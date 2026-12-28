#include <editor/assets/asset_registry.h>
#include <core/base/strings.h>
#include <core/project/project.h>
#include <algorithm>

namespace hh {

void AssetRegistry::_rebuild()
{
    dirty = false;
    entries.clear();
    by_name.clear();
    if (root.empty()) return;

    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(root, ec); !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const std::filesystem::path& path = it->path();
        const std::filesystem::path ext = path.extension();
        if (ext != ".mesh" && ext != ".texture" && ext != ".material" && ext != ".anim" && ext != ".scene" && ext != ".template" && ext != ".locomotion" && ext != ".particle" && ext != ".human") continue;
        const AssetInfo info = read_asset_info(path);
        if (!info.valid()) continue;
        entries[info.guid] = Entry{ path, Project::asset_path_from(root, path), path.stem().string(), info.type };
    }
    _sort();
}

void AssetRegistry::_sort()
{
    std::unordered_map<Guid, std::string> lowered;
    for (const auto& [guid, entry] : entries) {
        by_name[entry.type].push_back(guid);
        lowered[guid] = str_lowered(entry.name);
    }
    for (auto& [type, guids] : by_name) {
        std::sort(guids.begin(), guids.end(), [&](Guid a, Guid b) {
            const int order = lowered[a].compare(lowered[b]);
            return order ? order < 0 : a.value < b.value;
        });
    }
}

bool AssetRegistry::matches(Guid p_guid, const char* p_search) const
{
    const Entry* e = find(p_guid);
    return e && str_lowered(e->name).find(str_lowered(p_search)) != std::string::npos;
}

std::vector<Guid> AssetRegistry::list(AssetType p_type, const char* p_search) const
{
    const auto it = by_name.find(p_type);
    if (it == by_name.end()) return {};
    std::vector<Guid> out = it->second;
    if (*p_search) std::erase_if(out, [&](Guid g) { return !matches(g, p_search); });
    return out;
}

}
