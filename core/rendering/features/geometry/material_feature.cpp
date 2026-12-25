#include <core/rendering/features/geometry/material_feature.h>
#include <core/rendering/features/simulation/particle_feature.h>
#include <core/rendering/frame_data.h>
#include <core/rendering/gpu/material.h>
#include <core/rendering/gpu/skin.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace hh {

static constexpr uint32_t RESOLVE_WRITE_MOTION = 1u << 0;
static constexpr uint32_t RESOLVE_PLAIN = 1u << 1;

void MaterialFeature::_create_material_resolve_pass()
{
    material_resolve_pass.name = "MaterialResolve";
    material_resolve_pass.category = PASS_CATEGORY_MATERIAL;
    material_resolve_pass.never_cull = true;
    material_resolve_pass.setup = [this](RenderGraph::Builder& b) {
        drivers::DeviceDriverVulkan::ImageCreateInfo normal_ci{};
        normal_ci.name = "G_Normal";
        normal_ci.format = VK_FORMAT_R16G16_UNORM;
        normal_ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        b.create_image("G_Normal", normal_ci);

        drivers::DeviceDriverVulkan::ImageCreateInfo albedo_ci{};
        albedo_ci.name = "G_Albedo";
        albedo_ci.format = VK_FORMAT_R8G8B8A8_UNORM;
        albedo_ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        b.create_image("G_Albedo", albedo_ci);

        drivers::DeviceDriverVulkan::ImageCreateInfo surface_ci{};
        surface_ci.name = "G_Surface";
        surface_ci.format = VK_FORMAT_R8G8B8A8_UNORM;
        surface_ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        b.create_image("G_Surface", surface_ci);

        drivers::DeviceDriverVulkan::ImageCreateInfo emissive_ci{};
        emissive_ci.name = "G_Emissive";
        emissive_ci.format = VK_FORMAT_R32_UINT;
        emissive_ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        b.create_image("G_Emissive", emissive_ci);

        drivers::DeviceDriverVulkan::ImageCreateInfo motion_ci{};
        motion_ci.name = "G_Motion";
        motion_ci.format = VK_FORMAT_R16G16_SFLOAT;
        motion_ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        b.create_image("G_Motion", motion_ci);

        drivers::DeviceDriverVulkan::ImageCreateInfo spec_ci{};
        spec_ci.name = "G_SpecMask";
        spec_ci.format = VK_FORMAT_R32_UINT;
        spec_ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        spec_ci.sizing = drivers::DeviceDriverVulkan::ImageCreateInfo::Sizing::FIXED;
        spec_ci.fixed_width = std::max((b.graph->width + 3) / 4, 1u);
        spec_ci.fixed_height = std::max((b.graph->height + 3) / 4, 1u);
        b.create_image("G_SpecMask", spec_ci);

        drivers::DeviceDriverVulkan::BufferCreateInfo tiles_ci{};
        tiles_ci.size = SHADING_TILES_HEADER_SIZE + (VkDeviceSize)SHADING_TILE_LISTS * shading_tile_count(b.graph->width, b.graph->height) * sizeof(uint32_t);
        tiles_ci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        tiles_ci.device_local = true;
        b.create_buffer("ShadingTiles", tiles_ci);

        b.read_image("G_Visibility", VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        b.read_buffer("Camera", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_UNIFORM_READ_BIT);
        b.read_buffer("Geometry", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_UNIFORM_READ_BIT);
        b.read_buffer("Instances", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
        b.read_buffer("Transforms", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
        b.read_buffer("MeshletRefs", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
        if (b.graph->buffer_resource("SkinVerts")) b.read_buffer("SkinVerts", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
        if (b.graph->buffer_resource("TerrainHeights")) {
            b.read_image("G_Depth", VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            b.read_buffer("Terrain", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_UNIFORM_READ_BIT);
            b.read_buffer("TerrainHeights", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
        }
        if (b.graph->buffer_resource(ParticleFeature::BUFFER)) b.read_buffer(ParticleFeature::BUFFER, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
        if (b.graph->buffer_resource(ParticleFeature::DRAWN)) b.read_buffer(ParticleFeature::DRAWN, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
        b.write_buffer("ShadingTiles", VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);

        b.write_image("G_Normal", VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
        b.write_image("G_Albedo", VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
        b.write_image("G_Surface", VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
        b.write_image("G_Emissive", VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
        b.write_image("G_Motion", VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
        b.write_image("G_SpecMask", VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    };
    material_resolve_pass.execute = [this](RenderGraph::CommandList& cl) {
        auto vis = cl.graph->image("G_Visibility");
        auto normal = cl.graph->image("G_Normal");
        auto albedo = cl.graph->image("G_Albedo");
        auto surface = cl.graph->image("G_Surface");
        auto emissive = cl.graph->image("G_Emissive");
        auto motion = cl.graph->image("G_Motion");
        auto spec_mask = cl.graph->image("G_SpecMask");
        auto camera = cl.graph->buffer("Camera");
        auto geometry = cl.graph->buffer("Geometry");
        auto inst = cl.graph->buffer("Instances");
        auto xf = cl.graph->buffer("Transforms");
        auto refs = cl.graph->buffer("MeshletRefs");
        auto tiles = cl.graph->buffer("ShadingTiles");
        auto terrain = cl.graph->buffer("TerrainHeights") ? cl.graph->buffer("Terrain") : nullptr;
        auto depth = cl.graph->image("G_Depth");
        auto particle_frame = cl.graph->buffer(ParticleFeature::BUFFER);
        if (!tiles) return;

        uint32_t gx = (vis->extent.width + 7) / 8;
        uint32_t gy = (vis->extent.height + 7) / 8;

        struct {
            VkDeviceAddress camera_addr;
            VkDeviceAddress geometry_addr;
            VkDeviceAddress instances_addr;
            VkDeviceAddress transforms_addr;
            VkDeviceAddress meshlet_refs_addr;
            VkDeviceAddress shading_tiles_addr;
            VkDeviceAddress terrain_addr;
            VkDeviceAddress particles_addr;
            uint32_t vis_index;
            uint32_t depth_index;
            uint32_t normal_slot;
            uint32_t motion_slot;
            uint32_t width;
            uint32_t height;
            uint32_t flags;
            uint32_t albedo_slot;
            uint32_t sampler_index;
            uint32_t surface_slot;
            uint32_t emissive_slot;
            float mip_scale;
            uint32_t spec_mask_slot;
        } pc;
        pc.camera_addr = camera->device_address;
        pc.geometry_addr = geometry->device_address;
        pc.instances_addr = inst->device_address;
        pc.transforms_addr = xf->device_address;
        pc.meshlet_refs_addr = refs->device_address;
        pc.shading_tiles_addr = tiles->device_address;
        pc.terrain_addr = terrain ? terrain->device_address : 0;
        pc.particles_addr = particle_frame ? particle_frame->device_address : 0;
        pc.mip_scale = ctx->frame ? std::exp2(ctx->frame->mip_bias) : 1.0f;
        pc.vis_index = vis->bindless_sampled;
        pc.depth_index = depth ? depth->bindless_sampled : 0u;
        pc.normal_slot = normal->bindless_storage;
        pc.motion_slot = motion->bindless_storage;
        pc.spec_mask_slot = spec_mask->bindless_storage;
        pc.albedo_slot = albedo->bindless_storage;
        pc.surface_slot = surface->bindless_storage;
        pc.emissive_slot = emissive->bindless_storage;
        pc.width = vis->extent.width;
        pc.height = vis->extent.height;
        const RenderGraph::ImageResource* motion_res = cl.graph->image_resource("G_Motion");
        pc.flags = motion_res && motion_res->read ? RESOLVE_WRITE_MOTION : 0u;
        if (ctx->frame && ctx->frame->plain_materials) pc.flags |= RESOLVE_PLAIN;
        pc.sampler_index = material_sampler.bindless_sampler;

        cl.dd->command_render_set_viewport(cl.cmd, {{ {0,0}, vis->extent }});
        cl.dd->command_render_set_scissor(cl.cmd, {{ {0,0}, vis->extent }});
        cl.fill_buffer("Shading tiles clear", *tiles, 0u, 0, SHADING_TILES_HEADER_SIZE);
        VkMemoryBarrier2 mb{ VK_STRUCTURE_TYPE_MEMORY_BARRIER_2 };
        mb.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        mb.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
        mb.dstAccessMask = VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
        VkDependencyInfo dep{ VK_STRUCTURE_TYPE_DEPENDENCY_INFO };
        dep.memoryBarrierCount = 1;
        dep.pMemoryBarriers = &mb;
        vkCmdPipelineBarrier2(cl.cmd, &dep);

        const std::vector<SkinInstance>& skins = ctx->frame->skins_scratch;
        const bool uncached = ctx->frame->culling_frozen || std::any_of(skins.begin(), skins.end(), [](const SkinInstance& p_skin) { return p_skin.slot == SKIN_SLOT_NONE; });
        cl.dd->command_bind_pipeline(cl.cmd, uncached ? material_resolve_skin_pipe : material_resolve_pipe);
        cl.dd->command_bind_push_constants(cl.cmd, sizeof(pc), &pc);
        const uint32_t groups = gx * gy;
        cl.dispatch("Material resolve", std::min(groups, 65535u), (groups + 65534u) / 65535u);
    };
}

Error MaterialFeature::create_resources()
{
    _create_material_resolve_pass();
    drivers::DeviceDriverVulkan::SamplerCreateInfo material_sampler_ci{};
    material_sampler_ci.filter = VK_FILTER_LINEAR;
    material_sampler_ci.mipmap_mode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    material_sampler_ci.address_mode = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    material_sampler_ci.anisotropy = 8.0f;
    material_sampler_ci.name = "material";
    material_sampler = ctx->dd->sampler_create(material_sampler_ci);
    ERR_FAIL_COND_V_MSG(!material_sampler.sampler, Error::FAILED, "MaterialFeature: material sampler creation failed.");
    return Error::OK;
}

Error MaterialFeature::create_pipelines()
{
    const VkSpecializationMapEntry resolve_entry{ 0, 0, sizeof(VkBool32) };
    const VkBool32 skin_fallback[2] = { VK_FALSE, VK_TRUE };
    const VkSpecializationInfo resolve_spec[2] = { { 1, &resolve_entry, sizeof(VkBool32), &skin_fallback[0] }, { 1, &resolve_entry, sizeof(VkBool32), &skin_fallback[1] } };
    material_resolve_pipe = _compute_pipeline(L"SHADERS_MATERIAL_MATERIAL_RESOLVE_COMP", "material/material_resolve.comp", &resolve_spec[0]);
    material_resolve_skin_pipe = _compute_pipeline(L"SHADERS_MATERIAL_MATERIAL_RESOLVE_COMP", "material/material_resolve.comp (uncached skin)", &resolve_spec[1]);
    return Error::OK;
}

void MaterialFeature::destroy_resources()
{
    ctx->dd->pipeline_free(material_resolve_pipe);
    ctx->dd->pipeline_free(material_resolve_skin_pipe);
    ctx->dd->sampler_free(material_sampler);
}

void MaterialFeature::build(RenderGraph& g)
{
    if (!enabled || ctx->frame->dev || !g.image_resource("G_Visibility")) return;
    g.add(&material_resolve_pass);
}

}
