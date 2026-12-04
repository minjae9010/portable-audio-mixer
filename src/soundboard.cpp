#include "soundboard.hpp"
#include "wav_writer.hpp"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <filesystem>
#include <cstring>

using Microsoft::WRL::ComPtr;
namespace {
void check(HRESULT hr) { if(FAILED(hr)) throw std::runtime_error("Media Foundation decode failed"); }
struct MediaUnavailable : std::runtime_error {
    MediaUnavailable() : std::runtime_error("Windows Media Foundation is unavailable") {}
};
class MediaLibraries {
    HMODULE platform_=LoadLibraryExW(L"mfplat.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    HMODULE reader_=LoadLibraryExW(L"mfreadwrite.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    template<class F> static F resolve(HMODULE module,const char* name) {
        return module ? reinterpret_cast<F>(GetProcAddress(module,name)) : nullptr;
    }
public:
    const decltype(&MFStartup) startup=resolve<decltype(&MFStartup)>(platform_,"MFStartup");
    const decltype(&MFShutdown) shutdown=resolve<decltype(&MFShutdown)>(platform_,"MFShutdown");
    const decltype(&MFCreateMediaType) mediaType=resolve<decltype(&MFCreateMediaType)>(platform_,"MFCreateMediaType");
    const decltype(&MFCreateSourceReaderFromURL) sourceReader=
        resolve<decltype(&MFCreateSourceReaderFromURL)>(reader_,"MFCreateSourceReaderFromURL");
    ~MediaLibraries() { if(reader_) FreeLibrary(reader_); if(platform_) FreeLibrary(platform_); }
};
struct MediaRuntime {
    const MediaLibraries& api;
    static const MediaLibraries& libraries() { static const MediaLibraries value; return value; }
    MediaRuntime() : api(libraries()) {
        if(!api.startup || !api.shutdown || !api.mediaType || !api.sourceReader) throw MediaUnavailable{};
        check(api.startup(MF_VERSION,MFSTARTUP_LITE));
    }
    ~MediaRuntime() { api.shutdown(); }
};
constexpr size_t MemoryBudget=128*1024*1024;
constexpr DWORD AllStreams=static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS);
constexpr DWORD AudioStream=static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
struct MemoryLimit : std::runtime_error {
    MemoryLimit() : std::runtime_error("Soundboard PCM memory limit exceeded") {}
};
std::wstring section(int slot) { return L"Sound"+std::to_wstring(slot); }
bool validHotkey(UINT modifiers,UINT key) {
    if(key==VK_SHIFT || key==VK_CONTROL || key==VK_MENU ||
       key==VK_LSHIFT || key==VK_RSHIFT || key==VK_LCONTROL || key==VK_RCONTROL ||
       key==VK_LMENU || key==VK_RMENU || key==VK_LWIN || key==VK_RWIN) return false;
    return key && key!=VK_F12 && key<=255 && modifiers && !(modifiers & ~(MOD_CONTROL|MOD_ALT|MOD_SHIFT));
}
}

