#include "apu_voice.hpp"
#include "physical_memory.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace xbe::kernel {
namespace {

// MCPX NV1BA0 methods and NV_PAVS byte offsets (xemu, apu_regs.h).
constexpr uint32_t voice_on = 0x124, voice_off = 0x128, voice_pause = 0x140;
constexpr uint32_t select_voice = 0x2f8, voice_lock = 0x2fc;
constexpr uint32_t format = 0x04, base = 0x20, loop = 0x24, state = 0x54;
constexpr uint32_t cursor = 0x58, end = 0x5c, volume = 0x60, pitch = 0x7c;
constexpr uint32_t offset_mask = 0xffffff, paused = 1u << 18, active = 1u << 21;

struct Descriptor {
    std::span<uint8_t> bytes;

    uint32_t read(size_t offset) const {
        uint32_t value;
        std::memcpy(&value, bytes.data() + offset, sizeof(value));
        return value;
    }

    void update(size_t offset, uint32_t value, uint32_t mask = UINT32_MAX) {
        value = (read(offset) & ~mask) | (value & mask);
        std::memcpy(bytes.data() + offset, &value, sizeof(value));
    }
};

Descriptor descriptor(const GuestDmaAccess& dma, uint32_t table, uint32_t id) {
    constexpr uint32_t stride = 0x80;
    if (!table || (table & 3) || id > (UINT32_MAX - table) / stride) return {};
    return {dma.physical(table + id * stride, stride)};
}

void finish(const GuestDmaAccess& dma, Descriptor v, uint32_t notify, uint32_t id) {
    v.update(state, 0, active);
    // First of four 16-byte notifiers per voice, following two global slots.
    const uint32_t offset = (2 + id * 4) * 16;
    if (notify && notify <= UINT32_MAX - offset) {
        auto slot = dma.physical(notify + offset, 16);
        if (!slot.empty()) slot[15] = 1;
    }
    if (std::getenv("XXCL_TRACE_APU"))
        std::fprintf(stderr, "[APU VP] off voice=%u cursor=%u\n", id, v.read(cursor) & offset_mask);
}
} // namespace

void ApuVoiceProcessor::set_table(uint32_t address) {
    if (table == address) return;
    table = address;
    limiter_gain = 1.0f;
    voices = {};
    selected = UINT32_MAX;
}

void ApuVoiceProcessor::write(uint32_t method, uint32_t value) {
    if (method == select_voice) {
        selected = value;
        return;
    }
    const bool transport = method == voice_on || method == voice_off || method == voice_pause;
    const uint32_t id = transport ? value & 0xffff : selected;
    if (id >= voices.size()) return;
    auto& voice = voices[id];
    if (method == voice_lock) {
        voice.locked = value != 0;
        return;
    }
    if (!transport && (method < 0x300 || method > 0x3dc || (method & 3))) return;
    GuestDmaAccess dma;
    auto v = descriptor(dma, table, id);
    if (v.bytes.empty()) return;

    switch (method) {
    case voice_on:
        v.update(cursor, 0, offset_mask);
        v.update(state, value | active, 0xff000000 | active);
        voice.active = true;
        voice.fraction = 0;
        voice.trace_signal = std::getenv("XXCL_TRACE_APU") != nullptr;
        if (voice.trace_signal) {
            std::fprintf(stderr, "[APU VP] on voice=%u fmt=%08X base=%06X loop=%u end=%u pitch=%d vol=%08X\n",
                         id, v.read(format), v.read(base) & offset_mask, v.read(loop) & offset_mask,
                         v.read(end) & offset_mask, int16_t(v.read(pitch) >> 16), v.read(volume));
        }
        break;
    case voice_off:
        voice.active = false;
        finish(dma, v, notifier_base, id);
        break;
    case voice_pause: v.update(state, value, paused); break;
    case 0x31c: v.update(0x1c, value, 0xffff); break;
    case 0x37c: v.update(pitch, value, 0xffff0000); break;
    case 0x3a0: v.update(base, value, offset_mask); break;
    case 0x3a4: v.update(loop, value, offset_mask); break;
    case 0x3d8:
        v.update(cursor, value, offset_mask);
        voice.fraction = 0;
        break;
    case 0x3dc: v.update(end, value, offset_mask); break;
    default:
        // Routing, format, envelopes, target volumes and filter coefficients.
        if (method <= 0x318 || (method >= 0x360 && method <= 0x36c) ||
            method == 0x374 || method == 0x378) v.update(method - 0x300, value);
    }
}

