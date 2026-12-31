#include <core/assets/human_asset.h>
#include <core/assets/asset_common.h>
#include <core/io/file_io.h>
#include <toml++/toml.hpp>
#include <algorithm>
#include <sstream>
#include <string>
#include <utility>

namespace hh {

Error HumanAsset::load(const std::filesystem::path& p_path)
{
    using enum Error;
    toml::table tbl;
    try { tbl = toml::parse_file(p_path.string()); }
    catch (const toml::parse_error&) { return FAILED; }

    auto asset = tbl["asset"];
    if (asset_type_from_u32((uint32_t)asset["type"].value_or<int64_t>(0)) != AssetType::HUMAN) return FAILED;

    *this = HumanAsset{};
    guid = Guid::from_string(asset["guid"].value_or(std::string{}));
    const toml::node_view<const toml::node> human = std::as_const(tbl)[asset_type_section(AssetType::HUMAN)];
    base = (uint32_t)human["base"].value_or((int64_t)BASE);
    const auto read = [&](const char* p_section, const char* p_key, float& r_value, float p_min, float p_max) { r_value = std::clamp((float)human[p_section][p_key].value_or((double)r_value), p_min, p_max); };
    read("phenotype", "gender", phenotype.gender, 0.0f, 1.0f);
    read("phenotype", "age", phenotype.age, HumanPhenotype::AGE_MIN, HumanPhenotype::AGE_MAX);
    read("phenotype", "muscle", phenotype.muscle, 0.0f, 1.0f);
    read("phenotype", "weight", phenotype.weight, 0.0f, 1.0f);
    read("phenotype", "height", phenotype.height, HumanPhenotype::HEIGHT_MIN, HumanPhenotype::HEIGHT_MAX);
    read("phenotype", "proportions", phenotype.proportions, 0.0f, 1.0f);
    read("body", "chest_size", body.chest_size, 0.0f, 1.0f);
    read("body", "chest_firmness", body.chest_firmness, 0.0f, 1.0f);
    for (size_t i = 0; i < HumanBody::PART_COUNT; i++) read("body", HumanBody::PARTS[i].key, body.parts[i], -1.0f, 1.0f);
    const auto read_color = [](toml::node_view<const toml::node> p_node, glm::vec3& r_color) {
        const toml::array* c = p_node.as_array();
        if (!c || c->size() != 3) return;
        for (int i = 0; i < 3; i++) r_color[i] = std::clamp((float)(*c)[i].value_or((double)r_color[i]), 0.0f, 1.0f);
    };
    read_color(human["eye_color"], eyes.outer_color);
    eyes.inner_color = eyes.outer_color;
    read_color(human["eyes"]["inner_color"], eyes.inner_color);
    read_color(human["eyes"]["outer_color"], eyes.outer_color);
    read_color(human["eyes"]["white_color"], eyes.white_color);
    eyes.pattern = (uint32_t)std::clamp<int64_t>(human["eyes"]["pattern"].value_or((int64_t)eyes.pattern), 0, HumanEyes::PATTERN_COUNT - 1);
    read("eyes", "blend", eyes.blend, 0.0f, 1.0f);
    read("eyes", "iris_size", eyes.iris_size, HumanEyes::IRIS_MIN, HumanEyes::IRIS_MAX);
    read("eyes", "ring", eyes.ring, 0.0f, 1.0f);
    read("eyes", "ring_softness", eyes.ring_softness, 0.0f, 1.0f);
    read("eyes", "pupil_size", eyes.pupil_size, HumanEyes::PUPIL_MIN, HumanEyes::PUPIL_MAX);
    read("eyes", "veins", eyes.veins, 0.0f, 1.0f);
    return OK;
}

Error HumanAsset::save(const std::filesystem::path& p_path) const
{
    using enum Error;
    const auto color = [](const glm::vec3& p_color) { return toml::array{ (double)p_color.x, (double)p_color.y, (double)p_color.z }; };
    toml::table shape{ { "chest_size", (double)body.chest_size }, { "chest_firmness", (double)body.chest_firmness } };
    for (size_t i = 0; i < HumanBody::PART_COUNT; i++) shape.insert_or_assign(HumanBody::PARTS[i].key, (double)body.parts[i]);
    toml::table tbl {
        { "asset", toml::table{
            { "version", (int64_t)ASSET_VERSION },
            { "guid", guid.to_string() },
            { "type", (int64_t)AssetType::HUMAN } }},
        { std::string(asset_type_section(AssetType::HUMAN)), toml::table{
            { "base", (int64_t)base },
            { "eyes", toml::table{
                { "pattern", (int64_t)eyes.pattern },
                { "inner_color", color(eyes.inner_color) },
                { "outer_color", color(eyes.outer_color) },
                { "blend", (double)eyes.blend },
                { "iris_size", (double)eyes.iris_size },
                { "ring", (double)eyes.ring },
                { "ring_softness", (double)eyes.ring_softness },
                { "pupil_size", (double)eyes.pupil_size },
                { "white_color", color(eyes.white_color) },
                { "veins", (double)eyes.veins } } },
            { "phenotype", toml::table{
                { "gender", (double)phenotype.gender },
                { "age", (double)phenotype.age },
                { "muscle", (double)phenotype.muscle },
                { "weight", (double)phenotype.weight },
                { "height", (double)phenotype.height },
                { "proportions", (double)phenotype.proportions } } },
            { "body", std::move(shape) } }},
    };
    std::ostringstream ss;
    ss << tbl;
    return write_file_atomic(p_path, ss.str()) ? OK : FAILED;
}

}
