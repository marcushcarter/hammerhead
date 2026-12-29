#ifndef SPLASH_COMMON_GLSL
#define SPLASH_COMMON_GLSL

struct SplashBubble {
    vec2 center;
    vec2 radius;
    float angle;
};

layout(buffer_reference, scalar) readonly buffer SplashBubbleBuffer {
    SplashBubble bubbles[];
};

layout(push_constant, scalar) uniform Push {
    SplashBubbleBuffer bubbles;
    vec2 half_view;
    vec2 text_half;
    vec2 slab_half;
    float time;
    float beam;
    float liquid;
    float fill;
    float letter;
    float zoom;
    float fade;
    float blur;
    float bloom;
    float fringe;
    uint images[3];
    uint sampler_index;
    uint encode;
    vec2 button;
    float glyph;
    uint hover;
    float width;
} pc;

layout(set = 0, binding = 0) uniform texture2D u_textures[];
layout(set = 0, binding = 2) uniform sampler u_samplers[];

vec4 splash_sample(uint p_image, vec2 p_uv) {
    return textureLod(sampler2D(u_textures[p_image], u_samplers[pc.sampler_index]), p_uv, 0.0);
}

#endif
