#include "../src/kernel/apu.hpp"
#include "../src/kernel/physical_memory.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <sys/mman.h>

using namespace xbe::kernel;

namespace {
constexpr uintptr_t apu = 0xfe800000;
constexpr uint32_t ram = 0x100000;
alignas(4096) std::array<uint32_t, 0x10000 / 4> memory{};

#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::exit(1); \
} } while (false)

void write_reg(uint32_t offset, uint32_t value) {
    CHECK(apu_queue_mmio_write(apu + offset, value));
    CHECK(apu_process_mmio_writes() == 1);
}

void voice(uint32_t method, uint32_t value) {
    write_reg(0x20000 + method, value);
}

void commands() {
    auto* v = memory.data() + 3 * 32;
    v[0x20 / 4] = 0xa5000000;
    v[0x58 / 4] = 0x77000006;
    v[0x7c / 4] = 0x0000ffff;
    write_reg(0x202c, ram);
    voice(0x2f8, 3);
    voice(0x304, 0x5a010000);
    CHECK(v[1] == 0x5a010000);
    voice(0x3a0, 0xff000024);
    voice(0x3a4, 2);
    voice(0x3dc, 9);
    voice(0x360, 0x12345678);
    voice(0x37c, 0xf0001234);
    CHECK(v[8] == 0xa5000024 && v[9] == 2 && v[23] == 9);
    CHECK(v[24] == 0x12345678 && v[31] == 0xf000ffff);
    voice(0x2f8, 5); // Transport commands carry their own handle.
    voice(0x124, 0x21000003);
    CHECK(v[21] == 0x21200000 && v[22] == 0x77000000);
    voice(0x140, 0x40003);
    CHECK(v[21] == 0x21240000);
    voice(0x140, 3);
    CHECK(v[21] == 0x21200000);
    voice(0x128, 3);
    CHECK(v[21] == 0x21000000);

    write_reg(0x2030, ram + 1); // reject misaligned SGE table before writing
    voice(0x804, 0);
    voice(0x808, ram + 0x2000);
    CHECK(memory[0] == 0 && memory[1] == 0);

    const auto before = memory;
    voice(0x2f8, 256);
    voice(0x304, 12);
    voice(0x124, 256);
    write_reg(0x202c, ram + sizeof(memory) - 64);
    voice(0x124, 0);
    write_reg(0x202c, 0xffffff80);
    voice(0x124, 1);
    CHECK(memory == before);
}

ApuAudioBlock render() {
    apu_render_voice_frame();
    ApuAudioBlock block{};
    CHECK(apu_take_audio({&block, 1}) == 1);
    return block;
}

void samples() {
    CHECK(apu_initialize());
    memory.fill(0);
    write_reg(0x202c, ram);
    write_reg(0x115c, ram + 0x8000);
    write_reg(0x2030, ram + 0xc000);
    voice(0x804, 0);
    voice(0x808, ram + 0xf000);
    memory[0xfffc / 4] = 0xfffe0001; // stereo (1, -2)
    memory[0xd000 / 4] = 0x80007fff;
    auto& status = memory[0x802c / 4];
    status = 0x80123456;
    voice(0x2f8, 0);
    voice(0x304, 0x58010000);
    voice(0x3a0, 0xffc);
    voice(0x3dc, 1);
    voice(0x124, 0);
    const ApuAudioBlock silence{};
    // A missing second page must not partially play, advance or signal success.
    CHECK(render() == silence);
    CHECK(memory[22] == 0 && status == 0x80123456);
    voice(0x804, 1);
    voice(0x808, ram + 0xd000);
    voice(0x140, 0x40000);
    CHECK(render() == silence);
    voice(0x140, 0);
    voice(0x2fc, 1);
    CHECK(render() == silence);
    voice(0x2fc, 0);
    const ApuAudioBlock stereo{1, -2, 32767, -32768};
    CHECK(render() == stereo);
    CHECK(memory[22] == 1 && memory[21] == 0 && status == 0x01123456);
    CHECK(render() == silence);

    // A mono loop runs up to and including EBO, then repeats from LBO.
    voice(0x304, 0x52000000);
    voice(0x3a4, 2);
    voice(0x124, 0);
    CHECK(render() == silence); // invalid loop
    voice(0x3a4, 1);
    voice(0x37c, 0xf0000000); // half rate
    auto block = render();
    CHECK(block[0] == 1 && block[1] == 1);
    CHECK(block[2] == -1 && block[3] == -1); // halfway from 1 to -2, rounded
    for (size_t i = 4; i < block.size(); ++i) CHECK(block[i] == -2);
    CHECK(memory[22] == 1);
    status = 0x80123456;
    voice(0x128, 0);
    CHECK(status == 0x01123456);
    CHECK(render() == silence);

    memory[0xd000 / 4] = 0x20004000;
    for (uint32_t id : {1u, 2u, 3u}) {
        voice(0x2f8, id);
        voice(0x304, 0x5a010000);
        voice(0x3a0, 0x1000);
        voice(0x124, id);
    }
    block = render();
    // Overload on the left must preserve the 2:1 stereo balance.
    CHECK(block[0] > 28000);
    CHECK(std::abs(block[0] - 2 * block[1]) <= 1);
    voice(0x128, 3);
    voice(0x2f8, 2);
    memory[0xd000 / 4] = 0x80007fff;
    voice(0x128, 1);
    voice(0x360, 0xfff05000); // left -20 dB, right muted
    block = render();
    CHECK(block[0] > 0 && block[0] < 3277 && block[1] == 0); // smooth release
    for (int i = 0; i < 300; ++i) block = render();
    CHECK(block[0] == 3277 && block[1] == 0);
    voice(0x304, 0x59010000); // stream descriptors must never be read as PCM
    CHECK(render() == silence);
}

