#include <core/animation/hair_sim.h>
#include <core/threading/jobs.h>
#include <glm/gtc/constants.hpp>
#include <algorithm>
#include <cfloat>
#include <cmath>

namespace hh {

static uvec3 _cell(uint32_t p_index)
{
    return uvec3(p_index % HairSim::DIMS.x, p_index / HairSim::DIMS.x % HairSim::DIMS.y, p_index / (HairSim::DIMS.x * HairSim::DIMS.y));
}

static vec3 _rest_point(const vec3& p_lo, const vec3& p_hi, uint32_t p_index)
{
    return p_lo + (p_hi - p_lo) * vec3(_cell(p_index)) / vec3(HairSim::DIMS - 1u);
}

static vec3 _oct_decode(i16vec2 p_oct)
{
    const vec2 e = vec2(p_oct) / 32767.0f;
    vec3 n(e.x, e.y, 1.0f - std::abs(e.x) - std::abs(e.y));
    if (n.z < 0.0f) {
        n.x = (1.0f - std::abs(e.y)) * (e.x >= 0.0f ? 1.0f : -1.0f);
        n.y = (1.0f - std::abs(e.x)) * (e.y >= 0.0f ? 1.0f : -1.0f);
    }
    return normalize(n);
}

static void _pose(const mat4* p_skin, uint32_t p_count, const SkinVertex& p_vertex, const vec3& p_point, float p_w, float* r_out)
{
    float x = 0.0f, y = 0.0f, z = 0.0f;
    for (int k = 0; k < 4; k++) {
        const uint32_t joint = (&p_vertex.joints.x)[k];
        const float weight = (float)(&p_vertex.weights.x)[k] * (1.0f / 255.0f);
        if (weight == 0.0f || joint >= p_count) continue;
        const float* m = reinterpret_cast<const float*>(p_skin + joint);
        x += weight * (m[0] * p_point.x + m[4] * p_point.y + m[8] * p_point.z + m[12] * p_w);
        y += weight * (m[1] * p_point.x + m[5] * p_point.y + m[9] * p_point.z + m[13] * p_w);
        z += weight * (m[2] * p_point.x + m[6] * p_point.y + m[10] * p_point.z + m[14] * p_w);
    }
    r_out[0] = x;
    r_out[1] = y;
    r_out[2] = z;
}

template <typename T>
static void _thin(std::vector<T>& r_items, size_t p_max)
{
    if (r_items.size() <= p_max) return;
    const size_t count = r_items.size();
    for (size_t i = 0; i < p_max; i++) r_items[i] = r_items[i * count / p_max];
    r_items.resize(p_max);
}

Error HairSim::bake(const MeshData& p_mesh, int32_t p_head_joint, float p_scale, MeshHairGrid& r_grid)
{
    r_grid = {};
    if (!p_mesh.skinned() || !p_mesh.header.hair_tri_count || !p_mesh.has_page_data()) return Error::FAILED;

    const MeshLod& finest = p_mesh.lods[0];
    vec3 lo(FLT_MAX), hi(-FLT_MAX);
    for (uint32_t p = finest.page_first + finest.page_count - mesh_lod_hair_pages(finest.flags); p < finest.page_first + finest.page_count; p++) {
        const MeshPage& page = p_mesh.pages[p];
        for (uint32_t m = page.meshlet_first; m < page.meshlet_first + page.meshlet_count; m++) {
            const vec4 sphere = p_mesh.meshlets[m].cull_sphere;
            lo = min(lo, vec3(sphere) - sphere.w);
            hi = max(hi, vec3(sphere) + sphere.w);
        }
    }
    lo = max(lo, p_mesh.header.pos_min) - GRID_MARGIN * p_scale;
    hi = min(hi, p_mesh.header.pos_min + p_mesh.header.pos_extent) + GRID_MARGIN * p_scale;

    std::vector<BodyPoint> hair, body;
    const MeshLod& lod = p_mesh.lods[std::min(SOURCE_LOD, p_mesh.header.lod_count - 1)];
    const uint32_t hair_first = lod.page_first + lod.page_count - mesh_lod_hair_pages(lod.flags);
    for (uint32_t p = lod.page_first; p < lod.page_first + lod.page_count; p++) {
        const MeshPage& page = p_mesh.pages[p];
        for (uint32_t v = page.vertex_first; v < page.vertex_first + page.vertex_count; v++) {
            const vec3 position = p_mesh.header.pos_min + vec3(p_mesh.vertices[v].position.position) / 65535.0f * p_mesh.header.pos_extent;
            const BodyPoint point{ position, _oct_decode(p_mesh.vertices[v].attributes.normal), p_mesh.skin[v] };
            if (p >= hair_first) {
                hair.push_back(point);
            } else if (all(greaterThan(position, lo - BODY_RANGE * p_scale)) && all(lessThan(position, hi + BODY_RANGE * p_scale))) {
                body.push_back(point);
            }
        }
    }
    if (hair.empty()) return Error::FAILED;
    _thin(hair, MAX_HAIR_VERTICES);
    _thin(body, MAX_BODY_VERTICES);

    r_grid.header.lo = lo;
    r_grid.header.hi = hi;
    r_grid.header.dims = DIMS;
    r_grid.points.resize(COUNT);
    job_system().parallel_for(COUNT, 64, [&](uint32_t p_index) {
        const vec3 rest = _rest_point(lo, hi, p_index);
        const auto distance2 = [&](const vec3& p_point) {
            const float x = p_point.x - rest.x, y = p_point.y - rest.y, z = p_point.z - rest.z;
            return x * x + y * y + z * z;
        };
        MeshHairPoint point{};
        float best = FLT_MAX;
        for (const BodyPoint& h : hair) {
            const float d = distance2(h.position);
            if (d < best) {
                best = d;
                point.skin = h.skin;
            }
        }
        float nearest = FLT_MAX, head = FLT_MAX;
        for (const BodyPoint& b : body) {
            const float d = distance2(b.position);
            if (d < nearest) {
                nearest = d;
                point.body_position = b.position;
                point.body_normal = b.normal;
                point.body_skin = b.skin;
            }
            if (d >= head) continue;
            uint32_t weight = 0;
            for (int k = 0; k < 4; k++) if (b.skin.joints[k] == p_head_joint) weight += b.skin.weights[k];
            if (weight >= 128) head = d;
        }
        point.body_distance = std::sqrt(nearest);
        point.head_distance = std::sqrt(head);
        r_grid.points[p_index] = point;
    }, JobPriority::NORMAL, "Hair Bake");
    return Error::OK;
}

Error HairSim::load(const MeshHairGrid& p_grid, const Bones& p_bones, const vec3& p_eyes, float p_scale)
{
    ready = false;
    _settled = false;
    offsets = {};
    _scale = p_scale;
    _bones = p_bones;
    _drape = 0.0f;
    if (p_grid.header.dims != DIMS || p_grid.points.size() != COUNT) return Error::FAILED;

    _rest.resize(COUNT);
    _skin.resize(COUNT);
    _body.resize(COUNT);
    _near.resize(COUNT);
    _loose.resize(COUNT);
    _resting.resize(COUNT);
    _frequency.resize(COUNT);
    _rest_gap.assign(COUNT, GAP_MAX * _scale);
    _posed.assign(COUNT, vec3(0.0f));
    _position.assign(COUNT, vec3(0.0f));
    _velocity.assign(COUNT, vec3(0.0f));
    _target.assign(COUNT, vec3(0.0f));
    _target_last.assign(COUNT, vec3(0.0f));
    _offset.assign(COUNT, vec3(0.0f));
    _acceleration.assign(COUNT, vec3(0.0f));
    _body_position.assign(COUNT, vec3(0.0f));
    _body_normal.assign(COUNT, vec3(0.0f));

    for (uint32_t i = 0; i < COUNT; i++) {
        const MeshHairPoint& point = p_grid.points[i];
        const vec3 rest = _rest_point(p_grid.header.lo, p_grid.header.hi, i);
        _rest[i] = rest;
        _skin[i] = point.skin;
        _body[i] = { point.body_position, point.body_normal, point.body_skin };
        _near[i] = point.body_distance <= BODY_RANGE * _scale;
        if (_near[i]) _rest_gap[i] = dot(rest - point.body_position, point.body_normal);

        const float height = (rest.y - p_eyes.y) / _scale;
        const float hanging = 1.0f - smoothstep(-0.164f, 0.036f, height);
        const float lifted = 0.3f * smoothstep(0.03f, 0.09f, point.head_distance / _scale) * (1.0f - smoothstep(0.056f, 0.116f, height));
        _loose[i] = std::max(hanging, lifted);
        _resting[i] = p_bones.torso < 0 ? 0.0f : TORSO_FOLLOW * (1.0f - smoothstep(p_bones.neck_height, std::max(p_bones.head_height, p_bones.neck_height + 1e-4f), rest.y));
        _frequency[i] = glm::two_pi<float>() * mix(ROOT_FREQUENCY, TIP_FREQUENCY, std::sqrt(_loose[i]));
    }

    offsets.lo = p_grid.header.lo;
    offsets.hi = p_grid.header.hi;
    offsets.dims = DIMS;
    offsets.gap_min = GAP_MIN * _scale;
    offsets.gap_step = (GAP_MAX - GAP_MIN) * _scale / GAP_STEPS;
    offsets.clearance = HAIR_CLEARANCE * _scale;
    offsets.points.assign(COUNT, vec4(0.0f));
    ready = true;
    return Error::OK;
}

void HairSim::_place(const std::vector<mat4>& p_skin)
{
    _target_last.swap(_target);
    const mat4* skin = p_skin.data();
    const uint32_t joints = (uint32_t)p_skin.size();
    const SkinVertex* vertices = _skin.data();
    const vec3* rest = _rest.data();
    const uint8_t* near_body = _near.data();
    const BodyPoint* body = _body.data();
    const float* resting = _resting.data();
    const int32_t torso = _bones.torso < (int32_t)joints ? _bones.torso : -1;
    vec3* posed = _posed.data();
    vec3* target = _target.data();
    vec3* body_position = _body_position.data();
    vec3* body_normal = _body_normal.data();
    job_system().parallel_for(COUNT, BATCH, [=](uint32_t p_index) {
        _pose(skin, joints, vertices[p_index], rest[p_index], 1.0f, &posed[p_index].x);
        target[p_index] = torso < 0 || resting[p_index] <= 0.0f ? posed[p_index] : mix(posed[p_index], vec3(skin[torso] * vec4(rest[p_index], 1.0f)), resting[p_index]);
        if (!near_body[p_index]) return;
        const BodyPoint& point = body[p_index];
        _pose(skin, joints, point.skin, point.position, 1.0f, &body_position[p_index].x);
        float* n = &body_normal[p_index].x;
        _pose(skin, joints, point.skin, point.normal, 0.0f, n);
        const float scale = 1.0f / std::max(std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]), 1e-6f);
        n[0] *= scale;
        n[1] *= scale;
        n[2] *= scale;
    }, JobPriority::HIGH, "Hair Place");
}

