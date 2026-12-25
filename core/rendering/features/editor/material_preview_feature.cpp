#include <core/rendering/features/editor/material_preview_feature.h>
#include <core/rendering/view/render_view.h>
#include <core/rendering/resources/render_resources.h>

namespace hh {

Error MaterialPreviewFeature::create_resources()
{
    pass.name = "MaterialPreview";
    pass.category = PASS_CATEGORY_EDITOR;
    pass.never_cull = true;
    pass.setup = [](RenderGraph::Builder& b) {
        b.write_image("MaterialPreviewOutput", VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    };
    pass.execute = [this](RenderGraph::CommandList& cl) { _execute(cl); };
    return Error::OK;
}

Error MaterialPreviewFeature::create_pipelines()
{
    pipe = _compute_pipeline(L"SHADERS_EDITOR_MATERIAL_PREVIEW_COMP", "editor/material_preview.comp");
    return Error::OK;
}

void MaterialPreviewFeature::destroy_resources()
{
    ctx->dd->pipeline_free(pipe);
}

void MaterialPreviewFeature::build(RenderGraph& g)
{
    if (!output || !output->image || !mesh.nodes) return;
    g.import_image("MaterialPreviewOutput", output, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, true, true);
    g.add(&pass);
}

void MaterialPreviewFeature::_execute(RenderGraph::CommandList& cl)
{
    struct Push {
        MaterialPreviewFeature::MeshAddresses mesh;
        GPUMaterial material;
        uint32_t sampler_index;
        uint32_t out_slot;
        uint32_t width;
        uint32_t height;
        uint32_t sample_count;
        float hdr_peak;
    } pc{};
    static_assert(sizeof(pc) <= 128, "must fit the guaranteed push constant size");
    pc.mesh = mesh;
    pc.material = material;
    pc.sampler_index = ctx->resources->linear_sampler.bindless_sampler;
    pc.out_slot = output->bindless_storage;
    pc.width = output->extent.width;
    pc.height = output->extent.height;
    pc.sample_count = sample_count;
    pc.hdr_peak = ctx->view->frame.hdr_peak;
    cl.dd->command_bind_pipeline(cl.cmd, pipe);
    cl.dd->command_bind_push_constants(cl.cmd, sizeof(pc), &pc);
    cl.dispatch("MaterialPreview", (pc.width + 7) / 8, (pc.height + 7) / 8);
}

}
