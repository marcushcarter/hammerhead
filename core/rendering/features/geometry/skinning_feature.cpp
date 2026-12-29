#include <cfloat>
#include <core/rendering/features/geometry/skinning_feature.h>
#include <core/rendering/view/render_view.h>
#include <core/rendering/gpu/skin.h>
#include <algorithm>

namespace hh {

void SkinningFeature::_create_skin_select_pass()
{
    skin_select_pass.name = "SkinSelect";
    skin_select_pass.category = PASS_CATEGORY_RASTER;
    skin_select_pass.setup = [this](RenderGraph::Builder& b) {
        drivers::DeviceDriverVulkan::BufferCreateInfo work_ci{};
        work_ci.size = SKIN_WORK_HEADER_BYTES + (VkDeviceSize)std::max(1u, ctx->view->frame.skin_work_capacity) * 2 * sizeof(uint32_t);
        work_ci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        work_ci.device_local = true;
        b.create_buffer("SkinWork", work_ci);
        b.read_buffer("Camera", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_UNIFORM_READ_BIT);
        b.read_buffer("Geometry", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_UNIFORM_READ_BIT);
        b.read_buffer("Instances", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
        b.read_buffer("Transforms", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
        b.write_buffer("SkinWork", VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
        b.write_buffer("SkinVerts", VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    };
    skin_select_pass.execute = [this](RenderGraph::CommandList& cl) {
        FrameData& frame = ctx->view->frame;
        auto* work = cl.graph->buffer("SkinWork");
        auto* verts = cl.graph->buffer("SkinVerts");
        if (!work || !verts) return;
        if (ctx->view->skins.states_clear) {
            cl.fill_buffer("Clear skin states", *verts, 0, SKIN_POSITIONS_BYTES + SKIN_NORMALS_BYTES, SKIN_STATES_BYTES);
            ctx->view->skins.states_clear = false;
        }
        cl.fill_buffer("Clear skin work", *work, 0, 0, 2 * sizeof(uint32_t));
        cl.fill_buffer("Clear skin work", *work, 1, 2 * sizeof(uint32_t), 2 * sizeof(uint32_t));

        struct Push {
            VkDeviceAddress camera_addr;
            VkDeviceAddress geometry_addr;
            VkDeviceAddress instances_addr;
            VkDeviceAddress transforms_addr;
            VkDeviceAddress states_addr;
            VkDeviceAddress work_addr;
            uint32_t skin_count;
            uint32_t work_capacity;
            float px_per_unit;
            float player_lod_density;
            float shadow_range;
        } pc{};
        static_assert(sizeof(Push) <= drivers::DeviceDriverVulkan::BindlessHeap::PUSH_CONSTANT_SIZE);
        pc.camera_addr = cl.graph->buffer("Camera")->device_address;
        pc.geometry_addr = cl.graph->buffer("Geometry")->device_address;
        pc.instances_addr = cl.graph->buffer("Instances")->device_address;
        pc.transforms_addr = cl.graph->buffer("Transforms")->device_address;
        pc.states_addr = verts->device_address + SKIN_POSITIONS_BYTES + SKIN_NORMALS_BYTES;
        pc.work_addr = work->device_address;
        pc.skin_count = (uint32_t)frame.skins_scratch.size();
        pc.work_capacity = std::max(1u, ctx->view->frame.skin_work_capacity);
        pc.px_per_unit = frame.px_per_unit;
        pc.player_lod_density = frame.player_lod_density;
        for (uint32_t c = SUN_NEAR_FIELD; c <= SUN_DYNAMIC1 && frame.lit; c++) {
            const vec4& sphere = frame.sun_cascade_sphere[c];
            if (frame.sun_cascade_render[c]) pc.shadow_range = std::max(pc.shadow_range, length(vec3(sphere) - vec3(frame.camera.position)) + sphere.w);
        }
        if (frame.studio) pc.shadow_range = -FLT_MAX;

        cl.dd->command_bind_pipeline(cl.cmd, skin_select_pipe);
        cl.dd->command_bind_push_constants(cl.cmd, sizeof(pc), &pc);
        cl.dispatch("Skin select", pc.skin_count);
    };
}

void SkinningFeature::_create_skin_vertices_pass()
{
    skin_vertices_pass.name = "SkinVertices";
    skin_vertices_pass.category = PASS_CATEGORY_RASTER;
    skin_vertices_pass.setup = [](RenderGraph::Builder& b) {
        b.read_buffer("Camera", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_UNIFORM_READ_BIT);
        b.read_buffer("Geometry", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_UNIFORM_READ_BIT);
        b.read_buffer("Instances", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
        b.read_buffer("SkinWork", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
        b.write_buffer("SkinVerts", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    };
    skin_vertices_pass.execute = [this](RenderGraph::CommandList& cl) {
        auto* work = cl.graph->buffer("SkinWork");
        auto* verts = cl.graph->buffer("SkinVerts");
        if (!work || !verts) return;
        struct Push {
            VkDeviceAddress camera_addr;
            VkDeviceAddress geometry_addr;
            VkDeviceAddress instances_addr;
            VkDeviceAddress work_addr;
            VkDeviceAddress positions_addr;
            VkDeviceAddress normals_addr;
            uint32_t work_capacity;
        } pc{};
        static_assert(sizeof(Push) <= drivers::DeviceDriverVulkan::BindlessHeap::PUSH_CONSTANT_SIZE);
        pc.camera_addr = cl.graph->buffer("Camera")->device_address;
        pc.geometry_addr = cl.graph->buffer("Geometry")->device_address;
        pc.instances_addr = cl.graph->buffer("Instances")->device_address;
        pc.work_addr = work->device_address;
        pc.positions_addr = verts->device_address;
        pc.normals_addr = verts->device_address + SKIN_POSITIONS_BYTES;
        pc.work_capacity = std::max(1u, ctx->view->frame.skin_work_capacity);

        cl.dd->command_bind_pipeline(cl.cmd, skin_vertices_pipe);
        cl.dd->command_bind_push_constants(cl.cmd, sizeof(pc), &pc);
        cl.dispatch_indirect("Skin vertices", *work, sizeof(uint32_t));
    };
}

Error SkinningFeature::create_resources()
{
    _create_skin_select_pass();
    _create_skin_vertices_pass();
    return Error::OK;
}

Error SkinningFeature::create_pipelines()
{
    skin_select_pipe = _compute_pipeline(L"SHADERS_SKINNING_SKIN_SELECT_COMP", "skinning/skin_select.comp");
    skin_vertices_pipe = _compute_pipeline(L"SHADERS_SKINNING_SKIN_VERTICES_COMP", "skinning/skin_vertices.comp");
    return Error::OK;
}

void SkinningFeature::destroy_resources()
{
    ctx->dd->pipeline_free(skin_select_pipe);
    ctx->dd->pipeline_free(skin_vertices_pipe);
}

void SkinningFeature::build(RenderGraph& g)
{
    FrameData& frame = ctx->view->frame;
    if (!enabled || frame.skins_scratch.empty() || !frame.skin_verts || !frame.skin_verts->buffer) return;
    g.import_buffer("SkinVerts", frame.skin_verts, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT, true);
    g.add(&skin_select_pass);
    g.add(&skin_vertices_pass);
}

}
