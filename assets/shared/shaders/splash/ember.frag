#version 460
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require

#include "splash/splash_common.glsl"

layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 o_color;

float noise(vec2 p) {
    const vec2 i = floor(p);
    vec2 f = p - i;
    f = f*f*(3.0 - 2.0*f);
    const vec4 v = texelFetch(u_textures[pc.images[2]], ivec2(i) & 255, 0);
    return mix(mix(v.r, v.g, f.x), mix(v.b, v.a, f.x), f.y);
}

float sq(float x) { return x*x; }

float fbm(vec2 p) {
    return 0.53*noise(p) + 0.27*noise(p*2.03 + 1.7) + 0.13*noise(p*4.1 + 9.2) + 0.07*noise(p*8.3 + 4.4);
}

float text_distance(vec2 uv) { return splash_sample(pc.images[1], uv).r; }

vec3 text_sdf(vec2 p) {
    const vec2 q = clamp(p, -pc.text_half, pc.text_half);
    const vec2 u = q / pc.text_half * 0.5 + 0.5;
    const vec2 d = 0.0006 / pc.text_half;
    const vec2 g = vec2(text_distance(u + vec2(d.x, 0)) - text_distance(u - vec2(d.x, 0)),
                        text_distance(u + vec2(0, d.y)) - text_distance(u - vec2(0, d.y)));
    return vec3(text_distance(u) + length(p - q), g / max(length(g), 1e-5));
}

vec3 fire(float h) {
    h = max(h, 0.0);
    return vec3(2.4*pow(h, 1.5), 0.80*pow(h, 2.15), 0.50*pow(h, 5.0));
}

void main() {
    const vec2 p = (v_uv * 2.0 - 1.0) * pc.half_view / pc.zoom;
    const float t = pc.time;
    const float settle = smoothstep(1.85, 2.55, t);
    const float alive = smoothstep(0.25, 0.7, t) * (1.0 - smoothstep(1.7, 2.6, t));

    const float front = ((t - 0.45) / 0.95 * 2.0 - 1.0) * pc.text_half.x;
    const float smoke = smoothstep(0.25, 0.85, fbm(p*vec2(3.0, 2.2) + vec2(t*0.08, -t*0.45)));
    const vec2 to_front = p - vec2(clamp(front, -pc.text_half.x, pc.text_half.x), 0.0);
    const float glow = exp(-dot(to_front, to_front) / 0.045);
    const float bed = exp(-max(p.y + 0.5, 0.0) * 4.0);
    vec3 c = vec3(0.0011, 0.0010, 0.0012) * (1.0 - settle);
    c += alive * (0.25 + smoke) * (glow*vec3(0.075, 0.017, 0.0030) + bed*vec3(0.050, 0.0085, 0.0010));

    const vec2 haze = vec2(noise(p*vec2(38.0, 24.0) - vec2(0.0, t*7.0)),
                           noise(p*vec2(38.0, 24.0) + vec2(9.0, -t*7.0))) - 0.5;
    const vec2 q = p + haze * 0.0032 * alive;
    const vec3 s = text_sdf(q);
    const float px = fwidth(p.y);
    const float body = 1.0 - smoothstep(-px*0.75, px*0.75, s.x);

    const float age = t - 0.45 - 0.95*(q.x/pc.text_half.x*0.5 + 0.5) + 0.10*(noise(q*vec2(30.0, 22.0)) - 0.5);
    const float on = smoothstep(-0.02, 0.04, age);
    const float heat = on * exp(-max(age, 0.0) * 1.75);
    const float crust = noise(q*70.0)*0.6 + noise(q*160.0 + 5.0)*0.4;
    const float crack = pow(max(1.0 - abs(2.0*noise(q*52.0 + 3.0) - 1.0), 0.0), 6.0);
    const float h = heat*1.18 + on*(1.0 - heat)*(crack*heat*1.1 - crust*0.42*heat);

    const float rim = exp(-sq((s.x + 0.0016) / 0.0016));
    const float key = max(dot(s.yz, normalize(vec2(-0.6, 0.8))), 0.0);
    const vec3 steel = vec3(0.060, 0.064, 0.072) * (0.55 + 0.7*crust) + rim*key*vec3(0.55, 0.58, 0.64);
    const vec3 groove = vec3(0.0025, 0.0018, 0.0018) + rim*key*vec3(0.030, 0.015, 0.010)*alive;
    vec3 letter = mix(groove, steel * pow(max(1.0 - heat, 0.0), 4.0), on) + fire(h);
    letter = mix(letter, vec3(0.88, 0.85, 0.81), settle);
    c += exp(-max(s.x, 0.0) / 0.016) * heat * vec3(0.30, 0.062, 0.008) * (1.0 - settle);
    c = mix(c, letter, body);

    c += splash_sample(pc.images[0], v_uv).r * vec3(2.3, 0.72, 0.14);
    o_color = vec4(max(c, 0.0), 1.0);
}
