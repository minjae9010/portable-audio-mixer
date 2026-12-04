#pragma once
#include "mixer_core.hpp"
#include <windows.h>
#include <array>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <memory>

// Sends the chosen mixer feed to the default speakers. Never captures another device.
class MixMonitor {
public:
    enum class Feed { FullMix,Clips };
private:
    HANDLE wake_{};
    std::thread worker_;
    std::atomic<bool> stopping_{false}, running_{false}, failed_{false};
    std::atomic<unsigned> revision_{0};
    mutable std::mutex mutex_;
    std::wstring text_;
    std::array<mix::Block, 4> queue_{};
    size_t head_ = 0, count_ = 0;
    Feed feed_=Feed::FullMix;
    void status(std::wstring text);
    void run(std::wstring excludedEndpoint) noexcept;
public:
    std::atomic<bool> enabled{false}, active{false};
    std::atomic<uint64_t> dropped{0};
    MixMonitor();
    ~MixMonitor();
    MixMonitor(const MixMonitor&) = delete;
    void enable(bool value,Feed feed=Feed::FullMix);
    void start(std::wstring excludedEndpoint);
    void push(const mix::Block& block,Feed feed=Feed::FullMix);
    void stop();
    std::wstring statusText() const;
};

// A clip preview has its own WASAPI render stream and playback cursor.
// It never feeds the mixer, microphone output, or recording queues.
class ClipPreview {
public:
    using Audio=std::shared_ptr<const std::vector<int16_t>>;
    enum class State { Idle, Opening, Playing, Complete, Blocked, Failed };
private:
    HANDLE stop_{};
    std::thread worker_;
    std::atomic<State> state_{State::Idle};
    std::atomic<float> gain_{1};
    void run(Audio audio,std::wstring excludedEndpoint) noexcept;
public:
    ~ClipPreview() { stop(); }
    bool play(Audio audio,float gain,std::wstring excludedEndpoint={});
    void stop();
    void setGain(float gain) { gain_=std::clamp(mix::finiteSample(gain),0.0f,2.0f); }
    State state() const { return state_.load(); }
    bool active() const { const auto s=state(); return s==State::Opening || s==State::Playing; }
};
