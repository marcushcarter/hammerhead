#include <core/rendering/render_view.h>

namespace hh {

void FrameData::reset()
{
    instances_scratch.clear();
    skins_scratch.clear();
    candidates.clear();
    candidate_count = 0;
    skin_jobs.clear();
    transforms_scratch.clear();
    instance_count = 0;
    meshlet_ref_capacity = 0;
    skin_work_capacity = 0;
    motion_blur_tile = 0;
    player_instance = UINT32_MAX;
}

}
