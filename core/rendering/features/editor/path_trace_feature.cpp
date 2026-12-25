#include <core/rendering/features/editor/path_trace_feature.h>
#include <core/rendering/render_view.h>

namespace hh {

Error PathTraceFeature::create_resources()
{
    drivers::DeviceDriverVulkan::SamplerCreateInfo ci{};
    ci.filter = VK_FILTER_LINEAR;
    ci.mipmap_mode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    ci.address_mode = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    ci.name = "path_trace";
    sampler = ctx->dd->sampler_create(ci);
    ERR_FAIL_COND_V(!sampler.sampler, Error::FAILED);

    pass.name = "PathTrace";
    pass.category = PASS_CATEGORY_EDITOR;
    pass.never_cull = true;
    pass.setup = [](RenderGraph::Builder& b) {
        b.write_image(OUTPUT_NAME, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    };
    pass.execute = [this](RenderGraph::CommandList& cl) { _execute(cl); };
    return Error::OK;
}

Error PathTraceFeature::create_pipelines()
{
    pipe = _compute_pipeline(L"SHADERS_EDITOR_PATH_TRACE_COMP", "editor/path_trace.comp");
    return Error::OK;
}

void PathTraceFeature::destroy_resources()
{
    ctx->dd->pipeline_free(pipe);
    ctx->dd->sampler_free(sampler);
}

void PathTraceFeature::build(RenderGraph& g)
{
    if (!output || !output->image || !geometry.nodes) return;
    g.import_image(OUTPUT_NAME, output, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, true, true);
    g.add(&pass);
}

void PathTraceFeature::_execute(RenderGraph::CommandList& cl)
{
    struct Push {
        PathTraceFeature::Geometry geometry;
        GPUMaterial material;
        uint32_t sampler_index;
        uint32_t out_slot;
        uint32_t width;
        uint32_t height;
        uint32_t sample_count;
        float hdr_peak;
    } pc{};
    static_assert(sizeof(pc) <= 128, "must fit the guaranteed push constant size");
    pc.geometry = geometry;
    pc.material = material;
    pc.sampler_index = sampler.bindless_sampler;
    pc.out_slot = output->bindless_storage;
    pc.width = output->extent.width;
    pc.height = output->extent.height;
    pc.sample_count = sample_count;
    pc.hdr_peak = ctx->view->frame.hdr_peak;
    cl.dd->command_bind_pipeline(cl.cmd, pipe);
    cl.dd->command_bind_push_constants(cl.cmd, sizeof(pc), &pc);
    cl.dispatch("PathTrace", (pc.width + 7) / 8, (pc.height + 7) / 8);
}

}
