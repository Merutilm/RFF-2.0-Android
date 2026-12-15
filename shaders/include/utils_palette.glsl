//
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: `real` instead of double; palette_get_color_raw() keeps the palette position exact in the
//   RFF_FP32 build by evaluating it in double-float arithmetic (df.glsl).
//
#include <desc_time.glsl>
#include <desc_iteration.glsl>
#include <desc_palette.glsl>
#include <enums.glsl>
#ifdef RFF_FP32
#include <df.glsl>
#endif

#ifndef UTILS_PALETTE_INCLUDE
#define UTILS_PALETTE_INCLUDE

vec4 palette_get_color(real log_iteration) {

    if (log_iteration == 0 || log_iteration >= dload(iteration_info_settings.log_max_value)) {
        return palette_settings.interior;
    }

    real iteration;
    switch (palette_settings.coloring) {
        case ICM_LINEAR:
            iteration = exp10(log_iteration);
            break;
        case ICM_SQUARE_ROOT:
            iteration = sqrt(exp10(log_iteration));
            break;
        case ICM_LOG:
            iteration = log_iteration;
            break;
    }

    switch (palette_settings.single_coloring) {
        case SICM_NONE:
            iteration = iteration - mod(iteration, 1);
            break;
        case SICM_NORMAL:
            break;
        case SICM_REVERSED:
            iteration = iteration + 1 - 2 * mod(iteration, 1);
            break;
    }

    real timed_offset_ratio = dload(palette_settings.offset) - real(dload(time_settings.time) * palette_settings.animation_speed / palette_settings.interval);
    real palette_offset_ratio = mod(iteration / real(palette_settings.interval) + timed_offset_ratio, 1);
    real palette_offset = palette_offset_ratio * real(palette_settings.size);
    float palette_offset_decimal = float(mod(palette_offset, 1));

    uint cpl = uint(palette_offset_ratio * palette_settings.size);
    uint npl = (cpl + 1) % palette_settings.size;

    vec4 cc = palette_settings.palette[cpl];
    vec4 nc = palette_settings.palette[npl];

    return cc * (1 - palette_offset_decimal) + nc * (palette_offset_decimal);
}

#ifdef RFF_FP32
// [RFF_FP32] Palette color with an exact palette position.
//
// Why: the palette position is fract(iteration / interval + offset). A float has a 24-bit mantissa, so above 2^24
// iterations it can not even hold every integer: at 1.2e9 (between 2^30 and 2^31) neighbouring floats are
// 2^(30-23) = 128 apart. iteration / interval then loses its fraction completely and the colors break up into
// noise/bands, which is exactly what the plain float version (palette_get_color with real = float) shows.
//
// How: the CPU stores log10(iteration) as a 64-bit double. Instead of converting it to float (dload), the raw bits
// are split into a double-float hi + lo (~48-bit mantissa, df_from_raw) and the whole chain
//     10^log_it -> single coloring -> (it - time * speed) / interval + offset -> fract
// is computed in df. Only the final fraction in [0, 1) is converted to float, where 24 bits are plenty.
// Measured on the CPU with a float32 emulation: df error 0 up to 8.8e7 iterations, ~2e-6 at 1.2e9, ~2e-4 at 3.3e10
// (of one palette cycle), while plain float is off by up to a whole cycle.
vec4 palette_get_color_raw(dstore raw_log_iteration) {

    float log_iteration = dload(raw_log_iteration);
    if (log_iteration == 0 || log_iteration >= dload(iteration_info_settings.log_max_value)) {
        return palette_settings.interior;
    }

    df log_it = df_from_raw(raw_log_iteration);
    df iteration;
    switch (palette_settings.coloring) {
        case ICM_LINEAR:
            iteration = df_exp10(log_it);
            break;
        case ICM_SQUARE_ROOT:
            iteration = df_exp10(df_mul_f(log_it, 0.5));
            break;
        default: // ICM_LOG
            iteration = log_it;
            break;
    }

    switch (palette_settings.single_coloring) {
        case SICM_NONE:
            iteration = df_floor(iteration);
            break;
        case SICM_NORMAL:
            break;
        case SICM_REVERSED:
            iteration = df_add_f(df_sub(iteration, df(2.0 * df_fract(iteration), 0.0)), 1.0);
            break;
    }

    // iteration / interval + offset - time * speed / interval
    df ratio = df_div_f(df_sub(iteration, df_mul_f(df_from_raw(time_settings.time), palette_settings.animation_speed)),
                        palette_settings.interval);
    ratio = df_add(ratio, df_from_raw(palette_settings.offset));
    float palette_offset_ratio = df_fract(ratio);
    float palette_offset = palette_offset_ratio * float(palette_settings.size);
    float palette_offset_decimal = fract(palette_offset);

    // palette_offset_ratio < 1, but * size can round up to size in float: clamp so the index stays valid
    uint cpl = min(uint(palette_offset), palette_settings.size - 1u);
    uint npl = (cpl + 1) % palette_settings.size;

    vec4 cc = palette_settings.palette[cpl];
    vec4 nc = palette_settings.palette[npl];

    return cc * (1 - palette_offset_decimal) + nc * (palette_offset_decimal);
}
#endif

#endif