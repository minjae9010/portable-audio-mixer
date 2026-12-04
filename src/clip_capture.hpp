#pragma once
#include "mixer_core.hpp"
#include <mutex>
#include <utility>

namespace mix {
enum class Route { Live, Soundbox };

// The microphone is shared by both modes, independently of the selected bed.
inline Block compose(Route route,const Block& apps,const Block& voice,const Block& clips) {
    Block out=route==Route::Live ? apps : clips;
    add(out,voice);
    return out;
}
// The Soundbox speaker cue is taken before adding the microphone. The live
// tab still monitors the final outgoing mix as before.
inline const Block& speakerMonitorBlock(Route route,const Block& finalMix,const Block& clips) {
    return route==Route::Soundbox ? clips : finalMix;
}

class ClipCapture {
public:
    static constexpr size_t MaxFrames=Rate*300;
    struct State { bool recording; size_t frames; };
private:
    static constexpr size_t MaxSamples=MaxFrames*2;
    mutable std::mutex mutex_;
    std::vector<int16_t> samples_;
    bool recording_=false;
public:
    void start() {
        std::vector<int16_t> next;
        next.reserve(MaxSamples); // No allocation or file I/O in push().
        std::lock_guard<std::mutex> lock(mutex_);
        samples_.swap(next);
        recording_=true;
    }
    void halt() {
        std::lock_guard<std::mutex> lock(mutex_);
        recording_=false;
    }
    State state() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return {recording_,samples_.size()/2};
    }
    std::vector<int16_t> take() {
        std::lock_guard<std::mutex> lock(mutex_);
        recording_=false;
        return std::exchange(samples_,{});
    }
    void push(const Block& apps) {
        std::lock_guard<std::mutex> lock(mutex_);
        if(!recording_) return;
        for(const auto& frame:apps) {
            samples_.push_back(toPcm(frame.l));
            samples_.push_back(toPcm(frame.r));
        }
        static_assert(MaxFrames%BlockFrames==0,"The recording limit must end on a block boundary");
        if(samples_.size()==MaxSamples) recording_=false;
    }
};
} // namespace mix
