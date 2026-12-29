#version 460
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require

#include "splash/splash_common.glsl"

layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 o_color;

float hash(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float noise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f*f*(3.0 - 2.0*f);
    return mix(mix(hash(i), hash(i+vec2(1,0)), f.x),
               mix(hash(i+vec2(0,1)), hash(i+vec2(1,1)), f.x), f.y);
}
float sq(float x) { return x*x; }

vec3 water(vec2 p) {
    float h = clamp(p.y + 0.5, 0.0, 1.0);
    float x = p.x - 0.03;
    float w = mix(0.50, 0.24, h);
    float g = exp(-sq(x / w));
    float a = x / w;
    float rays = 0.72 + 0.35*noise(vec2(a*3.0 + pc.time*0.25, pc.time*0.4))
                      + 0.16*noise(vec2(a*9.0 - pc.time*0.35, 4.0 + pc.time*0.3));
    vec3 c = mix(vec3(0.0003, 0.0036, 0.0165), vec3(0.007, 0.046, 0.118), pow(h, 2.2));
    c *= g * mix(1.0, rays, h);
    c += vec3(0.0003, 0.0007, 0.0028) * exp(-dot(p, p) * 1.5);

    for (int i = 0; i < 7; i++) {
        float s = float(i) * 7.31;
        vec2 r = vec2(hash(vec2(s, 1.3)), hash(vec2(s, 8.7)));
        vec2 b = vec2((r.x - 0.5) * 1.15, (r.y - 0.5) * 0.75 + pc.time * 0.022);
        float R = 0.011 + 0.010 * hash(vec2(s, 3.1));
        vec2 e = (p - b) / R;
        float l = length(e);
        float ring = (1.0 - smoothstep(0.75, 1.15, l)) * (0.25 + 0.75*smoothstep(0.2, 0.95, l));
        c += ring * (0.45 + 0.55*dot(e / max(l, 0.01), vec2(0.6, 0.7))) * vec3(0.006, 0.018, 0.060);
    }
    return c * pc.beam;
}

vec3 caustics(vec2 p) {
    float t = pc.time;
    vec2 q = p * vec2(15.0, 17.0);
    q += 1.7 * vec2(noise(q*0.8 + t*0.7), noise(q*0.8 + 7.7 - t*0.6));
    float r1 = max(1.0 - abs(2.0*noise(q) - 1.0), 0.0);
    float r2 = max(1.0 - abs(2.0*noise(q*2.1 + 3.0 + t*0.4) - 1.0), 0.0);
    float web = pow(r1, 9.0) + 0.55*pow(r2, 8.0)*r1;
    float m = smoothstep(0.50, 0.86, noise(p*vec2(13.0, 10.0) + vec2(t*0.45, 11.0 - t*0.3)));
    vec3 c = m * vec3(0.001, 0.028, 0.105);
    c += web * m * vec3(0.008, 0.36, 1.00);
    c += sq(web * m) * vec3(0.40, 1.0, 1.2);
    return c;
}

