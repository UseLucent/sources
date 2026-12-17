#pragma once
// BGRA -> BGR row conversion, shared by both capture sources.
//
// This runs per pixel per frame, so it is written as a 4-pixel unrolled word copy rather
// than a per-byte loop: four source pixels (16 bytes) become twelve output bytes via three
// 32-bit writes. Unaligned 32-bit stores are fine on x86 and the destination is contiguous
// (3 bytes per pixel), so only source rows need their own pitch.

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace clarity::payload::capture {

inline void bgra_to_bgr_row(const std::uint8_t* src, std::uint8_t* dst, int pixels) {
    int x = 0;

    for (; x + 3 < pixels; x += 4) {
        std::uint32_t p0, p1, p2, p3;
        std::memcpy(&p0, src + x * 4, 4);
        std::memcpy(&p1, src + x * 4 + 4, 4);
        std::memcpy(&p2, src + x * 4 + 8, 4);
        std::memcpy(&p3, src + x * 4 + 12, 4);

        const std::uint32_t w0 = (p0 & 0xFFu) | ((p0 & 0xFF00u) << 8) |
                                 ((p0 & 0xFF0000u) << 16) | ((p1 & 0xFFu) << 24);
        const std::uint32_t w1 = ((p1 >> 8) & 0xFFu) | ((p1 >> 16) & 0xFF00u) |
                                 ((p2 & 0xFFu) << 16) | ((p2 & 0xFF00u) << 24);
        const std::uint32_t w2 = ((p2 >> 16) & 0xFFu) | ((p3 & 0xFFu) << 8) |
                                 ((p3 & 0xFF00u) << 16) | ((p3 & 0xFF0000u) << 24);

        std::uint8_t* out = dst + x * 3;
        std::memcpy(out, &w0, 4);
        std::memcpy(out + 4, &w1, 4);
        std::memcpy(out + 8, &w2, 4);
    }

    for (; x < pixels; ++x) {
        dst[x * 3 + 0] = src[x * 4 + 0];
        dst[x * 3 + 1] = src[x * 4 + 1];
        dst[x * 3 + 2] = src[x * 4 + 2];
    }
}

}  // namespace clarity::payload::capture
