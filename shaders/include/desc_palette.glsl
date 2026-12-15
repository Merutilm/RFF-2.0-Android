//
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: 64-bit values are declared as `dstore` (shaders/include/real.glsl) so this file also
//   compiles without shaderFloat64 (RFF_FP32 build). The buffer layout is unchanged.
//
#ifndef DESC_PALETTE_INCLUDE
#define DESC_PALETTE_INCLUDE

layout (set = DESC_PALETTE, binding = 0) buffer PaletteSSBO {
    uint size;
    float interval;
    dstore offset; // see real.glsl: raw double in the RFF_FP32 build
    uint coloring;
    uint single_coloring;
    float animation_speed;
    vec4 interior;
    vec4 palette[];
} palette_settings;

#endif
