#include <core/rendering/view/skin_cache.h>

namespace hh {

bool SkinCache::joint_alloc(SkinAllocation& r_skin, uint32_t p_count)
{
    for (size_t i = 0; i < joint_free.size(); ++i) {
        if (joint_free[i].y != p_count) continue;
        r_skin.joint_base = joint_free[i].x;
        r_skin.joint_size = p_count;
        joint_free[i] = joint_free.back();
        joint_free.pop_back();
        return true;
    }
    if (joint_top + p_count > MAX_SKIN_JOINTS) {
        joints_full = true;
        return false;
    }
    r_skin.joint_base = joint_top;
    r_skin.joint_size = p_count;
    joint_top += p_count;
    return true;
}

bool SkinCache::vertex_alloc(SkinAllocation& r_skin, uint32_t p_count)
{
    if (r_skin.slot != UINT32_MAX && r_skin.vertex_size == p_count) return false;
    if (r_skin.vertex_base != UINT32_MAX) vertex_free.push_back(uvec2(r_skin.vertex_base, r_skin.vertex_size));
    r_skin.vertex_base = UINT32_MAX;
    r_skin.vertex_size = 0;
    if (r_skin.slot == UINT32_MAX) {
        if (!slot_free.empty()) {
            r_skin.slot = slot_free.back();
            slot_free.pop_back();
        } else if (slot_top < MAX_SKINNED_INSTANCES) {
            r_skin.slot = slot_top++;
        } else {
            return true;
        }
    }
    for (size_t i = 0; i < vertex_free.size(); ++i) {
        if (vertex_free[i].y != p_count) continue;
        r_skin.vertex_base = vertex_free[i].x;
        vertex_free[i] = vertex_free.back();
        vertex_free.pop_back();
        break;
    }
    if (r_skin.vertex_base == UINT32_MAX && vertex_top + p_count <= MAX_SKIN_VERTICES) {
        r_skin.vertex_base = vertex_top;
        vertex_top += p_count;
    }
    if (r_skin.vertex_base == UINT32_MAX) return true;
    r_skin.vertex_size = p_count;
    return true;
}

void SkinCache::release(SkinAllocation& r_skin)
{
    if (r_skin.joint_base != UINT32_MAX) joint_free.push_back(uvec2(r_skin.joint_base, r_skin.joint_size));
    if (r_skin.vertex_base != UINT32_MAX) vertex_free.push_back(uvec2(r_skin.vertex_base, r_skin.vertex_size));
    if (r_skin.slot != UINT32_MAX) slot_free.push_back(r_skin.slot);
    r_skin = {};
}

void SkinCache::clear()
{
    joint_free.clear();
    joint_top = 0;
    joints_full = false;
    vertex_free.clear();
    vertex_top = 0;
    slot_free.clear();
    slot_top = 0;
}

}
