#version 460
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require

#include "translucency/surface.glsl"

layout(location = 2) in vec2 v_uv;
layout(location = 3) flat in uint v_item;

void main() {
    if (translucency_coverage(translucency_material(v_item), v_uv) < TRANSLUCENCY_ALPHA_MIN) discard;
}
