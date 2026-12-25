#pragma once

#include "../kernel/apu.hpp"
#include <algorithm>

namespace xbe::audio {
struct PlaybackStats {
    unsigned queued_ms = 0, underruns = 0, dropped = 0, peak = 0, frames = 0;
};

// 5 ms at 48 kHz. Approach unity gradually, then taper to zero if the
// producer falls behind. Count stereo frames after the current one.
class OutputRamp {
public:
    static constexpr unsigned duration = 240;
    unsigned advance(unsigned remaining) {
        level = std::min({level + 1, duration, remaining});
        return level;
    }
private:
    unsigned level = 0;
};

class Playback {
public:
    Playback() = default;
    Playback(const Playback&) = delete;
    Playback& operator=(const Playback&) = delete;
    ~Playback();
    bool open();
    PlaybackStats stats(bool reset_interval = false);

private:
    static void fill(void* user, uint8_t* data, int bytes);
    uint32_t device = 0;
    PlaybackStats counters;
    size_t target = 0;
    unsigned volume = 80;
    bool playing = false, reported_signal = false;
    OutputRamp ramp;
    size_t queued_blocks = 0;
    kernel::ApuAudioBlock block{};
    size_t offset = block.size();
};
} // namespace xbe::audio
