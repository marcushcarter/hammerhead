#include <core/rendering/view/frame_data.h>
#include <utility>

namespace hh {

void FrameData::reset()
{
    FrameData fresh;
    fresh.instances_scratch.swap(instances_scratch);
    fresh.transforms_scratch.swap(transforms_scratch);
    fresh.skins_scratch.swap(skins_scratch);
    fresh.candidates.swap(candidates);
    fresh.skin_jobs.swap(skin_jobs);
    *this = std::move(fresh);
    instances_scratch.clear();
    transforms_scratch.clear();
    skins_scratch.clear();
    candidates.clear();
    skin_jobs.clear();
}

}
