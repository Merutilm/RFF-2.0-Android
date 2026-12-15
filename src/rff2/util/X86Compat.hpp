//
// Modified by Claude Opus 5.5 on 2026-12-15.
//   New file for the Android port: arm64 versions of the x86 intrinsics RFF uses.
//
// Portability shim: provides the few x86 intrinsics used by RFF on non-x86 targets (Android arm64).
#pragma once

#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64)
#include <immintrin.h>
#include <x86intrin.h>
#else
#include <cstdint>

// _mm_pause: spin-wait hint -> ARM "yield". _mm_lfence: load fence -> ARM data memory barrier (inner shareable).
static inline void _mm_pause() { __asm__ __volatile__("yield" ::: "memory"); }
static inline void _mm_lfence() { __asm__ __volatile__("dmb ish" ::: "memory"); }

// __rdtscp (profiler timestamps) -> the ARM virtual counter. Its frequency differs from the x86 TSC, but the
// profiler only compares differences.
static inline uint64_t __rdtscp(unsigned int *aux) {
    if (aux) *aux = 0;
    uint64_t v;
    __asm__ __volatile__("mrs %0, cntvct_el0" : "=r"(v));
    return v;
}

// 64-bit add/subtract with carry (uint256 arithmetic) -> clang builtins, which compile to ADCS/SBCS on arm64.
static inline unsigned char _addcarry_u64(unsigned char c, unsigned long long a, unsigned long long b,
                                          unsigned long long *out) {
    unsigned long long carry_out;
    *out = __builtin_addcll(a, b, c, &carry_out);
    return static_cast<unsigned char>(carry_out);
}

static inline unsigned char _subborrow_u64(unsigned char c, unsigned long long a, unsigned long long b,
                                           unsigned long long *out) {
    unsigned long long borrow_out;
    *out = __builtin_subcll(a, b, c, &borrow_out);
    return static_cast<unsigned char>(borrow_out);
}
#endif
