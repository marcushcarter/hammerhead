#ifndef EYE_GLSL
#define EYE_GLSL

#include "lighting/brdf.glsl"

const int EYE_LIGHT_RADII = 12;
const int EYE_LIGHT_SIDES = 12;
const int EYE_LIGHT_ANGLES = 12;
const float EYE_LIGHT_COS_MIN = -0.40;
const float EYE_LIGHT_PEAK = 3.0;
const vec3 EYE_LIGHT_SKY = vec3(1.9723, -0.4679, -1.3040);
const vec2 EYE_LIGHT_LEAN = vec2(-0.1851, 0.1742);
const uint EYE_LIGHT[432] = uint[](
    0x05050404u, 0x0C070505u, 0x32302518u, 0x05050404u, 0x1A110705u, 0x04050813u, 0x05040404u, 0x0F0F0805u, 0x04040507u, 0x05040404u, 0x0A0A0605u, 0x04040505u,
    0x05040404u, 0x06060505u, 0x04040505u, 0x04040404u, 0x05050505u, 0x04040405u, 0x04040404u, 0x04040404u, 0x04040404u, 0x04040404u, 0x04040404u, 0x04040404u,
    0x04040404u, 0x04040404u, 0x04040404u, 0x04040404u, 0x04040404u, 0x04040404u, 0x04040404u, 0x04040404u, 0x04040404u, 0x04040404u, 0x04040404u, 0x04040404u,
    0x211A1714u, 0x61442F26u, 0x53686970u, 0x1F191614u, 0x484C3727u, 0x12121325u, 0x1D181614u, 0x2F3F3425u, 0x12121216u, 0x1A171514u, 0x28342B21u, 0x12121216u,
    0x18161514u, 0x2428221Cu, 0x12121218u, 0x16151414u, 0x1B1C1A17u, 0x12121216u, 0x14141414u, 0x13141414u, 0x12121212u, 0x13131414u, 0x12121213u, 0x12121212u,
    0x12131314u, 0x12121212u, 0x12121212u, 0x12121314u, 0x12121212u, 0x12121212u, 0x12121314u, 0x12121212u, 0x12121212u, 0x12121314u, 0x12121212u, 0x12121212u,
    0x5A504940u, 0x848B7565u, 0x1D222D53u, 0x564E4840u, 0x496C6A5Fu, 0x19191921u, 0x524C4640u, 0x3C5A5F59u, 0x1919191Fu, 0x4E494540u, 0x3D525753u, 0x19191A23u,
    0x49464340u, 0x3F4C4F4Du, 0x19191D2Bu, 0x44434240u, 0x3D454746u, 0x191A202Fu, 0x3F3F4040u, 0x31393D3Eu, 0x19191C25u, 0x393C3E40u, 0x232B3236u, 0x1919191Cu,
    0x34383C40u, 0x1B20272Eu, 0x19191919u, 0x2E353B40u, 0x191B2026u, 0x19191919u, 0x28313940u, 0x19191B21u, 0x19191919u, 0x242D3740u, 0x19191A1Du, 0x19191919u,
    0x716A6460u, 0x5885867Bu, 0x1F1F1F27u, 0x6D686360u, 0x486E7873u, 0x1F1F1F25u, 0x69656260u, 0x48656E6Cu, 0x1F1F1F29u, 0x65636160u, 0x4D606767u, 0x1F1F2232u,
    0x62616060u, 0x505C6163u, 0x1F212A3Du, 0x5F5F5F60u, 0x51595D5Fu, 0x1F233345u, 0x5D5E5F60u, 0x4F56595Cu, 0x1F212E42u, 0x5A5C5E60u, 0x47515658u, 0x1F1F2435u,
    0x585A5D60u, 0x38475055u, 0x1F1F2027u, 0x55595C60u, 0x2A3B4851u, 0x1F1F1F20u, 0x52575B60u, 0x222E3F4Bu, 0x1F1F1F1Fu, 0x4F565B60u, 0x20263545u, 0x1F1F1F1Fu,
    0x7D77726Eu, 0x517D8883u, 0x2424242Au, 0x7975716Eu, 0x52737E7Du, 0x2424242Fu, 0x7573706Eu, 0x576E7677u, 0x24242638u, 0x7271706Eu, 0x5C6B7173u, 0x24252E44u,
    0x706F6F6Eu, 0x5E686D6Fu, 0x252B3B4Fu, 0x6D6E6E6Eu, 0x5F666A6Cu, 0x25304555u, 0x6B6C6D6Eu, 0x5F646769u, 0x242D4557u, 0x696B6D6Eu, 0x5D626567u, 0x24273A52u,
    0x676A6C6Eu, 0x585F6265u, 0x24242E46u, 0x66686B6Eu, 0x4F5C6063u, 0x24242637u, 0x64676A6Eu, 0x42555E61u, 0x2424242Cu, 0x63666A6Eu, 0x354C5A60u, 0x24242426u,
    0x85817D78u, 0x5B7F8A89u, 0x28282834u, 0x827F7C78u, 0x617B8384u, 0x28282A3Du, 0x7F7D7B78u, 0x67787E80u, 0x2829314Au, 0x7D7C7A78u, 0x6A757B7Cu, 0x292E3F56u,
    0x7A7A7A78u, 0x6B73777Au, 0x2C394D5Eu, 0x78797978u, 0x6B717577u, 0x2D405663u, 0x77787878u, 0x6B6F7275u, 0x2B3C5765u, 0x75777878u, 0x6A6E7173u, 0x29345164u,
    0x73767778u, 0x696C6F71u, 0x282C455Fu, 0x72747778u, 0x666B6D70u, 0x28293856u, 0x71747678u, 0x61696C6Eu, 0x28282F4Au, 0x70737578u, 0x59676A6Du, 0x28282A3Cu,
    0x8C898683u, 0x6B858E8Eu, 0x2B2C2E44u, 0x8A888583u, 0x7183898Bu, 0x2C2C3652u, 0x87868583u, 0x74818688u, 0x2C31435Eu, 0x85858483u, 0x767F8385u, 0x303D5367u,
    0x84848483u, 0x777D8183u, 0x354A5E6Cu, 0x82838383u, 0x767B7F81u, 0x364F656Fu, 0x81828283u, 0x767A7D7Fu, 0x324C6771u, 0x7F818283u, 0x75787B7Du, 0x2F446471u,
    0x7E808183u, 0x74777A7Cu, 0x2D3A5D6Fu, 0x7D7F8183u, 0x7376787Bu, 0x2C33526Cu, 0x7C7E8183u, 0x7275777Au, 0x2C2E4566u, 0x7B7E8083u, 0x70747679u, 0x2C2C3B5Du,
    0x93918E8Bu, 0x7B8C9394u, 0x2F303C5Cu, 0x91908E8Bu, 0x7E8B9091u, 0x30354A68u, 0x8F8F8D8Bu, 0x80898D8Fu, 0x34415970u, 0x8E8E8D8Bu, 0x81878B8Du, 0x3C506576u,
    0x8C8D8C8Bu, 0x8186898Bu, 0x405A6D79u, 0x8B8C8C8Bu, 0x8085888Au, 0x405E727Bu, 0x8A8B8B8Bu, 0x80848688u, 0x3C5B747Bu, 0x898A8B8Bu, 0x7F828587u, 0x3755737Cu,
    0x888A8B8Bu, 0x7F818486u, 0x334C6F7Bu, 0x87898A8Bu, 0x7E818385u, 0x3142687Au, 0x86888A8Bu, 0x7D808284u, 0x303A5F78u, 0x85888A8Bu, 0x7D7F8183u, 0x2F355574u,
    0x99989693u, 0x88939899u, 0x333C5573u, 0x98979593u, 0x8A929697u, 0x3949637Bu, 0x96969593u, 0x8A919496u, 0x46586E7Fu, 0x95969593u, 0x8A909395u, 0x4B637682u,
    0x94959493u, 0x8A8F9193u, 0x4C697B84u, 0x93949493u, 0x8A8E9092u, 0x4A6B7E85u, 0x93949493u, 0x898D8F91u, 0x46697F85u, 0x92939393u, 0x898C8E90u, 0x41647F85u,
    0x91939393u, 0x888B8D8Fu, 0x3C5D7D85u, 0x90929393u, 0x888A8D8Fu, 0x38557A85u, 0x90919393u, 0x888A8C8Eu, 0x354C7584u, 0x8F919293u, 0x87898B8Du, 0x33446E83u,
    0x9F9F9D9Bu, 0x939A9E9Fu, 0x46597287u, 0x9E9E9D9Bu, 0x93999C9Eu, 0x55667A8Au, 0x9D9E9D9Bu, 0x93989B9Du, 0x5D6F808Cu, 0x9D9D9D9Bu, 0x93979A9Cu, 0x5B74848Du,
    0x9C9D9C9Bu, 0x9397999Bu, 0x5777878Eu, 0x9B9C9C9Bu, 0x9396989Au, 0x5478888Eu, 0x9B9C9C9Bu, 0x92959899u, 0x5076898Fu, 0x9A9B9C9Bu, 0x92959799u, 0x4B73898Fu,
    0x9A9B9B9Bu, 0x92949698u, 0x466E898Fu, 0x999B9B9Bu, 0x91949698u, 0x4268888Fu, 0x999A9B9Bu, 0x91939597u, 0x3E61868Fu, 0x989A9B9Bu, 0x91939597u, 0x3B5A838Eu,
    0xA5A5A4A2u, 0x9CA0A3A5u, 0x6E7B8A95u, 0xA5A5A4A2u, 0x9CA0A2A4u, 0x717F8D96u, 0xA4A5A4A2u, 0x9C9FA2A3u, 0x6E828F96u, 0xA4A4A4A2u, 0x9C9FA1A3u, 0x66839097u,
    0xA4A4A4A2u, 0x9B9EA1A2u, 0x60839197u, 0xA3A4A4A2u, 0x9B9EA0A2u, 0x5E839297u, 0xA3A4A3A2u, 0x9B9EA0A1u, 0x5A829398u, 0xA2A3A3A2u, 0x9B9D9FA1u, 0x57809398u,
    0xA2A3A3A2u, 0x9B9D9FA1u, 0x537D9398u, 0xA2A3A3A2u, 0x9A9D9FA0u, 0x4F7A9398u, 0xA1A3A3A2u, 0x9A9C9EA0u, 0x4B769298u, 0xA1A2A3A2u, 0x9A9C9EA0u, 0x47729298u,
    0xABABABAAu, 0xA3A6A8A9u, 0x668D9BA0u, 0xABABABAAu, 0xA3A6A8A9u, 0x668D9CA0u, 0xABABABAAu, 0xA3A6A8A9u, 0x668D9BA0u, 0xAAABABAAu, 0xA3A6A8A9u, 0x668D9CA0u,
    0xAAABABAAu, 0xA3A6A8A9u, 0x668D9CA0u, 0xABABABAAu, 0xA3A6A8A9u, 0x668D9CA0u, 0xAAABABAAu, 0xA3A6A8A9u, 0x668D9CA0u, 0xAAABABAAu, 0xA3A6A8A9u, 0x668D9CA0u,
    0xABABABAAu, 0xA3A6A8A9u, 0x658D9CA0u, 0xABABABAAu, 0xA3A6A8A9u, 0x658D9CA0u, 0xAAABABAAu, 0xA3A6A8A9u, 0x658D9CA0u, 0xAAABABAAu, 0xA3A6A8A9u, 0x658C9CA0u
);

