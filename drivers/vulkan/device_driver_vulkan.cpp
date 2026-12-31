#include <drivers/vulkan/device_driver_vulkan.h>
#include <core/io/path.h>
#include <vulkan/vulkan.hpp>
#include <algorithm>
#include <string_view>

namespace hh::drivers {

/***************/
/**** SETUP ****/
/***************/

bool DeviceDriverVulkan::memory_budget_enabled() const
{
    return enabled_device_extension_names.contains(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
}

void DeviceDriverVulkan::_register_requested_device_extension(const std::string& p_extension_name, bool p_required)
{
    requested_device_extensions[p_extension_name] = p_required;
}

Error DeviceDriverVulkan::_initialize_device_extensions()
{
    using enum Error;

    requested_device_extensions.clear();
    enabled_device_extension_names.clear();

    _register_requested_device_extension(VK_KHR_SWAPCHAIN_EXTENSION_NAME, true);
    _register_requested_device_extension(VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME, true);
    _register_requested_device_extension(VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME, true);

    _register_requested_device_extension(VK_KHR_DRIVER_PROPERTIES_EXTENSION_NAME, false);
    _register_requested_device_extension(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME, false);
    _register_requested_device_extension(VK_KHR_DEPTH_STENCIL_RESOLVE_EXTENSION_NAME, false);
    _register_requested_device_extension(VK_KHR_VULKAN_MEMORY_MODEL_EXTENSION_NAME, false);
    _register_requested_device_extension(VK_EXT_MESH_SHADER_EXTENSION_NAME, false);
    _register_requested_device_extension(VK_EXT_CALIBRATED_TIMESTAMPS_EXTENSION_NAME, false);
    _register_requested_device_extension(VK_NV_LOW_LATENCY_2_EXTENSION_NAME, false);
    _register_requested_device_extension(VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME, false);
    _register_requested_device_extension(VK_NV_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME, false);

#ifdef APP_EDITOR
    _register_requested_device_extension(VK_EXT_DEBUG_MARKER_EXTENSION_NAME, false);
    _register_requested_device_extension(VK_KHR_SHADER_NON_SEMANTIC_INFO_EXTENSION_NAME, false);
    _register_requested_device_extension(VK_EXT_DEVICE_MEMORY_REPORT_EXTENSION_NAME, false);
    _register_requested_device_extension(VK_EXT_DEVICE_FAULT_EXTENSION_NAME, false);
#endif

    std::vector<std::string> sdk_extensions;
    cd->upscalers.device_extensions(cd->instance, physical_device, sdk_extensions);
    for (const std::string& name : sdk_extensions) requested_device_extensions.try_emplace(name, false);

    // if (features.variable_rate_shading) {
    //     _register_requested_device_extension(VK_KHR_FRAGMENT_SHADING_RATE_EXTENSION_NAME, false);
    // }

    // if (features.subgroup_size_control) {
    //     _register_requested_device_extension(VK_EXT_SUBGROUP_SIZE_CONTROL_EXTENSION_NAME, false);
    // }

    // if (features.ray_tracing) {
    //     _register_requested_device_extension(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME, true);
    //     _register_requested_device_extension(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME, true);
    //     _register_requested_device_extension(VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME, true);
    // }

    uint32_t device_extension_count = 0;
    VkResult err = vkEnumerateDeviceExtensionProperties(physical_device, nullptr, &device_extension_count, nullptr);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "vkEnumerateDeviceExtensionProperties (count query) failed.");
    ERR_FAIL_COND_V_MSG(device_extension_count == 0, FAILED, "Couldn't find any Vulkan device extensions. Do you have a compatible Vulkan installable client driver (ICD) installed?");

    std::vector<VkExtensionProperties> device_extensions;
    device_extensions.resize(device_extension_count);
    err = vkEnumerateDeviceExtensionProperties(physical_device, nullptr, &device_extension_count, device_extensions.data());
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't get Vulkan device extension properties.");

    for (uint32_t i = 0; i < device_extension_count; i++) {
        std::string extension_name(device_extensions[i].extensionName);
        if (requested_device_extensions.contains(extension_name)) {
            enabled_device_extension_names.insert(extension_name);
        }
    }

    for (const auto& [name, is_required] : requested_device_extensions) {
        if (!enabled_device_extension_names.contains(name)) {
            ERR_FAIL_COND_V_MSG(is_required, FAILED, ("Required Vulkan device extension " + name + " was not found.").c_str());
        }
    }

    return OK;
}

void DeviceDriverVulkan::_get_device_properties()
{
    vkGetPhysicalDeviceProperties(physical_device, &physical_device_properties);

    std::string device_type = vk::to_string(vk::PhysicalDeviceType(physical_device_properties.deviceType));

    log_write("Vulkan %u.%u.%u - Driver %u.%u.%u - Using Device #%d: %s (%s)",
        VK_API_VERSION_MAJOR(physical_device_properties.apiVersion),
        VK_API_VERSION_MINOR(physical_device_properties.apiVersion),
        VK_API_VERSION_PATCH(physical_device_properties.apiVersion),
        VK_API_VERSION_MAJOR(physical_device_properties.driverVersion),
        VK_API_VERSION_MINOR(physical_device_properties.driverVersion),
        VK_API_VERSION_PATCH(physical_device_properties.driverVersion),
        cd->optimal_device_index,
        physical_device_properties.deviceName,
        device_type.c_str());
}

Error DeviceDriverVulkan::_check_device_features()
{
    using enum Error;

    vkGetPhysicalDeviceFeatures(physical_device, &physical_device_features);

    if (!physical_device_features.imageCubeArray || !physical_device_features.independentBlend) {
        std::string error_string = "Your GPU does not support required Vulkan features:\n";
        if (!physical_device_features.imageCubeArray) error_string += "- No support for image cube arrays.\n";
        if (!physical_device_features.independentBlend) error_string += "- No support for independentBlend.\n";
        error_string += "This is usually a hardware limitation; updating drivers won't help.";
        ERR_FAIL_COND_V_MSG(true, FAILED, error_string.c_str());
    }

#define VK_DEVICEFEATURE_ENABLE_IF(x) \
    if (physical_device_features.x) { \
        requested_device_features.x = physical_device_features.x; \
    } else \
        ((void)0)

    requested_device_features = {};
    VK_DEVICEFEATURE_ENABLE_IF(fullDrawIndexUint32);
    VK_DEVICEFEATURE_ENABLE_IF(imageCubeArray);
    VK_DEVICEFEATURE_ENABLE_IF(independentBlend);
    VK_DEVICEFEATURE_ENABLE_IF(geometryShader);
    VK_DEVICEFEATURE_ENABLE_IF(tessellationShader);
    VK_DEVICEFEATURE_ENABLE_IF(sampleRateShading);
    VK_DEVICEFEATURE_ENABLE_IF(dualSrcBlend);
    VK_DEVICEFEATURE_ENABLE_IF(logicOp);
    VK_DEVICEFEATURE_ENABLE_IF(multiDrawIndirect);
    VK_DEVICEFEATURE_ENABLE_IF(drawIndirectFirstInstance);
    VK_DEVICEFEATURE_ENABLE_IF(depthClamp);
    VK_DEVICEFEATURE_ENABLE_IF(depthBiasClamp);
    VK_DEVICEFEATURE_ENABLE_IF(fillModeNonSolid);
    VK_DEVICEFEATURE_ENABLE_IF(depthBounds);
    VK_DEVICEFEATURE_ENABLE_IF(wideLines);
    VK_DEVICEFEATURE_ENABLE_IF(largePoints);
    VK_DEVICEFEATURE_ENABLE_IF(samplerAnisotropy);
    VK_DEVICEFEATURE_ENABLE_IF(textureCompressionBC);
    VK_DEVICEFEATURE_ENABLE_IF(vertexPipelineStoresAndAtomics);
    VK_DEVICEFEATURE_ENABLE_IF(fragmentStoresAndAtomics);
    VK_DEVICEFEATURE_ENABLE_IF(shaderClipDistance);
    VK_DEVICEFEATURE_ENABLE_IF(shaderCullDistance);
    VK_DEVICEFEATURE_ENABLE_IF(shaderInt64);
    VK_DEVICEFEATURE_ENABLE_IF(shaderInt16);
    VK_DEVICEFEATURE_ENABLE_IF(pipelineStatisticsQuery);
    VK_DEVICEFEATURE_ENABLE_IF(occlusionQueryPrecise);
    VK_DEVICEFEATURE_ENABLE_IF(shaderStorageImageExtendedFormats);

#undef VK_DEVICEFEATURE_ENABLE_IF

    return OK;
}

void DeviceDriverVulkan::_check_subgroup_capabilities()
{
    // VkPhysicalDeviceSubgroupProperties subgroup_properties{};
    // subgroup_properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES;
    //
    // VkPhysicalDeviceProperties2 properties2{};
    // properties2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    // properties2.pNext = &subgroup_properties;
    //
    // vkGetPhysicalDeviceProperties2(physical_device, &properties2);
    //
    // subgroup_capabilities.size = subgroup_properties.subgroupSize;
    // subgroup_capabilities.supported_stages = subgroup_properties.supportedStages;
    // subgroup_capabilities.supported_operations = subgroup_properties.supportedOperations;

    VkPhysicalDeviceVulkan13Features features_1_3{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
    VkPhysicalDeviceFeatures2 features2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
    features2.pNext = &features_1_3;
    vkGetPhysicalDeviceFeatures2(physical_device, &features2);

    VkPhysicalDeviceVulkan13Properties properties_1_3{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_PROPERTIES };
    VkPhysicalDeviceVulkan11Properties properties_1_1{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES };
    VkPhysicalDeviceProperties2 properties2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
    properties2.pNext = &properties_1_1;
    properties_1_1.pNext = &properties_1_3;
    vkGetPhysicalDeviceProperties2(physical_device, &properties2);

    Capabilities::Subgroup& subgroup = capabilities.subgroup;
    subgroup.size = properties_1_1.subgroupSize;
    subgroup.min_size = properties_1_3.minSubgroupSize;
    subgroup.max_size = properties_1_3.maxSubgroupSize;
    subgroup.supported_stages = properties_1_1.subgroupSupportedStages;
    subgroup.supported_operations = properties_1_1.subgroupSupportedOperations;
    subgroup.required_size_stages = properties_1_3.requiredSubgroupSizeStages;
    subgroup.size_control = features_1_3.subgroupSizeControl == VK_TRUE;
    subgroup.compute_full = features_1_3.computeFullSubgroups == VK_TRUE;
}

void DeviceDriverVulkan::_check_mesh_shading_capabilities()
{
    capabilities.mesh = {};

    if (!enabled_device_extension_names.contains(VK_EXT_MESH_SHADER_EXTENSION_NAME)) return;

    VkPhysicalDeviceMeshShaderFeaturesEXT mesh_features{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT };
    VkPhysicalDeviceFeatures2 features2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
    features2.pNext = &mesh_features;
    vkGetPhysicalDeviceFeatures2(physical_device, &features2);

    // extension exposed but the feature isn't, don't enable a dead extension
    if (!mesh_features.meshShader) {
        enabled_device_extension_names.erase(VK_EXT_MESH_SHADER_EXTENSION_NAME);
        return;
    }

    VkPhysicalDeviceMeshShaderPropertiesEXT mesh_properties{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_PROPERTIES_EXT };
    VkPhysicalDeviceProperties2 properties2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
    properties2.pNext = &mesh_properties;
    vkGetPhysicalDeviceProperties2(physical_device, &properties2);

    Capabilities::MeshShading& mesh = capabilities.mesh;
    mesh.mesh_shader = true;
    mesh.task_shader = mesh_features.taskShader == VK_TRUE;
    mesh.max_output_vertices = mesh_properties.maxMeshOutputVertices;
    mesh.max_output_primitives = mesh_properties.maxMeshOutputPrimitives;
    mesh.max_workgroup_invocations = mesh_properties.maxMeshWorkGroupInvocations;
    mesh.preferred_workgroup_invocations = mesh_properties.maxPreferredMeshWorkGroupInvocations;
    mesh.max_task_payload_size = mesh_properties.maxTaskPayloadSize;
    mesh.prefers_local_invocation_vertex_output = mesh_properties.prefersLocalInvocationVertexOutput == VK_TRUE;
    mesh.prefers_local_invocation_primitive_output = mesh_properties.prefersLocalInvocationPrimitiveOutput == VK_TRUE;
}

void DeviceDriverVulkan::_check_ray_tracing_capabilities()
{
    capabilities.hwrt = false;

    uint32_t count = 0;
    if (vkEnumerateDeviceExtensionProperties(physical_device, nullptr, &count, nullptr) != VK_SUCCESS || count == 0) return;
    std::vector<VkExtensionProperties> extensions(count);
    if (vkEnumerateDeviceExtensionProperties(physical_device, nullptr, &count, extensions.data()) != VK_SUCCESS) return;
    bool acceleration_structure = false, ray_query = false, deferred = false;
    for (const VkExtensionProperties& e : extensions) {
        const std::string_view name(e.extensionName);
        acceleration_structure |= name == VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME;
        ray_query |= name == VK_KHR_RAY_QUERY_EXTENSION_NAME;
        deferred |= name == VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME;
    }
    if (!acceleration_structure || !ray_query || !deferred) return;

    VkPhysicalDeviceAccelerationStructureFeaturesKHR as_features{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR };
    VkPhysicalDeviceRayQueryFeaturesKHR rq_features{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR };
    as_features.pNext = &rq_features;
    VkPhysicalDeviceFeatures2 features2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
    features2.pNext = &as_features;
    vkGetPhysicalDeviceFeatures2(physical_device, &features2);
    capabilities.hwrt = as_features.accelerationStructure == VK_TRUE && rq_features.rayQuery == VK_TRUE;
}

Error DeviceDriverVulkan::_check_device_capabilities()
{
    using enum Error;

    _check_subgroup_capabilities();
    _check_mesh_shading_capabilities();
    _check_ray_tracing_capabilities();
    log_write("Vulkan: hardware ray tracing %s", capabilities.hwrt ? "supported" : "not supported");
    capabilities.presentation.low_latency = enabled_device_extension_names.contains(VK_NV_LOW_LATENCY_2_EXTENSION_NAME);

    // log_write("Subgroup size %u (%u-%u), mesh shading: %s",
    //     capabilities.subgroup.size,
    //     capabilities.subgroup.min_size,
    //     capabilities.subgroup.max_size,
    //     capabilities.mesh.mesh_shader ? "supported" : "not supported");

    return OK;
}

Error DeviceDriverVulkan::_add_queue_create_info(std::vector<VkDeviceQueueCreateInfo> &r_queue_create_info)
{
    using enum Error;

    static const float queue_priorities[] = { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };

    std::vector<uint32_t> distinct_families = {
        cd->graphics_queue_family,
        cd->present_queue_family,
        cd->transfer_queue_family,
        cd->compute_queue_family
    };

    std::sort(distinct_families.begin(), distinct_families.end());
    distinct_families.erase(std::unique(distinct_families.begin(), distinct_families.end()), distinct_families.end());

    queue_families.resize(cd->queue_family_get_count(device_index));

    std::vector<uint32_t> queue_counts(queue_families.size(), 0);
    for (uint32_t family_index : distinct_families) queue_counts[family_index] = 1;

    const auto reserve = [&](uint32_t p_family, uint32_t p_extra) {
        const uint32_t start = queue_counts[p_family];
        const uint32_t limit = std::min(cd->queue_family_get(device_index, p_family).queueCount, (uint32_t)std::size(queue_priorities));
        queue_counts[p_family] = std::min(start + p_extra, limit);
        return start;
    };
    sdk_graphics_queue_index = reserve(cd->graphics_queue_family, cd->upscalers.extra_graphics_queues());
    sdk_compute_queue_index = reserve(cd->compute_queue_family, cd->upscalers.extra_compute_queues());

    for (uint32_t family_index : distinct_families) {
        VkDeviceQueueCreateInfo create_info{};
        create_info.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        create_info.queueFamilyIndex = family_index;
        create_info.queueCount = queue_counts[family_index];
        create_info.pQueuePriorities = queue_priorities;
        r_queue_create_info.push_back(create_info);
        queue_families[family_index].resize(queue_counts[family_index]);
    }

    return OK;
}

void DeviceDriverVulkan::_query_features(DeviceFeatures& r_features) const
{
    r_features.supported_features2.pNext = &r_features.supported_1_2;
    r_features.supported_1_2.pNext = &r_features.supported_1_1;
    r_features.supported_1_1.pNext = &r_features.supported_1_3;
    r_features.mutable_ext = enabled_device_extension_names.contains(VK_EXT_MUTABLE_DESCRIPTOR_TYPE_EXTENSION_NAME);
    if (r_features.mutable_ext) r_features.supported_1_3.pNext = &r_features.supported_mutable;
    vkGetPhysicalDeviceFeatures2(physical_device, &r_features.supported_features2);
}

Error DeviceDriverVulkan::_require_features(const DeviceFeatures& p_features) const
{
    using enum Error;
    ERR_FAIL_COND_V_MSG(!physical_device_features.shaderStorageImageExtendedFormats, FAILED, "GPU lacks shaderStorageImageExtendedFormats, required for r16f Hi-Z and rg16 G-buffer storage.");

    VkFormatProperties rgb10a2_props{};
    vkGetPhysicalDeviceFormatProperties(physical_device, VK_FORMAT_A2B10G10R10_UNORM_PACK32, &rgb10a2_props);
    ERR_FAIL_COND_V_MSG(!(rgb10a2_props.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT), FAILED, "GPU lacks A2B10G10R10_UNORM storage support, required for G_Albedo.");

    ERR_FAIL_COND_V_MSG(!p_features.supported_1_1.storageBuffer16BitAccess, FAILED, "GPU lacks storageBuffer16BitAccess, required for 16-bit vertex data.");
    ERR_FAIL_COND_V_MSG(!p_features.supported_1_1.shaderDrawParameters, FAILED, "GPU lacks shaderDrawParameters, required for gl_DrawID in indirect draws.");

    ERR_FAIL_COND_V_MSG(!p_features.supported_1_2.descriptorIndexing, FAILED, "GPU lacks descriptorIndexing, required for bindless rendering.");
    ERR_FAIL_COND_V_MSG(!p_features.supported_1_2.runtimeDescriptorArray, FAILED, "GPU lacks runtimeDescriptorArray, required for bindless rendering.");
    ERR_FAIL_COND_V_MSG(!p_features.supported_1_2.descriptorBindingPartiallyBound, FAILED, "GPU lacks descriptorBindingPartiallyBound.");
    ERR_FAIL_COND_V_MSG(!p_features.supported_1_2.descriptorBindingSampledImageUpdateAfterBind, FAILED, "GPU lacks descriptorBindingSampledImageUpdateAfterBind.");
    ERR_FAIL_COND_V_MSG(!p_features.supported_1_2.descriptorBindingStorageImageUpdateAfterBind, FAILED, "GPU lacks descriptorBindingStorageImageUpdateAfterBind.");
    ERR_FAIL_COND_V_MSG(!p_features.supported_1_2.descriptorBindingVariableDescriptorCount, FAILED, "GPU lacks descriptorBindingVariableDescriptorCount.");
    ERR_FAIL_COND_V_MSG(!p_features.supported_1_2.shaderSampledImageArrayNonUniformIndexing, FAILED, "GPU lacks shaderSampledImageArrayNonUniformIndexing.");
    ERR_FAIL_COND_V_MSG(!p_features.supported_1_2.shaderStorageImageArrayNonUniformIndexing, FAILED, "GPU lacks shaderStorageImageArrayNonUniformIndexing.");
    ERR_FAIL_COND_V_MSG(!p_features.supported_1_2.scalarBlockLayout, FAILED, "GPU lacks scalarBlockLayout, required for POD SSBO struct layout.");
    ERR_FAIL_COND_V_MSG(!p_features.supported_1_2.storageBuffer8BitAccess, FAILED, "GPU lacks storageBuffer8BitAccess, required for 8-bit skin data.");
    ERR_FAIL_COND_V_MSG(!p_features.supported_1_2.drawIndirectCount, FAILED, "GPU lacks drawIndirectCount, required for GPU-driven indirect-count draws.");
    ERR_FAIL_COND_V_MSG(!p_features.supported_1_2.vulkanMemoryModel, FAILED, "GPU lacks vulkanMemoryModel, required for single-pass Hi-Z.");
    ERR_FAIL_COND_V_MSG(!p_features.supported_1_2.vulkanMemoryModelDeviceScope, FAILED, "GPU lacks vulkanMemoryModelDeviceScope.");
    ERR_FAIL_COND_V_MSG(!p_features.supported_1_2.shaderFloat16, FAILED, "GPU lacks shaderFloat16, required for 16-bit denoiser math.");
    ERR_FAIL_COND_V_MSG(!p_features.supported_1_2.bufferDeviceAddress, FAILED, "GPU lacks bufferDeviceAddress, required for BDA push constants.");
    ERR_FAIL_COND_V_MSG(!p_features.supported_1_2.separateDepthStencilLayouts, FAILED, "GPU lacks separateDepthStencilLayouts.");
    ERR_FAIL_COND_V_MSG(!p_features.supported_1_2.descriptorBindingUpdateUnusedWhilePending, FAILED, "GPU lacks descriptorBindingUpdateUnusedWhilePending, required to update bindless slots while frames are in flight.");
    ERR_FAIL_COND_V_MSG(physical_device_properties.apiVersion < VK_API_VERSION_1_3, FAILED, "GPU driver lacks Vulkan 1.3.");
    ERR_FAIL_COND_V_MSG(!physical_device_features.shaderInt16, FAILED, "GPU lacks shaderInt16, required for 16-bit vertex math.");
    ERR_FAIL_COND_V_MSG(!physical_device_features.multiDrawIndirect, FAILED, "GPU lacks multiDrawIndirect, required for GPU-driven draws.");
    ERR_FAIL_COND_V_MSG(!physical_device_features.geometryShader, FAILED, "GPU lacks geometryShader, required for gl_PrimitiveID in the visibility buffer.");
    ERR_FAIL_COND_V_MSG(!physical_device_features.fullDrawIndexUint32, FAILED, "GPU lacks fullDrawIndexUint32, required for 32-bit pooled indices.");
    return OK;
}

void* DeviceDriverVulkan::_enable_features(DeviceFeatures& r_features)
{
    void* create_info_next = nullptr;

    device_fault_enabled = false;
    if (enabled_device_extension_names.contains(VK_EXT_DEVICE_FAULT_EXTENSION_NAME)) {
        VkPhysicalDeviceFaultFeaturesEXT fault_supported{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FAULT_FEATURES_EXT };
        VkPhysicalDeviceFeatures2 query{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
        query.pNext = &fault_supported;
        vkGetPhysicalDeviceFeatures2(physical_device, &query);
        if (fault_supported.deviceFault) {
            r_features.fault_features.deviceFault = VK_TRUE;
            r_features.fault_features.pNext = create_info_next;
            create_info_next = &r_features.fault_features;
            device_fault_enabled = true;
        }
    }

    capabilities.compute_derivatives = false;
    if (enabled_device_extension_names.contains(VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME) || enabled_device_extension_names.contains(VK_NV_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME)) {
        VkPhysicalDeviceComputeShaderDerivativesFeaturesKHR derivative_supported{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_FEATURES_KHR };
        VkPhysicalDeviceFeatures2 query{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
        query.pNext = &derivative_supported;
        vkGetPhysicalDeviceFeatures2(physical_device, &query);
        if (derivative_supported.computeDerivativeGroupLinear) {
            r_features.derivative_features.computeDerivativeGroupLinear = VK_TRUE;
            r_features.derivative_features.computeDerivativeGroupQuads = derivative_supported.computeDerivativeGroupQuads;
            r_features.derivative_features.pNext = create_info_next;
            create_info_next = &r_features.derivative_features;
            capabilities.compute_derivatives = true;
        }
    }

    if (capabilities.mesh.mesh_shader) {
        r_features.mesh_features.meshShader = VK_TRUE;
        r_features.mesh_features.taskShader = capabilities.mesh.task_shader;
        r_features.mesh_features.pNext = create_info_next;
        create_info_next = &r_features.mesh_features;
    }

    r_features.features_1_3.dynamicRendering = VK_TRUE;
    r_features.features_1_3.synchronization2 = VK_TRUE;
    r_features.features_1_3.shaderDemoteToHelperInvocation = VK_TRUE;
    r_features.features_1_3.subgroupSizeControl = capabilities.subgroup.size_control;
    r_features.features_1_3.computeFullSubgroups = capabilities.subgroup.compute_full;
    r_features.features_1_3.pNext = create_info_next;
    create_info_next = &r_features.features_1_3;

    r_features.features_1_2.descriptorIndexing = VK_TRUE;
    r_features.features_1_2.shaderFloat16 = VK_TRUE;
    r_features.features_1_2.runtimeDescriptorArray = VK_TRUE;
    r_features.features_1_2.bufferDeviceAddress = VK_TRUE;
    r_features.features_1_2.descriptorBindingPartiallyBound = VK_TRUE;
    r_features.features_1_2.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
    r_features.features_1_2.descriptorBindingStorageImageUpdateAfterBind = VK_TRUE;
    r_features.features_1_2.descriptorBindingVariableDescriptorCount = VK_TRUE;
    r_features.features_1_2.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
    r_features.features_1_2.shaderStorageImageArrayNonUniformIndexing = VK_TRUE;
    r_features.features_1_2.separateDepthStencilLayouts = VK_TRUE;
    r_features.features_1_2.scalarBlockLayout = VK_TRUE;
    r_features.features_1_2.storageBuffer8BitAccess = VK_TRUE;
    r_features.features_1_2.drawIndirectCount = VK_TRUE;
    r_features.features_1_2.vulkanMemoryModel = VK_TRUE;
    r_features.features_1_2.vulkanMemoryModelDeviceScope = VK_TRUE;
    r_features.features_1_2.descriptorBindingUpdateUnusedWhilePending = VK_TRUE;
    r_features.features_1_2.pNext = create_info_next;
    create_info_next = &r_features.features_1_2;

    r_features.features_1_1.storageBuffer16BitAccess = VK_TRUE;
    r_features.features_1_1.shaderDrawParameters = VK_TRUE;
    r_features.features_1_1.pNext = create_info_next;
    create_info_next = &r_features.features_1_1;

    UpscalerSdks::FeatureRequest sdk_request;
    cd->upscalers.device_features(cd->instance, physical_device, sdk_request);
    UpscalerSdks::FeatureRequest sdk_supported;
    sdk_supported.core = r_features.supported_features2.features;
    sdk_supported.v11 = r_features.supported_1_1;
    sdk_supported.v12 = r_features.supported_1_2;
    sdk_supported.v13 = r_features.supported_1_3;
    sdk_supported.mutable_descriptor = r_features.supported_mutable;
    UpscalerSdks::merge_features(sdk_request, sdk_supported, requested_device_features, r_features.features_1_1, r_features.features_1_2, r_features.features_1_3, r_features.mutable_features);
    if (r_features.mutable_ext && r_features.mutable_features.mutableDescriptorType) {
        r_features.mutable_features.pNext = create_info_next;
        create_info_next = &r_features.mutable_features;
    }

    // VkPhysicalDeviceShaderFloat16Int8FeaturesKHR shader_features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES_KHR };
    // shader_features.shaderFloat16 = shader_capabilities.shader_float16_is_supported;
    // shader_features.shaderInt8 = shader_capabilities.shader_int8_is_supported;
    // shader_features.pNext = create_info_next;
    // create_info_next = &shader_features;

    //  VkPhysicalDeviceBufferDeviceAddressFeaturesKHR buffer_device_address_features = {};
    //  if (buffer_device_address_support) {
    //      buffer_device_address_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES_KHR;
    //      buffer_device_address_features.pNext = create_info_next;
    //      buffer_device_address_features.bufferDeviceAddress = buffer_device_address_support;
    //      create_info_next = &buffer_device_address_features;
    //  }

    //  VkPhysicalDeviceVulkanMemoryModelFeaturesKHR vulkan_memory_model_features = {};
    //  if (vulkan_memory_model_support && vulkan_memory_model_device_scope_support) {
    //      vulkan_memory_model_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_MEMORY_MODEL_FEATURES_KHR;
    //      vulkan_memory_model_features.pNext = create_info_next;
    //      vulkan_memory_model_features.vulkanMemoryModel = vulkan_memory_model_support;
    //      vulkan_memory_model_features.vulkanMemoryModelDeviceScope = vulkan_memory_model_device_scope_support;
    //      create_info_next = &vulkan_memory_model_features;
    //  }

    //  VkPhysicalDeviceFragmentShadingRateFeaturesKHR fsr_features = {};
    //  if (fsr_capabilities.pipeline_supported || fsr_capabilities.primitive_supported || fsr_capabilities.attachment_supported) {
    //      fsr_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_FEATURES_KHR;
    //      fsr_features.pNext = create_info_next;
    //      fsr_features.pipelineFragmentShadingRate = fsr_capabilities.pipeline_supported;
    //      fsr_features.primitiveFragmentShadingRate = fsr_capabilities.primitive_supported;
    //      fsr_features.attachmentFragmentShadingRate = fsr_capabilities.attachment_supported;
    //      create_info_next = &fsr_features;
    //  }

    //  VkPhysicalDeviceFragmentDensityMapFeaturesEXT fdm_features = {};
    //  if (fdm_capabilities.attachment_supported || fdm_capabilities.dynamic_attachment_supported || fdm_capabilities.non_subsampled_images_supported) {
    //      fdm_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_DENSITY_MAP_FEATURES_EXT;
    //      fdm_features.pNext = create_info_next;
    //      fdm_features.fragmentDensityMap = fdm_capabilities.attachment_supported;
    //      fdm_features.fragmentDensityMapDynamic = fdm_capabilities.dynamic_attachment_supported;
    //      fdm_features.fragmentDensityMapNonSubsampledImages = fdm_capabilities.non_subsampled_images_supported;
    //      create_info_next = &fdm_features;
    //  }

    //  VkPhysicalDeviceFragmentDensityMapOffsetFeaturesQCOM fdm_offset_features = {};
    //  if (fdm_capabilities.offset_supported) {
    //      fdm_offset_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_DENSITY_MAP_OFFSET_FEATURES_QCOM;
    //      fdm_offset_features.pNext = create_info_next;
    //      fdm_offset_features.fragmentDensityMapOffset = VK_TRUE;
    //      create_info_next = &fdm_offset_features;
    //  }

    //  VkPhysicalDevicePipelineCreationCacheControlFeatures pipeline_cache_control_features = {};
    //  if (pipeline_cache_control_support) {
    //      pipeline_cache_control_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_CREATION_CACHE_CONTROL_FEATURES;
    //      pipeline_cache_control_features.pNext = create_info_next;
    //      pipeline_cache_control_features.pipelineCreationCacheControl = pipeline_cache_control_support;
    //      create_info_next = &pipeline_cache_control_features;
    //  }

    //  VkPhysicalDeviceFaultFeaturesEXT device_fault_features = {};
    //  if (device_fault_support) {
    //      device_fault_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FAULT_FEATURES_EXT;
    //      device_fault_features.pNext = create_info_next;
    //      create_info_next = &device_fault_features;
    //  }

    // #if defined(VK_TRACK_DEVICE_MEMORY)
    //  VkDeviceDeviceMemoryReportCreateInfoEXT memory_report_info = {};
    //  if (device_memory_report_support) {
    //      memory_report_info.sType = VK_STRUCTURE_TYPE_DEVICE_DEVICE_MEMORY_REPORT_CREATE_INFO_EXT;
    //      memory_report_info.pfnUserCallback = ContextDriverVulkan::memory_report_callback;
    //      memory_report_info.pNext = create_info_next;
    //      memory_report_info.flags = 0;
    //      memory_report_info.pUserData = this;

    //      create_info_next = &memory_report_info;
    //  }
    // #endif

    //  VkPhysicalDeviceAccelerationStructureFeaturesKHR acceleration_structure_features = {};
    //  if (acceleration_structure_capabilities.acceleration_structure_support) {
    //      acceleration_structure_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR;
    //      acceleration_structure_features.pNext = create_info_next;
    //      acceleration_structure_features.accelerationStructure = acceleration_structure_capabilities.acceleration_structure_support;
    //      create_info_next = &acceleration_structure_features;
    //  }

    //  VkPhysicalDeviceRayTracingPipelineFeaturesKHR raytracing_pipeline_features = {};
    //  if (raytracing_capabilities.raytracing_pipeline_support) {
    //      raytracing_pipeline_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR;
    //      raytracing_pipeline_features.pNext = create_info_next;
    //      raytracing_pipeline_features.rayTracingPipeline = raytracing_capabilities.raytracing_pipeline_support;
    //      create_info_next = &raytracing_pipeline_features;
    //  }

    //  VkPhysicalDeviceRayTracingValidationFeaturesNV raytracing_validation_features = {};
    //  if (raytracing_capabilities.validation) {
    //      raytracing_validation_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_VALIDATION_FEATURES_NV;
    //      raytracing_validation_features.pNext = create_info_next;
    //      raytracing_validation_features.rayTracingValidation = raytracing_capabilities.validation;
    //      create_info_next = &raytracing_validation_features;
    //  }

    //  VkPhysicalDeviceVulkan11Features vulkan_1_1_features = {};
    //  VkPhysicalDevice16BitStorageFeaturesKHR storage_features = {};
    //  VkPhysicalDeviceMultiviewFeatures multiview_features = {};
    //  const bool enable_1_2_features = physical_device_properties.apiVersion >= VK_API_VERSION_1_2;
    //  if (enable_1_2_features) {
    //      // In Vulkan 1.2 and newer we use a newer struct to enable various features.
    //      vulkan_1_1_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
    //      vulkan_1_1_features.pNext = create_info_next;
    //      vulkan_1_1_features.storageBuffer16BitAccess = storage_buffer_capabilities.storage_buffer_16_bit_access_is_supported;
    //      vulkan_1_1_features.uniformAndStorageBuffer16BitAccess = storage_buffer_capabilities.uniform_and_storage_buffer_16_bit_access_is_supported;
    //      vulkan_1_1_features.storagePushConstant16 = storage_buffer_capabilities.storage_push_constant_16_is_supported;
    //      vulkan_1_1_features.storageInputOutput16 = storage_buffer_capabilities.storage_input_output_16;
    //      vulkan_1_1_features.multiview = multiview_capabilities.is_supported;
    //      vulkan_1_1_features.multiviewGeometryShader = multiview_capabilities.geometry_shader_is_supported;
    //      vulkan_1_1_features.multiviewTessellationShader = multiview_capabilities.tessellation_shader_is_supported;
    //      vulkan_1_1_features.variablePointersStorageBuffer = 0;
    //      vulkan_1_1_features.variablePointers = 0;
    //      vulkan_1_1_features.protectedMemory = 0;
    //      vulkan_1_1_features.samplerYcbcrConversion = 0;
    //      vulkan_1_1_features.shaderDrawParameters = 0;
    //      create_info_next = &vulkan_1_1_features;
    //  } else {
    //      // On Vulkan 1.0 and 1.1 we use our older structs to initialize these features.
    //      storage_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_16BIT_STORAGE_FEATURES_KHR;
    //      storage_features.pNext = create_info_next;
    //      storage_features.storageBuffer16BitAccess = storage_buffer_capabilities.storage_buffer_16_bit_access_is_supported;
    //      storage_features.uniformAndStorageBuffer16BitAccess = storage_buffer_capabilities.uniform_and_storage_buffer_16_bit_access_is_supported;
    //      storage_features.storagePushConstant16 = storage_buffer_capabilities.storage_push_constant_16_is_supported;
    //      storage_features.storageInputOutput16 = storage_buffer_capabilities.storage_input_output_16;
    //      create_info_next = &storage_features;

    //      const bool enable_1_1_features = physical_device_properties.apiVersion >= VK_API_VERSION_1_1;
    //      if (enable_1_1_features) {
    //          multiview_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES;
    //          multiview_features.pNext = create_info_next;
    //          multiview_features.multiview = multiview_capabilities.is_supported;
    //          multiview_features.multiviewGeometryShader = multiview_capabilities.geometry_shader_is_supported;
    //          multiview_features.multiviewTessellationShader = multiview_capabilities.tessellation_shader_is_supported;
    //          create_info_next = &multiview_features;
    //      }
    //  }
    return create_info_next;
}

void DeviceDriverVulkan::_load_mesh_functions()
{
    functions = {};
    if (capabilities.mesh.mesh_shader) {
        functions.CmdDrawMeshTasksEXT = reinterpret_cast<PFN_vkCmdDrawMeshTasksEXT>(vkGetDeviceProcAddr(device, "vkCmdDrawMeshTasksEXT"));
        functions.CmdDrawMeshTasksIndirectEXT = reinterpret_cast<PFN_vkCmdDrawMeshTasksIndirectEXT>(vkGetDeviceProcAddr(device, "vkCmdDrawMeshTasksIndirectEXT"));
        functions.CmdDrawMeshTasksIndirectCountEXT = reinterpret_cast<PFN_vkCmdDrawMeshTasksIndirectCountEXT>(vkGetDeviceProcAddr(device, "vkCmdDrawMeshTasksIndirectCountEXT"));
        if (!functions.CmdDrawMeshTasksEXT || !functions.CmdDrawMeshTasksIndirectEXT || !functions.CmdDrawMeshTasksIndirectCountEXT) {
            log_write("VK_EXT_mesh_shader entry points failed to load, disabling mesh shading.");
            capabilities.mesh = {};
            functions = {};
        }
    }
}

void DeviceDriverVulkan::_load_timestamp_calibration()
{
    timestamp_calibration = false;
    if (enabled_device_extension_names.contains(VK_EXT_CALIBRATED_TIMESTAMPS_EXTENSION_NAME)) {
        const auto get_domains = reinterpret_cast<PFN_vkGetPhysicalDeviceCalibrateableTimeDomainsEXT>(vkGetInstanceProcAddr(cd->instance, "vkGetPhysicalDeviceCalibrateableTimeDomainsEXT"));
        functions.GetCalibratedTimestampsEXT = reinterpret_cast<PFN_vkGetCalibratedTimestampsEXT>(vkGetDeviceProcAddr(device, "vkGetCalibratedTimestampsEXT"));
        uint32_t domain_count = 0;
        if (get_domains && functions.GetCalibratedTimestampsEXT && get_domains(physical_device, &domain_count, nullptr) == VK_SUCCESS && domain_count) {
            std::vector<VkTimeDomainEXT> domains(domain_count);
            get_domains(physical_device, &domain_count, domains.data());
            bool has_device = false;
            bool has_qpc = false;
            for (VkTimeDomainEXT d : domains) {
                has_device |= d == VK_TIME_DOMAIN_DEVICE_EXT;
                has_qpc |= d == VK_TIME_DOMAIN_QUERY_PERFORMANCE_COUNTER_EXT;
            }
            timestamp_calibration = has_device && has_qpc;
        }
        if (!timestamp_calibration) functions.GetCalibratedTimestampsEXT = nullptr;
    }
    log_write("Timestamp calibration (GPU <-> QPC): %s", timestamp_calibration ? "supported" : "unsupported, GPU profiler timeline will be approximate");
}

Error DeviceDriverVulkan::_initialize_device(const std::vector<VkDeviceQueueCreateInfo> &p_queue_create_info)
{
    using enum Error;

    std::vector<const char*> enabled_extension_names;
    enabled_extension_names.reserve(enabled_device_extension_names.size());
    for (const std::string& extension_name : enabled_device_extension_names) {
        enabled_extension_names.push_back(extension_name.c_str());
    }

    DeviceFeatures features;
    _query_features(features);
    if (Error required = _require_features(features); required != OK) return required;
    void* create_info_next = _enable_features(features);

    VkDeviceCreateInfo device_ci{ VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    device_ci.pNext = create_info_next;
    device_ci.queueCreateInfoCount = static_cast<uint32_t>(p_queue_create_info.size());
    device_ci.pQueueCreateInfos = p_queue_create_info.data();
    device_ci.enabledExtensionCount = static_cast<uint32_t>(enabled_extension_names.size());
    device_ci.ppEnabledExtensionNames = enabled_extension_names.data();
    device_ci.pEnabledFeatures = &requested_device_features;

    VkResult err = vkCreateDevice(physical_device, &device_ci, nullptr, &device);
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED,
        "vkCreateDevice failed. Do you have a compatible Vulkan driver installed?");

    for (uint32_t i = 0; i < queue_families.size(); i++) {
        for (uint32_t j = 0; j < queue_families[i].size(); j++) {
            vkGetDeviceQueue(device, i, j, &queue_families[i][j].queue);
        }
    }

    _load_mesh_functions();
    _load_timestamp_calibration();
    return OK;
}

Error DeviceDriverVulkan::initialize(ContextDriverVulkan& r_cd, uint32_t p_device_index, uint32_t p_frame_count)
{
    using enum Error;

    cd = &r_cd;

    device_index = p_device_index;
    driver_device = cd->device_get(device_index);
    physical_device = cd->physical_device_get(device_index);
    frame_count = p_frame_count;

    Error err = _initialize_device_extensions();
    ERR_FAIL_COND_V(err != OK, err);

    _get_device_properties();

    err = _check_device_features();
    ERR_FAIL_COND_V(err != OK, err);

    err = _check_device_capabilities();
    ERR_FAIL_COND_V(err != OK, err);

    std::vector<VkDeviceQueueCreateInfo> queue_create_info;
    err = _add_queue_create_info(queue_create_info);
    ERR_FAIL_COND_V(err != OK, err);

    err = _initialize_device(queue_create_info);
    ERR_FAIL_COND_V(err != OK, err);

    UpscalerSdks::DeviceInfo sdk_info;
    sdk_info.instance = cd->instance;
    sdk_info.physical_device = physical_device;
    sdk_info.device = device;
    sdk_info.graphics_family = cd->graphics_queue_family;
    sdk_info.graphics_index = sdk_graphics_queue_index;
    sdk_info.compute_family = cd->compute_queue_family;
    sdk_info.compute_index = sdk_compute_queue_index;
    sdk_info.compute_derivatives = capabilities.compute_derivatives;
    cd->upscalers.device_created(sdk_info);
    capabilities.upscaling = cd->upscalers.support;
    capabilities.presentation.low_latency = capabilities.presentation.low_latency && capabilities.upscaling.reflex;

    submission.initialize(device, queue_families[cd->graphics_queue_family][0].queue, queue_families[cd->present_queue_family][0].queue);
    cd->upscalers.submission = &submission;

    err = allocator_create();
    ERR_FAIL_COND_V(err != OK, err);

    err = pipeline_cache_create();
    ERR_FAIL_COND_V(err != OK, err);

    err = swapchain_create(&cd->surface);
    ERR_FAIL_COND_V(err != OK, err);

    err = swapchain_resize(frame_count);
    ERR_FAIL_COND_V(err != OK, err);

    err = bindless_heap_create(16384, 4096, 256);
    ERR_FAIL_COND_V(err != OK, err);

    SamplerCreateInfo sampler_ci{};
    sampler_ci.mipmap_mode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler_ci.address_mode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler_ci.name = "default_sampler";
    default_sampler = sampler_create(sampler_ci);

    return OK;
}

void DeviceDriverVulkan::shutdown()
{
    device_wait_idle();
    submission.shutdown();

    sampler_free(default_sampler);

    bindless_heap_free();
    swapchain_free();
    pipeline_cache_free();
    allocator_free();

    if (cd) cd->upscalers.device_destroying();

    if (device) {
        vkDestroyDevice(device, nullptr);
        device = VK_NULL_HANDLE;
    }
}

Error DeviceDriverVulkan::device_wait_idle()
{
    using enum Error;
    VkResult err = VK_SUCCESS;
    if (submission.thread.joinable()) {
        SubmissionThread::Job job;
        job.kind = SubmissionThread::JobKind::WAIT_IDLE;
        job.r_result = &err;
        submission.wait(submission.push(job));
    } else if (device) {
        err = vkDeviceWaitIdle(device);
    }
    ERR_FAIL_COND_V_MSG(err != VK_SUCCESS, FAILED, "Couldn't wait idle for Vulkan device.");
    return OK;
}

void DeviceDriverVulkan::device_fault_report()
{
    if (!device_fault_enabled || device == VK_NULL_HANDLE) {
        log_write("DeviceFault: VK_EXT_device_fault not available on this device.");
        return;
    }
    auto get_fault = (PFN_vkGetDeviceFaultInfoEXT)vkGetDeviceProcAddr(device, "vkGetDeviceFaultInfoEXT");
    if (!get_fault) return;

    VkDeviceFaultCountsEXT counts{ VK_STRUCTURE_TYPE_DEVICE_FAULT_COUNTS_EXT };
    if (get_fault(device, &counts, nullptr) != VK_SUCCESS && counts.addressInfoCount == 0 && counts.vendorInfoCount == 0) {
        log_write("DeviceFault: no fault information reported.");
        return;
    }
    std::vector<VkDeviceFaultAddressInfoEXT> addresses(counts.addressInfoCount);
    std::vector<VkDeviceFaultVendorInfoEXT> vendors(counts.vendorInfoCount);
    counts.vendorBinarySize = 0;
    VkDeviceFaultInfoEXT info{ VK_STRUCTURE_TYPE_DEVICE_FAULT_INFO_EXT };
    info.pAddressInfos = addresses.empty() ? nullptr : addresses.data();
    info.pVendorInfos = vendors.empty() ? nullptr : vendors.data();
    get_fault(device, &counts, &info);

    log_write("DeviceFault: %s", info.description);
    static const char* ADDRESS_TYPES[] = { "NONE", "READ_INVALID", "WRITE_INVALID", "EXECUTE_INVALID", "IP_UNKNOWN", "IP_INVALID", "IP_FAULT" };
    for (uint32_t i = 0; i < counts.addressInfoCount; i++) {
        const VkDeviceFaultAddressInfoEXT& a = addresses[i];
        const char* type = (uint32_t)a.addressType < 7 ? ADDRESS_TYPES[a.addressType] : "?";
        log_write("DeviceFault: address %s 0x%016llx (precision %llu)", type, (unsigned long long)a.reportedAddress, (unsigned long long)a.addressPrecision);
    }
    for (uint32_t i = 0; i < counts.vendorInfoCount; i++) {
        log_write("DeviceFault: vendor '%s' code 0x%llx data 0x%llx", vendors[i].description, (unsigned long long)vendors[i].vendorFaultCode, (unsigned long long)vendors[i].vendorFaultData);
    }
}

/**************/
/**** MISC ****/
/**************/

void DeviceDriverVulkan::set_object_name(VkObjectType p_type, uint64_t p_handle, const char* p_name)
{
    if (!p_name) return;
    auto fn = (PFN_vkSetDebugUtilsObjectNameEXT)vkGetDeviceProcAddr(device, "vkSetDebugUtilsObjectNameEXT");
    if (!fn) return;
    VkDebugUtilsObjectNameInfoEXT info{ VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT };
    info.objectType = p_type;
    info.objectHandle = p_handle;
    info.pObjectName = p_name;
    fn(device, &info);
}

DeviceDriverVulkan::GpuDescription DeviceDriverVulkan::gpu_describe() const
{
    GpuDescription d;

    VkPhysicalDeviceDriverProperties driver_props{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
    VkPhysicalDeviceProperties2 props2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
    props2.pNext = &driver_props;
    vkGetPhysicalDeviceProperties2(physical_device, &props2);

    const VkPhysicalDeviceProperties& p = props2.properties;

    d.name = p.deviceName;
    d.type = vk::to_string(vk::PhysicalDeviceType(p.deviceType));
    d.driver_id = vk::to_string(vk::DriverId(driver_props.driverID));
    d.driver_name = driver_props.driverName;

    char api[32];
    std::snprintf(api, sizeof(api), "%u.%u.%u", VK_API_VERSION_MAJOR(p.apiVersion), VK_API_VERSION_MINOR(p.apiVersion), VK_API_VERSION_PATCH(p.apiVersion));
    d.api_version = api;

    return d;
}

}