namespace {
// Copy only into temporary storage. A failed page invalidates this voice's
// entire output block, including any samples already read.
bool read_audio(const GuestDmaAccess& dma, uint32_t table, uint32_t offset,
                std::span<uint8_t> dest) {
    if (!table || (table & 3)) return false;
    while (!dest.empty()) {
        const uint32_t page = offset / 4096;
        if (page > (UINT32_MAX - table) / 8) return false;
        auto entry = dma.physical(table + page * 8, 4);
        if (entry.empty()) return false;
        uint32_t address;
        std::memcpy(&address, entry.data(), sizeof(address));
        if (address & 4095) return false;
        const size_t count = std::min<size_t>(dest.size(), 4096 - offset % 4096);
        auto data = dma.physical(address + offset % 4096, count);
        if (data.empty()) return false;
        std::memcpy(dest.data(), data.data(), count);
        offset += count;
        dest = dest.subspan(count);
    }
    return true;
}

// Xbox IMA ADPCM: each channel has a four-byte header and 32 data bytes.
// The VP addresses 64 samples per block, starting with the predictor.
struct AdpcmBlock {
    uint32_t index = UINT32_MAX;
    int16_t samples[64][2];

    bool decode(const GuestDmaAccess& dma, uint32_t table, uint32_t start,
                uint32_t block, uint32_t channels) {
        static constexpr int steps[] = {
            7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,
            66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,
            371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,
            1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,
            6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,
            20350,22385,24623,27086,29794,32767
        };
        static constexpr int change[] = {-1,-1,-1,-1,2,4,6,8};
        uint8_t bytes[72];
        const auto size = 36 * channels;
        if (!read_audio(dma, table, start + block * size, {bytes, size})) return false;
        for (uint32_t ch = 0; ch < channels; ++ch) {
            const auto* header = bytes + ch * 4;
            int predictor = int16_t(header[0] | (header[1] << 8));
            int step_index = header[2];
            if (step_index > 88) return false;
            samples[0][ch] = predictor;
            for (unsigned i = 0; i < 63; ++i) {
                const auto group = (1 + i / 8) * channels + ch;
                const auto packed = bytes[group * 4 + (i % 8) / 2];
                const int code = (packed >> ((i % 2) * 4)) & 15;
                const int step = steps[step_index];
                int delta = step / 8;
                if (code & 4) delta += step;
                if (code & 2) delta += step / 2;
                if (code & 1) delta += step / 4;
                predictor = std::clamp(predictor + ((code & 8) ? -delta : delta), -32768, 32767);
                samples[i + 1][ch] = predictor;
                step_index = std::clamp(step_index + change[code & 7], 0, 88);
            }
        }
        index = block;
        return true;
    }
};

float gain(uint32_t attenuation) {
    return attenuation == 0xfff ? 0.0f : std::pow(10.0f, -float(attenuation) / 1280);
}

using Mix = std::array<float, 64>;

bool mix_buffer(const GuestDmaAccess& dma, uint32_t sge_table, Descriptor v,
                double& fraction, Mix& mix, uint32_t id, bool& trace_signal) {
    const uint32_t fmt = v.read(format);
    const bool stereo = fmt & (1u << 27);
    const bool looping = fmt & (1u << 25);
    const uint32_t stride = 1 + ((fmt >> 16) & 31);
    const bool compressed = (fmt >> 28) == 0xa;
    // Streams and multipass voices use different addressing.
    if ((!compressed && (fmt >> 28) != 5) || (fmt & ((1u << 24) | (1u << 21))) ||
        stride != (stereo ? 2u : 1u)) return false;

    const uint32_t start = v.read(base) & offset_mask;
    const uint32_t last = v.read(end) & offset_mask;
    const uint32_t repeat = v.read(loop) & offset_mask;
    uint32_t pos = v.read(cursor) & offset_mask;
    if ((start & 1) || pos > last || (looping && repeat > last)) return false;

    const auto step = std::exp2(int16_t(v.read(pitch) >> 16) / 4096.0);
    double phase = fraction;
    Mix samples{};
    AdpcmBlock decoded;
    auto read_frame = [&](uint32_t index, int16_t* output) {
        if (compressed) {
            if (decoded.index != index / 64 &&
                !decoded.decode(dma, sge_table, start, index / 64, stride)) return false;
            output[0] = decoded.samples[index % 64][0];
            output[1] = decoded.samples[index % 64][stereo ? 1 : 0];
        } else {
            const uint32_t offset = start + index * stride * 2;
            auto* bytes = reinterpret_cast<uint8_t*>(output);
            if (!read_audio(dma, sge_table, offset, {bytes, stride * 2})) return false;
            if (!stereo) output[1] = output[0];
        }
        return true;
    };

    bool done = false;
    for (size_t i = 0; i < samples.size(); i += 2) {
        int16_t current[2], next[2];
        if (!read_frame(pos, current)) return false;
        // At fractional pitch interpolate across the loop seam, never beyond EBO.
        if (phase != 0 && (pos < last || looping)) {
            if (!read_frame(pos < last ? pos + 1 : repeat, next)) return false;
            for (int ch = 0; ch < 2; ++ch)
                samples[i + ch] = current[ch] + phase * (next[ch] - current[ch]);
        } else {
            samples[i] = current[0];
            samples[i + 1] = current[1];
        }
        phase += step;
        const auto advance = static_cast<uint32_t>(phase);
        phase -= advance;
        pos += advance;
        if (pos > last) {
            if (!looping) {
                pos = last;
                done = true;
                break;
            }
            pos = repeat + (pos - last - 1) % (last - repeat + 1);
        }
    }

    // Publish only after all reads succeeded. Use the first two sends as a
    // stereo monitor until DSP mix-bin routing is implemented.
    const uint32_t vol = v.read(volume);
    const float left = gain((vol >> 4) & 0xfff);
    const float right = gain(vol >> 20);
    for (size_t i = 0; i < samples.size(); i += 2) {
        mix[i] += left * samples[i];
        mix[i + 1] += right * samples[i + 1];
    }
    if (trace_signal) {
        int peak = 0;
        for (int sample : samples) peak = std::max(peak, std::abs(sample));
        if (peak) {
            std::fprintf(stderr, "[APU VP] voice=%u %s first source peak=%d\n",
                         id, compressed ? "ADPCM" : "PCM", peak);
            trace_signal = false;
        }
    }
    fraction = phase;
    v.update(cursor, pos, offset_mask);
    return done;
}
} // namespace