vec3 slab(vec2 p, vec3 behind) {
    if (abs(p.x) > pc.slab_half.x + 0.03 || abs(p.y) > pc.slab_half.y + 0.03) return behind;
    float t = pc.time;
    float amp = 0.0019 * pc.liquid;
    float wave = p.y > 0.0
        ? sin(p.x*46.0 + t*3.2) + 0.7*sin(p.x*83.0 - t*4.3)
        : sin(p.x*41.0 - t*2.7) + 0.7*sin(p.x*77.0 + t*3.9);
    vec2 q = vec2(p.x, p.y - amp*wave);
    const float R = 0.006;
    vec2 e = abs(q) - pc.slab_half + R;
    float d = length(max(e, 0.0)) + min(max(e.x, e.y), 0.0) - R;
    float px = 2.0 * pc.half_view.y / float(textureSize(u_textures[pc.images[0]], 0).y);
    float inside = 1.0 - smoothstep(-px, px, d);

    float lit = smoothstep(0.0, 0.5, t*1.35 - 0.30 - 0.42*(p.x/pc.slab_half.x*0.5 + 0.5)
                                     - 0.45*noise(p*vec2(11.0, 5.0) + 2.0));
    lit = max(lit, pc.fill);

    vec3 glass = behind * 0.62 + vec3(0.0016, 0.0022, 0.0060) * pc.beam;
    glass += (caustics(p) * lit) * mix(1.0, 0.55, pc.fill) * (1.0 - smoothstep(0.55, 1.0, pc.fill));

    vec3 flatBlue = vec3(0.0060, 0.092, 0.315);
    vec3 c = mix(glass, flatBlue + glass*(1.0 - pc.fill), pc.fill);

    vec2 lp = p + 0.0016*pc.liquid*(vec2(noise(p*55.0 + t), noise(p*55.0 + 9.0 - t)) - 0.5);
    vec2 tuv = lp / pc.text_half * 0.5 + 0.5;
    if (all(greaterThan(tuv, vec2(0.0))) && all(lessThan(tuv, vec2(1.0)))) {
        float s = splash_sample(pc.images[1], tuv).r;
        vec2 ts = vec2(0.0012);
        vec2 du = ts / (2.0 * pc.text_half);
        vec2 g = vec2(splash_sample(pc.images[1], tuv + vec2(du.x, 0)).r - splash_sample(pc.images[1], tuv - vec2(du.x, 0)).r,
                      splash_sample(pc.images[1], tuv + vec2(0, du.y)).r - splash_sample(pc.images[1], tuv - vec2(0, du.y)).r);
        g /= max(length(g), 1e-5);
        float body = 1.0 - smoothstep(-px*0.75, px*0.75, s);
        float rim = exp(-sq((s + 0.0009) / max(0.0013, px*0.7)));
        float key = pow(max(dot(g, normalize(vec2(-0.75, 0.65))), 0.0), 1.5);
        float back = pow(max(dot(g, normalize(vec2(0.7, -0.7))), 0.0), 2.0);
        vec3 glassText = c * mix(1.0, 0.55, body);
        glassText += rim * lit * (key*1.15 + back*0.42 + 0.07) * vec3(0.52, 0.76, 1.0);
        vec3 flatText = mix(c, vec3(0.93), body);
        vec3 half_ = mix(c, vec3(0.10, 0.29, 0.62), body*0.8) + rim*(key*0.5 + 0.05)*vec3(0.5, 0.75, 1.0);
        vec3 a = mix(glassText, half_, smoothstep(0.0, 0.5, pc.letter));
        c = mix(a, flatText, smoothstep(0.4, 1.0, pc.letter));
    }
    vec3 res = mix(behind, c, inside);

    float lw = max(0.00105, px*0.7);
    float line = exp(-sq((d + lw) / lw));
    float top = smoothstep(pc.slab_half.y - 0.010, pc.slab_half.y - 0.002, q.y);
    float bottom = smoothstep(pc.slab_half.y - 0.010, pc.slab_half.y - 0.002, -q.y);
    float broken = smoothstep(0.22, 0.62, noise(vec2(p.x*9.0 - t*0.5, t*0.8)));
    float glow = top*(0.12 + 1.25*broken) + bottom*(0.02 + 0.09*broken) + 0.018;
    res += line * glow * lit * (1.0 - pc.fill*0.97) * vec3(0.62, 0.82, 1.0);
    return res;
}

vec3 world(vec2 p) { return slab(p / pc.zoom, water(p)); }

void main() {
    vec2 p = (v_uv * 2.0 - 1.0) * pc.half_view;
    vec3 f = splash_sample(pc.images[0], v_uv).rgb;
    const float T = 0.16;
    float aa = max(fwidth(f.z), 1e-4);
    float m = smoothstep(T - aa*0.5, T + aa, f.z);
    vec3 c;
    if (m > 0.0) {
        vec2 n = f.xy / max(f.z, 1e-4) / sqrt(1.0 - sqrt(T));
        n += 0.45*(vec2(noise(p*170.0 + pc.time), noise(p*170.0 + 31.0 - pc.time)) - 0.5);
        float l = length(n);
        if (l > 0.995) n *= 0.995 / l;
        vec3 N = vec3(n, sqrt(max(1.0 - dot(n, n), 0.0)));

        vec3 lens = world(p - n * 0.012 * (0.3 + dot(n, n)));
        float hi = pow(max(dot(N, normalize(vec3(0.22, 0.80, 0.42))), 0.0), 18.0) * 4.2;
        float lo = pow(max(dot(N, normalize(vec3(-0.25, -0.82, 0.38))), 0.0), 11.0) * 1.9;
        float fres = pow(max(1.0 - N.z, 0.0), 3.0);
        vec3 light = (hi + lo)*vec3(0.80, 0.92, 1.0) + fres*vec3(0.05, 0.12, 0.26);
        vec3 b = lens * 0.8 + light * pc.beam;
        c = mix(world(p), b, m);
    } else {
        c = world(p);
    }
    o_color = vec4(max(c, 0.0), 1.0);
}
