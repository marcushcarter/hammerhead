#include <core/rendering/features/lighting/translucency_feature.h>
#include <core/rendering/view/render_view.h>
#include <core/rendering/resources/render_resources.h>
#include <core/rendering/features/lighting/sun_shadow_feature.h>
#include <core/rendering/resources/geometry_pool.h>
#include <core/rendering/resources/mesh_slot_cache.h>
#include <core/io/embedded_resource.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace hh {

static constexpr VkPipelineStageFlags2 COMPUTE = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
static constexpr VkPipelineStageFlags2 VERTEX = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
static constexpr VkPipelineStageFlags2 FRAGMENT = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;

bool TranslucencyFeature::_screen_rect(const Mesh& p_mesh, const glm::mat4& p_model, VkRect2D& r_rect) const
{
    const glm::mat4 mvp = ctx->view->frame.camera.curr_view_proj * p_model;
    glm::vec2 lo(1.0f);
    glm::vec2 hi(-1.0f);
    bool clipped = false;
    uint32_t outside[4] = {};
    for (uint32_t i = 0; i < 8; i++) {
        const glm::vec3 corner = p_mesh.pos_min + p_mesh.pos_extent * glm::vec3((float)(i & 1), (float)((i >> 1) & 1), (float)(i >> 2));
        const glm::vec4 c = mvp * glm::vec4(corner, 1.0f);
        outside[0] += c.x < -c.w;
        outside[1] += c.x > c.w;
        outside[2] += c.y < -c.w;
        outside[3] += c.y > c.w;
        if (c.w <= ctx->view->frame.camera.near_z) {
            clipped = true;
            continue;
        }
        const glm::vec2 ndc = glm::vec2(c) / c.w;
        lo = glm::min(lo, ndc);
        hi = glm::max(hi, ndc);
    }
    for (uint32_t o : outside) if (o == 8) return false;
    if (clipped) return true;
    const glm::vec2 size((float)r_rect.extent.width, (float)r_rect.extent.height);
    const glm::vec2 a = glm::clamp(glm::floor((lo * 0.5f + 0.5f) * size) - 1.0f, glm::vec2(0.0f), size);
    const glm::vec2 b = glm::clamp(glm::ceil((hi * 0.5f + 0.5f) * size) + 1.0f, glm::vec2(0.0f), size);
    if (!(b.x > a.x && b.y > a.y)) return false;
    r_rect.offset = { (int32_t)a.x, (int32_t)a.y };
    r_rect.extent = { (uint32_t)(b.x - a.x), (uint32_t)(b.y - a.y) };
    return true;
}

void TranslucencyFeature::_add(const Mesh& p_mesh, const TranslucentInstance& p_item, uint32_t p_bins, bool p_cull)
{
    const FrameData& f = ctx->view->frame;
    const glm::mat4& model = p_item.model;
    Entry e{};
    e.rect = { { 0, 0 }, { ctx->view->graph.width, ctx->view->graph.height } };
    if (p_cull && !_screen_rect(p_mesh, model, e.rect)) return;
    const float scale = std::max({ glm::length(glm::vec3(model[0])), glm::length(glm::vec3(model[1])), glm::length(glm::vec3(model[2])) });
    const glm::vec3 center = glm::vec3(model * glm::vec4(p_mesh.pos_min + p_mesh.pos_extent * 0.5f, 1.0f));
    e.distance = glm::length(center - glm::vec3(f.camera.position));
    const float radius = glm::length(p_mesh.pos_extent) * 0.5f * scale;
    const float density = scale * f.px_per_unit / std::max(e.distance - radius, MIN_DISTANCE);
    if (!std::isfinite(density) || density <= 0.0f) return;
    e.item = p_item;
    e.item.lod_density = density;
    e.item.flags |= p_bins << ITEM_BINS_SHIFT;
    e.bins = p_bins;
    entries.push_back(e);
}

