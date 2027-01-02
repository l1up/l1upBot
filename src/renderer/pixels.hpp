#pragma once

#include <cstddef>
#include <cstdint>
#include <emmintrin.h>

// Turns the pictures of the graphics card (BGRA, the bottom row first) into what
// ffmpeg takes. Only for x64.
namespace pixels {

    constexpr size_t yuvSize(size_t width, size_t height) { return width * height * 3 / 2; }

    // Both only do the rows from `first` to before `last`, so threads can share a picture.

    // The same order of rows, as RGB.
    inline void toRgb(uint8_t const* from, uint8_t* to, size_t width, size_t, size_t first, size_t last) {
        from += first * width * 4;
        to += first * width * 3;
        for (size_t i = first * width; i < last * width; i++, from += 4, to += 3) {
            to[0] = from[2];
            to[1] = from[1];
            to[2] = from[0];
        }
    }

    // Right side up, as yuv420p in the colors of HD video (BT.709, limited range).
    // All numbers have to be even.
    inline void toYuv(uint8_t const* from, uint8_t* to, size_t width, size_t height, size_t first, size_t last) {
        // Parts of 2^14, for blue, green and red.
        constexpr int y[] = { 1016, 10064, 2991 }, u[] = { 7196, -5547, -1649 }, v[] = { -660, -6536, 7196 };
        constexpr int yAdd = (16 << 14) + (1 << 13), uvAdd = (128 << 16) + (1 << 15);

        uint8_t* uOut = to + width * height + first * width / 4;
        uint8_t* vOut = uOut + width * height / 4;

        auto weights = [](int const* w) {
            return _mm_setr_epi16(w[0], w[1], w[2], 0, w[0], w[1], w[2], 0);
        };
        __m128i const zero = _mm_setzero_si128(), yW = weights(y), uW = weights(u), vW = weights(v);
        __m128i const yA = _mm_set1_epi32(yAdd), uvA = _mm_set1_epi32(uvAdd);

        // Two pixels of 16 bit parts each, times the weights: four sums.
        auto sums = [](__m128i a, __m128i b, __m128i w) {
            __m128i first = _mm_madd_epi16(a, w), second = _mm_madd_epi16(b, w);
            __m128 low = _mm_castsi128_ps(first), high = _mm_castsi128_ps(second);
            return _mm_add_epi32(_mm_castps_si128(_mm_shuffle_ps(low, high, 0x88)), _mm_castps_si128(_mm_shuffle_ps(low, high, 0xDD)));
        };

        size_t const wide = width & ~size_t(7);

        for (size_t row = first; row < last; row += 2) {
            uint8_t const* lines[] = { from + (height - 1 - row) * width * 4, from + (height - 2 - row) * width * 4 };

            for (int l = 0; l < 2; l++) {
                uint8_t* out = to + (row + l) * width;
                size_t x = 0;
                for (; x < wide; x += 8) {
                    __m128i a = _mm_loadu_si128(reinterpret_cast<__m128i const*>(lines[l] + x * 4));
                    __m128i b = _mm_loadu_si128(reinterpret_cast<__m128i const*>(lines[l] + x * 4 + 16));
                    __m128i first = sums(_mm_unpacklo_epi8(a, zero), _mm_unpackhi_epi8(a, zero), yW);
                    __m128i second = sums(_mm_unpacklo_epi8(b, zero), _mm_unpackhi_epi8(b, zero), yW);
                    first = _mm_srai_epi32(_mm_add_epi32(first, yA), 14);
                    second = _mm_srai_epi32(_mm_add_epi32(second, yA), 14);
                    __m128i both = _mm_packs_epi32(first, second);
                    _mm_storel_epi64(reinterpret_cast<__m128i*>(out + x), _mm_packus_epi16(both, both));
                }
                for (; x < width; x++) {
                    uint8_t const* p = lines[l] + x * 4;
                    out[x] = static_cast<uint8_t>((p[0] * y[0] + p[1] * y[1] + p[2] * y[2] + yAdd) >> 14);
                }
            }

            // One color for each square of four pixels.
            size_t x = 0;
            for (; x < wide; x += 8, uOut += 4, vOut += 4) {
                __m128i pairs[2];
                for (int i = 0; i < 2; i++) {
                    __m128i columns[2];
                    for (int j = 0; j < 2; j++) {
                        size_t at = (x + i * 4) * 4;
                        __m128i line = _mm_loadu_si128(reinterpret_cast<__m128i const*>(lines[j] + at));
                        __m128i low = _mm_unpacklo_epi8(line, zero), high = _mm_unpackhi_epi8(line, zero);
                        // (pixel 0, pixel 2) + (pixel 1, pixel 3)
                        columns[j] = _mm_add_epi16(_mm_unpacklo_epi64(low, high), _mm_unpackhi_epi64(low, high));
                    }
                    pairs[i] = _mm_add_epi16(columns[0], columns[1]);
                }
                auto store = [&](uint8_t* out, __m128i w) {
                    __m128i four = _mm_srai_epi32(_mm_add_epi32(sums(pairs[0], pairs[1], w), uvA), 16);
                    four = _mm_packs_epi32(four, four);
                    int packed = _mm_cvtsi128_si32(_mm_packus_epi16(four, four));
                    for (int i = 0; i < 4; i++) out[i] = static_cast<uint8_t>(packed >> (8 * i));
                };
                store(uOut, uW);
                store(vOut, vW);
            }
            for (; x < width; x += 2) {
                uint8_t const* a = lines[0] + x * 4;
                uint8_t const* b = lines[1] + x * 4;
                int sum[3];
                for (int c = 0; c < 3; c++) sum[c] = a[c] + a[c + 4] + b[c] + b[c + 4];
                *uOut++ = static_cast<uint8_t>((sum[0] * u[0] + sum[1] * u[1] + sum[2] * u[2] + uvAdd) >> 16);
                *vOut++ = static_cast<uint8_t>((sum[0] * v[0] + sum[1] * v[1] + sum[2] * v[2] + uvAdd) >> 16);
            }
        }
    }

}
