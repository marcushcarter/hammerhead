#version 460
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_samplerless_texture_functions : require
#extension GL_EXT_nonuniform_qualifier : require

#include "translucency/draw.glsl"

layout(set = 0, binding = 0) uniform texture2D u_textures[];

void main() {
    gl_FragDepth = texelFetch(u_textures[pc.depth_index], ivec2(gl_FragCoord.xy), 0).r;
}
