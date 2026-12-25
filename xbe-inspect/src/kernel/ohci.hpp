#pragma once
#include <array>
#include <chrono>
#include <cstdint>

namespace xbe::kernel {
constexpr uintptr_t usb0 = 0xfed00000;
using GamepadReport = std::array<uint8_t, 20>;
bool ohci_init();
// Single-step completion runs in the signal handler. No DMA or callbacks here.
void ohci_write(uint32_t offset, uint32_t prior);
struct OhciFrame {
    bool irq = false;
    bool input_read = false;
};
OhciFrame ohci_frame(const GamepadReport& input);

// A full-speed USB frame lasts 1 ms, independently of display refresh.
class OhciClock {
    using Time = std::chrono::steady_clock::time_point;
    Time next_frame;
public:
    explicit OhciClock(Time start) : next_frame(start) {}
    Time next() const { return next_frame; }
    unsigned due(Time now);
};
}
