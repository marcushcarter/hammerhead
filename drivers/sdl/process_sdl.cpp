#include <drivers/sdl/process_sdl.h>
#include <core/io/path.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <mutex>

namespace hh::drivers {

static constexpr size_t INPUT_CHUNK = 1024;

SDL_Process* SDLProcess::start(const std::vector<std::string>& p_args, const std::filesystem::path& p_directory, SDL_ProcessIO p_input, SDL_ProcessIO p_output)
{
    static std::mutex mutex;
    std::vector<const char*> args;
    for (const std::string& a : p_args) args.push_back(a.c_str());
    args.push_back(nullptr);

    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, args.data());
    if (!p_directory.empty()) SDL_SetStringProperty(props, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, path_to_utf8(p_directory).c_str());
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, p_input);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, p_output);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
#ifdef _WIN32
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
#endif
    std::lock_guard lock(mutex);
    SDL_Process* process = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    return process;
}

bool SDLProcess::run(const std::vector<std::string>& p_args, const std::filesystem::path& p_directory, std::string_view p_input, std::string& r_output, int& r_code)
{
    SDL_Process* process = start(p_args, p_directory, p_input.empty() ? SDL_PROCESS_STDIO_NULL : SDL_PROCESS_STDIO_APP, SDL_PROCESS_STDIO_APP);
    if (!process) return false;

    if (SDL_IOStream* in = SDL_GetProcessInput(process)) {
        for (size_t done = 0; done < p_input.size();) {
            const size_t written = SDL_WriteIO(in, p_input.data() + done, std::min(INPUT_CHUNK, p_input.size() - done));
            done += written;
            if (written) continue;
            if (SDL_GetIOStatus(in) != SDL_IO_STATUS_NOT_READY) break;
            SDL_Delay(1);
        }
        SDL_CloseIO(in);
    }

    size_t size = 0;
    if (void* data = SDL_ReadProcess(process, &size, nullptr)) {
        r_output.append(static_cast<const char*>(data), size);
        SDL_free(data);
    }
    SDL_WaitProcess(process, true, nullptr);
    SDL_WaitProcess(process, true, &r_code);
    SDL_DestroyProcess(process);
    return true;
}

}
