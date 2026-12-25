#include <core/rendering/features/post/motion_blur_feature.h>
#include <core/rendering/view/render_view.h>
#include <core/rendering/resources/render_resources.h>
#include <algorithm>

namespace hh {

static constexpr VkPipelineStageFlags2 COMPUTE = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;

static void _read(RenderGraph::Builder& b, const char* p_name)
{
    b.read_image(p_name, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, COMPUTE, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
}

static void _write(RenderGraph::Builder& b, const char* p_name)
{
    b.write_image(p_name, VK_IMAGE_LAYOUT_GENERAL, COMPUTE, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
}

void MotionBlurFeature::_create_tile_pass()
{
    tile_pass.name = "Motion Blur Tiles";
    tile_pass.category = PASS_CATEGORY_POST;
    tile_pass.setup = [this](RenderGraph::Builder& b) {
        const FrameData& f = ctx->view->frame;
        const uint32_t tiles_x = (f.output_width + f.motion_blur_tile - 1) / f.motion_blur_tile;
        const uint32_t tiles_y = (f.output_height + f.motion_blur_tile - 1) / f.motion_blur_tile;
        b.create_image("MotionBlurTiles", _storage_image_info("MotionBlurTiles", tiles_x, tiles_y));
        drivers::DeviceDriverVulkan::ImageCreateInfo packed_ci{};
        packed_ci.name = "MotionBlurPacked";
        packed_ci.format = VK_FORMAT_R16G16_SFLOAT;
        packed_ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        b.create_image("MotionBlurPacked", packed_ci);
        _read(b, "G_Motion");
        _read(b, "G_Depth");
        _write(b, "MotionBlurTiles");
        _write(b, "MotionBlurPacked");
    };
    tile_pass.execute = [this](RenderGraph::CommandList& cl) {
        auto* motion = cl.graph->image("G_Motion");
        auto* depth = cl.graph->image("G_Depth");
        auto* tiles = cl.graph->image("MotionBlurTiles");
        auto* packed = cl.graph->image("MotionBlurPacked");
        if (!motion || !depth || !tiles || !packed) return;

        struct Push {
            uint32_t motion_index;
            uint32_t depth_index;
            uint32_t sampler_index;
            uint32_t tile_slot;
            uint32_t packed_slot;
            uint32_t render_width;
            uint32_t render_height;
            uint32_t output_width;
            uint32_t output_height;
            uint32_t tile;
            float scale;
            float max_radius;
            float near_z;
            float far_z;
        } pc{};
        pc.motion_index = motion->bindless_sampled;
        pc.depth_index = depth->bindless_sampled;
        pc.sampler_index = ctx->resources->nearest_sampler.bindless_sampler;
        pc.tile_slot = tiles->bindless_storage;
        pc.packed_slot = packed->bindless_storage;
        pc.render_width = motion->extent.width;
        pc.render_height = motion->extent.height;
        pc.output_width = ctx->view->frame.output_width;
        pc.output_height = ctx->view->frame.output_height;
        pc.tile = ctx->view->frame.motion_blur_tile;
        pc.scale = ctx->view->frame.motion_blur * 0.5f;
        pc.max_radius = (float)pc.tile;
        pc.near_z = ctx->view->frame.camera.near_z;
        pc.far_z = ctx->view->frame.camera.far_z;

        cl.dd->command_bind_pipeline(cl.cmd, tile_pipe);
        cl.dd->command_bind_push_constants(cl.cmd, sizeof(pc), &pc);
        cl.dispatch("Motion Blur Tiles", tiles->extent.width, tiles->extent.height);
    };
}

void MotionBlurFeature::_create_neighbor_pass()
{
    neighbor_pass.name = "Motion Blur Neighbors";
    neighbor_pass.category = PASS_CATEGORY_POST;
    neighbor_pass.setup = [this](RenderGraph::Builder& b) {
        const FrameData& f = ctx->view->frame;
        const uint32_t tiles_x = (f.output_width + f.motion_blur_tile - 1) / f.motion_blur_tile;
        const uint32_t tiles_y = (f.output_height + f.motion_blur_tile - 1) / f.motion_blur_tile;
        b.create_image("MotionBlurNeighbors", _storage_image_info("MotionBlurNeighbors", tiles_x, tiles_y));
        _read(b, "MotionBlurTiles");
        _write(b, "MotionBlurNeighbors");
    };
    neighbor_pass.execute = [this](RenderGraph::CommandList& cl) {
        auto* tiles = cl.graph->image("MotionBlurTiles");
        auto* out = cl.graph->image("MotionBlurNeighbors");
        if (!tiles || !out) return;

        struct Push {
            uint32_t tiles_index;
            uint32_t sampler_index;
            uint32_t out_slot;
            uint32_t tiles_x;
            uint32_t tiles_y;
        } pc{};
        pc.tiles_index = tiles->bindless_sampled;
        pc.sampler_index = ctx->resources->nearest_sampler.bindless_sampler;
        pc.out_slot = out->bindless_storage;
        pc.tiles_x = tiles->extent.width;
        pc.tiles_y = tiles->extent.height;

        cl.dd->command_bind_pipeline(cl.cmd, neighbor_pipe);
        cl.dd->command_bind_push_constants(cl.cmd, sizeof(pc), &pc);
        cl.dispatch("Motion Blur Neighbors", (pc.tiles_x + 7) / 8, (pc.tiles_y + 7) / 8);
    };
}

Error MotionBlurFeature::create_resources()
{
    using enum Error;
    _create_tile_pass();
    _create_neighbor_pass();
    return OK;
}

Error MotionBlurFeature::create_pipelines()
{
    tile_pipe = _compute_pipeline(L"SHADERS_POST_MOTION_BLUR_TILE_COMP", "post/motion_blur_tile.comp");
    neighbor_pipe = _compute_pipeline(L"SHADERS_POST_MOTION_BLUR_NEIGHBOR_COMP", "post/motion_blur_neighbor.comp");
    return Error::OK;
}

void MotionBlurFeature::destroy_resources()
{
    ctx->dd->pipeline_free(tile_pipe);
    ctx->dd->pipeline_free(neighbor_pipe);
    tile_pipe = {};
    neighbor_pipe = {};
}

void MotionBlurFeature::build(RenderGraph& g)
{
    FrameData& f = ctx->view->frame;
    if (f.dev || !f.lit || f.motion_blur <= 0.0f || f.upscale_reset) return;
    if (!tile_pipe.pipeline || !neighbor_pipe.pipeline) return;
    if (!g.image_resource("UpscaledColor") || !g.image_resource("G_Depth") || !g.image_resource("G_Motion")) return;
    if (!f.output_width || !f.output_height) return;

    f.motion_blur_tile = std::max(MIN_TILE, f.output_height / TILE_DIVISOR);
    g.add(&tile_pass);
    g.add(&neighbor_pass);
}

}
