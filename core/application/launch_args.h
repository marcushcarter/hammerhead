#pragma once
#include <filesystem>
#include <vector>

namespace hh {

struct LaunchArgs
{
    bool game = false;
    bool pie = false;
    bool debug = false;
    std::filesystem::path project;
    std::filesystem::path world;

    void parse(const std::vector<std::filesystem::path>& p_args);
};

LaunchArgs& launch_args();

}
