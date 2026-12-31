#pragma once
#include <SDL3/SDL_process.h>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace hh::drivers {

struct SDLProcess
{
    static SDL_Process* start(const std::vector<std::string>& p_args, const std::filesystem::path& p_directory, SDL_ProcessIO p_input, SDL_ProcessIO p_output);
    static bool run(const std::vector<std::string>& p_args, const std::filesystem::path& p_directory, std::string_view p_input, std::string& r_output, int& r_code);
};

}