void HairSim::_substep(float p_blend, float p_dt)
{
    static constexpr int ROW = (int)DIMS.x * 3;
    static constexpr int LAYER = (int)DIMS.y * ROW;
    static constexpr int FLOATS = (int)COUNT * 3;

    const float* target = &_target[0].x;
    const float* last = &_target_last[0].x;
    const float* loose = _loose.data();
    const float* frequency = _frequency.data();
    const float* body_position = &_body_position[0].x;
    const float* body_normal = &_body_normal[0].x;
    const uint8_t* near_body = _near.data();
    const float* rest_gap = _rest_gap.data();
    float* position = &_position[0].x;
    float* velocity = &_velocity[0].x;
    float* offset = &_offset[0].x;
    float* acceleration = &_acceleration[0].x;

    for (int i = 0; i < FLOATS; i++) offset[i] = position[i] - last[i] - (target[i] - last[i]) * p_blend;

    int at = 0;
    for (uint32_t z = 0; z < DIMS.z; z++) for (uint32_t y = 0; y < DIMS.y; y++) for (uint32_t x = 0; x < DIMS.x; x++, at += 3) {
        const float w = frequency[at / 3];
        const float stiffness = w * w;
        const float damping = 2.0f * DAMPING * w;
        const float drag = DRAG * loose[at / 3];
        for (int i = at; i < at + 3; i++) {
            const float d = offset[i];
            float pull = 0.0f;
            if (x > 0) pull += offset[i - 3] - d;
            if (x + 1 < DIMS.x) pull += offset[i + 3] - d;
            if (y > 0) pull += VERTICAL_PULL * (offset[i - ROW] - d);
            if (y + 1 < DIMS.y) pull += VERTICAL_PULL * (offset[i + ROW] - d);
            if (z > 0) pull += offset[i - LAYER] - d;
            if (z + 1 < DIMS.z) pull += offset[i + LAYER] - d;
            float a = NEIGHBOUR_PULL * pull - stiffness * d - damping * velocity[i];
            if (y + 1 < DIMS.y) a += drag * (velocity[i + ROW] - velocity[i]);
            acceleration[i] = a;
        }
    }

    const float slowdown = std::min(1.0f, 8.0f * p_dt);
    for (uint32_t k = 0; k < COUNT; k++) {
        const int i = (int)k * 3;
        const float tx = last[i] + (target[i] - last[i]) * p_blend;
        const float ty = last[i + 1] + (target[i + 1] - last[i + 1]) * p_blend;
        const float tz = last[i + 2] + (target[i + 2] - last[i + 2]) * p_blend;
        float vx = velocity[i] + acceleration[i] * p_dt;
        float vy = velocity[i + 1] + acceleration[i + 1] * p_dt;
        float vz = velocity[i + 2] + acceleration[i + 2] * p_dt;
        float ox = offset[i] + vx * p_dt;
        float oy = offset[i + 1] + vy * p_dt;
        float oz = offset[i + 2] + vz * p_dt;

        const float limit = MAX_SWING * _scale * loose[k] + 1e-5f;
        const float soft = 0.6f * limit;
        const float length2 = ox * ox + oy * oy + oz * oz;
        if (length2 > soft * soft) {
            const float l = std::sqrt(length2);
            const float outward = std::max((vx * ox + vy * oy + vz * oz) / l, 0.0f) * slowdown / l;
            vx -= ox * outward;
            vy -= oy * outward;
            vz -= oz * outward;
            const float shrink = (soft + 0.4f * limit * std::tanh((l - soft) / (0.4f * limit))) / l;
            ox *= shrink;
            oy *= shrink;
            oz *= shrink;
        }
        if (near_body[k]) {
            const float nx = body_normal[i], ny = body_normal[i + 1], nz = body_normal[i + 2];
            const float rest = (tx - body_position[i]) * nx + (ty - body_position[i + 1]) * ny + (tz - body_position[i + 2]) * nz;
            const float push = std::min(rest_gap[k], CLEARANCE * _scale) - rest - (ox * nx + oy * ny + oz * nz);
            if (push > 0.0f) {
                const float inward = std::min(vx * nx + vy * ny + vz * nz, 0.0f);
                ox += nx * push;
                oy += ny * push;
                oz += nz * push;
                vx -= nx * inward;
                vy -= ny * inward;
                vz -= nz * inward;
            }
        }
        velocity[i] = vx;
        velocity[i + 1] = vy;
        velocity[i + 2] = vz;
        position[i] = tx + ox;
        position[i + 1] = ty + oy;
        position[i + 2] = tz + oz;
    }
}

