#pragma once
#include <filesystem>
#include <vector>

namespace hh::drivers {

struct SDLDialogs
{
    enum class SaveChoice { SAVE, DISCARD, CANCEL };

    struct Filter {
        const char* name = nullptr;
        const char* extensions = nullptr;
    };

    static std::filesystem::path save_file(const std::vector<Filter>& p_filters);
    static std::filesystem::path open_file(const std::vector<Filter>& p_filters);
    static std::vector<std::filesystem::path> open_files(const std::vector<Filter>& p_filters);

    static std::filesystem::path open_folder(const wchar_t* p_title);

    static void warning(const wchar_t* p_title, const wchar_t* p_heading, const wchar_t* p_body);
    static bool confirm(const wchar_t* p_title, const wchar_t* p_heading, const wchar_t* p_body);
    static bool ask(const wchar_t* p_title, const wchar_t* p_heading, const wchar_t* p_body, const wchar_t* p_accept, const wchar_t* p_decline);
    static SaveChoice ask_save(const wchar_t* p_title, const wchar_t* p_heading, const wchar_t* p_body, const wchar_t* p_save);
};

}
