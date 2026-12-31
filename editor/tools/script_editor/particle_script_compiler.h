#pragma once
#include <core/assets/guid.h>
#include <core/assets/particle_asset.h>
#include <core/assets/particle_program.h>
#include <cstdint>
#include <filesystem>
#include <future>
#include <string>
#include <unordered_map>
#include <vector>

namespace hh {

struct EditorContext;

struct ParticleScriptCompiler
{
    struct Message {
        uint32_t line = 0;
        std::string text;
        bool warning = false;
    };

    struct Result {
        ParticleProgram program;
        std::vector<Message> messages;
        bool ok = false;
    };

    struct State {
        ParticleAsset asset;
        uint64_t hash = 0;
        uint64_t failed_hash = 0;
        uint64_t checked_hash = 0;
        ParticleProgram checked;
        bool wanted = false;
        std::vector<Message> messages;
        std::future<Result> job;
    };

    std::unordered_map<Guid, State> states;

    static bool _run(const std::vector<std::wstring>& p_args, const std::filesystem::path& p_directory, std::string& r_output);
    static bool _stage(const wchar_t* p_define, const wchar_t* p_output, const std::filesystem::path& p_directory, std::vector<uint32_t>& r_spirv, Result& r_result);
    static void _parse(const std::string& p_output, bool p_failed, std::vector<Message>& r_messages);
    static Result compile(const std::string& p_code);

    static bool _write(EditorContext& ctx, const ParticleAsset& p_asset, const ParticleProgram& p_program);
    void request(EditorContext& ctx, const ParticleAsset& p_asset);
    void check(EditorContext& ctx, Guid p_guid, const std::string& p_code);
    void _install(EditorContext& ctx, State& r_state, const ParticleProgram& p_program);
    void tick(EditorContext& ctx);
    void release() { states.clear(); }
    bool compiling(Guid p_guid) const;
    bool failed(Guid p_guid) const;
    const std::vector<Message>* messages(Guid p_guid) const;
    const char* status(const EditorContext& ctx, Guid p_guid, const std::string& p_code) const;
};

}
