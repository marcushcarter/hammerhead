#include <drivers/vulkan/device_driver_vulkan.h>
#include <core/io/path.h>
#include <vulkan/vulkan.hpp>
#include <mutex>
#include <fstream>
#include <filesystem>
#include <cstring>

namespace hh::drivers {

/******************/
/**** PIPELINE ****/
/******************/

static uint32_t _read_le_u32(const uint8_t* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

bool DeviceDriverVulkan::_pipeline_cache_header_valid(const std::vector<uint8_t>& p_data) const
{
    if (p_data.size() < 32) return false;

    const uint8_t* b = p_data.data();
    const uint32_t header_size = _read_le_u32(b + 0);
    const uint32_t header_version = _read_le_u32(b + 4);
    const uint32_t vendor_id = _read_le_u32(b + 8);
    const uint32_t device_id = _read_le_u32(b + 12);

    if (header_size < 32 || header_size > p_data.size()) return false;
    if (header_version != VK_PIPELINE_CACHE_HEADER_VERSION_ONE) return false;
    if (vendor_id != physical_device_properties.vendorID) return false;
    if (device_id != physical_device_properties.deviceID) return false;
    if (memcmp(b + 16, physical_device_properties.pipelineCacheUUID, VK_UUID_SIZE) != 0) return false;

    return true;
}

void DeviceDriverVulkan::pipeline_cache_save()
{
    if (!pipeline_cache || pipeline_cache_file.empty()) return;

    size_t size = 0;
    if (vkGetPipelineCacheData(device, pipeline_cache, &size, nullptr) != VK_SUCCESS || size == 0) return;

    std::vector<uint8_t> data(size);
    if (vkGetPipelineCacheData(device, pipeline_cache, &size, data.data()) != VK_SUCCESS) return;
    data.resize(size);

    const std::filesystem::path final_path = pipeline_cache_file;
    std::filesystem::path temp_path = final_path;
    temp_path += ".tmp";

    {
        std::ofstream out(temp_path, std::ios::binary | std::ios::trunc);
        if (!out) return;
        out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        if (!out) {
            out.close();
            std::error_code rm;
            std::filesystem::remove(temp_path, rm);
            return;
        }
    }

    std::error_code ec;
    std::filesystem::rename(temp_path, final_path, ec);
    if (ec) {
        std::filesystem::remove(final_path, ec);
        std::filesystem::rename(temp_path, final_path, ec);
        if (ec) std::filesystem::remove(temp_path, ec);
    }
}

Error DeviceDriverVulkan::pipeline_cache_create()
{
    using enum Error;

    pipeline_cache_file = (Paths::pipeline_cache() / "pipeline.bin").string();

    std::vector<uint8_t> initial_data;
    if (!pipeline_cache_file.empty()) {
        std::ifstream f(pipeline_cache_file, std::ios::binary | std::ios::ate);
        if (f) {
            const std::streamsize bytes = f.tellg();
            if (bytes > 0) {
                initial_data.resize(static_cast<size_t>(bytes));
                f.seekg(0);
                if (!f.read(reinterpret_cast<char*>(initial_data.data()), bytes)) {
                    initial_data.clear();
                }
            }
        }
    }

    if (!_pipeline_cache_header_valid(initial_data)) {
        initial_data.clear();
    }

    VkPipelineCacheCreateInfo cache_ci{ VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO };
    cache_ci.initialDataSize = initial_data.size();
    cache_ci.pInitialData = initial_data.empty() ? nullptr : initial_data.data();

    VkResult err = vkCreatePipelineCache(device, &cache_ci, nullptr, &pipeline_cache);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't create Vulkan pipeline cache.");

    return OK;
}

void DeviceDriverVulkan::pipeline_cache_free()
{
    pipeline_cache_save();
    if (pipeline_cache) {
        vkDestroyPipelineCache(device, pipeline_cache, nullptr);
        pipeline_cache = VK_NULL_HANDLE;
    }
}

static std::array<uint32_t, 3> _spirv_local_size(const uint32_t* p_words, size_t p_count)
{
    constexpr uint32_t HEADER_WORDS = 5;
    constexpr uint32_t OP_EXECUTION_MODE = 16;
    constexpr uint32_t OP_FUNCTION = 54;
    constexpr uint32_t MODE_LOCAL_SIZE = 17;
    for (size_t i = HEADER_WORDS; i < p_count;) {
        const uint32_t op = p_words[i] & 0xFFFFu;
        const uint32_t words = p_words[i] >> 16;
        if (words == 0 || i + words > p_count || op == OP_FUNCTION) break;
        if (op == OP_EXECUTION_MODE && words >= 6 && p_words[i + 2] == MODE_LOCAL_SIZE) return { p_words[i + 3], p_words[i + 4], p_words[i + 5] };
        i += words;
    }
    return {};
}

VkShaderModule DeviceDriverVulkan::shader_create(const ShaderCreateInfo& p_ci)
{
    ERR_FAIL_COND_V_MSG(!p_ci.spirv || p_ci.spirv_size == 0 || p_ci.spirv_size % sizeof(uint32_t) != 0, VK_NULL_HANDLE, "No shader code provided.");

    VkShaderModuleCreateInfo shader_ci{ VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
    shader_ci.codeSize = p_ci.spirv_size;
    shader_ci.pCode = static_cast<const uint32_t*>(p_ci.spirv);

    VkShaderModule module;
    VkResult err = vkCreateShaderModule(device, &shader_ci, nullptr, &module);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, VK_NULL_HANDLE, "Couldn't create Vulkan shader module.");

    set_object_name(VK_OBJECT_TYPE_SHADER_MODULE, (uint64_t)module, p_ci.name);
    const std::array<uint32_t, 3> local_size = _spirv_local_size(shader_ci.pCode, p_ci.spirv_size / sizeof(uint32_t));
    if (local_size[0]) {
        std::lock_guard lock(shader_local_sizes_mutex);
        shader_local_sizes[module] = local_size;
    }
    return module;
}

void DeviceDriverVulkan::shader_free(VkShaderModule& r_shader)
{
    if (r_shader) {
        {
            std::lock_guard lock(shader_local_sizes_mutex);
            shader_local_sizes.erase(r_shader);
        }
        vkDestroyShaderModule(device, r_shader, nullptr);
        r_shader = VK_NULL_HANDLE;
    }
}

VkPipelineColorBlendAttachmentState DeviceDriverVulkan::_blend_state(BlendMode p_mode)
{
    VkPipelineColorBlendAttachmentState s{};
    s.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    s.colorBlendOp = VK_BLEND_OP_ADD;
    s.alphaBlendOp = VK_BLEND_OP_ADD;

    switch (p_mode) {
        case DeviceDriverVulkan::BlendMode::NONE:
            s.blendEnable = VK_FALSE;
            break;
        case DeviceDriverVulkan::BlendMode::ALPHA:
            s.blendEnable = VK_TRUE;
            s.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            s.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            s.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            s.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            break;
        case DeviceDriverVulkan::BlendMode::ADDITIVE:
            s.blendEnable = VK_TRUE;
            s.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            s.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
            s.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            s.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            break;
        case DeviceDriverVulkan::BlendMode::PREMULTIPLIED_ALPHA:
            s.blendEnable = VK_TRUE;
            s.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
            s.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            s.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            s.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            break;
    }
    return s;
}

DeviceDriverVulkan::Pipeline DeviceDriverVulkan::_graphics_pipeline_create(const GraphicsPipelineCreateInfo& p_ci)
{
    using enum Error;

    ERR_FAIL_COND_V_MSG(!p_ci.render_pass, {}, "Graphics pipeline needs a render pass.");
    ERR_FAIL_COND_V_MSG(!p_ci.vertex_shader, {}, "Graphics pipeline needs a vertex shader.");

    // ---- shader stages ----
    VkPipelineShaderStageCreateInfo stages[2]{};
    uint32_t stage_count = 0;

    stages[stage_count] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO };
    stages[stage_count].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[stage_count].module = p_ci.vertex_shader;
    stages[stage_count].pName = "main";
    stage_count++;

    if (p_ci.fragment_shader != VK_NULL_HANDLE) {
        stages[stage_count] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO };
        stages[stage_count].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[stage_count].module = p_ci.fragment_shader;
        stages[stage_count].pName = "main";
        stage_count++;
    }

