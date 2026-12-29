#version 460
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require

#include "splash/splash_common.glsl"

layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 o_color;

void main() {
    vec2 px = 1.0 / vec2(textureSize(u_textures[pc.images[0]], 0));
    vec3 c = splash_sample(pc.images[0], v_uv).rgb * 4.0;
    c += 2.0*(splash_sample(pc.images[0], v_uv + px*vec2(1,0)).rgb + splash_sample(pc.images[0], v_uv - px*vec2(1,0)).rgb
            + splash_sample(pc.images[0], v_uv + px*vec2(0,1)).rgb + splash_sample(pc.images[0], v_uv - px*vec2(0,1)).rgb);
    c += splash_sample(pc.images[0], v_uv + px*vec2(-1,-1)).rgb + splash_sample(pc.images[0], v_uv + px*vec2(1,-1)).rgb
       + splash_sample(pc.images[0], v_uv + px*vec2(-1, 1)).rgb + splash_sample(pc.images[0], v_uv + px*vec2(1, 1)).rgb;
    o_color = vec4(mix(splash_sample(pc.images[1], v_uv).rgb, c / 16.0, 0.6), 1.0);
}