const float EYE_F0 = 0.0207;
const float EYE_ETA = 1.0 / 1.336;
const float EYE_DEPTH = 0.56;
const float EYE_REFRACT_COS_MIN = 0.2;
const float EYE_SLOPE_MAX = 0.98;
const float EYE_BOWL = 0.25;
const float EYE_SKY_OPEN = 0.6;
const float EYE_AXIS_BLEND = 0.3;
const vec3 EYE_WRAP = vec3(0.30, 0.18, 0.12);
const float EYE_SCATTER = 0.35;
const float EYE_IRIS_SLOPE = 0.45;

float eye_slope(float p_radius) { return max(min(EYE_IRIS_SLOPE * p_radius, EYE_SLOPE_MAX), min(p_radius * (0.9 - 0.25 * p_radius), 0.65)); }

float eye_fresnel(float p_cos) { return brdf_fresnel(vec3(EYE_F0), p_cos).x; }

vec3 eye_radial(vec3 p_n, vec3 p_axis) {
    const vec3 radial = p_n - p_axis * dot(p_n, p_axis);
    const float len2 = dot(radial, radial);
    return len2 > 1e-8 ? radial * inversesqrt(len2) : vec3(0.0);
}

float eye_depth(float p_depth, float p_radius) { return p_depth * (1.0 - 0.78 * p_radius * p_radius); }