    // ---- vertex input ----
    VkPipelineVertexInputStateCreateInfo vertex_input{ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    vertex_input.vertexBindingDescriptionCount = 0;
    vertex_input.vertexAttributeDescriptionCount = 0;

    // ---- input assembly ----
    VkPipelineInputAssemblyStateCreateInfo input_assembly{ VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    input_assembly.topology = p_ci.topology;
    input_assembly.primitiveRestartEnable = VK_FALSE;

    // ---- viewport/scissor ----
    VkPipelineViewportStateCreateInfo viewport_state{ VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    viewport_state.viewportCount = 1;
    viewport_state.scissorCount = 1;
    viewport_state.pViewports = nullptr;
    viewport_state.pScissors = nullptr;

    VkDynamicState dynamic_states[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dynamic_state{ VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    dynamic_state.dynamicStateCount = 2;
    dynamic_state.pDynamicStates = dynamic_states;

    // ---- rasterizer ----
    VkPipelineRasterizationStateCreateInfo rasterizer{ VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    rasterizer.depthClampEnable = VK_FALSE;
    rasterizer.rasterizerDiscardEnable = VK_FALSE;
    rasterizer.polygonMode = p_ci.polygon_mode;
    rasterizer.cullMode = p_ci.cull_mode;
    rasterizer.frontFace = p_ci.front_face;
    rasterizer.depthBiasEnable = VK_FALSE;
    rasterizer.lineWidth = 1.0f;

    // ---- multisample ----
    VkPipelineMultisampleStateCreateInfo multisample{ VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    multisample.rasterizationSamples = p_ci.samples;
    multisample.sampleShadingEnable = VK_FALSE;

    // ---- depth/stencil ----
    VkPipelineDepthStencilStateCreateInfo depth_stencil{ VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    depth_stencil.depthTestEnable = p_ci.depth_test ? VK_TRUE : VK_FALSE;
    depth_stencil.depthWriteEnable = p_ci.depth_write ? VK_TRUE : VK_FALSE;
    depth_stencil.depthCompareOp = p_ci.depth_compare;
    depth_stencil.depthBoundsTestEnable = VK_FALSE;
    depth_stencil.stencilTestEnable = VK_FALSE;

    // ---- color blend ----
    std::vector<VkPipelineColorBlendAttachmentState> blend_attachments;
    if (!p_ci.blend_overrides.empty()) {
        blend_attachments = p_ci.blend_overrides;
    } else if (p_ci.blend_modes.empty()) {
        blend_attachments.push_back(_blend_state(BlendMode::NONE));
    } else {
        blend_attachments.reserve(p_ci.blend_modes.size());
        for (BlendMode m : p_ci.blend_modes)
            blend_attachments.push_back(_blend_state(m));
    }

    VkPipelineColorBlendStateCreateInfo color_blend{ VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    color_blend.logicOpEnable = VK_FALSE;
    color_blend.attachmentCount = (uint32_t)blend_attachments.size();
    color_blend.pAttachments = blend_attachments.data();

    // ---- assemble ----
    VkGraphicsPipelineCreateInfo pipeline_ci{ VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    pipeline_ci.stageCount = stage_count;
    pipeline_ci.pStages = stages;
    pipeline_ci.pVertexInputState = &vertex_input;
    pipeline_ci.pInputAssemblyState = &input_assembly;
    pipeline_ci.pViewportState = &viewport_state;
    pipeline_ci.pRasterizationState = &rasterizer;
    pipeline_ci.pMultisampleState = &multisample;
    pipeline_ci.pDepthStencilState = &depth_stencil;
    pipeline_ci.pColorBlendState = &color_blend;
    pipeline_ci.pDynamicState = &dynamic_state;
    pipeline_ci.layout = bindless_heap.pipeline_layout;
    pipeline_ci.renderPass = p_ci.render_pass;
    pipeline_ci.subpass = p_ci.subpass;

    Pipeline pipeline;
    pipeline.bind_point = VK_PIPELINE_BIND_POINT_GRAPHICS;
    VkResult err = vkCreateGraphicsPipelines(device, pipeline_cache, 1, &pipeline_ci, nullptr, &pipeline.pipeline);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, {}, "Couldn't create Vulkan graphics pipeline.");

    set_object_name(VK_OBJECT_TYPE_PIPELINE, (uint64_t)pipeline.pipeline, p_ci.name);
    return pipeline;
}

DeviceDriverVulkan::Pipeline DeviceDriverVulkan::_compute_pipeline_create(const ComputePipelineCreateInfo& p_ci)
{
    using enum Error;

    ERR_FAIL_COND_V_MSG(!p_ci.compute_shader, {}, "Compute pipeline needs a compute shader.");

    VkPipelineShaderStageCreateInfo stage{ VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO };
    stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    stage.module = p_ci.compute_shader;
    stage.pName = "main";
    stage.pSpecializationInfo = p_ci.specialization;

    VkComputePipelineCreateInfo pipeline_ci{ VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
    pipeline_ci.stage = stage;
    pipeline_ci.layout = bindless_heap.pipeline_layout;

    Pipeline pipeline;
    pipeline.bind_point = VK_PIPELINE_BIND_POINT_COMPUTE;
    {
        std::lock_guard lock(shader_local_sizes_mutex);
        const auto it = shader_local_sizes.find(p_ci.compute_shader);
        if (it != shader_local_sizes.end()) pipeline.local_size = it->second;
    }
    VkResult err = vkCreateComputePipelines(device, pipeline_cache, 1, &pipeline_ci, nullptr, &pipeline.pipeline);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, {}, "Couldn't create Vulkan compute pipeline.");

    set_object_name(VK_OBJECT_TYPE_PIPELINE, (uint64_t)pipeline.pipeline, p_ci.name);
    return pipeline;
}

DeviceDriverVulkan::Pipeline DeviceDriverVulkan::graphics_pipeline_create(const GraphicsPipelineCreateInfo& p_ci)
{
    Pipeline pipeline = _graphics_pipeline_create(p_ci);
    if (!pipeline.pipeline) pipeline_failures++;
    return pipeline;
}

DeviceDriverVulkan::Pipeline DeviceDriverVulkan::compute_pipeline_create(const ComputePipelineCreateInfo& p_ci)
{
    Pipeline pipeline = _compute_pipeline_create(p_ci);
    if (!pipeline.pipeline) pipeline_failures++;
    return pipeline;
}

void DeviceDriverVulkan::pipeline_free(Pipeline& r_pipeline)
{
    if (r_pipeline.pipeline) {
        vkDestroyPipeline(device, r_pipeline.pipeline, nullptr);
        r_pipeline.pipeline = VK_NULL_HANDLE;
    }
}

void DeviceDriverVulkan::command_bind_pipeline(VkCommandBuffer p_cmd, const Pipeline& p_pipeline)
{
    vkCmdBindPipeline(p_cmd, p_pipeline.bind_point, p_pipeline.pipeline);
    if (p_pipeline.bind_point == VK_PIPELINE_BIND_POINT_COMPUTE) compute_local_size = p_pipeline.local_size;
}

void DeviceDriverVulkan::_command_bind_uniform_sets(VkCommandBuffer p_cmd, VkPipelineBindPoint p_bind_point, const VkDescriptorSet* p_sets, uint32_t p_count, uint32_t p_first_set_index, uint32_t p_dynamic_offset)
{
    if (p_count == 0) return;
    const uint32_t* offsets = nullptr;
    uint32_t offset_count = 0;
    if (p_dynamic_offset != UINT32_MAX) {
        offsets = &p_dynamic_offset;
        offset_count = 1;
    }
    vkCmdBindDescriptorSets(p_cmd, p_bind_point, bindless_heap.pipeline_layout, p_first_set_index, p_count, p_sets, offset_count, offsets);
}

void DeviceDriverVulkan::command_bind_graphics_uniform_sets(VkCommandBuffer p_cmd, const std::vector<VkDescriptorSet>& p_sets, uint32_t p_first_set_index, uint32_t p_dynamic_offset)
{
    _command_bind_uniform_sets(p_cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p_sets.data(), (uint32_t)p_sets.size(), p_first_set_index, p_dynamic_offset);
}

void DeviceDriverVulkan::command_bind_compute_uniform_sets(VkCommandBuffer p_cmd, const std::vector<VkDescriptorSet>& p_sets, uint32_t p_first_set_index, uint32_t p_dynamic_offset)
{
    _command_bind_uniform_sets(p_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p_sets.data(), (uint32_t)p_sets.size(), p_first_set_index, p_dynamic_offset);
}

void DeviceDriverVulkan::command_bind_graphics_uniform_sets(VkCommandBuffer p_cmd, std::initializer_list<VkDescriptorSet> p_sets, uint32_t p_first_set_index, uint32_t p_dynamic_offset)
{
    _command_bind_uniform_sets(p_cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p_sets.begin(), (uint32_t)p_sets.size(), p_first_set_index, p_dynamic_offset);
}

void DeviceDriverVulkan::command_bind_compute_uniform_sets(VkCommandBuffer p_cmd, std::initializer_list<VkDescriptorSet> p_sets, uint32_t p_first_set_index, uint32_t p_dynamic_offset)
{
    _command_bind_uniform_sets(p_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p_sets.begin(), (uint32_t)p_sets.size(), p_first_set_index, p_dynamic_offset);
}

void DeviceDriverVulkan::command_compute_dispatch(VkCommandBuffer p_cmd, uint32_t p_x_groups, uint32_t p_y_groups, uint32_t p_z_groups)
{
    vkCmdDispatch(p_cmd, p_x_groups, p_y_groups, p_z_groups);
}

void DeviceDriverVulkan::command_compute_dispatch_indirect(VkCommandBuffer p_cmd, const Buffer& p_indirect_buffer, uint64_t p_offset)
{
    vkCmdDispatchIndirect(p_cmd, p_indirect_buffer.buffer, p_offset);
}

}
