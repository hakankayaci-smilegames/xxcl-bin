#pragma once

#include "nv2a_texture.hpp"
#include <emmintrin.h>

namespace xbe::kernel::scanline {

// SDL hosts are x86-64 running the i386 binary. SSE2 is available but
// surface pitch, clipping and the guest allocation need not be 16-byte aligned.
inline __m128i load(const uint32_t* p) {
    return _mm_loadu_si128(reinterpret_cast<const __m128i*>(p));
}

inline void store(uint32_t* p, __m128i value) {
    _mm_storeu_si128(reinterpret_cast<__m128i*>(p), value);
}

inline __m128i select(__m128i mask, __m128i a, __m128i b) {
    return _mm_or_si128(_mm_and_si128(mask, a), _mm_andnot_si128(mask, b));
}

// Four independent ARGB pixels. Match nv2a_mix's 8.8 rounding exactly.
inline __m128i mix(__m128i a, __m128i b, unsigned weight) {
    const auto w = _mm_set1_epi16(weight);
    const auto interpolate = [w](__m128i p, __m128i q) {
        const auto delta = _mm_mullo_epi16(_mm_sub_epi16(q, p), w);
        const auto sum = _mm_add_epi16(_mm_slli_epi16(p, 8), delta);
        return _mm_srli_epi16(_mm_add_epi16(sum, _mm_set1_epi16(128)), 8);
    };
    const auto zero = _mm_setzero_si128();
    return _mm_packus_epi16(interpolate(_mm_unpacklo_epi8(a, zero), _mm_unpacklo_epi8(b, zero)),
                            interpolate(_mm_unpackhi_epi8(a, zero), _mm_unpackhi_epi8(b, zero)));
}

} // namespace xbe::kernel::scanline