void HairSim::step(const std::vector<mat4>& p_skin, float p_dt, float p_swing)
{
    if (!ready || p_skin.empty()) return;
    _place(p_skin);
    if (!_settled || p_dt > MAX_STEP || length(_target[COUNT / 2] - _target_last[COUNT / 2]) > TELEPORT * _scale) {
        _target_last = _target;
        _position = _target;
        std::fill(_velocity.begin(), _velocity.end(), vec3(0.0f));
        _settled = true;
    }
    const int steps = std::clamp((int)std::ceil(p_dt * STEP_RATE), 0, MAX_SUBSTEPS);
    for (int i = 1; i <= steps; i++) _substep((float)i / (float)steps, p_dt / (float)steps);

    const float longest = MAX_OFFSET * _scale;
    const float* position = &_position[0].x;
    const float* target = &_target[0].x;
    const float* posed = &_posed[0].x;
    const float drape_last = _drape;
    float drape2 = 0.0f;
    const float* body_position = &_body_position[0].x;
    const float* body_normal = &_body_normal[0].x;
    float* point = &offsets.points[0].x;
    for (uint32_t k = 0; k < COUNT; k++, point += 4) {
        const uint32_t i = k * 3;
        const float x = position[i] - target[i];
        const float y = position[i + 1] - target[i + 1];
        const float z = position[i + 2] - target[i + 2];
        const float length2 = x * x + y * y + z * z;
        const float scale = length2 > longest * longest ? p_swing * longest / std::sqrt(length2) : p_swing;
        float ox = x * scale, oy = y * scale, oz = z * scale;
        float gap = GAP_MAX * _scale;
        if (_near[k]) {
            const float nx = body_normal[i], ny = body_normal[i + 1], nz = body_normal[i + 2];
            const float rest = (target[i] - body_position[i]) * nx + (target[i + 1] - body_position[i + 1]) * ny + (target[i + 2] - body_position[i + 2]) * nz;
            const float push = std::clamp(std::min(_rest_gap[k], CLEARANCE * _scale) - rest - (ox * nx + oy * ny + oz * nz), 0.0f, MAX_PUSH * _scale);
            ox += nx * push;
            oy += ny * push;
            oz += nz * push;
            gap = rest + ox * nx + oy * ny + oz * nz;
        }
        const float dx = target[i] - posed[i], dy = target[i + 1] - posed[i + 1], dz = target[i + 2] - posed[i + 2];
        drape2 = std::max(drape2, dx * dx + dy * dy + dz * dz);
        const auto steps_of = [&](float p_gap) { return std::floor(std::clamp((p_gap - offsets.gap_min) / offsets.gap_step + 0.5f, 0.0f, GAP_STEPS)); };
        point[0] = ox + dx;
        point[1] = oy + dy;
        point[2] = oz + dz;
        point[3] = steps_of(gap) + steps_of(_rest_gap[k]) * (GAP_STEPS + 1.0f);
    }
    _drape = std::sqrt(drape2);
    offsets.reach = longest * p_swing + 2.0f * MAX_PUSH * _scale + std::max(_drape, drape_last);
}

}
