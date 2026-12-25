#ifndef WIND_GLSL
#define WIND_GLSL

#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require

layout(set = 0, binding = 0) uniform texture2D u_wind_textures[];
layout(set = 0, binding = 2) uniform sampler u_wind_samplers[];

const float WIND_LARGE_GUST_WEIGHT = 0.7;

layout(buffer_reference, scalar) readonly buffer WindBuffer {
    vec3 velocity;
    float gust_min;
    vec4 scroll;
    vec2 inv_tile;
    float gust_max;
    uint noise_index;
    uint sampler_index;
};

float wind_noise(WindBuffer p_wind, vec2 p_uv) {
    return textureLod(sampler2D(u_wind_textures[p_wind.noise_index], u_wind_samplers[p_wind.sampler_index]), p_uv, 0.0).r;
}

vec3 global_wind(WindBuffer p_wind, vec3 p_position) {
    const float large = wind_noise(p_wind, p_position.xz * p_wind.inv_tile.x - p_wind.scroll.xy);
    const float small = wind_noise(p_wind, p_position.xz * p_wind.inv_tile.y - p_wind.scroll.zw);
    return p_wind.velocity * mix(p_wind.gust_min, p_wind.gust_max, mix(small, large, WIND_LARGE_GUST_WEIGHT));
}

vec3 wind_at(WindBuffer p_wind, vec3 p_position) {
    return global_wind(p_wind, p_position);
}

#endif
