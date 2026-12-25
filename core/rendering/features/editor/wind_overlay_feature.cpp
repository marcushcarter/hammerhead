#include <core/rendering/features/editor/wind_overlay_feature.h>
#include <core/rendering/features/editor/editor_overlay.h>
#include <core/rendering/resources/terrain_cache.h>
#include <core/io/embedded_resource.h>

namespace hh {

static constexpr const char* FALLBACK_TARGET = "Viewport";

static bool _has_terrain(const RenderContext& p_ctx)
{
    return p_ctx.terrain && p_ctx.terrain->owner == p_ctx.frame && p_ctx.terrain->frame_active;
}

void WindOverlayFeature::_execute(RenderGraph::CommandList& cl)
{
    const char* target = editor_overlay_target(*cl.graph);
    auto* out = target ? cl.graph->image(target) : nullptr;
    auto* depth = cl.graph->image("G_Depth");
    auto* camera = cl.graph->buffer("Camera");
    auto* wind = cl.graph->buffer("Wind");
    auto* terrain = _has_terrain(*ctx) ? cl.graph->buffer("Terrain") : nullptr;
    if (!out || !depth || !camera || !wind) return;

    struct Push {
        VkDeviceAddress camera_addr;
        VkDeviceAddress wind_addr;
        VkDeviceAddress terrain_addr;
        uint32_t out_width;
        uint32_t out_height;
        uint32_t depth_width;
        uint32_t depth_height;
        uint32_t depth_index;
        uint32_t grid;
        uint32_t has_terrain;
    } pc{};
    pc.camera_addr = camera->device_address;
    pc.wind_addr = wind->device_address;
    pc.terrain_addr = terrain ? terrain->device_address : 0;
    pc.out_width = out->extent.width;
    pc.out_height = out->extent.height;
    pc.depth_width = depth->extent.width;
    pc.depth_height = depth->extent.height;
    pc.depth_index = depth->bindless_sampled;
    pc.grid = GRID;
    pc.has_terrain = terrain ? 1u : 0u;

    cl.dd->command_render_set_viewport(cl.cmd, {{ {0, 0}, out->extent }});
    cl.dd->command_render_set_scissor(cl.cmd, {{ {0, 0}, out->extent }});
    cl.dd->command_bind_pipeline(cl.cmd, pipe);
    cl.dd->command_bind_push_constants(cl.cmd, sizeof(pc), &pc);
    cl.draw("Wind arrows", ARROW_VERTICES, GRID * GRID);
}

Error WindOverlayFeature::create_resources()
{
    pass.name = "WindOverlay";
    pass.category = PASS_CATEGORY_EDITOR;
    pass.setup = [this](RenderGraph::Builder& b) {
        const char* target = editor_overlay_target(*b.graph);
        b.read_image("G_Depth", VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        b.read_buffer("Camera", VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT, VK_ACCESS_2_UNIFORM_READ_BIT);
        b.read_buffer("Wind", VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT, VK_ACCESS_2_UNIFORM_READ_BIT);
        if (_has_terrain(*ctx) && b.graph->buffer_resource("TerrainHeights")) {
            b.read_buffer("Terrain", VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT, VK_ACCESS_2_UNIFORM_READ_BIT);
            b.read_buffer("TerrainHeights", VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
        }
        b.color_attachment(target ? target : FALLBACK_TARGET, VK_ATTACHMENT_LOAD_OP_LOAD);
    };
    pass.execute = [this](RenderGraph::CommandList& cl) { _execute(cl); };
    return Error::OK;
}

Error WindOverlayFeature::create_pipelines()
{
    ctx->graph->declare_image_format(FALLBACK_TARGET, VK_FORMAT_R16G16B16A16_SFLOAT);
    VkRenderPass rp = ctx->graph->acquire_render_pass(pass);

    EmbeddedResource::Blob vs_blob = EmbeddedResource::load(L"SHADERS_EDITOR_WIND_OVERLAY_VERT");
    EmbeddedResource::Blob fs_blob = EmbeddedResource::load(L"SHADERS_EDITOR_WIND_OVERLAY_FRAG");
    VkShaderModule vs = ctx->dd->shader_create({ .stage = drivers::DeviceDriverVulkan::ShaderStage::VERTEX, .glsl = (const char*)vs_blob.data, .glsl_size = vs_blob.size, .name = "editor/wind_overlay.vert" });
    VkShaderModule fs = ctx->dd->shader_create({ .stage = drivers::DeviceDriverVulkan::ShaderStage::FRAGMENT, .glsl = (const char*)fs_blob.data, .glsl_size = fs_blob.size, .name = "editor/wind_overlay.frag" });

    drivers::DeviceDriverVulkan::GraphicsPipelineCreateInfo ci{};
    ci.vertex_shader = vs;
    ci.fragment_shader = fs;
    ci.render_pass = rp;
    ci.cull_mode = VK_CULL_MODE_NONE;
    ci.blend_modes = { drivers::DeviceDriverVulkan::BlendMode::ALPHA };
    ci.name = "editor/wind_overlay";
    pipe = ctx->dd->graphics_pipeline_create(ci);

    ctx->dd->shader_free(vs);
    ctx->dd->shader_free(fs);
    return Error::OK;
}

void WindOverlayFeature::destroy_resources()
{
    ctx->dd->pipeline_free(pipe);
}

void WindOverlayFeature::build(RenderGraph& g)
{
    if (!show || !editor_overlay_target(g) || !g.image_resource("G_Depth")) return;
    g.add(&pass);
}

}
