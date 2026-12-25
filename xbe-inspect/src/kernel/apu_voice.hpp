#pragma once

#include "apu.hpp"
#include <array>
#include <cstdint>

namespace xbe::kernel {

// Owned by the APU worker. Guest descriptors are borrowed only during DMA.
class ApuVoiceProcessor {
public:
    void write(uint32_t method, uint32_t value);
    void set_table(uint32_t address);
    ApuAudioBlock mix(uint32_t sge_table);
    uint32_t notifier_base = 0;

private:
    struct Voice {
        bool active = false;
        bool locked = false;
        bool trace_signal = false;
        double fraction = 0;
    };
    std::array<Voice, 256> voices{};
    float limiter_gain = 1.0f;
    uint32_t table = 0;
    uint32_t selected = UINT32_MAX;
};

} // namespace xbe::kernel