void TranslucencyFeature::_gather()
{
    entries.clear();
    batches.clear();
    preview_drawn = false;
    const FrameData& f = ctx->view->frame;
    const MeshSlotCache& slots = ctx->resources->mesh_slots;

    if (slots.any_translucent) {
        const StaticInstanceCache& st = ctx->view->static_instances;
        const uint32_t base = (uint32_t)st.instances.size();
        for (uint32_t i : f.candidates) {
            const bool fixed = i < base;
            const Instance& inst = fixed ? st.instances[i] : f.instances_scratch[i - base];
            const uint32_t bins = slots.bins_translucent(inst.slot_base);
            if (!bins) continue;
            const Mesh* mesh = ctx->resources->geometry.get(inst.mesh_id);
            if (!mesh) continue;
            TranslucentInstance item{};
            item.model = fixed ? st.transforms[i].curr_mtx : f.transforms_scratch[i - base].curr_mtx;
            item.mesh = inst.mesh_id;
            item.slot_base = inst.slot_base;
            item.skin_id = inst.skin_id;
            item.tint = inst.tint;
            item.opacity = 1.0f;
            _add(*mesh, item, bins, inst.skin_id == SKIN_NONE);
        }
    }

    if (preview.active) {
        uint32_t mesh_index, slot_base;
        slots.lookup(preview.mesh, mesh_index, slot_base);
        if (const Mesh* mesh = ctx->resources->geometry.get(mesh_index)) {
            ctx->resources->geometry.require(mesh_index);
            TranslucentInstance item{};
            item.model = preview.model;
            item.mesh = mesh_index;
            item.slot_base = slot_base;
            item.skin_id = SKIN_NONE;
            item.tint = 0xFFFFFFFFu;
            item.opacity = preview.opacity;
            item.flags = ITEM_ALL_SLOTS;
            _add(*mesh, item, slots.bins(slot_base), true);
            preview_drawn = true;
        }
    }
    preview.active = false;

    std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.distance > b.distance; });
    if (entries.size() > MAX_ITEMS) entries.erase(entries.begin(), entries.end() - MAX_ITEMS);
    if (!entries.empty()) _batch();
}

void TranslucencyFeature::_batch()
{
    const uint32_t count = (uint32_t)entries.size();
    int32_t x0 = INT32_MAX, y0 = INT32_MAX, x1 = 0, y1 = 0;
    for (uint32_t i = 0; i < count; i++) {
        Entry& e = entries[i];
        const VkRect2D& r = e.rect;
        const int32_t right = r.offset.x + (int32_t)r.extent.width;
        const int32_t bottom = r.offset.y + (int32_t)r.extent.height;
        x0 = std::min(x0, r.offset.x);
        y0 = std::min(y0, r.offset.y);
        x1 = std::max(x1, right);
        y1 = std::max(y1, bottom);
        e.rank = count - 1u - i;
        e.layer = 0;
        for (uint32_t j = 0; j < i; j++) {
            const Entry& o = entries[j];
            if (o.layer < e.layer) continue;
            const VkRect2D& q = o.rect;
            const bool apart = q.offset.x >= right || r.offset.x >= q.offset.x + (int32_t)q.extent.width || q.offset.y >= bottom || r.offset.y >= q.offset.y + (int32_t)q.extent.height;
            if (!apart) e.layer = o.layer + 1u;
        }
    }
    bounds = { { x0, y0 }, { (uint32_t)(x1 - x0), (uint32_t)(y1 - y0) } };

    std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.layer < b.layer; });
    for (uint32_t i = 0; i < count; i++) {
        entries[entries[i].rank].item.nearest = i;
        if (i == 0 || entries[i].layer != entries[i - 1].layer) batches.push_back({ i, 0, 0 });
        batches.back().count++;
        batches.back().bins |= entries[i].bins;
    }
}

