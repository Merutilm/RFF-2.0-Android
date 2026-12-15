//
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: 64-bit values are declared as `dstore` (shaders/include/real.glsl) so this file also
//   compiles without shaderFloat64 (RFF_FP32 build). The buffer layout is unchanged.
//
#ifndef DESC_SMOOTH_ZOOM_INCLUDE
#define DESC_SMOOTH_ZOOM_INCLUDE

// dstore = double (default build) or uvec2 holding the raw IEEE-754 double (RFF_FP32 build). The CPU writes doubles
// in both cases, so the memory layout is identical; read with dload(), write with dpack().
layout(set = DESC_SMOOTH_ZOOM, binding = 0) uniform SmoothZoomUBO{
    vec2 pos_delta;
    dstore log_zoom_delta;
} smooth_zoom_settings;

#endif