vec3 eye_iris_hit(vec3 p_view, vec3 p_n, vec3 p_axis, float p_radius) {
    const vec3 ray = refract(p_view, p_n, EYE_ETA);
    const float down = dot(ray, p_axis);
    const vec3 hit = eye_radial(p_n, p_axis) * p_radius + (ray - p_axis * down) * (eye_depth(EYE_DEPTH, min(p_radius, 1.0)) / max(-down, EYE_REFRACT_COS_MIN));
    return hit / max(length(hit), 1.0);
}

float eye_light_texel(int p_index) { return float((EYE_LIGHT[p_index >> 2] >> ((p_index & 3) * 8)) & 0xFFu) * (1.0 / 255.0); }

float eye_light(float p_radius, float p_toward, float p_cos) {
    const vec3 at = clamp(vec3(p_radius, p_toward * 0.5 + 0.5, (p_cos - EYE_LIGHT_COS_MIN) / (1.0 - EYE_LIGHT_COS_MIN)), 0.0, 1.0) * vec3(EYE_LIGHT_RADII - 1, EYE_LIGHT_SIDES - 1, EYE_LIGHT_ANGLES - 1);
    const ivec3 base = min(ivec3(at), ivec3(EYE_LIGHT_RADII, EYE_LIGHT_SIDES, EYE_LIGHT_ANGLES) - 2);
    const vec3 f = at - vec3(base);
    float sum = 0.0;
    for (int i = 0; i < 8; i++) {
        const ivec3 o = ivec3(i & 1, (i >> 1) & 1, i >> 2);
        const ivec3 q = base + o;
        const vec3 w = mix(1.0 - f, f, vec3(o));
        sum += eye_light_texel((q.z * EYE_LIGHT_SIDES + q.y) * EYE_LIGHT_RADII + q.x) * (w.x * w.y * w.z);
    }
    return sum * sum * EYE_LIGHT_PEAK * smoothstep(EYE_LIGHT_COS_MIN, EYE_LIGHT_COS_MIN + 0.1, p_cos);
}

