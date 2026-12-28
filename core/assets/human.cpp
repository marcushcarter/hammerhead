#include <core/assets/human.h>
#include <core/assets/asset_common.h>
#include <core/io/file_io.h>
#include <toml++/toml.hpp>
#include <sstream>
#include <string>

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
    base = (uint32_t)tbl[asset_type_section(AssetType::HUMAN)]["base"].value_or((int64_t)BASE);
    return OK;
}

Error HumanAsset::save(const std::filesystem::path& p_path) const
{
    using enum Error;
    toml::table tbl {
        { "asset", toml::table{
            { "version", (int64_t)ASSET_VERSION },
            { "guid", guid.to_string() },
            { "type", (int64_t)AssetType::HUMAN } }},
        { std::string(asset_type_section(AssetType::HUMAN)), toml::table{
            { "base", (int64_t)base } }},
    };
    std::ostringstream ss;
    ss << tbl;
    return write_file_atomic(p_path, ss.str()) ? OK : FAILED;
}

}
