#include <editor/tools/script_editor/particle_script_compiler.h>
#include <core/io/file_io.h>
#include <core/project/project.h>
#include <core/rendering/renderer.h>
#include <editor/application/editor_context.h>
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace hh {

bool ParticleScriptCompiler::_run(const std::vector<std::wstring>& p_args, const std::filesystem::path& p_directory, std::string& r_output)
{
    SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
    HANDLE out_read = nullptr;
    HANDLE out_write = nullptr;
    if (!CreatePipe(&out_read, &out_write, &sa, 0)) return false;
    SetHandleInformation(out_read, HANDLE_FLAG_INHERIT, 0);

    const std::filesystem::path compiler = APP_GLSLC;
    std::wstring cmd = L"\"" + compiler.wstring() + L"\"";
    for (const std::wstring& a : p_args) cmd += L" \"" + a + L"\"";

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = out_write;
    si.hStdError = out_write;
    PROCESS_INFORMATION pi{};
    const BOOL created = CreateProcessW(compiler.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, p_directory.c_str(), &si, &pi);
    CloseHandle(out_write);
    if (!created) {
        CloseHandle(out_read);
        r_output = "Couldn't start the shader compiler at " APP_GLSLC;
        return false;
    }

    char buffer[4096];
    DWORD read = 0;
    while (ReadFile(out_read, buffer, (DWORD)sizeof(buffer), &read, nullptr) && read) r_output.append(buffer, read);
    CloseHandle(out_read);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return code == 0;
}

void ParticleScriptCompiler::_parse(const std::string& p_output, bool p_failed, std::vector<Message>& r_messages)
{
    std::istringstream in(p_output);
    std::string line;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line.find(" generated.") != std::string::npos) continue;
        if (line.find("'spawn' : no matching") != std::string::npos) {
            r_messages.push_back({ 0, "Missing: void spawn(inout Particle p)" });
            continue;
        }
        if (line.find("'update' : no matching") != std::string::npos) {
            r_messages.push_back({ 0, "Missing: void update(inout Particle p, float dt)" });
            continue;
        }
        const std::string tag = "script.glsl:";
        const size_t at = line.find(tag);
        const bool own = at != std::string::npos && (at == 0 || line[at - 1] == '/' || line[at - 1] == '\\');
        if (!own) {
            if (p_failed) r_messages.push_back({ 0, line });
            continue;
        }
        char* end = nullptr;
        const uint32_t number = (uint32_t)std::strtoul(line.c_str() + at + tag.size(), &end, 10);
        std::string text = end;
        if (text.starts_with(": ")) text.erase(0, 2);
        if (text.starts_with("error: ")) text.erase(0, 7);
        const bool warning = text.starts_with("warning: ");
        if (warning) text.erase(0, 9);
        if (text.starts_with("'' : ")) text.erase(0, 5);
        text.erase(0, text.find_first_not_of(' '));
        if (text.find("expecting COMMA or SEMICOLON") != std::string::npos) text = "Missing ; before this";
        const auto same = [&](const Message& m) { return m.line == number && m.warning == warning; };
        if (std::none_of(r_messages.begin(), r_messages.end(), same)) r_messages.push_back({ number, text, warning });
    }
    const auto is_error = [](const Message& m) { return !m.warning; };
    if (p_failed && std::none_of(r_messages.begin(), r_messages.end(), is_error)) r_messages.push_back({ 0, "The shader compiler failed without a message" });
}

bool ParticleScriptCompiler::_stage(const wchar_t* p_define, const wchar_t* p_output, const std::filesystem::path& p_directory, std::vector<uint32_t>& r_spirv, Result& r_result)
{
    const std::filesystem::path shaders = APP_SHADER_DIR;
    const std::vector<std::wstring> args = {
        L"--target-env=vulkan1.3", L"-O0", L"-fshader-stage=compute", p_define,
        L"-I", shaders.wstring(), L"-I", L".", L"-o", p_output,
        (shaders / "simulation/particles/particle_script.glsl").wstring(),
    };
    std::string output;
    const bool compiled = _run(args, p_directory, output);
    _parse(output, !compiled, r_result.messages);
    if (!compiled) return false;

    std::ifstream in(p_directory / p_output, std::ios::binary | std::ios::ate);
    const std::streamoff size = in ? (std::streamoff)in.tellg() : 0;
    if (size > 0 && size % (std::streamoff)sizeof(uint32_t) == 0) {
        r_spirv.resize((size_t)size / sizeof(uint32_t));
        in.seekg(0);
        in.read(reinterpret_cast<char*>(r_spirv.data()), size);
        if (in) return true;
    }
    r_result.messages.push_back({ 0, "Couldn't read the compiled shader" });
    return false;
}

ParticleScriptCompiler::Result ParticleScriptCompiler::compile(const std::string& p_code)
{
    static std::atomic<uint32_t> next{ 0 };
    Result result;
    result.program.source_hash = ParticleProgram::hash(p_code);
    std::error_code ec;
    const std::filesystem::path directory = std::filesystem::temp_directory_path(ec) / ("hammerhead_script_" + std::to_string(GetCurrentProcessId()) + "_" + std::to_string(next++));
    std::filesystem::create_directories(directory, ec);
    if (!write_file_atomic(directory / "script.glsl", p_code + "\n")) {
        result.messages.push_back({ 0, "Couldn't write a temporary file" });
        return result;
    }
    result.ok = _stage(L"-DPARTICLE_SPAWN", L"spawn.spv", directory, result.program.spawn, result)
        && _stage(L"-DPARTICLE_UPDATE", L"update.spv", directory, result.program.update, result);
    std::filesystem::remove_all(directory, ec);
    return result;
}

