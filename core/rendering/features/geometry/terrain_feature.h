#pragma once
#include <core/rendering/features/feature.h>

namespace hh {

struct TerrainFeature : Feature
{
    Error create_resources() override;
    void build(RenderGraph& g) override;

private:
    RenderGraph::Pass terrain_upload_pass;
};

}
