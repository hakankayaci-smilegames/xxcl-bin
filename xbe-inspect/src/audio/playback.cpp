#include "playback.hpp"

#include <SDL2/SDL.h>
#include <algorithm>
#include <charconv>
#include <cstring>
#include <cstdio>
#include <cstdlib>

namespace xbe::audio {

namespace {
unsigned setting(const char* name, unsigned fallback, unsigned low, unsigned high) {
    const char* text = std::getenv(name);
    if (!text) return fallback;
    const char* end = text + std::strlen(text);
    unsigned n = 0;
    auto [pos, error] = std::from_chars(text, end, n);
    return pos == end && error == std::errc{} && n >= low && n <= high ? n : fallback;
}
}

// The main thread owns SDL. SDL_Quit closes the device on window shutdown.
bool Playback::open() {
    const unsigned target_ms = setting("XXCL_AUDIO_BUFFER_MS", 96, 32, 120);
    volume = setting("XXCL_AUDIO_VOLUME", 80, 0, 100);
    SDL_AudioSpec spec{};
    spec.freq = 48000;
    spec.format = AUDIO_S16SYS;
    spec.channels = 2;
    spec.samples = 512;
    spec.callback = fill;
    spec.userdata = this;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0)
        device = SDL_OpenAudioDevice(nullptr, 0, &spec, nullptr, 0);
    if (!device) {
        std::fprintf(stderr, "[AUDIO] VP monitor unavailable: %s\n", SDL_GetError());
        return false;
    }
    std::fprintf(stderr, "[AUDIO] VP monitor 48000 Hz stereo driver=%s buffer=%ums volume=%u%%\n",
                 SDL_GetCurrentAudioDriver(), target_ms, volume);
    target = target_ms * 48 / 32;
    kernel::apu_set_audio_target(target);
    SDL_PauseAudioDevice(device, 0);
    return true;
}

Playback::~Playback() {
    if (!device) return;
    if (SDL_WasInit(SDL_INIT_AUDIO)) SDL_CloseAudioDevice(device);
    kernel::apu_set_audio_target(0);
}

// No SDL calls, logging, heap allocations or guest access on the device thread.
void Playback::fill(void* user, uint8_t* data, int bytes) {
    auto& self = *static_cast<Playback*>(user);
    std::memset(data, 0, bytes);
    if (!self.playing) {
        if (kernel::apu_audio_queue().blocks < self.target) return;
        self.playing = true;
    }
    auto* out = reinterpret_cast<int16_t*>(data);
    for (int i = 0; i + 3 < bytes; i += 4) {
        if (self.offset == self.block.size()) {
            if (!kernel::apu_take_audio({&self.block, 1}, &self.queued_blocks)) {
                ++self.counters.underruns;
                self.playing = false;
                return;
            }
            self.offset = 0;
        }
        const auto remaining = 32 * self.queued_blocks + (self.block.size() - self.offset) / 2 - 1;
        const int gain = self.volume * self.ramp.advance(remaining);
        for (int channel = 0; channel < 2; ++channel) {
            int sample = self.block[self.offset++] * gain / int(100 * OutputRamp::duration);
            *out++ = static_cast<int16_t>(sample);
            self.counters.peak = std::max(self.counters.peak, unsigned(std::abs(sample)));
        }
        ++self.counters.frames;
    }
}

PlaybackStats Playback::stats(bool reset_interval) {
    if (!device) return {};
    SDL_LockAudioDevice(device);
    auto snapshot = counters;
    if (reset_interval) counters.peak = counters.frames = 0;
    SDL_UnlockAudioDevice(device);
    const auto queue = kernel::apu_audio_queue();
    snapshot.queued_ms = queue.blocks * 32 / 48;
    snapshot.dropped = queue.dropped;
    if (!reported_signal && snapshot.peak && std::getenv("XXCL_TRACE_APU")) {
        std::fprintf(stderr, "[AUDIO] first nonzero VP output, peak=%u\n", snapshot.peak);
        reported_signal = true;
    }
    return snapshot;
}

} // namespace xbe::audio
