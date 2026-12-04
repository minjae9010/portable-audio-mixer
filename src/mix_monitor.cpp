#include "mix_monitor.hpp"
#include "virtual_microphone.hpp"
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <memory>
#include <stdexcept>
#include <sstream>

using Microsoft::WRL::ComPtr;
namespace {
struct Failure { HRESULT hr; };
void check(HRESULT hr) { if (FAILED(hr)) throw Failure{hr}; }
struct Apartment {
    Apartment() { check(CoInitializeEx(nullptr, COINIT_MULTITHREADED)); }
    ~Apartment() { CoUninitialize(); }
};
struct SpeakerSink {
    ComPtr<IAudioClient> client;
    ComPtr<IAudioRenderClient> writer;
    UINT32 capacity = 0;
    explicit SpeakerSink(const std::wstring& excludedEndpoint,bool refuseCable=false) {
        ComPtr<IMMDeviceEnumerator> enumerator; ComPtr<IMMDevice> device;
        check(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator)));
        check(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device));
        LPWSTR raw = nullptr; check(device->GetId(&raw));
        const std::wstring id(raw); CoTaskMemFree(raw);
        if (id == excludedEndpoint) throw Failure{E_INVALIDARG};
        if(refuseCable) {
            const auto cables=virtual_mic::cables();
            if(std::any_of(cables.begin(),cables.end(),[&](const auto& cable){
                return virtual_mic::endpointBelongsTo(device.Get(),enumerator.Get(),cable);
            })) throw Failure{E_INVALIDARG};
        }
        check(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
            reinterpret_cast<void**>(client.GetAddressOf())));
        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_PCM; format.nChannels = 2;
        format.nSamplesPerSec = mix::Rate; format.wBitsPerSample = 16;
        format.nBlockAlign = 4; format.nAvgBytesPerSec = mix::Rate * 4;
        check(client->Initialize(AUDCLNT_SHAREMODE_SHARED,
            AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
            1000000, 0, &format, nullptr));
        check(client->GetBufferSize(&capacity));
        check(client->GetService(IID_PPV_ARGS(&writer)));
        check(client->Start());
    }
    ~SpeakerSink() { if (client) client->Stop(); }
    UINT32 pending() {
        UINT32 padding = 0; check(client->GetCurrentPadding(&padding));
        return padding;
    }
    bool writable() {
        const auto padding=pending();
        return padding <= capacity && capacity-padding >= mix::BlockFrames;
    }
    void push(const mix::Block& block) {
        BYTE* target = nullptr; check(writer->GetBuffer(mix::BlockFrames, &target));
        auto* pcm = reinterpret_cast<int16_t*>(target);
        for (size_t i = 0; i < block.size(); ++i) {
            pcm[2*i] = mix::toPcm(block[i].l); pcm[2*i+1] = mix::toPcm(block[i].r);
        }
        check(writer->ReleaseBuffer(mix::BlockFrames, 0));
    }
};
}
MixMonitor::MixMonitor() : wake_(CreateEventW(nullptr, FALSE, FALSE, nullptr)) {
    if (!wake_) throw std::runtime_error("Cannot create mix monitor event");
}
MixMonitor::~MixMonitor() { stop(); CloseHandle(wake_); }
void MixMonitor::status(std::wstring text) { std::lock_guard<std::mutex> lock(mutex_); text_ = std::move(text); }
std::wstring MixMonitor::statusText() const {
    if (!enabled.load()) return running_.load() ? L"믹스 듣기 꺼짐 · 가상 마이크 송출은 유지됩니다." : L"믹스 듣기 꺼짐 · 위의 믹스 시작을 눌러 송출하세요.";
    if (!running_.load() && !failed_.load()) return L"믹스를 시작하면 같은 소리를 Windows 기본 스피커로 들려줍니다.";
    std::lock_guard<std::mutex> lock(mutex_); return text_;
}
void MixMonitor::enable(bool value,Feed feed) {
    { std::lock_guard<std::mutex> lock(mutex_);
      head_=count_=0; feed_=feed; enabled=value; failed_=false; ++revision_; }
    SetEvent(wake_);
}
void MixMonitor::start(std::wstring excludedEndpoint) {
    stop(); stopping_ = false; failed_ = false; dropped = 0;
    status(L"스피커 연결 중…"); running_ = true;
    try { worker_ = std::thread(&MixMonitor::run, this, std::move(excludedEndpoint)); }
    catch (...) { running_ = false; failed_ = true; status(L"스피커 듣기를 시작하지 못했습니다."); }
}
void MixMonitor::push(const mix::Block& block,Feed feed) {
    if (!enabled.load() || !active.load()) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // A block in flight from the old tab must not enter the new monitor feed.
        if(!enabled.load() || feed!=feed_) return;
        if (count_ == queue_.size()) { head_ = (head_+1)%queue_.size(); --count_; ++dropped; }
        queue_[(head_+count_)%queue_.size()] = block; ++count_;
    }
    SetEvent(wake_);
}
void MixMonitor::stop() {
    stopping_ = true; SetEvent(wake_);
    if (worker_.joinable()) worker_.join();
    active = false; running_ = false;
    std::lock_guard<std::mutex> lock(mutex_); head_ = count_ = 0;
}
void MixMonitor::run(std::wstring excludedEndpoint) noexcept {
    try {
        Apartment apartment;
        std::unique_ptr<SpeakerSink> speakers;
        unsigned revision = revision_.load();
        while (!stopping_.load()) {
            if (revision != revision_.load()) {
                speakers.reset(); active = false; revision = revision_.load();
            }
            if (!enabled.load()) {
                speakers.reset(); active = false;
                { std::lock_guard<std::mutex> lock(mutex_); head_ = count_ = 0; }
            } else if (!failed_.load()) {
                try {
                    if (!speakers) {
                        speakers = std::make_unique<SpeakerSink>(excludedEndpoint,true);
                        status(L"최종 믹스를 Windows 기본 스피커로 듣는 중"); active = true;
                    }
                    while (enabled.load() && revision==revision_.load() && !stopping_.load() && speakers->writable()) {
                        mix::Block block;
                        { std::lock_guard<std::mutex> lock(mutex_);
                          if (!count_) break;
                          block = queue_[head_]; head_ = (head_+1)%queue_.size(); --count_; }
                        speakers->push(block);
                    }
                } catch (const Failure& f) {
                    speakers.reset(); active = false; failed_ = true;
                    if (f.hr == E_INVALIDARG) status(L"Windows 기본 출력을 가상 마이크 대신 실제 스피커로 설정하세요.");
                    else { std::wostringstream text; text << L"스피커 연결 실패 (0x" << std::hex << static_cast<unsigned long>(f.hr) << L"). 듣기를 껐다 켜서 다시 시도하세요."; status(text.str()); }
                }
            }
            WaitForSingleObject(wake_, enabled.load() ? 5 : 100);
        }
    } catch (...) { failed_ = true; status(L"스피커 듣기 오류 · 가상 마이크 송출은 계속됩니다."); }
    active = false; running_ = false;
}