std::vector<int16_t> Soundboard::decode(const std::wstring& path,const std::atomic<bool>& cancelled,size_t pcmBudgetBytes) {
    const size_t sampleBudget=std::min(MaxFrames*2,(pcmBudgetBytes/4)*2);
    if(!sampleBudget) throw MemoryLimit{};
    MediaRuntime runtime;
    if(!std::filesystem::is_regular_file(path)) throw std::runtime_error("Missing file");
    ComPtr<IMFSourceReader> reader;
    check(runtime.api.sourceReader(path.c_str(),nullptr,&reader));
    check(reader->SetStreamSelection(AllStreams,FALSE));
    check(reader->SetStreamSelection(AudioStream,TRUE));
    ComPtr<IMFMediaType> format; check(runtime.api.mediaType(&format));
    check(format->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Audio));
    check(format->SetGUID(MF_MT_SUBTYPE,MFAudioFormat_PCM));
    check(format->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS,2));
    check(format->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND,mix::Rate));
    check(format->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE,16));
    check(format->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT,4));
    check(format->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND,mix::Rate*4));
    check(reader->SetCurrentMediaType(AudioStream,nullptr,format.Get()));
    auto verify=[&] {
        ComPtr<IMFMediaType> actual; check(reader->GetCurrentMediaType(AudioStream,&actual));
        UINT32 rate=0,channels=0,bits=0; GUID subtype{};
        check(actual->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND,&rate));
        check(actual->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS,&channels));
        check(actual->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE,&bits));
        check(actual->GetGUID(MF_MT_SUBTYPE,&subtype));
        if(rate!=mix::Rate || channels!=2 || bits!=16 || subtype!=MFAudioFormat_PCM)
            throw std::runtime_error("Unsupported decoded format");
    };
    verify();
    std::vector<int16_t> result;
    while(!cancelled.load()) {
        DWORD flags=0; LONGLONG timestamp=0; ComPtr<IMFSample> sample;
        check(reader->ReadSample(AudioStream,0,nullptr,&flags,&timestamp,&sample));
        if(flags & MF_SOURCE_READERF_ERROR) throw std::runtime_error("Decode error");
        if(flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) verify();
        if(sample) {
            ComPtr<IMFMediaBuffer> buffer; check(sample->ConvertToContiguousBuffer(&buffer));
            DWORD length=0; check(buffer->GetCurrentLength(&length));
            if(length%4 || length/2>MaxFrames*2-result.size()) throw std::runtime_error("File exceeds five minutes");
            if(length/2>sampleBudget-result.size()) throw MemoryLimit{};
            const auto offset=result.size(), required=offset+length/2;
            if(required>result.capacity()) result.reserve(std::min(sampleBudget,std::max(required,result.capacity()*2)));
            result.resize(required);
            BYTE* bytes=nullptr; check(buffer->Lock(&bytes,nullptr,nullptr));
            if(length) std::memcpy(result.data()+offset,bytes,length);
            check(buffer->Unlock());
        }
        if(flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
    }
    if(cancelled.load()) throw std::runtime_error("Cancelled");
    if(result.empty()) throw std::runtime_error("No audio");
    return result;
}

