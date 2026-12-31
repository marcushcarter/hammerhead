#include <core/rendering/view/sun_light.h>
#include <core/rendering/view/render_view.h>
#include <core/rendering/resources/geometry_pool.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cfloat>
#include <cmath>

namespace hh {

using namespace glm;

/******************/
/**** CASCADES ****/
/******************/

static constexpr float SUN_CASCADE_RADIUS_STEP = 0.5f;
static constexpr float SUN_CASCADE_BACK_SCALE = 2.0f;
static constexpr float SUN_CASCADE_BIAS_TEXELS = 1.5f;
static constexpr float SUN_CASCADE_NORMAL_OFFSET_TEXELS = 1.5f;
static constexpr float SUN_CASCADE_FRONT_SCALE = 4.0f;
static constexpr float SUN_CASCADE_RECEIVER_REACH = 4.25f;
static constexpr float SUN_NEAR_FIELD_FIT = 1.15f;
static constexpr float SUN_NEAR_FIELD_FIT_STEPS = 4.0f;
static constexpr float SUN_NEAR_FIELD_FIT_MIN_RADIUS = 0.001f;
static constexpr float SUN_NEAR_FIELD_FIT_MIN_DISTANCE = 0.1f;
static constexpr float SUN_STATIC_RECENTER = 0.2f;
static constexpr float SUN_STATIC_BACK = 600.0f;
static constexpr float SUN_STATIC_SUN_COS[3] = { 0.99999391f, 0.99996192f, 0.99996192f };
static constexpr float SUN_DYNAMIC_REUSE_SHIFT = 0.05f;
static constexpr float SUN_DYNAMIC_REUSE_SUN_COS = 0.99999391f;
static constexpr uint64_t SUN_STATIC_REFRESH_FRAMES[3] = { 240, 480, 960 };

struct SunOrtho {
    mat4 view_proj;
    vec4 params;
    vec4 planes[5];
    vec3 center;
};

static SunOrtho _sun_ortho(const vec3& p_dir_in, const vec3& p_center, float p_radius, float p_back, float p_front, uint32_t p_size)
{
    SunOrtho o{};
    const vec3 dir = normalize(p_dir_in);
    const vec3 up = std::abs(dir.y) > 0.99f ? vec3(1.0f, 0.0f, 0.0f) : vec3(0.0f, 1.0f, 0.0f);
    const mat4 rotation = lookAt(vec3(0.0f), dir, up);
    const float texel = 2.0f * p_radius / (float)std::max(p_size, 1u);
    vec3 aligned = vec3(rotation * vec4(p_center, 1.0f));
    aligned.x = std::floor(aligned.x / texel) * texel;
    aligned.y = std::floor(aligned.y / texel) * texel;
    const vec3 snapped = vec3(transpose(rotation) * vec4(aligned, 1.0f));
    const float depth_range = p_back + p_front;
    const mat4 view = lookAt(snapped - dir * p_back, snapped, up);
    mat4 proj(1.0f);
    proj[0][0] = 1.0f / p_radius;
    proj[1][1] = 1.0f / p_radius;
    proj[2][2] = -1.0f / depth_range;
    proj[3][2] = 0.0f;
    o.view_proj = proj * view;
    o.params = vec4(texel * SUN_CASCADE_NORMAL_OFFSET_TEXELS, texel * SUN_CASCADE_BIAS_TEXELS / depth_range, 1.0f / p_radius, 1.0f / depth_range);
    const vec3 right(rotation[0][0], rotation[1][0], rotation[2][0]);
    const vec3 top(rotation[0][1], rotation[1][1], rotation[2][1]);
    o.planes[0] = vec4(right, -dot(right, snapped) + p_radius);
    o.planes[1] = vec4(-right, dot(right, snapped) + p_radius);
    o.planes[2] = vec4(top, -dot(top, snapped) + p_radius);
    o.planes[3] = vec4(-top, dot(top, snapped) + p_radius);
    o.planes[4] = vec4(-dir, dot(dir, snapped) + p_front);
    o.center = snapped;
    return o;
}

static void _sun_cascade_set(FrameData& r_frame, uint32_t p_cascade, const mat4& p_view_proj, const vec4& p_params, const vec4* p_planes, uint32_t p_plane_count, const vec4& p_sphere)
{
    DirectLight& light = r_frame.direct_light;
    light.cascade_view_proj[p_cascade] = p_view_proj;
    light.cascade_params[p_cascade] = p_params;
    for (uint32_t i = 0; i < p_plane_count; i++) light.cascade_planes[p_cascade][i] = p_planes[i];
    light.cascade_plane_count[p_cascade] = p_plane_count;
    r_frame.sun_cascade_sphere[p_cascade] = p_sphere;
}

static void _sun_cascade_ortho(FrameData& r_frame, uint32_t p_cascade, const vec3& p_center, float p_radius, float p_back, float p_front)
{
    const bool rim = r_frame.studio && p_cascade == SUN_DYNAMIC0;
    const SunOrtho o = _sun_ortho(rim ? r_frame.direct_light.rim_direction : r_frame.direct_light.direction, p_center, p_radius, p_back, p_front, r_frame.shadow.cascade_size[p_cascade]);
    _sun_cascade_set(r_frame, p_cascade, o.view_proj, o.params, o.planes, 5, vec4(o.center, p_radius));
}

static void _sun_cascade_volume(DirectLight& r_light, uint32_t p_cascade, const Camera& p_camera, float p_aspect, float p_near, float p_far)
{
    const vec3 dir = normalize(r_light.direction);
    const vec3 forward = p_camera.forward();
    const vec3 right = p_camera.right();
    const vec3 up = p_camera.up();
    const float t = std::tan(p_camera.fov_y * 0.5f);
    vec3 corners[8];
    for (uint32_t i = 0; i < 8; i++) {
        const float d = (i & 4) ? p_far : p_near;
        const float x = ((i & 1) ? 1.0f : -1.0f) * d * t * p_aspect;
        const float y = ((i & 2) ? 1.0f : -1.0f) * d * t;
        corners[i] = p_camera.position + forward * d + right * x + up * y;
    }
    vec3 centroid(0.0f);
    for (const vec3& c : corners) centroid += c * 0.125f;

    static constexpr uint32_t FACES[6][4] = { { 0, 1, 3, 2 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 }, { 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 3, 7, 5 } };
    static constexpr uint32_t EDGES[12][4] = {
        { 0, 1, 0, 2 }, { 2, 3, 0, 3 }, { 0, 2, 0, 4 }, { 1, 3, 0, 5 },
        { 4, 5, 1, 2 }, { 6, 7, 1, 3 }, { 4, 6, 1, 4 }, { 5, 7, 1, 5 },
        { 0, 4, 2, 4 }, { 1, 5, 2, 5 }, { 2, 6, 3, 4 }, { 3, 7, 3, 5 },
    };
    auto inward = [&](vec3 p_normal, const vec3& p_point) {
        vec4 plane(p_normal, -dot(p_normal, p_point));
        if (dot(vec3(plane), centroid) + plane.w < 0.0f) plane = -plane;
        return plane;
    };

    vec4 faces[6];
    bool kept[6];
    for (uint32_t f = 0; f < 6; f++) {
        const vec3& a = corners[FACES[f][0]];
        const vec3 n = cross(corners[FACES[f][1]] - a, corners[FACES[f][3]] - a);
        const float len = length(n);
        faces[f] = len > 1e-6f ? inward(n / len, a) : vec4(0.0f, 0.0f, 0.0f, 1.0f);
        kept[f] = dot(vec3(faces[f]), dir) <= 0.0f;
    }

    vec4* planes = r_light.cascade_planes[p_cascade];
    uint32_t count = r_light.cascade_plane_count[p_cascade];
    for (uint32_t f = 0; f < 6 && count < SUN_CASCADE_MAX_PLANES; f++) {
        if (kept[f]) planes[count++] = faces[f];
    }
    for (const auto& e : EDGES) {
        if (kept[e[2]] == kept[e[3]] || count >= SUN_CASCADE_MAX_PLANES) continue;
        const vec3 n = cross(corners[e[1]] - corners[e[0]], dir);
        const float len = length(n);
        if (len < 1e-6f) continue;
        planes[count++] = inward(n / len, corners[e[0]]);
    }
    r_light.cascade_plane_count[p_cascade] = count;
}

static void _sun_near_field_fit(FrameData& r_frame)
{
    const vec3 lo = r_frame.near_field_min;
    const vec3 hi = r_frame.near_field_max;
    if (!all(lessThanEqual(lo, hi))) return;
    const vec3 center = (lo + hi) * 0.5f;
    const float extent = std::max(length(hi - lo) * 0.5f, SUN_NEAR_FIELD_FIT_MIN_RADIUS);
    const float radius = std::exp2(std::ceil(std::log2(extent * SUN_NEAR_FIELD_FIT) * SUN_NEAR_FIELD_FIT_STEPS) / SUN_NEAR_FIELD_FIT_STEPS);
    if (!std::isfinite(radius) || !std::isfinite(center.x + center.y + center.z)) return;
    r_frame.shadow.caster_lod_distance[SUN_NEAR_FIELD] = std::max(length(center - vec3(r_frame.camera.position)) - extent, SUN_NEAR_FIELD_FIT_MIN_DISTANCE);
    _sun_cascade_ortho(r_frame, SUN_NEAR_FIELD, center, radius, radius, radius);
    if (!r_frame.studio) return;
    r_frame.shadow.caster_lod_distance[SUN_DYNAMIC0] = r_frame.shadow.caster_lod_distance[SUN_NEAR_FIELD];
    _sun_cascade_ortho(r_frame, SUN_DYNAMIC0, center, radius, radius, radius);
    r_frame.sun_cascade_render[SUN_DYNAMIC0] = true;
}

static bool _sun_static_dirty(const FrameData& p_frame, const SunShadowCache& p_cache, uint32_t p_cascade, uint32_t p_slot, const vec3& p_camera, float p_radius)
{
    const SunShadowCache::Cascade& c = p_cache.cascades[p_cascade];
    if (!c.valid || c.size != p_frame.shadow.cascade_size[p_cascade] || std::abs(c.sphere.w - p_radius) > 1e-3f) return true;
    if (length(p_camera - vec3(c.sphere)) > p_radius * SUN_STATIC_RECENTER) return true;
    if (dot(normalize(c.sun), normalize(p_frame.direct_light.direction)) < SUN_STATIC_SUN_COS[p_slot]) return true;
    return p_cache.frame >= c.frame + SUN_STATIC_REFRESH_FRAMES[p_slot];
}

static void _sun_static_cascades(FrameData& r_frame, SunShadowCache& r_cache, const Camera& p_camera, const bool* p_enabled)
{
    const ShadowTuning& t = r_frame.shadow;
    const uint32_t cascades[3] = { SUN_STATIC0, SUN_STATIC1, SUN_TERRAIN };
    const float radii[3] = { t.static_radius[0], t.static_radius[1], t.terrain_radius };
    uint32_t pick = UINT32_MAX;
    uint64_t oldest = UINT64_MAX;
    for (uint32_t i = 0; i < 3; i++) {
        const uint32_t c = cascades[i];
        if (!p_enabled[c]) {
            r_cache.cascades[c].valid = false;
            continue;
        }
        if (!_sun_static_dirty(r_frame, r_cache, c, i, p_camera.position, radii[i])) continue;
        const uint64_t age = r_cache.cascades[c].valid ? r_cache.cascades[c].frame : 0;
        if (pick == UINT32_MAX || age < oldest) {
            pick = i;
            oldest = age;
        }
    }
    if (pick != UINT32_MAX) {
        const uint32_t c = cascades[pick];
        const float radius = radii[pick];
        const SunOrtho o = _sun_ortho(r_frame.direct_light.direction, p_camera.position, radius, std::max(radius, SUN_STATIC_BACK), radius, t.cascade_size[c]);
        SunShadowCache::Cascade& cache = r_cache.cascades[c];
        cache.view_proj = o.view_proj;
        cache.params = o.params;
        for (uint32_t i = 0; i < 5; i++) cache.planes[i] = o.planes[i];
        cache.plane_count = 5;
        cache.sphere = vec4(p_camera.position, radius);
        cache.sun = r_frame.direct_light.direction;
        cache.frame = r_cache.frame;
        cache.size = t.cascade_size[c];
        cache.valid = true;
        r_frame.sun_cascade_render[c] = true;
    }
    for (uint32_t i = 0; i < 3; i++) {
        const uint32_t c = cascades[i];
        const SunShadowCache::Cascade& cache = r_cache.cascades[c];
        if (!p_enabled[c] || !cache.valid) continue;
        _sun_cascade_set(r_frame, c, cache.view_proj, cache.params, cache.planes, cache.plane_count, vec4(vec3(cache.sphere), radii[i]));
    }
}

static bool _sun_dynamic_reuse(FrameData& r_frame, const SunShadowCache& p_cache, uint32_t p_cascade, const vec3& p_center, float p_radius)
{
    const SunShadowCache::Cascade& c = p_cache.cascades[p_cascade];
    if (!c.valid || (p_cache.frame & 1u) == 0 || c.frame + 1 != p_cache.frame) return false;
    if (c.size != r_frame.shadow.cascade_size[p_cascade] || std::abs(c.sphere.w - p_radius) > 1e-3f) return false;
    if (length(p_center - vec3(c.sphere)) > p_radius * SUN_DYNAMIC_REUSE_SHIFT) return false;
    if (dot(normalize(c.sun), normalize(r_frame.direct_light.direction)) < SUN_DYNAMIC_REUSE_SUN_COS) return false;
    _sun_cascade_set(r_frame, p_cascade, c.view_proj, c.params, c.planes, c.plane_count, c.sphere);
    return true;
}

static void _sun_dynamic_store(const FrameData& p_frame, SunShadowCache& r_cache, uint32_t p_cascade)
{
    const DirectLight& light = p_frame.direct_light;
    SunShadowCache::Cascade& c = r_cache.cascades[p_cascade];
    c.view_proj = light.cascade_view_proj[p_cascade];
    c.params = light.cascade_params[p_cascade];
    c.plane_count = light.cascade_plane_count[p_cascade];
    for (uint32_t i = 0; i < c.plane_count; i++) c.planes[i] = light.cascade_planes[p_cascade][i];
    c.sphere = p_frame.sun_cascade_sphere[p_cascade];
    c.sun = light.direction;
    c.frame = r_cache.frame;
    c.size = p_frame.shadow.cascade_size[p_cascade];
    c.valid = true;
}

void sun_cascades_fit(RenderView& r_view)
{
    FrameData& frame = r_view.frame;
    SunShadowCache& cache = r_view.sun_shadows;
    const Camera& camera = r_view.camera;
    DirectLight& light = frame.direct_light;
    cache.frame++;
    bool enabled[SUN_CASCADE_COUNT];
    for (uint32_t c = 0; c < SUN_CASCADE_COUNT; c++) {
        const bool on = frame.shadow.cascade_size[c] != 0;
        enabled[c] = on;
        if (!on) cache.cascades[c].history = false;
        if (!on && c == SUN_DYNAMIC1) cache.cascades[c].valid = false;
        frame.sun_cascade_render[c] = false;
        light.cascade_params[c] = vec4(0.0f);
        light.cascade_plane_count[c] = 0;
        frame.sun_cascade_sphere[c] = vec4(0.0f);
    }
    if (!std::isfinite(camera.position.x + camera.position.y + camera.position.z)) return;

    if (enabled[SUN_NEAR_FIELD]) {
        _sun_near_field_fit(frame);
        frame.sun_cascade_render[SUN_NEAR_FIELD] = light.cascade_params[SUN_NEAR_FIELD].z != 0.0f;
    }

    if (frame.studio) return;

    const float tan_y = std::tan(camera.fov_y * 0.5f);
    const float k2 = tan_y * tan_y * (1.0f + frame.aspect * frame.aspect);
    const vec3 forward = camera.forward();
    for (uint32_t d = 0; d < SUN_DYNAMIC_COUNT; d++) {
        const uint32_t c = SUN_DYNAMIC0 + d;
        if (!enabled[c]) continue;
        const float n = camera.near_z;
        const float f = std::max(frame.shadow.dynamic_splits[d], n + 1.0f);
        const float z = std::min(0.5f * (n + f) * (1.0f + k2), f);
        float radius = std::sqrt(std::max((f - z) * (f - z) + f * f * k2, (z - n) * (z - n) + n * n * k2));
        radius = std::ceil(radius / SUN_CASCADE_RADIUS_STEP) * SUN_CASCADE_RADIUS_STEP;
        if (!std::isfinite(radius) || radius <= 0.0f) continue;
        const vec3 center = camera.position + forward * z;
        if (c == SUN_DYNAMIC1 && cache.cascades[c].history && _sun_dynamic_reuse(frame, cache, c, center, radius)) continue;
        _sun_cascade_ortho(frame, c, center, radius, radius * SUN_CASCADE_BACK_SCALE, radius * SUN_CASCADE_FRONT_SCALE);
        _sun_cascade_volume(light, c, camera, frame.aspect, n, z + radius * SUN_CASCADE_RECEIVER_REACH);
        frame.sun_cascade_render[c] = true;
        if (c == SUN_DYNAMIC1) _sun_dynamic_store(frame, cache, c);
    }

    _sun_static_cascades(frame, cache, camera, enabled);
}

void sun_near_field_bounds(FrameData& r_frame, const StaticInstanceCache& p_static, const GeometryPool& p_geometry)
{
    vec3 lo(FLT_MAX);
    vec3 hi(-FLT_MAX);
    for (size_t i = 0; i < p_static.bounds_min.size(); i++) {
        lo = glm::min(lo, p_static.bounds_min[i]);
        hi = glm::max(hi, p_static.bounds_max[i]);
    }
    for (size_t i = 0; i < r_frame.instances_scratch.size(); i++) {
        const Instance& instance = r_frame.instances_scratch[i];
        const mat4& model = r_frame.transforms_scratch[i].curr_mtx;
        vec3 box_lo, box_hi;
        if (instance.skin_id != SKIN_NONE) {
            const SkinInstance& skin = r_frame.skins_scratch[instance.skin_id];
            box_transform(skin.box_min, skin.box_extent, model, box_lo, box_hi);
        } else {
            const Mesh* mesh = p_geometry.get(instance.mesh_id);
            if (!mesh) continue;
            world_box(*mesh, model, box_lo, box_hi);
        }
        lo = glm::min(lo, box_lo);
        hi = glm::max(hi, box_hi);
    }
    r_frame.near_field_min = lo;
    r_frame.near_field_max = hi;
}

/***********************/
/**** TRANSMITTANCE ****/
/***********************/

static constexpr float AIR_BOTTOM = 6360.0f;
static constexpr float AIR_TOP = 6460.0f;
static constexpr vec3 AIR_RAYLEIGH = vec3(5.802e-3f, 13.558e-3f, 33.1e-3f);
static constexpr float AIR_RAYLEIGH_HEIGHT = 8.0f;
static constexpr float AIR_MIE = 4.44e-3f;
static constexpr float AIR_MIE_HEIGHT = 1.2f;
static constexpr vec3 AIR_OZONE = vec3(0.650e-3f, 1.881e-3f, 0.085e-3f);
static constexpr float AIR_OZONE_CENTER = 25.0f;
static constexpr float AIR_OZONE_WIDTH = 15.0f;
static constexpr float AIR_MIN_ALTITUDE = 0.0002f;
static constexpr float AIR_MAX_ALTITUDE = 90.0f;
static constexpr uint32_t AIR_SUN_STEPS = 40;

static vec3 _air_extinction(float p_radius, float p_haze)
{
    const float h = std::max(p_radius - AIR_BOTTOM, 0.0f);
    const float ozone = std::max(0.0f, 1.0f - std::abs(h - AIR_OZONE_CENTER) / AIR_OZONE_WIDTH);
    return AIR_RAYLEIGH * std::exp(-h / AIR_RAYLEIGH_HEIGHT) + vec3(AIR_MIE * std::exp(-h / AIR_MIE_HEIGHT) * p_haze) + AIR_OZONE * ozone;
}

vec3 sun_transmittance(float p_world_y, vec3 p_to_sun, float p_haze)
{
    const vec3 o = vec3(0.0f, AIR_BOTTOM + std::clamp(p_world_y * 0.001f, AIR_MIN_ALTITUDE, AIR_MAX_ALTITUDE), 0.0f);
    const vec3 d = normalize(p_to_sun);
    const float b = dot(o, d);
    const float ground = b * b - (dot(o, o) - AIR_BOTTOM * AIR_BOTTOM);
    if (ground >= 0.0f && -b - std::sqrt(ground) >= 0.0f) return vec3(0.0f);
    const float top = b * b - (dot(o, o) - AIR_TOP * AIR_TOP);
    if (top < 0.0f) return vec3(1.0f);
    const float t_max = -b + std::sqrt(top);
    if (t_max <= 0.0f) return vec3(1.0f);
    const float dt = t_max / (float)AIR_SUN_STEPS;
    vec3 depth = vec3(0.0f);
    for (uint32_t i = 0; i < AIR_SUN_STEPS; i++) depth += _air_extinction(length(o + d * ((float)i + 0.5f) * dt), p_haze) * dt;
    return exp(-depth);
}

}
