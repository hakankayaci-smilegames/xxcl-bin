#pragma once
#include "../kernel/ohci.hpp"
namespace xbe::video {
kernel::GamepadReport poll_gamepad(bool previous_read = true);
}
