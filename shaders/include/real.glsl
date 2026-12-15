//
// Modified by Claude Opus 5.5 on 2026-12-15.
//   New file for the Android port: the `real` / `dstore` abstraction that lets every shader compile with and
//   without shaderFloat64.
//
#ifndef INCLUDE_REAL
#define INCLUDE_REAL

// "real" is the working floating point type of the graphics shaders.
//  - default build        : double (requires shaderFloat64)
//  - RFF_FP32 build       : float  (any GPU). Buffers written by the CPU as 64-bit doubles are read as uvec2 and
//                           converted in software (dload) / written back as doubles (dpack).
#ifdef RFF_FP32

#define real float
#define dstore uvec2

// IEEE-754 binary64 (little endian words: x = low, y = high) -> float
//   double: sign | exponent 11 bits (bias 1023) | fraction 52 bits
//   float : sign | exponent  8 bits (bias  127) | fraction 23 bits
// The exponent is re-biased (e - 1023 + 127) and the top 23 fraction bits are kept (20 from the high word, 3 from
// the low word). The rest is truncated (rounding toward zero, error < 1 float ulp). Values outside the float range
// become 0 or +-3.4e38; Inf/NaN become +-3.4e38.
float dload(uvec2 v) {
    uint hi = v.y;
    uint sign = hi >> 31u;
    int e = int((hi >> 20u) & 0x7FFu);
    if (e == 0) return 0.0;
    if (e == 0x7FF) return sign != 0u ? -3.4e38 : 3.4e38;
    int e2 = e - 1023 + 127;
    if (e2 <= 0) return 0.0;
    if (e2 >= 255) return sign != 0u ? -3.4e38 : 3.4e38;
    uint mant = ((hi & 0xFFFFFu) << 3u) | (v.x >> 29u);
    return uintBitsToFloat((sign << 31u) | (uint(e2) << 23u) | mant);
}

// float -> IEEE-754 binary64 words (exact: every float is a double). Re-bias the exponent, put the 23 fraction
// bits at the top of the 52-bit fraction: 20 in the high word, the last 3 at the top of the low word.
uvec2 dpack(float f) {
    uint b = floatBitsToUint(f);
    uint sign = b >> 31u;
    int e = int((b >> 23u) & 0xFFu);
    uint m = b & 0x7FFFFFu;
    if (e == 0) return uvec2(0u, sign << 31u);
    if (e == 0xFF) return uvec2(0u, (sign << 31u) | 0x7FF00000u);
    uint hi = (sign << 31u) | (uint(e - 127 + 1023) << 20u) | (m >> 3u);
    uint lo = (m & 7u) << 29u;
    return uvec2(lo, hi);
}

#else

#define real double
#define dstore double
#define dload(x) (x)
#define dpack(x) (x)

#endif

#endif