float eye_iris_light(vec3 p_axis, vec3 p_hit, vec3 p_l, float p_fiber, float p_strength) {
    const float up = dot(p_axis, p_l);
    const vec3 side = p_l - p_axis * up;
    const float radius = length(p_hit);
    const float toward = dot(p_hit, side) / max(radius * length(side), 1e-4);
    const vec3 inside = side * EYE_ETA;
    const vec3 around = cross(p_axis, p_hit / max(radius, 1e-3));
    const float tilt = (p_fiber * dot(around, inside) + EYE_BOWL * dot(p_hit, inside)) / sqrt(max(1.0 - dot(inside, inside), 0.1));
    return mix(max(up, 0.0), eye_light(radius, toward, up), p_strength) * clamp(1.0 - tilt, 0.2, 1.8);
}

vec3 eye_body(vec3 p_n, vec3 p_axis, float p_radius) {
    const float slope = eye_slope(p_radius);
    const vec3 smoothed = slope < 0.88 ? p_axis * sqrt(1.0 - slope * slope) + eye_radial(p_n, p_axis) * slope : p_n;
    return normalize(mix(smoothed, p_axis, EYE_AXIS_BLEND));
}

vec3 eye_sclera_light(float p_body_l) { return clamp((p_body_l + EYE_WRAP) / ((1.0 + EYE_WRAP) * (1.0 + EYE_WRAP)), vec3(0.0), vec3(1.0)); }

float eye_sky_scale(float p_radius) {
    const float r2 = p_radius * p_radius;
    return max(EYE_LIGHT_SKY.x + r2 * (EYE_LIGHT_SKY.y + r2 * EYE_LIGHT_SKY.z), 0.0) * EYE_SKY_OPEN;
}

vec3 eye_sky_normal(vec3 p_axis, vec3 p_hit) { return normalize(p_axis + p_hit * (EYE_LIGHT_LEAN.x + EYE_LIGHT_LEAN.y * length(p_hit))); }

#endif
