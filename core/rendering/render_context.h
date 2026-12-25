#pragma once

namespace hh {

struct RenderGraph;
struct FrameData;
struct ViewCache;
struct TextureCache;
struct GeometryPool;
struct TerrainCache;
struct MaterialCache;
struct MeshSlotCache;
struct ProfilingSettings;
namespace drivers { struct DeviceDriverVulkan; struct ImGuiDriver; }

struct RenderContext
{
    drivers::DeviceDriverVulkan* dd = nullptr;
    drivers::ImGuiDriver* imgui = nullptr;
    RenderGraph* graph = nullptr;
    TextureCache* textures = nullptr;
    GeometryPool* geometry = nullptr;
    TerrainCache* terrain = nullptr;
    FrameData* frame = nullptr;
    ViewCache* view_cache = nullptr;
    const MaterialCache* materials = nullptr;
    const MeshSlotCache* mesh_slots = nullptr;
    const ProfilingSettings* profiling = nullptr;
};

}
