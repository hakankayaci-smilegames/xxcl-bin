#include "../src/audio/playback.hpp"
#include "../src/kernel/apu.hpp"
#include <SDL2/SDL.h>
#include <cstdlib>

int main() {
    // Both channels receive the same five-millisecond fade, including
    // when the producer recovers just before an underrun.
    xbe::audio::OutputRamp ramp;
    for (unsigned i = 1; i <= 240; ++i)
        if (ramp.advance(512) != i) return 7;
    if (ramp.advance(512) != 240 || ramp.advance(239) != 239) return 8;
    if (ramp.advance(512) != 240) return 9;
    for (int i = 239; i >= 0; --i)
        if (ramp.advance(i) != unsigned(i)) return 10;
    if (ramp.advance(512) != 1) return 11;

    xbe::audio::Playback playback;
    setenv("SDL_AUDIODRIVER", "nonexistent-xxcl-driver", 1);
    if (playback.open()) return 1;
    SDL_Quit();
    setenv("SDL_AUDIODRIVER", "dummy", 1);
    setenv("XXCL_AUDIO_BUFFER_MS", "32", 1);
    if (!playback.open()) return 2;
    auto wait_for = [&](unsigned underruns) {
        for (int i = 0; i < 200; ++i) {
            if (playback.stats().underruns == underruns) return true;
            SDL_Delay(5);
        }
        return false;
    };

    for (int i = 0; i < 2; ++i) xbe::kernel::apu_render_voice_frame();
    SDL_Delay(50);
    // Nothing has pumped the main loop. The device must wait for prefill,
    // consume exactly 32 ms and count one starvation until fully primed again.
    if (playback.stats().frames || playback.stats().underruns) return 3;
    for (int i = 0; i < 46; ++i) xbe::kernel::apu_render_voice_frame();
    if (!wait_for(1) || playback.stats().frames != 1536) return 4;
    SDL_Delay(50);
    if (playback.stats().underruns != 1) return 5;
    for (int i = 0; i < 48; ++i) xbe::kernel::apu_render_voice_frame();
    if (!wait_for(2) || playback.stats().frames != 3072) return 6;
    SDL_Quit();
}