void compressed() {
    CHECK(apu_initialize());
    memory.fill(0);
    write_reg(0x202c, ram);
    write_reg(0x2030, ram + 0xc000);
    voice(0x804, 0);
    voice(0x808, ram + 0xf000);
    voice(0x2f8, 0);
    voice(0x304, 0xa0000000);
    voice(0x3a0, 0xffc);
    voice(0x3dc, 65);
    voice(0x124, 0);
    auto& header = memory[0xfffc / 4];
    header = 100;
    CHECK(render() == ApuAudioBlock{}); // block split across missing page
    voice(0x804, 1);
    voice(0x808, ram + 0xd000);
    auto* codes = memory.data() + 0xd000 / 4;
    codes[0] = 0x91; // +1, -1 at initial step 7
    codes[8] = 200; // next mono block predictor
    header = 0x00590064; // invalid step index 89
    CHECK(render() == ApuAudioBlock{} && memory[22] == 0);
    header = 100;
    auto block = render();
    CHECK(block[0] == 100 && block[1] == 100 && block[2] == 101 && block[4] == 100);
    CHECK(render()[63] == 100 && memory[22] == 64);
    block = render();
    CHECK(block[0] == 200 && block[2] == 200 && block[4] == 0);

    // Stereo headers followed by alternating four-byte groups.
    voice(0x304, 0xa8010000);
    voice(0x3a0, 0x1000);
    voice(0x3dc, 10);
    codes[0] = 0x00007fff;
    codes[1] = 0x00008000;
    codes[2] = 1;
    codes[3] = 9;
    codes[4] = 9;
    codes[5] = 1;
    voice(0x124, 0);
    block = render();
    CHECK(block[2] == 32767 && block[3] == -32768);
    CHECK(block[18] == 32766 && block[19] == -32767);

    // Invalid right channel must discard even the valid left predictor.
    codes[1] |= 0xff0000;
    voice(0x124, 0);
    CHECK(render() == ApuAudioBlock{} && memory[22] == 0);
    voice(0x128, 0);
}

void queue_overflow() {
    CHECK(apu_initialize());
    memory.fill(0);
    write_reg(0x202c, ram);
    write_reg(0x2030, ram + 0xc000);
    voice(0x804, 0);
    voice(0x808, ram + 0xd000);
    voice(0x2f8, 0);
    voice(0x304, 0x52000000);
    voice(0x3dc, 0);
    voice(0x124, 0);
    for (uint32_t i = 0; i < 100; ++i) {
        memory[0xd000 / 4] = i;
        apu_render_voice_frame();
    }
    std::array<ApuAudioBlock, 100> output{};
    CHECK(apu_audio_queue().dropped == 36);
    CHECK(apu_take_audio(output) == 64);
    CHECK(output[0][0] == 36 && output[63][0] == 99);
    CHECK(apu_take_audio(output) == 0);
    apu_render_voice_frame();
    CHECK(apu_initialize());
    CHECK(apu_take_audio(output) == 0);
    CHECK(render() == ApuAudioBlock{});
}
} // namespace

int main() {
    CHECK(mmap(reinterpret_cast<void*>(apu), 0x80000, PROT_READ | PROT_WRITE,
               MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != MAP_FAILED);
    CHECK(physical_memory_register(memory.data(), sizeof(memory), 4096, ram, 0) == ram);
    CHECK(apu_initialize());
    commands();
    samples();
    compressed();
    queue_overflow();
    CHECK(physical_memory_unregister(memory.data()));
    munmap(reinterpret_cast<void*>(apu), 0x80000);
}