ApuAudioBlock ApuVoiceProcessor::mix(uint32_t sge_table) {
    Mix mix{};
    for (uint32_t id = 0; id < voices.size(); ++id) {
        auto& voice = voices[id];
        if (!voice.active || voice.locked) continue;
        GuestDmaAccess dma;
        auto v = descriptor(dma, table, id);
        if (v.bytes.empty() || !(v.read(state) & active)) {
            voice.active = false;
            continue;
        }
        if (v.read(state) & paused) continue;
        if (mix_buffer(dma, sge_table, v, voice.fraction, mix, id, voice.trace_signal)) {
            voice.active = false;
            finish(dma, v, notifier_base, id);
        }
    }
    // One gain for both ears. Attack before clipping and restore at most
    // unity gain over 150 blocks (100 ms) to avoid pumping on loud passages.
    float peak = 0;
    for (float sample : mix) peak = std::max(peak, std::abs(sample));
    const float ceiling = peak > 32768 ? 32768 / peak : 1.0f;
    limiter_gain = std::min(ceiling, limiter_gain + 1.0f / 150);
    ApuAudioBlock output;
    for (size_t i = 0; i < output.size(); ++i)
        output[i] = static_cast<int16_t>(std::clamp(std::lround(mix[i] * limiter_gain), -32768L, 32767L));
    return output;
}

} // namespace xbe::kernel
