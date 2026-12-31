#pragma once
#include <core/base/error.h>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace hh {

inline std::string path_to_utf8(const std::filesystem::path& p_path)
{
    const std::u8string text = p_path.u8string();
    return std::string(text.begin(), text.end());
}

inline std::filesystem::path path_from_utf8(std::string_view p_text)
{
    return std::filesystem::path(std::u8string(p_text.begin(), p_text.end()));
}

struct Paths
{
    static std::filesystem::path local_data(std::wstring_view p_subpath = {});
    static std::filesystem::path roaming_data(std::wstring_view p_subpath = {});

    static std::filesystem::path pipeline_cache();

    static std::filesystem::path screenshots();
    static std::filesystem::path logs();

    static std::filesystem::path executable();
    static std::filesystem::path executable_dir();

    static void reveal_in_explorer(const std::filesystem::path& p_path);

    static void move(const std::filesystem::path& p_src, const std::filesystem::path& p_dst);
    static void rename(const std::filesystem::path& p_path, std::string_view p_new_stem);
    static void remove_to_recycle(const std::filesystem::path& p_src);

    static bool is_under(const std::filesystem::path& p_path, const std::filesystem::path& p_base);
};

}
