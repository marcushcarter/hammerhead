#pragma once
#include <core/assets/guid.h>
#include <core/assets/human.h>
#include <core/assets/material.h>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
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

    struct Build {
        static constexpr uint32_t MAX_TRIES = 300;

        HumanAsset asset;
        std::filesystem::path bin;
        std::atomic<State> state{ State::PENDING };
        uint32_t tries = 0;
    };

    std::unordered_map<Guid, State> states;
    std::unordered_map<Guid, HumanAsset> _queue;
    std::shared_ptr<Build> _build;
    bool _textures_current = false;

    static std::vector<Guid> slots(Guid p_human);
    static std::vector<Material> materials(const HumanAsset& p_asset);
    static void set_materials(RenderResources& r_resources, const HumanAsset& p_asset);
    static bool cooked(const Project& p_project, const HumanAsset& p_asset);
    static Cook cook(const Project& p_project, const HumanAsset& p_asset, bool p_textures = true);
    inline static std::atomic<bool> stop = false;

    static bool _cook_textures(const Project& p_project, bool& r_changed);
    static bool _cook_materials(const Project& p_project, const HumanAsset& p_asset, bool& r_changed);
    static bool _cook_mesh(const std::filesystem::path& p_bin, const HumanAsset& p_asset);
    static void unload(RenderResources& r_resources, Guid p_human);

    State state(Guid p_human) const;
    Cook save(EditorContext& ctx, const HumanAsset& p_asset);
    void reset();
    void tick(EditorContext& ctx);
    State _load(EditorContext& ctx, const HumanAsset& p_asset, bool p_replaced = false);
    void _tick_build(EditorContext& ctx);
};

}
