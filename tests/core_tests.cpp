#include "mixer_core.hpp"
#include "wav_writer.hpp"
#include "mix_output.hpp"
#include "clip_capture.hpp"
#include "../shared/pcm_ring.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
int assertions = 0;
void require(bool condition, const char* message) {
    ++assertions;
    if (!condition) throw std::runtime_error(message);
}
bool near(float a, float b) { return std::abs(a-b) < 0.0001f; }
std::vector<int16_t> constant(int frames, int16_t left, int16_t right) {
    std::vector<int16_t> v(static_cast<size_t>(frames)*2);
    for (int i = 0; i < frames; ++i) { v[2*i] = left; v[2*i+1] = right; }
    return v;
}
uint32_t u32(const std::vector<unsigned char>& v, size_t n) {
    return uint32_t(v[n]) | (uint32_t(v[n+1]) << 8) | (uint32_t(v[n+2]) << 16) | (uint32_t(v[n+3]) << 24);
}
void timelineTests() {
    auto pcm = constant(8, 8192, -16384);
    mix::Timeline timeline(8);
    timeline.put(-2, pcm.data(), 8, false);
    require(timeline.late == 2, "negative pre-epoch samples must be discarded");
    auto a = timeline.take(0);
    require(near(a.l, 0.25f) && near(a.r, -0.5f), "stereo PCM decode");
    require(near(timeline.take(0).l, 0), "consumed data must not be replayed");
    for (int i = 1; i < 8; ++i) timeline.take(i);
    require(timeline.missing == 2, "missing packet tail becomes silence");
    require(near(timeline.take(8).l, 0), "old ring slot cannot replay after wrap");
    timeline.put(0, pcm.data(), 1, false);
    require(timeline.late == 3, "late arrival must not change emitted audio");
    timeline.put(30, pcm.data(), 8, false);
    require(timeline.overflow == 8, "future data beyond bounded ring must be counted");
    timeline.put(9, nullptr, 1, true);
    require(near(timeline.take(9).l, 0), "silent flag does not dereference null");
    timeline.put(10, pcm.data(), 1, false);
    require(near(timeline.take(10).r, -0.5f), "ring still works after gaps and wrap");
    require(mix::samplePosition(100010000, 100000000) == 48, "QPC to 48 kHz conversion");
    require(mix::samplePosition(99990000, 100000000) == -48, "QPC before epoch stays signed");
    bool rejected = false;
    try { mix::Timeline invalid(0); } catch (const std::invalid_argument&) { rejected = true; }
    require(rejected, "zero capacity must be rejected");
}
void mixingTests() {
    auto p = constant(1440, 16384, -16384), v = constant(1440, 8192, 8192);
    mix::Timeline process, mic; mix::Mixer mixer; mix::Block output;
    process.put(0, p.data(), 1440, false); mic.put(0, v.data(), 1440, false);
    const auto first = mixer.render(process, mic, 0, 1, 1, output);
    require(near(output[0].l, 0.75f) && near(output[479].r, -0.25f), "independent source sum");
    require(near(first.process, 0.5f) && near(first.mic, 0.25f), "input meters");
    require(first.clipped == 0 && near(first.output, 0.75f), "output meter");
    mixer.render(process, mic, 480, 0, 2, output);
    require(near(output[479].l, 0.5f) && near(output[479].r, 0.5f), "gain ramp reaches independent targets");
    require(output[0].l > output[479].l, "gain changes ramp across a block");
    mixer.render(process, mic, 960, 0, 2, output);
    require(near(output[0].l, 0.5f) && near(output[479].l, 0.5f), "stable independent mute and gain");
    mix::Timeline p2, m2; mix::Mixer clipMixer;
    p2.put(0, p.data(), 480, false); m2.put(0, p.data(), 480, false);
    const auto clipped = clipMixer.render(p2, m2, 0, 2, 2, output);
    require(clipped.clipped == 480, "clip counter counts frames");
    require(output[479].l == 1 && output[479].r == -1, "hard clipping contains PCM range");
    mix::Timeline empty1, empty2;
    clipMixer.render(empty1, empty2, 0, 1, 1, output);
    for (const auto f : output) require(f.l == 0 && f.r == 0, "missing inputs are silence");
    require(mix::toPcm(-1) == -32768 && mix::toPcm(1) == 32767, "PCM full scale");
    require(mix::toPcm(4) == 32767 && mix::toPcm(-4) == -32768, "PCM clamp");
    require(mix::toPcm(std::numeric_limits<float>::quiet_NaN()) == 0, "NaN containment");
}
void wavTests(const std::filesystem::path& path) {
    mix::Block block{}; block[0] = {1, -1};
    {
        mix::WavWriter writer(path); writer.write(block); writer.write(block); writer.finish(); writer.finish();
    }
    std::ifstream file(path, std::ios::binary);
    std::vector<unsigned char> data((std::istreambuf_iterator<char>(file)), {});
    require(data.size() == 44 + 480*4*2, "WAV size");
    require(std::string(data.begin(), data.begin()+4) == "RIFF", "RIFF signature");
    require(u32(data, 4) == data.size()-8, "RIFF patched size");
    require(u32(data, 24) == 48000 && u32(data, 28) == 192000, "WAV sample rate and byte rate");
    require(u32(data, 40) == 3840, "WAV patched data size");
    require(data[44] == 0xff && data[45] == 0x7f && data[46] == 0 && data[47] == 0x80, "PCM little-endian stereo");
    bool rejected = false;
    try { mix::WavWriter invalid(path / "absent" / "bad.wav"); } catch (const std::runtime_error&) { rejected = true; }
    require(rejected, "invalid output path is reported");
}
void outputFaderTests() {
    mix::OutputControl output;
    output.gain=2;
    mix::OutputFader boost(output.target());
    mix::Block amplified; amplified.fill({.3f,-.2f});
    require(near(boost.apply(amplified,output),.6f) && near(amplified.back().r,-.4f),"200 percent must amplify both stereo channels");
    amplified.fill({.8f,-.8f}); boost.apply(amplified,output);
    require(mix::limit(amplified)==mix::BlockFrames && near(amplified.back().l,1) && near(amplified.back().r,-1),"Boost overload must be counted and bounded before output");
    output.gain=10;
    require(near(output.target(),2),"Excessive boost must be bounded");
    output.gain=.5f;
    mix::OutputFader fader(output.target());
    mix::Block block; block.fill({.8f,-.4f});
    float peak=fader.apply(block,output);
    require(near(peak,.4f) && near(block.back().l,.4f) && near(block.back().r,-.2f),"Master gain must scale the mixed stereo signal and its meter");
    block.fill({1.6f,-1.6f}); fader.apply(block,output);
    require(mix::limit(block)==0 && near(block.back().l,.8f),"Master attenuation must preserve headroom before final limiting");
    output.muted=true; block.fill({.8f,-.4f}); fader.apply(block,output);
    require(block.front().l>0 && near(block.back().l,0),"Mute must ramp over one block without a discontinuous gain step");
    block.fill({.8f,-.4f}); peak=fader.apply(block,output);
    require(near(peak,0),"Muted outgoing audio must be silent");
    for(const auto& frame:block) require(near(frame.l,0) && near(frame.r,0),"Mute must silence both output channels");
    output.gain=.25f; block.fill({.8f,-.4f});
    require(near(fader.apply(block,output),0),"Changing the fader while muted must not leak audio");
    output.muted=false; block.fill({.8f,-.4f}); fader.apply(block,output);
    require(block.front().l<block.back().l && near(block.back().l,.2f),"Unmute must restore the selected gain with a ramp");
    output.muted=true; mix::OutputFader restarted(output.target()); block.fill({1,1});
    require(near(restarted.apply(block,output),0),"Starting a mix while muted must not leak an initial audio block");
}
void independentInputTests() {
    mix::Block a,b,sum{}; a.fill({.8f,-.4f}); b.fill({.4f,.8f});
    mix::InputFader appA(.25f),appB(.5f);
    appA.apply(a,.25f); appB.apply(b,.5f);
    mix::add(sum,a); mix::add(sum,b);
    require(near(sum[0].l,.4f) && near(sum[0].r,.3f),"Independent app gains must affect only their contributions to the shared mix");
    b.fill({.4f,.8f}); appB.apply(b,0); b.fill({.4f,.8f}); appB.apply(b,0);
    sum=a; mix::add(sum,b);
    require(near(sum[0].l,.2f) && near(sum[0].r,-.1f),"Muting one app must leave another app's mixed signal intact");
    // Opposing signals cancel before the limiter; individual inputs are not clipped early.
    sum.fill({1.5f,-1.5f}); b.fill({-.75f,.75f}); mix::add(sum,b);
    require(mix::limit(sum)==0 && near(sum[0].l,.75f),"Multiple inputs must sum before final clipping");
    sum.fill({2,-2}); require(mix::limit(sum)==mix::BlockFrames && sum[0].l==1 && sum[0].r==-1,"Final bus must limit combined audio once");
    mix::InputFader initiallyMuted(0); sum.fill({1,1}); initiallyMuted.apply(sum,0);
    require(sum[0].l==0 && sum.back().r==0,"Starting an app muted must not leak its first block");
}
void routeAndClipTests() {
    mix::Block apps,voice,clips;
    apps.fill({.25f,-.125f}); voice.fill({.125f,.25f}); clips.fill({-.5f,.125f});
    auto live=mix::compose(mix::Route::Live,apps,voice,clips);
    auto box=mix::compose(mix::Route::Soundbox,apps,voice,clips);
    require(near(live[0].l,.375f) && near(live[0].r,.125f),"Live includes the browser/app and mic but not the saved clip");
    require(near(box[0].l,-.375f) && near(box[0].r,.375f),"Soundbox includes the clip and same mic but not live apps");
    const auto& localClips=mix::speakerMonitorBlock(mix::Route::Soundbox,box,clips);
    require(near(localClips[0].l,-.5f) && near(localClips[0].r,.125f),
            "Soundbox speakers must contain only the clip, not the live mic");
    require(near(mix::speakerMonitorBlock(mix::Route::Live,live,clips)[0].l,.375f),
            "Live speaker monitoring still uses the complete mix");
    box=mix::compose(mix::Route::Soundbox,apps,voice,{});
    require(near(box[0].l,.125f) && near(box[0].r,.25f),"Mic remains live when a soundbox clip ends");

    mix::ClipCapture recorder;
    recorder.push(apps); require(recorder.take().empty(),"Idle input must never be recorded");
    recorder.start(); recorder.push(apps);
    require(recorder.state().recording && recorder.state().frames==mix::BlockFrames,"Armed clip must collect the app block");
    auto pcm=recorder.take();
    require(pcm.size()==mix::BlockFrames*2 && pcm[0]==mix::toPcm(.25f) && pcm[1]==mix::toPcm(-.125f),
            "A clip stores the app signal without the voice or playback bus");
    recorder.start();
    for(size_t n=0;n<mix::ClipCapture::MaxFrames/mix::BlockFrames+1;++n) recorder.push(apps);
    require(!recorder.state().recording && recorder.state().frames==mix::ClipCapture::MaxFrames,
            "A recording stops and preserves audio at five minutes");
    require(recorder.take().size()==mix::ClipCapture::MaxFrames*2,"Auto-stop must still hand over the recording");
}
void virtualMicRingTests() {
    pm::PcmRing ring;
    pm::Cursor a, b;
    int16_t input[480], output[480];
    for (int i = 0; i < 480; ++i) input[i] = static_cast<int16_t>(i - 240);
    ring.read(a, output, 480);
    for (auto value : output) require(value == 0, "empty virtual mic is silent");
    ring.write(input, 480);
    ring.read(a, output, 480);
    for (int i = 0; i < 480; ++i) require(output[i] == input[i], "virtual mic preserves PCM samples");
    ring.read(b, output, 480);
    for (int i = 0; i < 480; ++i) require(output[i] == input[i], "independent capture clients receive same audio");
    ring.read(a, output, 480);
    for (auto value : output) require(value == 0, "underrun does not replay old audio");
    ring.reset();
    ring.read(b, output, 480);
    for (auto value : output) require(value == 0, "writer close clears previous conversation");
    for (int block = 0; block < 20; ++block) {
        for (auto& value : input) value = static_cast<int16_t>(block);
        ring.write(input, 480);
    }
    ring.read(a, output, 480);
    for (auto value : output) require(value == 18, "late capture skips to bounded live window");
    ring.read(a, output, 480);
    for (auto value : output) require(value == 19, "ring wrap retains latest audio in order");
    ring.reset();
    for (auto& value : input) value = 123;
    ring.write(input, 480); ring.read(a, output, 480);
    for (auto value : output) require(value == 123, "writer restart reinitializes existing capture cursor");
}
}
int main(int argc, char** argv) {
    try {
        timelineTests(); mixingTests(); outputFaderTests(); independentInputTests(); routeAndClipTests(); virtualMicRingTests();
        const auto path = argc > 1 ? std::filesystem::path(argv[1]) : std::filesystem::path("core-test.wav");
        wavTests(path);
        std::cout << "PASS: " << assertions << " assertions; WAV artifact: " << path.string() << '\n';
        return 0;
    } catch (const std::exception& e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; }
}