bool ClipPreview::play(Audio audio,float gain,std::wstring excludedEndpoint) {
    stop();
    if(!audio || audio->empty() || audio->size()%2) return false;
    stop_=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    if(!stop_) { state_=State::Failed; return false; }
    setGain(gain);
    state_=State::Opening;
    try { worker_=std::thread(&ClipPreview::run,this,std::move(audio),std::move(excludedEndpoint)); }
    catch(...) { stop(); state_=State::Failed; return false; }
    return true;
}
void ClipPreview::stop() {
    if(stop_) SetEvent(stop_);
    if(worker_.joinable()) worker_.join();
    if(stop_) { CloseHandle(stop_); stop_=nullptr; }
    state_=State::Idle;
}
void ClipPreview::run(Audio audio,std::wstring excludedEndpoint) noexcept {
    try {
        Apartment apartment;
        SpeakerSink speakers(excludedEndpoint,true);
        state_=State::Playing;
        size_t cursor=0;
        const size_t frames=audio->size()/2;
        float previous=gain_.load();
        auto stopping=[&](DWORD wait) { return WaitForSingleObject(stop_,wait)!=WAIT_TIMEOUT; };
        while(cursor<frames && !stopping(0)) {
            if(!speakers.writable()) { if(stopping(5)) break; continue; }
            mix::Block block{};
            const float target=gain_.load();
            const size_t count=std::min(frames-cursor,block.size());
            for(size_t i=0;i<count;++i,++cursor) {
                const auto edge=std::min(1.0f,static_cast<float>(std::min(cursor+1,frames-cursor))/240.0f);
                const auto level=(previous+(target-previous)*static_cast<float>(i+1)/mix::BlockFrames)*edge/32768.0f;
                block[i]={(*audio)[cursor*2]*level,(*audio)[cursor*2+1]*level};
            }
            previous=target;
            if(!stopping(0)) speakers.push(block);
        }
        // Let the last audio leave the device buffer before closing the stream.
        const auto deadline=GetTickCount64()+2000;
        while(!stopping(5) && speakers.pending() && GetTickCount64()<deadline) {}
        state_=State::Complete;
    } catch(const Failure& error) { state_=error.hr==E_INVALIDARG ? State::Blocked : State::Failed; }
      catch(...) { state_=State::Failed; }
}
