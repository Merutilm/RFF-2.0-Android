//
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: 64-bit values are declared as `dstore` (shaders/include/real.glsl) so this file also
//   compiles without shaderFloat64 (RFF_FP32 build). The buffer layout is unchanged.
//
#ifndef DESC_ITERATION_INCLUDE
#define DESC_ITERATION_INCLUDE

#ifndef DESC_ITERATION_BUFFER_ACCESS
#define DESC_ITERATION_BUFFER_ACCESS readonly
#endif

// dstore = double (default build) or uvec2 holding the raw IEEE-754 double (RFF_FP32 build). The CPU writes doubles
// in both cases, so the memory layout is identical; read with dload(), write with dpack().
layout (set = DESC_ITERATION, binding = 0) uniform IterUBO {
    uvec2 extent;
    dstore log_max_value;
} iteration_info_settings;

layout (set = DESC_ITERATION, binding = 1) DESC_ITERATION_BUFFER_ACCESS buffer IterSSBO {
    dstore log_iterations[];
} iteration_settings;

#endif