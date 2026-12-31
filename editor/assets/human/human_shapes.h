#pragma once
#include <core/assets/human_asset.h>
#include <core/assets/mesh.h>
#include <core/assets/skeleton.h>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace hh {

struct HumanShape
{
    std::vector<float> weights;
    vec3 shift = vec3(0.0f);
    float size = 0.0f;
};

struct HumanShapes
{
    static constexpr uint32_t MAGIC = 0x48505348u;
    static constexpr uint32_t VERSION = 2;
    static constexpr uint32_t CORNERS = 144;
    static constexpr uint32_t CHEST_CORNERS = 144;
    static constexpr uint32_t HEAD_MORPHS = 4;
    static constexpr float HEAD_UNIT = 0.5f;
    static constexpr uint32_t ON_HEAD = UINT32_MAX;

    uint32_t count = 0;
    uint32_t dense = 0;
    uint32_t chest_count = 0;
    uint32_t points = 0;
    vec3 pivot = vec3(0.0f);
    float top = 0.0f;
    std::vector<float> corners;
    std::vector<float> chest;
    std::vector<vec4> head;
    std::vector<vec3> joint_moves;
    std::vector<vec3> base;
    std::vector<std::string> joints;
    std::vector<vec3> moves;
    std::vector<float> rest;

    static const HumanShapes& get();
    static uint32_t hash(const HumanAsset& p_asset);
    bool valid() const { return count > 0; }
    HumanShape shape(const HumanAsset& p_asset) const;
    vec3 head_point(const HumanShape& p_shape, vec3 p_point) const { return p_point + p_shape.shift + p_shape.size * (p_point - pivot); }
    void move_rig(const HumanShape& p_shape, MeshRig& r_rig, Skeleton& r_skeleton) const;
    void morphs(const HumanShape& p_shape, std::vector<float>& r_weights) const;
    bool build(const HumanAsset& p_asset, const std::filesystem::path& p_bin) const;
    bool build_preview() const;

    bool _load();
    std::vector<float> _weights(const HumanAsset& p_asset) const;
    std::vector<vec3> _points(const std::vector<float>& p_weights) const;
    std::vector<uint32_t> _match(const MeshData& p_mesh) const;
};

}
