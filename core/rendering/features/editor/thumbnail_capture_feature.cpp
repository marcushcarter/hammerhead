#include <core/rendering/features/editor/thumbnail_capture_feature.h>
#include <core/rendering/view/render_view.h>
#include <core/rendering/features/post/post_process_feature.h>
#include <core/io/embedded_resource.h>
#include <algorithm>
#include <cstring>

namespace hh {

bool ThumbnailCaptureFeature::collect(uint32_t p_slot, uint64_t& r_ticket, std::vector<uint8_t>& r_pixels)
{
    if (p_slot >= tickets.size() || tickets[p_slot] == 0) return false;
    drivers::DeviceDriverVulkan::Buffer& rb = readback[p_slot];
    const size_t bytes = (size_t)OUTPUT_SIZE * OUTPUT_SIZE * 4;
    ctx->dd->buffer_invalidate(rb, 0, bytes);
    r_pixels.resize(bytes);
    std::memcpy(r_pixels.data(), rb.mapped, bytes);
    r_ticket = tickets[p_slot];
    tickets[p_slot] = 0;
    return true;
}

Error ThumbnailCaptureFeature::create_resources()
{
    using enum Error;
    const uint32_t slots = ctx->view->graph.frame_count;
    readback.resize(slots);
    tickets.assign(slots, 0);
    for (uint32_t i = 0; i < slots; ++i) {
        drivers::DeviceDriverVulkan::BufferCreateInfo ci{};
        ci.name = "Thumbnail_Readback";
        ci.size = (VkDeviceSize)OUTPUT_SIZE * OUTPUT_SIZE * 4;
        ci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        ci.device_local = false;
        ci.host_visible = true;
        ci.cpu_read = true;
        readback[i] = ctx->dd->buffer_create(ci);
        if (!readback[i].buffer || !readback[i].mapped) return FAILED;
    }

    drivers::DeviceDriverVulkan::BufferCreateInfo coverage_ci{};
    coverage_ci.name = "Thumbnail_Coverage";
    coverage_ci.size = (VkDeviceSize)SOURCE_SIZE * SOURCE_SIZE * sizeof(uint32_t);
    coverage_ci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    coverage = ctx->dd->buffer_create(coverage_ci);
    if (!coverage.buffer) return FAILED;

    coverage_pass.name = "ThumbnailCoverage";
    coverage_pass.category = PASS_CATEGORY_EDITOR;
    coverage_pass.never_cull = true;
    coverage_pass.setup = [this](RenderGraph::Builder& b) {
        if (iris_only) for (const char* name : { "G_Surface", "G_Emissive" }) b.read_image(name, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        b.read_image("G_Depth", VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        if (b.graph->image_resource("TranslucencyDepth")) b.read_image("TranslucencyDepth", VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        b.write_buffer("ThumbnailCoverage", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    };
    coverage_pass.execute = [this](RenderGraph::CommandList& cl) {
        auto* depth = cl.graph->image("G_Depth");
        auto* translucent = cl.graph->image("TranslucencyDepth");
        auto* dst = cl.graph->buffer("ThumbnailCoverage");
        if (!depth || !dst) return;

        struct Push {
            uint64_t coverage;
            uint32_t depth_index;
            uint32_t translucent_index;
            uint32_t width;
            uint32_t height;
            uint32_t stride;
            uint32_t restart;
            uint32_t surface_index;
            uint32_t custom_index;
        } pc{};
        pc.coverage = dst->device_address;
        pc.depth_index = depth->bindless_sampled;
        pc.translucent_index = translucent ? translucent->bindless_sampled : UINT32_MAX;
        pc.width = std::min(depth->extent.width, SOURCE_SIZE);
        pc.height = std::min(depth->extent.height, SOURCE_SIZE);
        pc.stride = SOURCE_SIZE;
        pc.restart = frames <= 1 ? 1u : 0u;
        auto* surface = iris_only ? cl.graph->image("G_Surface") : nullptr;
        auto* custom = iris_only ? cl.graph->image("G_Emissive") : nullptr;
        pc.surface_index = surface && custom ? surface->bindless_sampled : UINT32_MAX;
        pc.custom_index = surface && custom ? custom->bindless_sampled : UINT32_MAX;

        cl.dd->command_bind_pipeline(cl.cmd, coverage_pipe);
        cl.dd->command_bind_push_constants(cl.cmd, sizeof(pc), &pc);
        cl.dispatch("ThumbnailCoverage", (pc.width + 7) / 8, (pc.height + 7) / 8);
    };

    capture_pass.name = "ThumbnailCapture";
    capture_pass.category = PASS_CATEGORY_EDITOR;
    capture_pass.never_cull = true;
    capture_pass.setup = [](RenderGraph::Builder& b) {
        b.read_image("DisplayColor", VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        b.read_buffer("ThumbnailCoverage", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
        b.write_buffer("ThumbnailReadback", VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    };
    capture_pass.execute = [this](RenderGraph::CommandList& cl) {
        auto* src = cl.graph->image("DisplayColor");
        auto* dst = cl.graph->buffer("ThumbnailReadback");
        auto* cover = cl.graph->buffer("ThumbnailCoverage");
        auto* depth = cl.graph->image("G_Depth");
        if (!src || !dst || !cover || !depth) return;

        struct Push {
            uint64_t out_addr;
            uint64_t coverage;
            uint32_t src_index;
            uint32_t src_width;
            uint32_t src_height;
            uint32_t out_size;
            uint32_t coverage_width;
            uint32_t coverage_height;
            uint32_t coverage_stride;
            uint32_t frames;
            uint32_t sky_hidden;
            uint32_t iris_only;
        } pc{};
        pc.coverage = cover->device_address;
        pc.coverage_width = std::min(depth->extent.width, SOURCE_SIZE);
        pc.coverage_height = std::min(depth->extent.height, SOURCE_SIZE);
        pc.coverage_stride = SOURCE_SIZE;
        pc.frames = frames;
        pc.sky_hidden = ctx->view->frame.direct_light.sky_hidden != 0.0f ? 1u : 0u;
        pc.iris_only = iris_only ? 1u : 0u;
        pc.out_addr = dst->device_address;
        pc.src_index = src->bindless_sampled;
        pc.src_width = src->extent.width;
        pc.src_height = src->extent.height;
        pc.out_size = OUTPUT_SIZE;

        cl.dd->command_bind_pipeline(cl.cmd, capture_pipe);
        cl.dd->command_bind_push_constants(cl.cmd, sizeof(pc), &pc);
        cl.dispatch("ThumbnailCapture", (OUTPUT_SIZE + 7) / 8, (OUTPUT_SIZE + 7) / 8);
    };
    return OK;
}

Error ThumbnailCaptureFeature::create_pipelines()
{
    capture_pipe = _compute_pipeline(L"SHADERS_EDITOR_THUMBNAIL_CAPTURE_COMP", "editor/thumbnail_capture.comp");
    coverage_pipe = _compute_pipeline(L"SHADERS_EDITOR_THUMBNAIL_COVERAGE_COMP", "editor/thumbnail_coverage.comp");
    return Error::OK;
}

void ThumbnailCaptureFeature::destroy_resources()
{
    ctx->dd->pipeline_free(capture_pipe);
    ctx->dd->pipeline_free(coverage_pipe);
    if (coverage.buffer) ctx->dd->buffer_free(coverage);
    coverage = {};
    for (drivers::DeviceDriverVulkan::Buffer& b : readback) {
        if (b.buffer) ctx->dd->buffer_free(b);
    }
    readback.clear();
    tickets.clear();
}

void ThumbnailCaptureFeature::build(RenderGraph& g)
{
    const uint32_t slot = g.current_frame;
    if (!g.image_resource("G_Depth") || !coverage.buffer) return;
    frames = restart ? 1 : frames + 1;
    restart = false;
    g.import_buffer("ThumbnailCoverage", &coverage, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, true);
    g.add(&coverage_pass);
    if (request == 0 || slot >= readback.size() || !g.image_resource("DisplayColor")) return;
    g.import_buffer("ThumbnailReadback", &readback[slot], VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT, true);
    g.add(&capture_pass);
    tickets[slot] = request;
    request = 0;
}

}
