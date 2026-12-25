#include <core/rendering/features/lighting/subsurface_feature.h>
#include <core/rendering/render_view.h>
#include <core/rendering/features/lighting/lighting_feature.h>
#include <core/rendering/gpu/material.h>

namespace hh {

static void _create_image(RenderGraph::Builder& b, const char* p_name)
{
    drivers::DeviceDriverVulkan::ImageCreateInfo ci{};
    ci.name = p_name;
    ci.format = VK_FORMAT_R16G16B16A16_SFLOAT;
    ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    b.create_image(p_name, ci);
}

void SubsurfaceFeature::create_light(RenderGraph::Builder& b)
{
    _create_image(b, LIGHT_NAME);
    b.write_image(LIGHT_NAME, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
}

void SubsurfaceFeature::_create_pass(RenderGraph::Pass& r_pass, bool p_composite)
{
    r_pass.name = p_composite ? "SubsurfaceComposite" : "SubsurfaceBlur";
    r_pass.category = PASS_CATEGORY_LIGHTING;
    r_pass.setup = [this, p_composite](RenderGraph::Builder& b) {
        for (const char* name : { p_composite ? BLUR_NAME : LIGHT_NAME, "G_Surface", "G_Emissive", "G_Albedo", "G_Depth" }) {
            b.read_image(name, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        }
        b.read_buffer("ShadingTiles", VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
        b.read_buffer("Camera", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_UNIFORM_READ_BIT);
        if (p_composite) {
            b.write_image("SceneColor", VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
            if (ctx->view->frame.irradiance) b.write_image(LightingFeature::IRRADIANCE_NAME, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
        } else {
            _create_image(b, BLUR_NAME);
            b.write_image(BLUR_NAME, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
        }
    };
    r_pass.execute = [this, p_composite](RenderGraph::CommandList& cl) {
        auto* light = cl.graph->image(p_composite ? BLUR_NAME : LIGHT_NAME);
        auto* surface = cl.graph->image("G_Surface");
        auto* custom = cl.graph->image("G_Emissive");
        auto* albedo = cl.graph->image("G_Albedo");
        auto* depth = cl.graph->image("G_Depth");
        auto* out = cl.graph->image(p_composite ? "SceneColor" : BLUR_NAME);
        auto* camera = cl.graph->buffer("Camera");
        auto* tiles = cl.graph->buffer("ShadingTiles");
        if (!light || !surface || !custom || !albedo || !depth || !out || !camera || !tiles) return;
        auto* irradiance = p_composite && ctx->view->frame.irradiance ? cl.graph->image(LightingFeature::IRRADIANCE_NAME) : nullptr;
        struct Push {
            VkDeviceAddress camera_addr;
            VkDeviceAddress tiles_addr;
            uint32_t light_index;
            uint32_t surface_index;
            uint32_t custom_index;
            uint32_t albedo_index;
            uint32_t depth_index;
            uint32_t out_slot;
            uint32_t width;
            uint32_t height;
            uint32_t frame;
            uint32_t irradiance_slot;
        } pc{ camera->device_address, tiles->device_address, light->bindless_sampled, surface->bindless_sampled, custom->bindless_sampled, albedo->bindless_sampled, depth->bindless_sampled, out->bindless_storage, out->extent.width, out->extent.height, frame, irradiance ? irradiance->bindless_storage : UINT32_MAX };
        static_assert(sizeof(Push) <= drivers::DeviceDriverVulkan::BindlessHeap::PUSH_CONSTANT_SIZE);
        cl.dd->command_bind_pipeline(cl.cmd, p_composite ? composite_pipe : blur_pipe);
        cl.dd->command_bind_push_constants(cl.cmd, sizeof(pc), &pc);
        cl.dispatch_indirect(p_composite ? "Subsurface composite" : "Subsurface blur", *tiles, SHADING_TILE_SUBSURFACE * SHADING_TILES_ARGS_STRIDE);
    };
}

Error SubsurfaceFeature::create_resources()
{
    _create_pass(blur_pass, false);
    _create_pass(composite_pass, true);
    return Error::OK;
}

Error SubsurfaceFeature::create_pipelines()
{
    const VkSpecializationMapEntry entry{ 0, 0, sizeof(VkBool32) };
    const VkBool32 values[2] = { VK_FALSE, VK_TRUE };
    const VkSpecializationInfo blur{ 1, &entry, sizeof(VkBool32), &values[0] };
    const VkSpecializationInfo composite{ 1, &entry, sizeof(VkBool32), &values[1] };
    blur_pipe = _compute_pipeline(L"SHADERS_LIGHTING_SUBSURFACE_COMP", "lighting/subsurface (blur)", &blur);
    composite_pipe = _compute_pipeline(L"SHADERS_LIGHTING_SUBSURFACE_COMP", "lighting/subsurface (composite)", &composite);
    return Error::OK;
}

void SubsurfaceFeature::destroy_resources()
{
    for (drivers::DeviceDriverVulkan::Pipeline* p : { &blur_pipe, &composite_pipe }) {
        if (p->pipeline) ctx->dd->pipeline_free(*p);
        *p = {};
    }
}

void SubsurfaceFeature::build(RenderGraph& g)
{
    if (!ctx->view->frame.lit || ctx->view->frame.dev) return;
    if (!g.image_resource(LIGHT_NAME) || !g.image_resource("SceneColor") || !g.image_resource("G_Surface") || !g.image_resource("G_Emissive") || !g.image_resource("G_Depth")) return;
    frame++;
    g.add(&blur_pass);
    g.add(&composite_pass);
}

}
