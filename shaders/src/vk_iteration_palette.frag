#version 450
//
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: RFF_FP32 variant uses descriptor sets 0..2 only and the exact palette position
//   (palette_get_color_raw).
//
#include <common.glsl>

// define descriptors
#define DESC_ITERATION 0
#define DESC_PALETTE 1
#define DESC_TIME 2
// [RFF_FP32] Sets 3..5 (batch result, smooth zoom, snapshot) only serve the GPU (compute shader) iterator, which needs
// shaderFloat64 + shaderInt64 and is therefore never used in this build. They are left out of the shader, and
// GPCIterationPalette binds only sets 0..2 in that case so the pipeline layout matches.
#ifndef RFF_FP32
#define DESC_BATCH_RESULT 3
#define DESC_SMOOTH_ZOOM 4
#endif

// include descriptors
#include <desc_iteration.glsl>
#include <desc_palette.glsl>
#include <desc_time.glsl>
#ifndef RFF_FP32
#include <desc_batch_result.glsl>
#include <desc_smooth_zoom.glsl>
#endif

// include utilities
#include <utils_iteration.glsl>
#include <utils_palette.glsl>

#ifndef RFF_FP32
layout (set = 5, binding = 1) writeonly buffer SnapshotSSBO {
    dstore iterations[];
} snapshot_settings;
#endif

layout (location = 0) in vec3 fragColor;
layout (location = 1) in vec2 fragTexcoord;

layout (location = 0) out vec4 color;
layout (constant_id = 0) const uint perturbation_main_iterator = 0;

void main() {

    ivec2 iter_coord = ivec2(gl_FragCoord.xy);
    real iteration = get_log_iteration(iter_coord);

    if (iteration == 0) {;
        color = vec4(0, 0, 0, 1);
        return;
    }

#ifdef RFF_FP32
    // pass the raw 64-bit value: the palette position is computed in double-float (see utils_palette.glsl)
    color = palette_get_color_raw(iteration_settings.log_iterations[get_iteration_index(iter_coord)]);
#else
    color = palette_get_color(iteration);
#endif

#ifndef RFF_FP32
    // dims pixels that the GPU iterator has not finished yet (not compiled in the RFF_FP32 build, see above)
    uint index = (iteration_info_settings.extent.y - iter_coord.y - 1) * iteration_info_settings.extent.x + iter_coord.x;
    if(smooth_zoom_settings.pos_delta == vec2(0) && dload(smooth_zoom_settings.log_zoom_delta) == 0 && perturbation_main_iterator == PMI_GPU && batch_result_data.completed[index] != 1){
        color.rgb *= 0.2;
    }
#endif

}