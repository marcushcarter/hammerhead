#pragma once
#include <core/assets/asset_common.h>
#include <core/assets/guid.h>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace hh {

struct AssetRegistry
{
    struct Entry {
        std::filesystem::path path;
        std::string asset_path;
        std::string name;
        AssetType type = AssetType::NONE;
    };

    std::unordered_map<Guid, Entry> entries;
    std::unordered_map<AssetType, std::vector<Guid>> by_name;
    std::filesystem::path root;
    bool dirty = false;

    void open(const std::filesystem::path& p_root) { root = p_root; dirty = true; }
    void close() { entries.clear(); by_name.clear(); root.clear(); dirty = false; }
    void request_rebuild() { dirty = true; }
    void tick() { if (dirty) _rebuild(); }

    const Entry* find(Guid p_guid) const {
        auto it = entries.find(p_guid);
        return it == entries.end() ? nullptr : &it->second;
    }

    std::vector<Guid> list(AssetType p_type, const char* p_search) const;
    bool matches(Guid p_guid, const char* p_search) const;
    void _sort();
    void _rebuild();
};

}
