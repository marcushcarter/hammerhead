#include <editor/play/play_session.h>
#include <core/application/launch_args.h>
#include <core/io/path.h>
#include <drivers/sdl/process_sdl.h>
#include <SDL3/SDL_timer.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include <string>
#include <vector>

namespace hh {

Error PlaySession::initialize()
{
    using enum Error;
#ifdef _WIN32
    HANDLE j = CreateJobObjectW(nullptr, nullptr);
    ERR_FAIL_COND_V_MSG(!j, FAILED, "PlaySession: CreateJobObject failed.");

    JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
    jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION;
    if (!SetInformationJobObject(j, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli))) {
        log_write("PlaySession: SetInformationJobObject failed (%lu).", GetLastError());
        CloseHandle(j);
        return FAILED;
    }

    job = j;
#endif
    return OK;
}

void PlaySession::shutdown()
{
    if (process) {
        if (running) SDL_KillProcess(process, true);
        SDL_DestroyProcess(process);
        process = nullptr;
    }
    running = false;
    stopping = false;
#ifdef _WIN32
    if (job) CloseHandle((HANDLE)job);
    job = nullptr;
#endif
}

void PlaySession::_tie_to_editor(uint32_t p_process_id)
{
#ifdef _WIN32
    AllowSetForegroundWindow(p_process_id);
    HANDLE game = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, p_process_id);
    if (!game || !AssignProcessToJobObject((HANDLE)job, game)) log_write("PlaySession: AssignProcessToJobObject failed (%lu); game will not close with the editor.", GetLastError());
    if (game) CloseHandle(game);
#else
    (void)p_process_id;
#endif
}

void PlaySession::_on_exit(int p_code)
{
    last_exit_code = p_code;
    last_crashed = !terminated && p_code != 0;

    if (terminated) log_write("Play: game terminated.");
    else if (p_code == 0) log_write("Play: game exited.");
    else if (p_code < 0) log_write("Play: game crashed (0x%08X). Editor unaffected.", (uint32_t)p_code);
    else log_write("Play: game exited with error code %d (see its crash log). Editor unaffected.", p_code);

    SDL_DestroyProcess(process);
    process = nullptr;
    root.clear();
    running = false;
    stopping = false;
    terminated = false;
}

Error PlaySession::launch(const std::filesystem::path& p_project_root, const std::filesystem::path& p_world)
{
    using enum Error;
    if (running) return OK;
    ERR_FAIL_COND_V_MSG(p_project_root.empty(), FAILED, "PlaySession: no project loaded.");

    const std::filesystem::path exe = Paths::executable();
    ERR_FAIL_COND_V_MSG(exe.empty(), FAILED, "PlaySession: couldn't find the editor's own executable.");
    const std::filesystem::path v_root = _normalize_root(p_project_root);

    std::vector<std::string> args = { path_to_utf8(exe), "--game", "--pie", "--project", path_to_utf8(v_root) };
    if (launch_args().debug) args.push_back("--debug");
    if (!p_world.empty()) args.insert(args.end(), { "--world", path_to_utf8(p_world) });

    process = drivers::SDLProcess::start(args, {}, SDL_PROCESS_STDIO_NULL, SDL_PROCESS_STDIO_INHERITED);
    if (!process) {
        log_write("PlaySession: couldn't start the game (%s).", SDL_GetError());
        return FAILED;
    }
    const uint32_t process_id = (uint32_t)SDL_GetNumberProperty(SDL_GetProcessProperties(process), SDL_PROP_PROCESS_PID_NUMBER, 0);
    _tie_to_editor(process_id);

    this->root = v_root;
    running = true;
    stopping = false;
    terminated = false;
    stop_deadline_ms = 0;

    log_write("Play: launched game (pid %u) for '%s'.", process_id, root.string().c_str());
    return OK;
}

void PlaySession::relaunch(const std::filesystem::path& p_project_root)
{
    if (!running) {
        launch(p_project_root);
        return;
    }
    pending_root = p_project_root;
    stop();
}

void PlaySession::stop()
{
    if (!running) return;

    if (stopping) {
        terminated = true;
        SDL_KillProcess(process, true);
        return;
    }

    SDL_KillProcess(process, false);
    stopping = true;
    stop_deadline_ms = SDL_GetTicks() + STOP_TIMEOUT_MS;
}

void PlaySession::poll()
{
    if (!running) {
        if (!pending_root.empty()) {
            const std::filesystem::path next = pending_root;
            pending_root.clear();
            launch(next);
        }
        return;
    }

    if (SDL_WaitProcess(process, false, nullptr)) {
        int code = 0;
        SDL_WaitProcess(process, false, &code);
        _on_exit(code);
        return;
    }

    if (stopping && !terminated && SDL_GetTicks() >= stop_deadline_ms) {
        log_write("Play: game did not close within %u ms, terminating.", STOP_TIMEOUT_MS);
        terminated = true;
        SDL_KillProcess(process, true);
    }
}

bool PlaySession::is_running_for(const std::filesystem::path& p_project_root) const
{
    return running && root == _normalize_root(p_project_root);
}

std::filesystem::path PlaySession::_normalize_root(const std::filesystem::path& p_project_root)
{
    std::filesystem::path r = p_project_root.lexically_normal();
    if (!r.has_filename()) r = r.parent_path();
    return r;
}

}
