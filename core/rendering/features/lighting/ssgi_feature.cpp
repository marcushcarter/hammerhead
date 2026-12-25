#include <core/rendering/features/lighting/ssgi_feature.h>
#include <core/rendering/render_view.h>
#include <algorithm>

namespace hh {

static constexpr uint32_t SSGI_BLOCK = 2;
static constexpr VkPipelineStageFlags2 COMPUTE = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;

Error SsgiFeature::create_resources()
{
    pass.name = "SSGI";
    pass.category = PASS_CATEGORY_GI;
    pass.setup = [this](RenderGraph::Builder& b) {
        for (const char* name : { "G_Depth", "G_Normal", "G_Motion", COLOR_NAMES[1], LIGHT_NAMES[1], GUIDE_NAMES[1] }) b.read_image(name, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, COMPUTE, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        b.read_buffer("Camera", COMPUTE, VK_ACCESS_2_UNIFORM_READ_BIT);
        b.write_image(LIGHT_NAMES[0], VK_IMAGE_LAYOUT_GENERAL, COMPUTE, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
        b.write_image(GUIDE_NAMES[0], VK_IMAGE_LAYOUT_GENERAL, COMPUTE, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    };
    pass.execute = [this](RenderGraph::CommandList& cl) {
        auto* depth = cl.graph->image("G_Depth");
        auto* normal = cl.graph->image("G_Normal");
        auto* motion = cl.graph->image("G_Motion");
        auto* prev_color = cl.graph->image(COLOR_NAMES[1]);
        auto* prev_light = cl.graph->image(LIGHT_NAMES[1]);
        auto* prev_guide = cl.graph->image(GUIDE_NAMES[1]);
        auto* out = cl.graph->image(LIGHT_NAMES[0]);
        auto* out_guide = cl.graph->image(GUIDE_NAMES[0]);
        auto* camera = cl.graph->buffer("Camera");
        if (!depth || !normal || !motion || !prev_color || !prev_light || !prev_guide || !out || !out_guide || !camera) return;
        struct Push {
            VkDeviceAddress camera;
            uint32_t depth_index;
            uint32_t normal_index;
            uint32_t motion_index;
            uint32_t color_index;
            uint32_t sampler_index;
            uint32_t history_index;
            uint32_t prev_guide_index;
            uint32_t out_slot;
            uint32_t guide_slot;
            uint32_t frame;
            uint32_t width;
            uint32_t height;
            float color_scale;
        } pc{ camera->device_address, depth->bindless_sampled, normal->bindless_sampled, motion->bindless_sampled, history_valid ? prev_color->bindless_sampled : UINT32_MAX, cl.dd->default_sampler.bindless_sampler, history_valid ? prev_light->bindless_sampled : UINT32_MAX, prev_guide->bindless_sampled, out->bindless_storage, out_guide->bindless_storage, frame, cl.graph->width, cl.graph->height, color_scale };
        static_assert(sizeof(Push) <= drivers::DeviceDriverVulkan::BindlessHeap::PUSH_CONSTANT_SIZE);
        cl.dd->command_bind_pipeline(cl.cmd, pipe);
        cl.dd->command_bind_push_constants(cl.cmd, sizeof(pc), &pc);
        cl.dispatch("SSGI", (out->extent.width + 7) / 8, (out->extent.height + 7) / 8);
    };
    return Error::OK;
}

Error SsgiFeature::create_pipelines()
{
    pipe = _compute_pipeline(L"SHADERS_LIGHTING_SSGI_COMP", "lighting/ssgi.comp");
    return Error::OK;
}

void SsgiFeature::destroy_resources()
{
    if (pipe.pipeline) ctx->dd->pipeline_free(pipe);
    pipe = {};
    persistent.collect(ctx, 0, true);
    for (uint32_t i = 0; i < 2; i++) {
        PersistentImages::release(ctx, light[i]);
        PersistentImages::release(ctx, guide[i]);
        PersistentImages::release(ctx, color[i]);
    }
    written = history_valid = false;
}

bool SsgiFeature::_fit(RenderGraph& g)
{
    const uint32_t w = (g.width + SSGI_BLOCK - 1) / SSGI_BLOCK;
    const uint32_t h = (g.height + SSGI_BLOCK - 1) / SSGI_BLOCK;
    bool ready = true;
    for (uint32_t i = 0; i < 2; i++) {
        bool fresh = persistent.fit(ctx, g.epoch, light[i], "ssgi_light", w, h, VK_FORMAT_R16G16B16A16_SFLOAT);
        fresh |= persistent.fit(ctx, g.epoch, guide[i], "ssgi_guide", w, h, VK_FORMAT_R32_UINT);
        fresh |= persistent.fit(ctx, g.epoch, color[i], "scene_color", g.width, g.height, VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
        if (fresh) written = false;
        ready &= light[i].image && guide[i].image && color[i].image;
    }
    return ready;
}

void SsgiFeature::build(RenderGraph& g)
{
    const FrameData& f = ctx->view->frame;
    if (!f.lit || f.dev || !pipe.pipeline || g.width == 0 || g.height == 0 || !g.image_resource("G_Depth") || !g.image_resource("G_Normal") || !g.image_resource("G_Motion")) {
        written = false;
        return;
    }
    persistent.collect(ctx, g.epoch, false);
    if (!_fit(g)) {
        written = false;
        return;
    }
    history_valid = written && f.hiz_history_valid;
    written = true;
    color_scale = 1.0f / std::max(exposure, 1e-8f);
    exposure = f.camera.pre_exposure;
    parity ^= 1u;
    frame++;
    for (uint32_t i = 0; i < 2; i++) {
        const uint32_t slot = parity ^ i;
        g.import_image(LIGHT_NAMES[i], &light[slot], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, COMPUTE, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, true);
        g.import_image(GUIDE_NAMES[i], &guide[slot], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, COMPUTE, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, true);
        g.import_image(COLOR_NAMES[i], &color[slot], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, COMPUTE, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, true);
    }
    g.add(&pass);
}

}
