#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace xbe::kernel {

struct ApuDspDebugStats {
    uint32_t program_counter = 0;
    uint32_t program_words[3] = {};
    uint64_t instructions_executed = 0;
    bool worker_running = false;
};

// Initialize register defaults for the memory-mapped APU device.
bool apu_initialize();
// One 32-frame interleaved stereo block. Called only by the APU worker.
using ApuAudioBlock = std::array<int16_t, 64>;
void apu_render_voice_frame();
// Device callback borrows only completed blocks, never guest memory.
constexpr size_t apu_audio_capacity = 192;
struct ApuQueueStats { size_t blocks; unsigned dropped; };
ApuQueueStats apu_audio_queue();
void apu_set_audio_target(size_t blocks);
size_t apu_take_audio(std::span<ApuAudioBlock> blocks, size_t* remaining = nullptr);
bool apu_queue_mmio_write(uintptr_t address, uint32_t value);
size_t apu_process_mmio_writes(size_t max_writes = static_cast<size_t>(-1));
// Run up to instruction_budget GP DSP instructions; execution stops at the
// first unsupported instruction so missing firmware support stays observable.
size_t apu_run_gp_dsp(uint32_t instruction_budget);
ApuDspDebugStats apu_gp_dsp_debug_stats();
bool apu_start_worker();
void apu_stop_worker();

// Copy between an APU scratch buffer and guest pages described by an SGE table.
// max_sge is the inclusive final SGE index, matching the MCPX register.
bool apu_sge_transfer(uint32_t sge_table_physical, uint32_t max_sge,
                      uint32_t scratch_offset, std::span<std::byte> buffer,
                      bool write_to_guest);
bool apu_gp_program_read(uint32_t address, uint32_t& value);

} // namespace xbe::kernel
