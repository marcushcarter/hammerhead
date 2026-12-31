#include <core/rendering/view/skin_upload.h>
#include <core/rendering/resources/geometry_pool.h>
#include <core/scene/components.h>
#include <glm/glm.hpp>
#include <algorithm>
#include <vector>

namespace hh {

using namespace glm;

/***************/

static vec4 _matrix_row(const mat4& p_m, int p_row)
{
    return vec4(p_m[0][p_row], p_m[1][p_row], p_m[2][p_row], p_m[3][p_row]);
}

uint32_t skin_reserve(FrameData& r_frame, SkinCache& r_skins, EntityCache::Entry& r_entry, uint32_t p_entity_index, uint32_t p_instance_id, bool p_continuous, const PoseComponent& p_pose, uint32_t p_mesh_index, const GeometryPool& p_geometry)
{
    const uint32_t joint_count = std::min<uint32_t>((uint32_t)p_pose.skin.size(), MESH_MAX_JOINTS);
    if (joint_count == 0 || r_frame.skins_scratch.size() >= MAX_SKINNED_INSTANCES) return SKIN_NONE;
    const uint32_t morph_count = p_geometry.morph_count(p_mesh_index);
    const bool morphed = morph_count > 0 && p_pose.morphs.size() == morph_count;
    const uint32_t morph_first = joint_count;
    const uint32_t hair_points = (uint32_t)p_pose.hair.points.size();
    const bool haired = hair_points > 0 && hair_points == p_pose.hair.dims.x * p_pose.hair.dims.y * p_pose.hair.dims.z;
    const uint32_t hair_first = morph_first + (morphed ? (morph_count + MORPHS_PER_JOINT - 1) / MORPHS_PER_JOINT : 0u);
    const uint32_t needed = hair_first + (haired ? 1 + (hair_points + HAIR_POINTS_PER_JOINT - 1) / HAIR_POINTS_PER_JOINT : 0u);
    SkinAllocation& skin = r_entry.skin;
    if (skin.joint_base == UINT32_MAX || skin.joint_size != needed) {
        r_skins.release(skin);
        if (!r_skins.joint_alloc(skin, needed)) return SKIN_NONE;
    }
    const uint32_t vertices = p_geometry.skin_vertices(p_mesh_index);
    const uint32_t shadow_first = vertices + p_geometry.lod_meshlets(p_mesh_index) * SKIN_BOX_WORDS;
    const uint32_t shadow_box_first = shadow_first + p_geometry.shadow_vertices(p_mesh_index);
    const bool moved = vertices > 0 && r_skins.vertex_alloc(skin, shadow_box_first + p_geometry.shadow_meshlets(p_mesh_index) * SKIN_BOX_WORDS);
    const bool ranged = vertices > 0 && skin.slot != UINT32_MAX && skin.vertex_base != UINT32_MAX;
    if (ranged) {
        if (const Mesh* mesh = p_geometry.get(p_mesh_index)) r_frame.skin_work_capacity += mesh->meshlet_count;
    }
    const uint32_t flags = !p_continuous || moved ? SKIN_DISCONTINUOUS : 0u;

    const auto weighted = [](float p_weight) { return p_weight != 0.0f; };
    const bool active = morphed && (std::any_of(p_pose.morphs.begin(), p_pose.morphs.end(), weighted) || std::any_of(r_entry.prev_morphs.begin(), r_entry.prev_morphs.end(), weighted));

    const uint32_t skin_id = (uint32_t)r_frame.skins_scratch.size();
    r_frame.skins_scratch.push_back(SkinInstance{ vec3(0.0f), skin.joint_base, vec3(0.0f), joint_count | flags, p_instance_id,
        ranged ? skin.vertex_base : 0u, ranged ? vertices : 0u, ranged ? skin.slot : SKIN_SLOT_NONE,
        active ? p_geometry.morphs(p_mesh_index) : MORPH_NONE, skin.joint_base + morph_first, glm::packUnorm4x8(vec4(p_pose.blush, p_pose.wrinkles)), ranged ? skin.vertex_base + vertices : 0u, haired ? skin.joint_base + hair_first : SKIN_HAIR_NONE,
        ranged ? skin.vertex_base + shadow_first : 0u, ranged ? skin.vertex_base + shadow_box_first : 0u });
    r_frame.skin_jobs.push_back({ p_entity_index, skin_id, &p_pose, p_mesh_index, p_continuous });
    return skin_id;
}

static void _skin_rows(JointMatrices* r_target, const std::vector<mat4>& p_curr, const std::vector<mat4>& p_prev, bool p_has_prev, uint32_t p_count)
{
    for (uint32_t j = 0; j < p_count; j++) {
        const mat4& m = p_curr[j];
        const mat4& pm = p_has_prev ? p_prev[j] : m;
        JointMatrices& jm = r_target[j];
        for (int r = 0; r < 3; r++) {
            jm.curr[r] = _matrix_row(m, r);
            jm.prev[r] = _matrix_row(pm, r);
        }
    }
}

static void _morph_rows(JointMatrices* r_target, const std::vector<float>& p_curr, const std::vector<float>& p_prev, bool p_has_prev)
{
    const bool prev = p_has_prev && p_prev.size() == p_curr.size();
    for (size_t first = 0; first < p_curr.size(); first += MORPHS_PER_JOINT) {
        JointMatrices jm{};
        for (uint32_t i = 0; i < MORPHS_PER_JOINT && first + i < p_curr.size(); i++) {
            jm.curr[i / 4][i % 4] = p_curr[first + i];
            jm.prev[i / 4][i % 4] = prev ? p_prev[first + i] : p_curr[first + i];
        }
        *r_target++ = jm;
    }
}

static void _hair_rows(JointMatrices* r_target, const HairOffsets& p_curr, const std::vector<vec4>& p_prev, bool p_has_prev)
{
    const std::vector<vec4>& prev = p_has_prev && p_prev.size() == p_curr.points.size() ? p_prev : p_curr.points;
    r_target->curr[0] = vec4(p_curr.lo, p_curr.gap_min);
    r_target->curr[1] = vec4(p_curr.hi, p_curr.gap_step);
    r_target->curr[2] = vec4(vec3(p_curr.dims), p_curr.clearance);
    for (size_t i = 0; i < p_curr.points.size(); i++) {
        JointMatrices& jm = r_target[1 + i / HAIR_POINTS_PER_JOINT];
        jm.curr[i % HAIR_POINTS_PER_JOINT] = p_curr.points[i];
        jm.prev[i % HAIR_POINTS_PER_JOINT] = prev[i];
    }
}

void skin_write(FrameData& r_frame, EntityCache& r_entities, const FrameData::SkinJob& p_job, const GeometryPool& p_geometry)
{
    EntityCache::Entry& cache = r_entities.entries[p_job.entity_index];
    SkinAllocation& alloc = cache.skin;
    const PoseComponent& pose = *p_job.pose;
    SkinInstance& skin = r_frame.skins_scratch[p_job.skin_id];
    const uint32_t joint_count = skin.joint_count & ~SKIN_DISCONTINUOUS;
    const uint64_t revision = pose.skin_revision;
    const bool has_prev = p_job.continuous && cache.prev_skin.size() == joint_count;
    const bool same = has_prev && cache.skin_revision == revision;
    const uint64_t prev_revision = has_prev ? cache.skin_revision : revision;
    const uint32_t k = r_frame.joint_frame;
    const bool tracked = k < SkinAllocation::JOINT_FRAMES;
    const bool stored = tracked && alloc.written_curr[k] == revision && alloc.written_prev[k] == prev_revision;

    JointMatrices* target = r_frame.joint_target + alloc.joint_base;
    if (!stored) {
        _skin_rows(target, pose.skin, cache.prev_skin, has_prev, joint_count);
        const uint32_t morph_end = skin.hair_base != SKIN_HAIR_NONE ? skin.hair_base : alloc.joint_base + alloc.joint_size;
        if (skin.hair_base != SKIN_HAIR_NONE) _hair_rows(r_frame.joint_target + skin.hair_base, pose.hair, cache.prev_hair, has_prev);
        if (morph_end > skin.morph_base) _morph_rows(r_frame.joint_target + skin.morph_base, pose.morphs, cache.prev_morphs, has_prev);
        if (tracked) {
            alloc.written_curr[k] = revision;
            alloc.written_prev[k] = prev_revision;
        }
    }

    if (same) {
        skin.box_min = cache.prev_box_min;
        skin.box_extent = cache.prev_box_max - cache.prev_box_min;
        return;
    }
    vec3 lo, hi;
    p_geometry.posed_box(p_job.mesh_index, pose.skin.data(), joint_count, lo, hi);
    if (skin.hair_base != SKIN_HAIR_NONE) {
        lo -= pose.hair.reach;
        hi += pose.hair.reach;
    }
    vec3 box_lo = lo, box_hi = hi;
    if (has_prev) {
        box_lo = glm::min(box_lo, cache.prev_box_min);
        box_hi = glm::max(box_hi, cache.prev_box_max);
    }
    cache.prev_box_min = lo;
    cache.prev_box_max = hi;
    cache.prev_skin.assign(pose.skin.begin(), pose.skin.begin() + joint_count);
    cache.prev_morphs = pose.morphs;
    cache.prev_hair = pose.hair.points;
    cache.skin_revision = revision;
    skin.box_min = box_lo;
    skin.box_extent = box_hi - box_lo;
}

}
