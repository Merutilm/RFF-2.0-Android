//
// Modified by Claude Opus 5.5 on 2026-12-15.
//   New file for the Android port: double-float arithmetic for the RFF_FP32 palette (see utils_palette.glsl).
//
#ifndef INCLUDE_DF
#define INCLUDE_DF

// Double-float ("df") arithmetic for the RFF_FP32 build: a value is hi + lo with two floats (~48-bit mantissa).
// hi carries the leading 24 bits, lo the rounding error of hi (|lo| <= ulp(hi) / 2), so hi + lo is exact.
// Every operation below follows the classic error-free transformations (Dekker / Knuth): compute the float
// result, recover its exact rounding error with a few more float operations, and fold that error into lo.
// `precise` forbids the compiler from reassociating or fusing these operations, which would cancel the error terms.
// Used only where float precision is visibly not enough: the palette position of large iteration counts.
// The raw 64-bit double from the CPU is split straight into hi/lo, so no precision is lost on the way in.

#define df vec2

// Knuth's TwoSum: s = fl(a + b) and e = the exact error, so a + b == s + e exactly (any magnitudes).
//   bb = s - a is the part of b that made it into s; (a - (s - bb)) is what was lost of a, (b - bb) what was lost of b.
precise vec2 df_two_sum(float a, float b) {
    precise float s = a + b;
    precise float bb = s - a;
    precise float e = (a - (s - bb)) + (b - bb);
    return vec2(s, e);
}

// Dekker's FastTwoSum: same as above with 3 operations, valid when |a| >= |b|.
precise vec2 df_quick_two_sum(float a, float b) {
    precise float s = a + b;
    precise float e = b - (s - a);
    return vec2(s, e);
}

// (a.hi + a.lo) + (b.hi + b.lo): exact sum of the his, then add the small terms and renormalize.
df df_add(df a, df b) {
    precise vec2 s = df_two_sum(a.x, b.x);
    precise float e = s.y + a.y + b.y;
    return df_quick_two_sum(s.x, e);
}

df df_add_f(df a, float b) { return df_add(a, df(b, 0.0)); }

df df_sub(df a, df b) { return df_add(a, -b); }

// Product: p = fl(a.hi * b.hi); fma(a.hi, b.hi, -p) is its exact rounding error (one rounding only).
// The cross terms a.hi*b.lo + a.lo*b.hi are added to it; a.lo*b.lo is below the precision and dropped.
df df_mul(df a, df b) {
    precise float p = a.x * b.x;
    precise float e = fma(a.x, b.x, -p);
    e += a.x * b.y + a.y * b.x;
    return df_quick_two_sum(p, e);
}

df df_mul_f(df a, float b) { return df_mul(a, df(b, 0.0)); }

// Division by a float: q1 = first quotient, r = a - q1 * b is the exact remainder (in df), q2 = r / b corrects it.
df df_div_f(df a, float b) {
    precise float q1 = a.x / b;
    precise df r = df_sub(a, df_mul_f(df(q1, 0.0), b));
    precise float q2 = r.x / b;
    return df_quick_two_sum(q1, q2);
}

// floor(hi + lo):
//   hi not an integer: integers are representable at hi's magnitude, so hi is at least ulp(hi) away from the nearest
//   integer, while |lo| <= ulp(hi) / 2. Adding lo can not cross that integer -> floor(hi + lo) = floor(hi).
//   hi an integer: the fraction lives in lo -> hi + floor(lo).
df df_floor(df a) {
    float f = floor(a.x);
    if (f != a.x) return df(f, 0.0);
    return df_quick_two_sum(f, floor(a.y));
}

// a - floor(a), in [0, 1)
float df_fract(df a) {
    df r = df_sub(a, df_floor(a));
    return clamp(r.x + r.y, 0.0, 0.99999994);
}

// IEEE-754 binary64 raw words (x = low, y = high) -> df. Top 24 mantissa bits go to hi, the next 29 to lo.
//   binary64: 1 sign bit, 11 exponent bits (bias 1023), 52 fraction bits; value = 1.f * 2^(e - 1023)
//   The 53-bit significand M (with the implicit 1) is M = mh * 2^29 + ml, mh = top 24 bits, ml = low 29 bits.
//   value = M * 2^(e - 1023 - 52) = M * 2^(e - 1075)
//     hi = mh * 2^29 * 2^(e - 1075) = mh * 2^(e - 1046)   (24 bits: fits a float exactly)
//     lo = ml * 2^(e - 1075)                              (29 bits: rounded to 24, still far below hi)
df df_from_raw(uvec2 v) {
    uint hiWord = v.y;
    int e = int((hiWord >> 20u) & 0x7FFu);
    if (e == 0) return df(0.0);
    float sgn = (hiWord >> 31u) != 0u ? -1.0 : 1.0;
    if (e == 0x7FF) return df(sgn * 3.4e38, 0.0);
    uint mh = (1u << 23u) | ((hiWord & 0xFFFFFu) << 3u) | (v.x >> 29u); // 24 bits
    uint ml = v.x & 0x1FFFFFFFu;                                       // 29 bits
    // value = (mh * 2^29 + ml) * 2^(e - 1075)
    float hi = ldexp(float(mh), e - 1046);
    float lo = ldexp(float(ml), e - 1075);
    return df_quick_two_sum(sgn * hi, sgn * lo);
}

const df DF_LOG2_10 = df(3.321928024291992, 7.059536955011936e-08);
const df DF_LN2 = df(0.6931471824645996, -1.9046542121259336e-09);

// 10^x for moderate x (iteration counts):
//   10^x = 2^(x * log2(10)) = 2^y,  y = k + r with k = floor(y), r in [0, 1)
//   2^y  = 2^k * 2^r = 2^k * e^(r * ln2)
//   e^t with t = r * ln2 in [0, 0.694): evaluate e^(t/8) by its Taylor series (t/8 < 0.087, so 10 terms leave an
//   error below 0.087^11 / 11! ~ 6e-20, far below df precision), then square three times: (e^(t/8))^8 = e^t.
//   Multiplying by 2^k is exact (ldexp only changes the exponent).
//   log2(10) and ln2 are stored as df constants (hi + lo), otherwise their float rounding would limit the result.
df df_exp10(df x) {
    df y = df_mul(x, DF_LOG2_10);
    float k = floor(y.x);
    df r = df_add_f(y, -k);              // [0, 1)
    df t = df_mul(r, DF_LN2);            // [0, ln2)
    t = df_div_f(t, 8.0);                // [0, 0.087): fast Taylor convergence, squared back 3 times below
    df sum = df(1.0, 0.0);
    df term = df(1.0, 0.0);
    for (int n = 1; n <= 10; ++n) {
        term = df_div_f(df_mul(term, t), float(n));
        sum = df_add(sum, term);
    }
    sum = df_mul(sum, sum);
    sum = df_mul(sum, sum);
    sum = df_mul(sum, sum);
    int ki = int(k);
    return df(ldexp(sum.x, ki), ldexp(sum.y, ki));
}

#endif
