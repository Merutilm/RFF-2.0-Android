#version 450
//
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: 64-bit values are declared as `dstore` (shaders/include/real.glsl) so this file also
//   compiles without shaderFloat64 (RFF_FP32 build). The buffer layout is unchanged.
//
#include <common.glsl>

// define descriptors
#define DESC_SMOOTH_ZOOM 1
#define DESC_ITERATION 2

// include descriptors
#include <desc_smooth_zoom.glsl>
#include <desc_iteration.glsl>

// include utilities
#include <utils_iteration.glsl>


layout(set = 0, binding = 0) uniform sampler2D canvas;

layout (set = 3, binding = 1) writeonly buffer SnapshotSSBO {
    dstore iterations[];
} snapshot_settings;





layout(location = 0) in vec3 fragColor;
layout(location = 1) in vec2 fragTexcoord;

layout(location = 0) out vec4 color;

void main() {

    ivec2 curr_iter_coord = ivec2(gl_FragCoord.xy);
    vec2 coord = gl_FragCoord.xy / iteration_info_settings.extent;

    float zoom_delta = pow(10, float(dload(smooth_zoom_settings.log_zoom_delta)));

    coord = (coord - 0.5f) / zoom_delta - smooth_zoom_settings.pos_delta + 0.5f;
    color = texture(canvas, coord);

    vec2 iter_coord = vec2(coord * iteration_info_settings.extent);

    if(iter_coord.x < 0 || iter_coord.y < 0 || iter_coord.x >= iteration_info_settings.extent.x || iter_coord.y >= iteration_info_settings.extent.y) {
        snapshot_settings.iterations[get_iteration_index(curr_iter_coord)] = dpack(0.0); // dpack: real -> 64-bit double
        return;
    }
    snapshot_settings.iterations[get_iteration_index(curr_iter_coord)] = dpack(get_iteration_interpolated(iter_coord));
}