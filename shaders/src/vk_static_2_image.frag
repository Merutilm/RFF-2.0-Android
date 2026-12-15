#version 450
//
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: 64-bit values are declared as `dstore` (shaders/include/real.glsl) so this file also
//   compiles without shaderFloat64 (RFF_FP32 build). The buffer layout is unchanged.
//
#include <common.glsl>

// define descriptors

// include descriptors

// include utilities


layout (set = 0, binding = 0) uniform sampler2D normal;
layout (set = 0, binding = 1) uniform sampler2D zoomed;

layout (set = 1, binding = 0) uniform VideoUBO {
    dstore default_zoom_increment;
    dstore current_frame;
} video_settings;


layout (location = 0) in vec3 fragColor;
layout (location = 1) in vec2 fragTexcoord;

layout (location = 0) out vec4 color;

void main(){
    vec2 resolution = vec2(textureSize(normal, 0));
    vec2 coord = gl_FragCoord.xy / resolution;

    float r = float(int(max(0, dload(video_settings.current_frame))) - dload(video_settings.current_frame));

    float nsr = pow(float(dload(video_settings.default_zoom_increment)), r + 1);// r = 0 ~ 1
    float zsr = pow(float(dload(video_settings.default_zoom_increment)), r);// r = -1 ~ 0


    float off = 3;
    vec2 ntx = (coord - 0.5) / nsr + 0.5;
    vec2 ztx = (coord - 0.5) / zsr + 0.5;
    vec2 px = off / resolution;

    if (ztx.x >= 1 - px.x || ztx.y >= 1 - px.y || ztx.x <= px.x || ztx.y <= px.y || float(dload(video_settings.current_frame)) < 1){
        color = texture(normal, ntx).bgra;
    } else {
        color = texture(normal, ntx).bgra * (-r) + texture(zoomed, ztx).bgra * (r + 1);
    }

}