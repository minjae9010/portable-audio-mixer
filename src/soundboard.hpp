#pragma once
#include "mixer_core.hpp"
#include <windows.h>
#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

// Files are decoded off the audio/UI threads, then mixed directly into the bus.
class Soundboard {
public:
    static constexpr int Slots=16, HotkeyBase=0x5100;
    static constexpr UINT QuickModifiers=MOD_CONTROL|MOD_ALT;
    static constexpr size_t MaxFrames=mix::Rate*300;
    using Audio=std::shared_ptr<const std::vector<int16_t>>;
    struct Item {
        int slot=0;
        std::wstring path, error;
        UINT modifiers=MOD_CONTROL|MOD_ALT, key=0;
        float gain=1;
        bool ready=false, playing=false, registered=false;
    };
private:
    struct Clip {
        Item info;
        Audio pcm;
        size_t cursor=0;
        unsigned stopping=0;
        float previousGain=1;
    };
    mutable std::mutex mutex_;
    std::array<Clip,Slots> clips_;
    HWND owner_=nullptr;
    std::wstring config_;
    std::thread loader_;
    std::atomic<bool> cancel_{false}, loading_{false};
    void loadPending();
    bool save();
    bool addEntry(const std::wstring& path,UINT modifiers,UINT key,std::wstring& error);
public:
    ~Soundboard();
    void attach(HWND owner, const std::wstring& configOverride=L"");
    void detach();
    void suspendHotkeys(bool suspend);
    std::vector<Item> items() const;
    bool loading() const { return loading_.load(); }
    bool add(const std::wstring& path, UINT modifiers, UINT key, std::wstring& error);
    // Stores the newly recorded audio as a persistent, initially unassigned clip.
    // A nonempty return with a warning means the WAV was saved but the list or
    // its settings could not be updated.
    std::wstring saveRecording(const std::vector<int16_t>& pcm,std::wstring& warning);
    bool changeHotkey(int slot, UINT modifiers, UINT key, std::wstring& error);
    UINT assignShortcut(int slot,std::wstring& error);
    void remove(int slot);
    void setGain(int slot,float value,bool persist=true);
    bool saveSettings() { return save(); }
    // Shares decoded samples without touching the on-air playback cursor.
    Audio previewAudio(int slot) const;
    bool toggle(int slot);
    void stopAll();
    void render(mix::Block& destination);
    // Same decoder used by imports and the integration test; never renders audio.
    static std::vector<int16_t> decode(const std::wstring& path, const std::atomic<bool>& cancelled,
                                     size_t pcmBudgetBytes=MaxFrames*4);
};
