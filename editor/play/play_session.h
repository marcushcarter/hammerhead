#pragma once
#include <core/base/error.h>
#include <filesystem>
#include <cstdint>

struct SDL_Process;

namespace hh {

struct PlaySession
{
    static constexpr uint32_t STOP_TIMEOUT_MS = 3000;

    void* job = nullptr;
    SDL_Process* process = nullptr;

    bool running = false;
    bool stopping = false;
    bool terminated = false;
    uint64_t stop_deadline_ms = 0;

    bool last_crashed = false;
    int last_exit_code = 0;

    std::filesystem::path root;
    std::filesystem::path pending_root;

    void _on_exit(int p_code);
    void _tie_to_editor(uint32_t p_process_id);
    static std::filesystem::path _normalize_root(const std::filesystem::path& p_project_root);

    Error initialize();
    void shutdown();
    Error launch(const std::filesystem::path& p_project_root, const std::filesystem::path& p_world = {});
    void relaunch(const std::filesystem::path& p_project_root);
    void stop();
    void poll();

    bool is_running_for(const std::filesystem::path& p_project_root) const;
};

}
