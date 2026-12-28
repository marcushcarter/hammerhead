#pragma once
#include <core/assets/guid.h>
#include <core/assets/human.h>
#include <core/assets/material.h>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace hh {

struct EditorContext;
struct Project;
struct RenderResources;

struct HumanLibrary
{
    enum class State : uint8_t { PENDING, READY, FAILED };
    enum class Cook : uint8_t { CURRENT, COOKED, FAILED };

    std::unordered_map<Guid, State> states;

    static std::vector<Guid> slots(Guid p_human);
    static std::vector<Material> materials(const HumanAsset& p_asset);
    static void set_materials(RenderResources& r_resources, const HumanAsset& p_asset);
    static bool cooked(const Project& p_project, Guid p_human);
    static Cook cook(const Project& p_project, const HumanAsset& p_asset);
    static void unload(RenderResources& r_resources, Guid p_human);

    State state(Guid p_human) const;
    void reset() { states.clear(); }
    void tick(EditorContext& ctx);
    State _load(EditorContext& ctx, const HumanAsset& p_asset);
};

}