void TranslucencyFeature::_create_passes()
{
    setup_pass.name = "TranslucencySetup";
    setup_pass.category = PASS_CATEGORY_CULLING;
    setup_pass.setup = [](RenderGraph::Builder& b) {
        drivers::DeviceDriverVulkan::BufferCreateInfo ci{};
        ci.device_local = true;
        ci.size = LIST_HEADER + (VkDeviceSize)MAX_MESHLETS * 2 * sizeof(uint32_t);
        ci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
        b.create_buffer("TranslucencyList", ci);
        b.read_buffer("Geometry", COMPUTE, VK_ACCESS_2_UNIFORM_READ_BIT);
        b.write_buffer("TranslucencyList", COMPUTE, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    };
    setup_pass.execute = [this](RenderGraph::CommandList& cl) {
        auto* geometry = cl.graph->buffer("Geometry");
        auto* list = cl.graph->buffer("TranslucencyList");
        if (!geometry || !list) return;
        struct Push {
            VkDeviceAddress geometry;
            VkDeviceAddress items;
            VkDeviceAddress list;
            uint32_t meshlet_capacity;
            uint32_t index_capacity;
        } pc{};
        pc.geometry = geometry->device_address;
        pc.items = item_buffers[cl.graph->current_frame % item_buffers.size()].device_address;
        pc.list = list->device_address;
        pc.meshlet_capacity = MAX_MESHLETS;
        pc.index_capacity = MAX_INDICES;
        cl.dd->command_bind_pipeline(cl.cmd, setup_pipe);
        cl.dd->command_bind_push_constants(cl.cmd, sizeof(pc), &pc);
        cl.dispatch("Translucency setup", 1);
    };

    cull_pass.name = "TranslucencyCull";
    cull_pass.category = PASS_CATEGORY_CULLING;
    cull_pass.setup = [this](RenderGraph::Builder& b) {
        if (hiz_frame) b.read_image("HiZ", VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, COMPUTE, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        b.read_buffer("Camera", COMPUTE, VK_ACCESS_2_UNIFORM_READ_BIT);
        b.read_buffer("Geometry", COMPUTE, VK_ACCESS_2_UNIFORM_READ_BIT);
        b.write_buffer("TranslucencyList", COMPUTE | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
    };
    cull_pass.execute = [this](RenderGraph::CommandList& cl) {
        auto* camera = cl.graph->buffer("Camera");
        auto* geometry = cl.graph->buffer("Geometry");
        auto* list = cl.graph->buffer("TranslucencyList");
        auto* hiz = hiz_frame ? cl.graph->image("HiZ") : nullptr;
        if (!camera || !geometry || !list) return;
        struct Push {
            VkDeviceAddress camera;
            VkDeviceAddress geometry;
            VkDeviceAddress items;
            VkDeviceAddress list;
            uint32_t hiz_index;
            uint32_t hiz_mips;
            uint32_t hiz_enabled;
            uint32_t _pad;
            float screen_size[2];
        } pc{};
        pc.camera = camera->device_address;
        pc.geometry = geometry->device_address;
        pc.items = item_buffers[cl.graph->current_frame % item_buffers.size()].device_address;
        pc.list = list->device_address;
        if (hiz) {
            pc.hiz_index = hiz->bindless_sampled;
            pc.hiz_mips = hiz->mip_levels;
            pc.hiz_enabled = 1u;
        }
        pc.screen_size[0] = (float)cl.graph->width;
        pc.screen_size[1] = (float)cl.graph->height;
        cl.dd->command_bind_pipeline(cl.cmd, cull_pipe);
        cl.dd->command_bind_push_constants(cl.cmd, sizeof(pc), &pc);
        cl.dispatch_indirect("Translucency cull", *list, 0);
    };

    expand_pass.name = "TranslucencyExpand";
    expand_pass.category = PASS_CATEGORY_CULLING;
    expand_pass.setup = [](RenderGraph::Builder& b) {
        drivers::DeviceDriverVulkan::BufferCreateInfo ci{};
        ci.device_local = true;
        ci.size = (VkDeviceSize)MAX_INDICES * sizeof(uint32_t);
        ci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
        b.create_buffer("TranslucencyIndices", ci);
        ci.size = (VkDeviceSize)MAX_TRIANGLES * sizeof(uint32_t);
        ci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        b.create_buffer("TranslucencyMaterials", ci);
        b.read_buffer("Geometry", COMPUTE, VK_ACCESS_2_UNIFORM_READ_BIT);
        b.write_buffer("TranslucencyList", COMPUTE | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
        b.write_buffer("TranslucencyIndices", COMPUTE, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
        b.write_buffer("TranslucencyMaterials", COMPUTE, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    };
    expand_pass.execute = [this](RenderGraph::CommandList& cl) {
        auto* geometry = cl.graph->buffer("Geometry");
        auto* list = cl.graph->buffer("TranslucencyList");
        auto* indices = cl.graph->buffer("TranslucencyIndices");
        auto* materials = cl.graph->buffer("TranslucencyMaterials");
        if (!geometry || !list || !indices || !materials) return;
        struct Push {
            VkDeviceAddress geometry;
            VkDeviceAddress items;
            VkDeviceAddress list;
            VkDeviceAddress indices;
            VkDeviceAddress materials;
        } pc{};
        pc.geometry = geometry->device_address;
        pc.items = item_buffers[cl.graph->current_frame % item_buffers.size()].device_address;
        pc.list = list->device_address;
        pc.indices = indices->device_address;
        pc.materials = materials->device_address;
        cl.dd->command_bind_pipeline(cl.cmd, expand_pipe);
        cl.dd->command_bind_push_constants(cl.cmd, sizeof(pc), &pc);
        cl.dispatch_indirect("Translucency expand", *list, EXPAND_ARGS_OFFSET);
    };

    draw_pass.name = "Translucency";
    draw_pass.category = PASS_CATEGORY_LIGHTING;
    draw_pass.setup = [](RenderGraph::Builder& b) {
        drivers::DeviceDriverVulkan::ImageCreateInfo ci{};
        ci.name = "TranslucencyDepth";
        ci.format = VK_FORMAT_D32_SFLOAT;
        ci.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        ci.aspect = VK_IMAGE_ASPECT_DEPTH_BIT;
        b.create_image("TranslucencyDepth", ci);
        b.color_attachment("SceneColor", VK_ATTACHMENT_LOAD_OP_LOAD);
        b.depth_attachment("TranslucencyDepth", VK_ATTACHMENT_LOAD_OP_CLEAR, [] { VkClearValue v{}; v.depthStencil = { 0.0f, 0 }; return v; }());
        b.read_image("G_Depth", VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, FRAGMENT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        b.read_buffer("TranslucencyList", VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT | VERTEX | FRAGMENT, VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
        b.read_buffer("TranslucencyIndices", VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT, VK_ACCESS_2_INDEX_READ_BIT);
        b.read_buffer("TranslucencyMaterials", FRAGMENT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
        b.read_buffer("Camera", VERTEX | FRAGMENT, VK_ACCESS_2_UNIFORM_READ_BIT);
        b.read_buffer("Geometry", VERTEX | FRAGMENT, VK_ACCESS_2_UNIFORM_READ_BIT);
        b.read_buffer("DirectLight", FRAGMENT, VK_ACCESS_2_UNIFORM_READ_BIT);
        if (b.graph->buffer_resource("SkinVerts")) b.read_buffer("SkinVerts", VERTEX, VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
        SunShadowFeature::read(b, FRAGMENT);
    };
    draw_pass.execute = [this](RenderGraph::CommandList& cl) {
        auto* color = cl.graph->image("SceneColor");
        auto* depth = cl.graph->image("G_Depth");
        auto* list = cl.graph->buffer("TranslucencyList");
        auto* indices = cl.graph->buffer("TranslucencyIndices");
        auto* materials = cl.graph->buffer("TranslucencyMaterials");
        auto* camera = cl.graph->buffer("Camera");
        auto* geometry = cl.graph->buffer("Geometry");
        auto* light = cl.graph->buffer("DirectLight");
        if (!color || !depth || !list || !indices || !materials || !camera || !geometry || !light) return;
        struct Push {
            VkDeviceAddress camera;
            VkDeviceAddress geometry;
            VkDeviceAddress items;
            VkDeviceAddress list;
            VkDeviceAddress materials;
            VkDeviceAddress direct_light;
            VkDeviceAddress shadows;
            uint32_t sampler_index;
            uint32_t depth_index;
            uint32_t bin;
            uint32_t dev;
            uint32_t reflections;
            uint32_t _pad;
        } pc{};
        static_assert(sizeof(Push) <= drivers::DeviceDriverVulkan::BindlessHeap::PUSH_CONSTANT_SIZE);
        pc.camera = camera->device_address;
        pc.geometry = geometry->device_address;
        pc.items = item_buffers[cl.graph->current_frame % item_buffers.size()].device_address;
        pc.list = list->device_address;
        pc.materials = materials->device_address;
        pc.direct_light = light->device_address;
        pc.shadows = SunShadowFeature::address(cl);
        pc.sampler_index = ctx->resources->linear_sampler.bindless_sampler;
        pc.depth_index = depth->bindless_sampled;
        pc.dev = ctx->view->frame.dev ? 1u : 0u;
        pc.reflections = ctx->view->frame.reflections ? 1u : 0u;

        cl.dd->command_render_set_viewport(cl.cmd, {{ {0, 0}, color->extent }});
        cl.dd->command_render_set_scissor(cl.cmd, { bounds });
        cl.dd->command_bind_index_buffer(cl.cmd, indices->buffer, 0, VK_INDEX_TYPE_UINT32);
        cl.dd->command_bind_pipeline(cl.cmd, seed_pipe);
        cl.dd->command_bind_push_constants(cl.cmd, sizeof(pc), &pc);
        cl.draw("Translucency depth seed", 3);

        auto draw = [&](const char* p_name, const drivers::DeviceDriverVulkan::Pipeline& p_pipe, const Batch& p_batch, uint32_t p_bin) {
            if (!((p_batch.bins >> p_bin) & 1u)) return;
            cl.dd->command_bind_pipeline(cl.cmd, p_pipe);
            cl.dd->command_bind_push_constants(cl.cmd, sizeof(p_bin), &p_bin, offsetof(Push, bin));
            cl.draw_indexed_indirect(p_name, *list, DRAWS_OFFSET + (VkDeviceSize)(p_bin * MAX_ITEMS + p_batch.first) * DRAW_STRIDE, p_batch.count, DRAW_STRIDE);
        };
        for (const Batch& batch : batches) {
            for (uint32_t b = 0; b < BINS; b++) draw("Translucency depth", prime_pipes[b], batch, b);
            for (uint32_t b = 0; b < BINS; b++) draw("Translucency shade", shade_pipes[(b & RASTER_BIN_TWO_SIDED) ? 1 : 0], batch, b);
        }
    };
}

Error TranslucencyFeature::create_resources()
{
    item_buffers.resize(ctx->view->graph.frame_count);
    for (drivers::DeviceDriverVulkan::Buffer& b : item_buffers) {
        b = ctx->dd->buffer_create({ .size = ITEMS_HEADER + (VkDeviceSize)MAX_ITEMS * sizeof(TranslucentInstance), .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, .device_local = false, .host_visible = true, .name = "translucency_items" });
        ERR_FAIL_COND_V(!b.buffer, Error::FAILED);
    }
    ctx->view->graph.declare_image_format("SceneColor", VK_FORMAT_R16G16B16A16_SFLOAT);
    _create_passes();
    return Error::OK;
}

Error TranslucencyFeature::create_pipelines()
{
    setup_pipe = _compute_pipeline(L"SHADERS_TRANSLUCENCY_SETUP_COMP", "translucency/setup.comp");
    cull_pipe = _compute_pipeline(L"SHADERS_TRANSLUCENCY_CULL_COMP", "translucency/cull.comp");
    expand_pipe = _compute_pipeline(L"SHADERS_TRANSLUCENCY_EXPAND_COMP", "translucency/expand.comp");

    using Driver = drivers::DeviceDriverVulkan;
    auto shader = [&](const wchar_t* p_resource, Driver::ShaderStage p_stage, const char* p_name) {
        EmbeddedResource::Blob blob = EmbeddedResource::load(p_resource);
        return ctx->dd->shader_create({ .stage = p_stage, .glsl = (const char*)blob.data, .glsl_size = blob.size, .name = p_name });
    };
    VkShaderModule vs = shader(L"SHADERS_TRANSLUCENCY_DRAW_VERT", Driver::ShaderStage::VERTEX, "translucency/draw.vert");
    VkShaderModule seed_vs = shader(L"SHADERS_TRANSLUCENCY_SEED_VERT", Driver::ShaderStage::VERTEX, "translucency/seed.vert");
    VkShaderModule seed_fs = shader(L"SHADERS_TRANSLUCENCY_SEED_FRAG", Driver::ShaderStage::FRAGMENT, "translucency/seed.frag");
    VkShaderModule prime_vs = shader(L"SHADERS_TRANSLUCENCY_PRIME_VERT", Driver::ShaderStage::VERTEX, "translucency/prime.vert");
    VkShaderModule prime = shader(L"SHADERS_TRANSLUCENCY_PRIME_FRAG", Driver::ShaderStage::FRAGMENT, "translucency/prime.frag");
    VkShaderModule shade = shader(L"SHADERS_TRANSLUCENCY_SHADE_FRAG", Driver::ShaderStage::FRAGMENT, "translucency/shade.frag");

    Driver::GraphicsPipelineCreateInfo ci{};
    ci.render_pass = ctx->view->graph.acquire_render_pass(draw_pass);
    ci.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    ci.cull_mode = VK_CULL_MODE_NONE;
    ci.depth_test = true;

    ci.depth_write = true;
    ci.blend_overrides = { VkPipelineColorBlendAttachmentState{} };
    ci.depth_compare = VK_COMPARE_OP_ALWAYS;
    ci.vertex_shader = seed_vs;
    ci.fragment_shader = seed_fs;
    ci.name = "translucency/seed";
    seed_pipe = ctx->dd->graphics_pipeline_create(ci);

    static const char* PRIME_NAMES[BINS] = { "translucency/prime", "translucency/prime_two_sided", "translucency/prime_alpha", "translucency/prime_alpha_two_sided" };
    ci.depth_compare = VK_COMPARE_OP_GREATER_OR_EQUAL;
    for (uint32_t b = 0; b < BINS; b++) {
        const bool alpha = (b & RASTER_BIN_MASKED) != 0u;
        ci.cull_mode = (b & RASTER_BIN_TWO_SIDED) ? VK_CULL_MODE_NONE : VK_CULL_MODE_FRONT_BIT;
        ci.vertex_shader = alpha ? vs : prime_vs;
        ci.fragment_shader = alpha ? prime : VK_NULL_HANDLE;
        ci.name = PRIME_NAMES[b];
        prime_pipes[b] = ctx->dd->graphics_pipeline_create(ci);
    }

    ci.depth_write = false;
    ci.depth_compare = VK_COMPARE_OP_EQUAL;
    ci.vertex_shader = vs;
    ci.fragment_shader = shade;
    ci.blend_overrides.clear();
    ci.blend_modes = { Driver::BlendMode::PREMULTIPLIED_ALPHA };
    for (uint32_t s = 0; s < 2; s++) {
        ci.cull_mode = s ? VK_CULL_MODE_NONE : VK_CULL_MODE_FRONT_BIT;
        ci.name = s ? "translucency/shade_two_sided" : "translucency/shade";
        shade_pipes[s] = ctx->dd->graphics_pipeline_create(ci);
    }

    ctx->dd->shader_free(vs);
    ctx->dd->shader_free(seed_vs);
    ctx->dd->shader_free(seed_fs);
    ctx->dd->shader_free(prime_vs);
    ctx->dd->shader_free(prime);
    ctx->dd->shader_free(shade);
    return Error::OK;
}

void TranslucencyFeature::destroy_resources()
{
    ctx->dd->pipeline_free(setup_pipe);
    ctx->dd->pipeline_free(cull_pipe);
    ctx->dd->pipeline_free(expand_pipe);
    ctx->dd->pipeline_free(seed_pipe);
    for (drivers::DeviceDriverVulkan::Pipeline& p : prime_pipes) ctx->dd->pipeline_free(p);
    for (drivers::DeviceDriverVulkan::Pipeline& p : shade_pipes) ctx->dd->pipeline_free(p);
    for (drivers::DeviceDriverVulkan::Buffer& b : item_buffers) {
        if (b.buffer) ctx->dd->buffer_free(b);
    }
    item_buffers.clear();
}

void TranslucencyFeature::build(RenderGraph& g)
{
    preview_drawn = false;
    if (item_buffers.empty()) return;
    if (!g.image_resource("SceneColor") || !g.image_resource("G_Depth") || !g.buffer_resource("Geometry") || !g.buffer_resource("Camera") || !g.buffer_resource("DirectLight")) {
        preview.active = false;
        return;
    }
    _gather();
    if (entries.empty()) return;
    hiz_frame = g.image_resource("HiZ") && g.buffer_resource("HiZTail");

    drivers::DeviceDriverVulkan::Buffer& buffer = item_buffers[g.current_frame % item_buffers.size()];
    const uint32_t header[4] = { (uint32_t)entries.size(), 0u, 0u, 0u };
    std::memcpy(buffer.mapped, header, sizeof(header));
    TranslucentInstance* out = reinterpret_cast<TranslucentInstance*>(static_cast<uint8_t*>(buffer.mapped) + ITEMS_HEADER);
    for (const Entry& e : entries) *out++ = e.item;
    ctx->dd->buffer_flush(buffer);

    g.add(&setup_pass);
    g.add(&cull_pass);
    g.add(&expand_pass);
    g.add(&draw_pass);
}

}
