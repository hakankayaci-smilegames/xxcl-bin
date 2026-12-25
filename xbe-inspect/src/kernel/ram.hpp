#pragma once
#include <cstdint>

namespace xbe::kernel {
// The retail RAM budget is shared by all guest allocators. The host's
// address space, aliases and reserved but uncommitted pages are separate.
enum class RamUse { pool, contiguous, stack };
bool charge_ram(RamUse use, uint32_t bytes);
void release_ram(RamUse use, uint32_t bytes);
bool set_image_bytes(uint32_t bytes);
}
