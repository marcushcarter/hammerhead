#pragma once
#include <core/rendering/view/entity_cache.h>
#include <core/rendering/view/frame_data.h>
#include <core/rendering/view/skin_cache.h>
#include <cstdint>

namespace hh {

struct GeometryPool;
struct PoseComponent;

uint32_t skin_reserve(FrameData& r_frame, SkinCache& r_skins, EntityCache::Entry& r_entry, uint32_t p_entity_index, uint32_t p_instance_id, bool p_continuous, const PoseComponent& p_pose, uint32_t p_mesh_index, const GeometryPool& p_geometry);
void skin_write(FrameData& r_frame, EntityCache& r_entities, const FrameData::SkinJob& p_job, const GeometryPool& p_geometry);

}
