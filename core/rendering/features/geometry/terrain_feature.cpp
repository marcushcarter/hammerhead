#include <core/rendering/features/geometry/terrain_feature.h>
#include <core/rendering/view/render_view.h>
#include <core/rendering/resources/render_resources.h>
#include <core/rendering/resources/terrain_cache.h>

namespace hh {

Error TerrainFeature::create_resources()
{
    terrain_upload_pass.name = "TerrainUpload";
    terrain_upload_pass.category = PASS_CATEGORY_UPLOAD;
    terrain_upload_pass.never_cull = true;
    terrain_upload_pass.setup = [](RenderGraph::Builder& b) {
        b.write_buffer("TerrainHeights", VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    };
    terrain_upload_pass.execute = [this](RenderGraph::CommandList& cl) {
        const TerrainCache& t = ctx->resources->terrain;
        auto* heights = cl.graph->buffer("TerrainHeights");
        if (!heights) return;
        const drivers::DeviceDriverVulkan::Buffer& src = t.staging[t.upload_slot];
        for (const TerrainCache::Upload& u : t.uploads) cl.dd->command_copy_buffer(cl.cmd, src, *heights, u.size, u.src, u.dst);
    };
    return Error::OK;
}

void TerrainFeature::build(RenderGraph& g)
{
    TerrainCache& terrain = ctx->resources->terrain;
    if (terrain.owner != ctx->view || !terrain.frame_active) return;
    g.import_buffer("TerrainHeights", &terrain.heights, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, 0);
    g.import_buffer("Terrain", &terrain.uniform_buffers[terrain.upload_slot], VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, 0);
    if (!terrain.uploads.empty()) g.add(&terrain_upload_pass);
}

}