bool ParticleScriptCompiler::_write(EditorContext& ctx, const ParticleAsset& p_asset, const ParticleProgram& p_program)
{
    const std::filesystem::path bin = ctx.project->content_path(p_asset.guid);
    if (p_asset.cooked_current(bin, p_program) || p_asset.save_cooked(bin, p_program) == Error::OK) return true;
    log_write("Particle: couldn't write '%s'.", bin.string().c_str());
    return false;
}

void ParticleScriptCompiler::request(EditorContext& ctx, const ParticleAsset& p_asset)
{
    if (!ctx.renderer || !ctx.project) return;
    ParticleProgramCache& programs = ctx.renderer->resources.particle_programs;
    State& state = states[p_asset.guid];
    state.asset = p_asset;
    state.hash = ParticleProgram::hash(p_asset.code);
    if (p_asset.code.empty()) programs.unload(p_asset.guid);
    const ParticleProgramCache::Entry* entry = programs.find(p_asset.guid);
    const ParticleProgram program = entry ? entry->program : ParticleProgram{};
    _write(ctx, p_asset, program);
    state.wanted = false;
    if (program.matches(p_asset.code)) {
        if (p_asset.code.empty() || state.checked_hash != state.hash) state.messages.clear();
        state.failed_hash = 0;
        return;
    }
    if (state.failed_hash == state.hash) return;
    if (state.checked.matches(p_asset.code)) {
        _install(ctx, state, state.checked);
        return;
    }
    state.wanted = true;
    if (state.job.valid()) return;
    state.job = std::async(std::launch::async, [code = p_asset.code] { return compile(code); });
}

void ParticleScriptCompiler::check(EditorContext& ctx, Guid p_guid, const std::string& p_code)
{
    if (!ctx.renderer || p_code.empty()) return;
    State& state = states[p_guid];
    const uint64_t hash = ParticleProgram::hash(p_code);
    if (state.job.valid() || state.checked_hash == hash) return;
    const ParticleProgramCache::Entry* entry = ctx.renderer->resources.particle_programs.find(p_guid);
    if (entry && entry->program.matches(p_code)) {
        state.messages.clear();
        state.failed_hash = 0;
        state.checked_hash = hash;
        return;
    }
    state.job = std::async(std::launch::async, [code = p_code] { return compile(code); });
}

void ParticleScriptCompiler::_install(EditorContext& ctx, State& r_state, const ParticleProgram& p_program)
{
    if (!_write(ctx, r_state.asset, p_program)) r_state.messages.push_back({ 0, "Couldn't write the compiled script into the project" });
    ctx.renderer->resources.particle_programs.set(r_state.asset.guid, ParticleProgram(p_program));
}

void ParticleScriptCompiler::tick(EditorContext& ctx)
{
    if (!ctx.renderer || !ctx.project) return;
    for (auto& [guid, state] : states) {
        if (!state.job.valid() || state.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) continue;
        Result result = state.job.get();
        if (state.wanted && result.program.source_hash != state.hash) {
            const ParticleAsset asset = state.asset;
            request(ctx, asset);
            continue;
        }
        const uint64_t hash = result.program.source_hash;
        state.failed_hash = result.ok ? 0 : hash;
        state.checked_hash = hash;
        state.messages = std::move(result.messages);
        state.checked = result.ok ? std::move(result.program) : ParticleProgram{};
        if (state.wanted && result.ok) _install(ctx, state, state.checked);
        state.wanted = false;
    }
}

bool ParticleScriptCompiler::compiling(Guid p_guid) const
{
    const auto it = states.find(p_guid);
    return it != states.end() && it->second.job.valid();
}

bool ParticleScriptCompiler::failed(Guid p_guid) const
{
    const auto it = states.find(p_guid);
    return it != states.end() && it->second.failed_hash != 0;
}

const std::vector<ParticleScriptCompiler::Message>* ParticleScriptCompiler::messages(Guid p_guid) const
{
    const auto it = states.find(p_guid);
    return it == states.end() || it->second.messages.empty() ? nullptr : &it->second.messages;
}

const char* ParticleScriptCompiler::status(const EditorContext& ctx, Guid p_guid, const std::string& p_code) const
{
    if (p_code.empty()) return "Built-in leaf motion";
    const auto it = states.find(p_guid);
    if (compiling(p_guid)) return it->second.wanted ? "Compiling..." : "Checking...";
    const uint64_t hash = ParticleProgram::hash(p_code);
    if (it != states.end() && it->second.failed_hash == hash) return "Has errors";
    const ParticleProgramCache::Entry* entry = ctx.renderer ? ctx.renderer->resources.particle_programs.find(p_guid) : nullptr;
    if (entry && entry->program.source_hash == hash) return "Compiled";
    return it != states.end() && it->second.checked_hash == hash ? "No errors, save to apply" : "Compiles on save";
}

}
