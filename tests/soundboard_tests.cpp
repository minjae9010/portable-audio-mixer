#include "soundboard.hpp"
#include "clip_capture.hpp"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mftransform.h>
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <iostream>

using Microsoft::WRL::ComPtr;
namespace {
void require(bool ok,const char* message) { if(!ok) throw std::runtime_error(message); }
bool closeSample(float a,float b) { return std::abs(a-b)<.0001f; }
void check(HRESULT hr) { if(FAILED(hr)) { std::cerr << "HRESULT 0x" << std::hex << static_cast<unsigned>(hr) << '\n'; throw std::runtime_error("Media test failed"); } }
void wait(Soundboard& board) {
    const auto deadline=GetTickCount64()+15000;
    while(board.loading() && GetTickCount64()<deadline) Sleep(5);
    require(!board.loading(),"File loading must finish");
}
float peak(const mix::Block& block) {
    float value=0; for(const auto& frame:block) value=std::max(value,std::max(std::abs(frame.l),std::abs(frame.r))); return value;
}
// Generate our own fixtures: no network, devices, or playback.
void wav(const std::filesystem::path& path) {
    std::ofstream out(path,std::ios::binary);
    auto u16=[&](uint16_t n) { out.put(static_cast<char>(n)); out.put(static_cast<char>(n>>8)); };
    auto u32=[&](uint32_t n) { u16(static_cast<uint16_t>(n)); u16(static_cast<uint16_t>(n>>16)); };
    constexpr int frames=44100;
    out.write("RIFF",4); u32(36+frames*2); out.write("WAVEfmt ",8); u32(16); u16(1); u16(1);
    u32(44100); u32(88200); u16(2); u16(16); out.write("data",4); u32(frames*2);
    for(int i=0;i<frames;++i) u16(static_cast<uint16_t>(mix::toPcm(static_cast<float>(.25*std::sin(i*2*3.141592653589793*440/44100)))));
}
void compressed(const std::filesystem::path& path,const GUID& subtype,UINT32 bytesPerSecond) {
    std::cout << "Encoding fixture: " << path.filename().string() << std::endl;
    ComPtr<IMFSinkWriter> writer; check(MFCreateSinkWriterFromURL(path.c_str(),nullptr,nullptr,&writer));
    ComPtr<IMFMediaType> output;
    ComPtr<IMFCollection> types;
    check(MFTranscodeGetAudioOutputAvailableTypes(subtype,MFT_ENUM_FLAG_ALL,nullptr,&types));
    DWORD count=0; check(types->GetElementCount(&count));
    bool found=false;
    for(DWORD i=0;i<count;++i) {
        ComPtr<IUnknown> unknown; check(types->GetElement(i,&unknown));
        ComPtr<IMFMediaType> candidate; check(unknown.As(&candidate));
        UINT32 channels=0,rate=0,bytes=0;
        candidate->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS,&channels);
        candidate->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND,&rate);
        candidate->GetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND,&bytes);
        if(channels==2 && rate==44100 && bytes==bytesPerSecond) { output=candidate; found=true; break; }
    }
    require(found,"Expected audio encoding format must be available");
    DWORD stream=0; check(writer->AddStream(output.Get(),&stream));
    ComPtr<IMFMediaType> input; check(MFCreateMediaType(&input));
    check(input->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Audio));
    check(input->SetGUID(MF_MT_SUBTYPE,MFAudioFormat_PCM));
    check(input->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS,2));
    check(input->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND,44100));
    check(input->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE,16));
    check(input->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT,4));
    check(input->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND,44100*4));
    check(writer->SetInputMediaType(stream,input.Get(),nullptr)); check(writer->BeginWriting());
    for(int block=0;block<100;++block) {
        ComPtr<IMFMediaBuffer> buffer; check(MFCreateMemoryBuffer(441*4,&buffer)); BYTE* data=nullptr;
        check(buffer->Lock(&data,nullptr,nullptr)); auto* pcm=reinterpret_cast<int16_t*>(data);
        for(int i=0;i<441;++i) { auto v=mix::toPcm(static_cast<float>(.25*std::sin((block*441+i)*2*3.141592653589793*440/44100))); pcm[2*i]=v; pcm[2*i+1]=v; }
        check(buffer->Unlock()); check(buffer->SetCurrentLength(441*4));
        ComPtr<IMFSample> sample; check(MFCreateSample(&sample)); check(sample->AddBuffer(buffer.Get()));
        check(sample->SetSampleTime(block*100000LL)); check(sample->SetSampleDuration(100000));
        check(writer->WriteSample(stream,sample.Get()));
    }
    check(writer->Finalize());
}
}
int main(int argc,char** argv) {
    check(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
    try {
        const auto root=std::filesystem::absolute(argc>1 ? argv[1] : "soundboard-fixtures");
        std::filesystem::create_directories(root);
        auto source=root/L"테스트 클립.wav",config=root/L"settings.ini";
        wav(source);
        check(MFStartup(MF_VERSION));
        compressed(root/L"tone.mp3",MFAudioFormat_MP3,16000);
        compressed(root/L"tone.mp4",MFAudioFormat_AAC,20000);
        MFShutdown();
        std::atomic<bool> cancelled{false};
        for(const auto& file:{source,root/L"tone.mp3",root/L"tone.mp4"}) {
            auto decoded=Soundboard::decode(file.wstring(),cancelled);
            std::cout << "Decoded " << file.extension().string() << ": " << decoded.size()/2 << " frames" << std::endl;
            require(decoded.size()>80000 && decoded.size()<120000,"Encoded fixtures must decode to approximately one second including codec delay/padding");
            float maximum=0;
            unsigned crossings=0;
            for(size_t i=0;i<decoded.size();i+=2) {
                maximum=std::max(maximum,std::abs(decoded[i]/32768.0f));
                if(i>=12000 && i<72000 && decoded[i-2]<0 && decoded[i]>=0) ++crossings;
                require(std::abs(static_cast<int>(decoded[i])-decoded[i+1])<16,"Mono/dual-mono fixtures must stay centered");
            }
            require(maximum>.2f && maximum<.4f,"Decode must preserve tone level");
            const double frequency=crossings*48000.0/30000;
            std::cout << "Tone frequency: " << frequency << " Hz" << std::endl;
            require(frequency>410 && frequency<460,"Resampling must preserve pitch instead of reinterpreting 44.1 kHz samples");
        }
        bool rejected=false;
        try { Soundboard::decode((root/L"missing.mp4").wstring(),cancelled); } catch(...) { rejected=true; }
        require(rejected,"Missing files must fail clearly");
        for(size_t budget:{size_t{0},size_t{3},size_t{4096}}) {
            rejected=false;
            try { Soundboard::decode(source.wstring(),cancelled,budget); }
            catch(const std::runtime_error& e) {
                rejected=std::string(e.what())=="Soundboard PCM memory limit exceeded";
            }
            require(rejected,"Decoding must reject exhausted PCM budgets before retaining oversized buffers");
        }
        auto bounded=Soundboard::decode(source.wstring(),cancelled,256*1024);
        require(!bounded.empty() && bounded.capacity()*sizeof(int16_t)<=256*1024,
                "Decoder allocation growth must respect the remaining PCM budget");
        HWND owner=CreateWindowExW(0,L"STATIC",L"SoundboardTest",0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
        require(owner!=nullptr,"Test window");
        constexpr UINT modifiers=MOD_CONTROL|MOD_ALT|MOD_SHIFT;
        std::wstring recordedPath;
        {
            Soundboard board; board.attach(owner,config.wstring()); wait(board);
            // Clear only our fixture registrations if this test is rerun.
            for(const auto& item:board.items()) board.remove(item.slot);
            std::wstring error;
            require(!board.add(L"",modifiers,VK_F10,error),"An empty path must not consume a slot or hotkey");
            for(UINT key:{UINT(VK_CONTROL),UINT(VK_LSHIFT),UINT(VK_RMENU),UINT(VK_LWIN),UINT(VK_F12)})
                require(!board.add(source.wstring(),modifiers,key,error),"Modifier-only and reserved shortcut keys must be rejected");
            const bool added=board.add(source.wstring(),modifiers,VK_F10,error);
            if(!added) std::cerr << "Add failed, Windows error " << GetLastError() << ", message length " << error.size() << '\n';
            require(added,"Register WAV with a global hotkey"); wait(board);
            auto items=board.items(); require(items.size()==1 && items[0].ready,"Asynchronous decode must publish a ready clip");
            int slot=items[0].slot;
            require(!RegisterHotKey(owner,0x5200,modifiers,VK_F10),"Registered global combination must be reserved");
            require(!board.add(source.wstring(),modifiers,VK_F10,error),"Duplicate combinations must be rejected");
            require(RegisterHotKey(owner,0x5201,modifiers,VK_F9)!=FALSE,"Reserve conflict key");
            require(!board.changeHotkey(slot,modifiers,VK_F9,error),"Conflicting hotkey changes must fail");
            require(board.items()[0].registered,"Failed changes must restore the original hotkey");
            UnregisterHotKey(owner,0x5201);
            require(board.changeHotkey(slot,modifiers,VK_F8,error),"Hotkey reassignment must work");
            board.setGain(slot,1.5f);
            require(board.toggle(slot),"Ready clip can start"); mix::Block block{}; board.render(block);
            require(peak(block)>.3f && peak(block)<.4f,"Clip gain must reach the outgoing block");
            const auto firstBlock=block;
            require(board.toggle(slot),"Same shortcut stops a playing clip"); block.fill({}); board.render(block);
            block.fill({}); board.render(block); require(peak(block)==0,"Stopped clips must not replay stale audio");
            require(board.toggle(slot),"Pressing once more restarts a stopped clip");
            block.fill({}); board.render(block);
            require(closeSample(block[0].l,firstBlock[0].l) && closeSample(block[240].l,firstBlock[240].l),
                    "The restarted clip begins at its first sample");
            require(board.toggle(slot) && board.toggle(slot),"A quick stop and restart must cancel the pending fade");
            block.fill({}); board.render(block);
            require(closeSample(block[240].l,firstBlock[240].l) && board.items()[0].playing,
                    "Restarting before a fade is rendered still starts from the beginning");
            for(int i=0;i<110;++i) { block.fill({}); board.render(block); }
            require(!board.items()[0].playing && peak(block)==0,"Clip must stop at EOF without looping");
            board.toggle(slot); board.stopAll(); block.fill({.1f,-.1f}); board.render(block);
            require(std::abs(block[0].l-.1f)<.00001f,"Stopping the mix must clear queued soundboard playback");
            board.detach();
        }
        {
            Soundboard restored; restored.attach(owner,config.wstring()); wait(restored);
            auto items=restored.items();
            require(items.size()==1 && items[0].ready && items[0].path==source.wstring(),"Unicode file registrations must survive restart");
            require(items[0].key==VK_F8 && items[0].gain==1.5f && items[0].registered,"Hotkey and gain must survive restart");
            restored.remove(items[0].slot); require(restored.items().empty(),"Removing a registration must remove its audio");
            require(RegisterHotKey(owner,0x5200,modifiers,VK_F8)!=FALSE,"Removing a clip must release the hotkey"); UnregisterHotKey(owner,0x5200);
            std::wstring error;
            const auto unavailable=root/L"absent-parent"/L"tone.wav";
            require(restored.add(unavailable.wstring(),modifiers,VK_F8,error),"Unavailable files must keep a manageable registration");
            wait(restored);
            require(restored.items().size()==1 && !restored.items()[0].error.empty() && !restored.items()[0].ready,
                    "A failed import must leave a visible error and be unplayable");
            require(restored.add(source.wstring(),modifiers,VK_F10,error),"Adding another clip after an import error must work");
            mix::ClipCapture recorder;
            mix::Block app, mic, audible;
            app.fill({.25f,-.125f}); mic.fill({.125f,.25f});
            recorder.start();
            for(int i=0;i<10;++i) recorder.push(app);
            recordedPath=restored.saveRecording(recorder.take(),error);
            require(!recordedPath.empty() && error.empty(),"An app recording must persist to WAV and enter the soundbox automatically");
            wait(restored);
            items=restored.items();
            require(items.size()==3 && !items[0].ready && items[1].ready && items[2].ready,"A broken file must not block later registrations");
            require(items[2].path==recordedPath && !items[2].registered && !items[2].key,
                    "The recording must not claim a global shortcut before the user assigns it");
            const auto preview=restored.previewAudio(items[2].slot);
            require(preview && !preview->empty() && preview==restored.previewAudio(items[2].slot),
                    "Preview uses the decoded samples without copying the clip");
            mix::Block silent{};
            restored.render(silent);
            require(peak(silent)==0 && !restored.items()[2].playing,
                    "Reading preview audio must not activate the outgoing clip");
            require(restored.toggle(items[2].slot),"A recorded clip is playable without a hotkey");
            mix::Block rendered{}; restored.render(rendered);
            audible=mix::compose(mix::Route::Soundbox,app,mic,rendered);
            require(std::abs(audible.back().l-.375f)<.001f && std::abs(audible.back().r-.125f)<.001f,
                    "The saved recording and live mic must be combined without repeating the app input");
            restored.remove(items[0].slot); restored.remove(items[1].slot);
        }
        {
            Soundboard restored; restored.attach(owner,config.wstring()); wait(restored);
            const auto items=restored.items();
            require(items.size()==1 && items[0].ready && items[0].path==recordedPath && items[0].key==0,
                    "Saved recordings and their unassigned state must survive restart");
            std::wstring error;
            require(restored.changeHotkey(items[0].slot,modifiers,VK_F10,error) && restored.items()[0].registered,
                    "A saved recording must support later shortcut assignment");
            require(restored.changeHotkey(items[0].slot,0,0,error) && !restored.items()[0].key && !restored.items()[0].registered,
                    "Clearing a shortcut must return the clip to an unassigned state");
            require(RegisterHotKey(owner,0x5200,modifiers,VK_F10)!=FALSE,"Clearing a shortcut must release it");
            UnregisterHotKey(owner,0x5200);
            restored.remove(items[0].slot);
            require(std::filesystem::exists(recordedPath),"Removing the registration must preserve the source WAV");
            std::filesystem::remove(recordedPath);
        }
        DestroyWindow(owner);
        std::cout << "PASS: MP3/MP4/WAV decode, resampling, mixing, stop/EOF, hotkeys, conflicts and persistence\n";
        CoUninitialize(); return 0;
    } catch(const std::exception& e) { std::cerr << "FAIL: " << e.what() << '\n'; CoUninitialize(); return 1; }
}