Soundboard::~Soundboard() { detach(); cancel_=true; if(loader_.joinable()) loader_.join(); }
void Soundboard::attach(HWND owner,const std::wstring& configOverride) {
    owner_=owner; config_=configOverride;
    if(config_.empty()) {
        PWSTR base=nullptr;
        if(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&base))) {
            auto folder=std::filesystem::path(base)/L"PortableAudioMixer"; CoTaskMemFree(base);
            std::error_code ec; std::filesystem::create_directories(folder,ec);
            if(!ec) config_=(folder/L"soundboard.ini").wstring();
        }
    }
    for(int i=0;i<Slots;++i) clips_[i].info.slot=i;
    if(config_.empty()) return;
    for(int i=0;i<Slots;++i) {
        auto& c=clips_[i]; c.info.slot=i;
        wchar_t path[32768]{};
        GetPrivateProfileStringW(section(i).c_str(),L"Path",L"",path,32768,config_.c_str());
        if(!*path) continue;
        c.info.path=path;
        c.info.modifiers=GetPrivateProfileIntW(section(i).c_str(),L"Modifiers",MOD_CONTROL|MOD_ALT,config_.c_str());
        c.info.key=GetPrivateProfileIntW(section(i).c_str(),L"Key",0,config_.c_str());
        c.info.gain=std::clamp(GetPrivateProfileIntW(section(i).c_str(),L"Gain",100,config_.c_str()),0u,200u)/100.0f;
        c.info.registered=validHotkey(c.info.modifiers,c.info.key) &&
            RegisterHotKey(owner_,HotkeyBase+i,c.info.modifiers|MOD_NOREPEAT,c.info.key);
    }
    if(std::any_of(clips_.begin(),clips_.end(),[](const Clip& clip) { return !clip.info.path.empty(); }))
        loadPending();
}
void Soundboard::detach() {
    if(owner_) {
        std::lock_guard<std::mutex> lock(mutex_);
        for(auto& c:clips_) if(c.info.registered) { UnregisterHotKey(owner_,HotkeyBase+c.info.slot); c.info.registered=false; }
        owner_=nullptr;
    }
    stopAll();
}
void Soundboard::suspendHotkeys(bool suspend) {
    std::lock_guard<std::mutex> lock(mutex_);
    if(!owner_) return;
    for(auto& c:clips_) {
        if(c.info.path.empty()) continue;
        if(suspend) { if(c.info.registered) UnregisterHotKey(owner_,HotkeyBase+c.info.slot); c.info.registered=false; }
        else if(!c.info.registered) c.info.registered=validHotkey(c.info.modifiers,c.info.key) &&
            RegisterHotKey(owner_,HotkeyBase+c.info.slot,c.info.modifiers|MOD_NOREPEAT,c.info.key);
    }
}
bool Soundboard::save() {
    const auto saved=items();
    if(config_.empty()) return false;
    std::error_code configError;
    const bool exists=std::filesystem::exists(config_,configError);
    if(configError) return false;
    if(!exists) {
        HANDLE file=CreateFileW(config_.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file==INVALID_HANDLE_VALUE) return false;
        const WORD bom=0xfeff; DWORD written=0; const bool ok=WriteFile(file,&bom,sizeof(bom),&written,nullptr) && written==sizeof(bom);
        CloseHandle(file); if(!ok) return false;
    }
    bool ok=true;
    for(int slot=0;slot<Slots;++slot) {
        const auto name=section(slot);
        auto it=std::find_if(saved.begin(),saved.end(),[&](const Item& item){return item.slot==slot;});
        if(it==saved.end()) { if(!WritePrivateProfileStringW(name.c_str(),nullptr,nullptr,config_.c_str())) ok=false; continue; }
        const auto& info=*it;
        for(const auto& value:std::array<std::pair<std::wstring,std::wstring>,4>{{
            {L"Path",info.path},{L"Modifiers",std::to_wstring(info.modifiers)},
            {L"Key",std::to_wstring(info.key)},{L"Gain",std::to_wstring(static_cast<int>(info.gain*100+.5f))}}})
            if(!WritePrivateProfileStringW(name.c_str(),value.first.c_str(),value.second.c_str(),config_.c_str())) ok=false;
    }
    return ok;
}
std::vector<Soundboard::Item> Soundboard::items() const {
    std::lock_guard<std::mutex> lock(mutex_); std::vector<Item> out;
    for(const auto& c:clips_) if(!c.info.path.empty()) out.push_back(c.info);
    return out;
}
void Soundboard::loadPending() {
    if(loading_.exchange(true)) return;
    if(loader_.joinable()) loader_.join();
    try { loader_=std::thread([this] {
        const HRESULT com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        for(;;) {
            int i=0;
            std::wstring path;
            size_t available=MemoryBudget;
            { std::lock_guard<std::mutex> lock(mutex_);
              const auto pending=std::find_if(clips_.begin(),clips_.end(),[](const Clip& clip) {
                  return !clip.info.path.empty() && !clip.info.ready && clip.info.error.empty();
              });
              if(cancel_ || pending==clips_.end()) { loading_=false; break; }
              i=static_cast<int>(pending-clips_.begin());
              path=clips_[i].info.path;
              for(const auto& entry:clips_) if(entry.pcm) available-=entry.pcm->capacity()*sizeof(int16_t);
            }
            Audio pcm; std::wstring error;
            try { check(com); pcm=std::make_shared<const std::vector<int16_t>>(decode(path,cancel_,available)); }
            catch(const MemoryLimit&) { error=L"사운드보드 메모리 한도 128 MB를 초과했습니다."; }
            catch(const MediaUnavailable&) { error=L"Windows Media Foundation이 없습니다. Windows N에서는 미디어 기능 팩이 필요합니다."; }
            catch(...) { error=L"불러오기 실패: 파일·코덱·오디오 트랙을 확인하세요 (최대 5분)."; }
            std::lock_guard<std::mutex> lock(mutex_);
            auto& c=clips_[i]; if(c.info.path!=path) continue;
            c.pcm=std::move(pcm); c.info.ready=static_cast<bool>(c.pcm); c.info.error=error;
        }
        if(SUCCEEDED(com)) CoUninitialize();
    }); } catch(...) { loading_=false; throw; }
}
bool Soundboard::add(const std::wstring& path,UINT modifiers,UINT key,std::wstring& error) {
    error.clear();
    if(path.empty()) { error=L"등록할 오디오 파일을 선택하세요."; return false; }
    if(loading_) { error=L"파일을 불러오는 중입니다. 완료 후 추가하세요."; return false; }
    if(key && !validHotkey(modifiers,key)) { error=L"Ctrl / Alt / Shift와 다른 키를 조합하세요. F12는 사용할 수 없습니다."; return false; }
    return addEntry(path,modifiers,key,error);
}
bool Soundboard::addEntry(const std::wstring& path,UINT modifiers,UINT key,std::wstring& error) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it=std::find_if(clips_.begin(),clips_.end(),[](const Clip& c){return c.info.path.empty();});
        if(it==clips_.end()) { error=L"최대 16개까지 등록할 수 있습니다."; return false; }
        if(key && (!owner_ || !RegisterHotKey(owner_,HotkeyBase+it->info.slot,modifiers|MOD_NOREPEAT,key))) {
            error=L"이미 사용 중이거나 사용할 수 없는 단축키입니다."; return false;
        }
        it->info.path=path; it->info.modifiers=modifiers; it->info.key=key; it->info.registered=key!=0;
    }
    if(!save()) error=L"등록했지만 설정 저장에 실패했습니다.";
    loadPending(); return true;
}
std::wstring Soundboard::saveRecording(const std::vector<int16_t>& pcm,std::wstring& warning) {
    warning.clear();
    if(pcm.empty() || pcm.size()%2 || pcm.size()>MaxFrames*2) {
        warning=L"저장할 녹음이 없습니다.";
        return {};
    }
    if(config_.empty()) { warning=L"녹음을 저장할 폴더를 찾지 못했습니다."; return {}; }
    std::filesystem::path finalPath,partialPath;
    try {
        auto folder=std::filesystem::path(config_).parent_path()/L"recordings";
        std::filesystem::create_directories(folder);
        GUID id{}; check(CoCreateGuid(&id));
        wchar_t unique[40]{}; StringFromGUID2(id,unique,40);
        SYSTEMTIME now{}; GetLocalTime(&now);
        wchar_t name[100]{};
        swprintf_s(name,L"녹음 %04u-%02u-%02u %02u-%02u-%02u %.8ls.wav",
            static_cast<unsigned>(now.wYear),static_cast<unsigned>(now.wMonth),static_cast<unsigned>(now.wDay),
            static_cast<unsigned>(now.wHour),static_cast<unsigned>(now.wMinute),static_cast<unsigned>(now.wSecond),unique+1);
        finalPath=folder/name;
        partialPath=finalPath; partialPath+=L".part";
        {
            mix::WavWriter writer(partialPath);
            for(size_t offset=0;offset<pcm.size();offset+=mix::BlockFrames*2)
                writer.writePcm(pcm.data()+offset,std::min(pcm.size()-offset,size_t{mix::BlockFrames*2}));
            writer.finish();
        }
        std::filesystem::rename(partialPath,finalPath);
    } catch(...) {
        std::error_code ignored;
        if(!partialPath.empty()) std::filesystem::remove(partialPath,ignored);
        warning=L"녹음 WAV 파일을 저장하지 못했습니다. 저장 공간과 폴더 권한을 확인하세요.";
        return {};
    }
    const auto path=finalPath.wstring();
    try {
        if(!addEntry(path,MOD_CONTROL|MOD_ALT,0,warning))
            warning=L"WAV는 저장했지만 사운드박스에 추가하지 못했습니다. "+warning;
    } catch(...) { warning=L"WAV는 저장했지만 사운드박스 불러오기를 시작하지 못했습니다."; }
    return path;
}
bool Soundboard::changeHotkey(int slot,UINT modifiers,UINT key,std::wstring& error) {
    error.clear();
    if(slot<0 || slot>=Slots || (key ? !validHotkey(modifiers,key) : modifiers!=0)) {
        error=L"Ctrl, Alt, Shift 중 하나 이상과 키를 함께 누르세요. F12는 사용할 수 없습니다."; return false;
    }
    { std::lock_guard<std::mutex> lock(mutex_); auto& info=clips_[slot].info;
    if(info.path.empty()) return false;
    if(info.registered && info.modifiers==modifiers && info.key==key) return true;
    if(info.registered) UnregisterHotKey(owner_,HotkeyBase+slot);
    if(key && (!owner_ || !RegisterHotKey(owner_,HotkeyBase+slot,modifiers|MOD_NOREPEAT,key))) {
        info.registered=owner_ && validHotkey(info.modifiers,info.key) &&
            RegisterHotKey(owner_,HotkeyBase+slot,info.modifiers|MOD_NOREPEAT,info.key)!=FALSE;
        error=L"이미 사용 중이거나 사용할 수 없는 단축키입니다."; return false;
    }
    info.modifiers=modifiers; info.key=key; info.registered=key!=0;
    }
    if(!save()) error=L"변경했지만 설정 저장에 실패했습니다.";
    return true;
}
UINT Soundboard::assignShortcut(int slot,std::wstring& error) {
    constexpr UINT keys[]{'1','2','3','4','5','6','7','8','9','0',
        VK_F1,VK_F2,VK_F3,VK_F4,VK_F5,VK_F6,VK_F7,VK_F8,VK_F9,VK_F10,VK_F11};
    const auto registered=items();
    if(std::none_of(registered.begin(),registered.end(),[&](const auto& item){ return item.slot==slot; })) {
        error=L"클립을 찾을 수 없습니다.";
        return 0;
    }
    for(UINT key:keys) {
        // Preserve configured shortcuts, even when a different application currently owns one.
        if(std::any_of(registered.begin(),registered.end(),[&](const auto& item){
            return item.modifiers==QuickModifiers && item.key==key;
        })) continue;
        if(changeHotkey(slot,QuickModifiers,key,error)) return key;
    }
    error=L"자동으로 지정할 수 있는 키가 없습니다. 원하는 조합을 직접 입력하세요.";
    return 0;
}
void Soundboard::remove(int slot) {
    if(slot<0 || slot>=Slots) return;
    { std::lock_guard<std::mutex> lock(mutex_); auto& c=clips_[slot];
    if(c.info.registered) UnregisterHotKey(owner_,HotkeyBase+slot);
    c=Clip{}; c.info.slot=slot; }
    save();
}
void Soundboard::setGain(int slot,float value,bool persist) {
    if(slot<0 || slot>=Slots) return;
    { std::lock_guard<std::mutex> lock(mutex_);
    if(clips_[slot].info.path.empty()) return;
    clips_[slot].info.gain=std::clamp(mix::finiteSample(value),0.0f,2.0f); }
    if(persist) save();
}
Soundboard::Audio Soundboard::previewAudio(int slot) const {
    if(slot<0 || slot>=Slots) return {};
    std::lock_guard<std::mutex> lock(mutex_);
    return clips_[slot].pcm;
}
bool Soundboard::toggle(int slot) {
    if(slot<0 || slot>=Slots) return false;
    std::lock_guard<std::mutex> lock(mutex_); auto& c=clips_[slot];
    if(!c.info.ready) return false;
    if(c.info.playing && !c.stopping) c.stopping=240;
    else { c.cursor=0; c.stopping=0; c.previousGain=c.info.gain; c.info.playing=true; }
    return true;
}
void Soundboard::stopAll() {
    std::lock_guard<std::mutex> lock(mutex_);
    for(auto& c:clips_) { c.info.playing=false; c.cursor=0; c.stopping=0; }
}
void Soundboard::render(mix::Block& destination) {
    std::lock_guard<std::mutex> lock(mutex_);
    for(auto& c:clips_) {
        if(!c.info.playing) continue;
        const auto& pcm=*c.pcm;
        const size_t frames=pcm.size()/2;
        size_t index=0;
        for(auto& frame:destination) {
            if(c.cursor>=frames) { c.info.playing=false; break; }
            // Five millisecond edge fades avoid abrupt starts/stops.
            float envelope=std::min(1.0f,static_cast<float>(std::min(c.cursor+1,frames-c.cursor))/240);
            if(c.stopping) envelope*=static_cast<float>(c.stopping)/240;
            const float level=c.previousGain+(c.info.gain-c.previousGain)*static_cast<float>(++index)/mix::BlockFrames;
            const float gain=level*envelope/32768;
            frame.l+=pcm[c.cursor*2]*gain; frame.r+=pcm[c.cursor*2+1]*gain; ++c.cursor;
            if(c.stopping && !--c.stopping) { c.info.playing=false; break; }
        }
        c.previousGain=c.info.gain;
        if(c.cursor>=frames) c.info.playing=false;
    }
}
