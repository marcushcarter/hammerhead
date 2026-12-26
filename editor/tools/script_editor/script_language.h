#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace hh {

enum class ScriptTokenKind : uint8_t { TEXT, KEYWORD, TYPE, NUMBER, COMMENT, PREPROCESSOR, HELPER, BUILTIN };

struct ScriptToken
{
    uint32_t begin = 0;
    uint32_t end = 0;
    ScriptTokenKind kind = ScriptTokenKind::TEXT;
};

struct ScriptSymbol
{
    std::string name;
    std::string detail;
    std::string type;
    ScriptTokenKind kind = ScriptTokenKind::TEXT;
    bool function = false;
};

struct ScriptHelp
{
    std::string group;
    std::string label;
    std::string insert;
    std::string signature;
    std::string text;
};

struct ScriptCall
{
    const ScriptSymbol* symbol = nullptr;
    uint32_t begin = 0;
    uint32_t parameter = 0;
};

struct ScriptLanguage
{
    static constexpr size_t MAX_COMPLETIONS = 64;

    std::vector<ScriptSymbol> symbols;
    std::unordered_map<std::string, size_t> lookup;
    std::unordered_map<std::string, std::vector<ScriptSymbol>> fields;
    std::vector<ScriptHelp> help;
    bool loaded = false;

    std::vector<ScriptToken> tokens;
    std::vector<ScriptSymbol> locals;

    void _add(ScriptSymbol p_symbol);
    void _add_functions(const char* p_list);
    void _load_structs(const std::string& p_text, const std::unordered_map<std::string, std::string>& p_names);
    void _load_api(const std::string& p_text, const std::filesystem::path& p_root);
    void _load_help(const std::string& p_text);
    void load(const std::filesystem::path& p_root);

    static std::vector<ScriptToken> _scan(std::string_view p_code);
    const ScriptSymbol* find(std::string_view p_name) const;
    bool is_type(std::string_view p_name) const;
    void analyze(const std::string& p_code);

    int _token_before(uint32_t p_cursor) const;
    std::string _type_of(const std::string& p_code, int p_token) const;
    bool in_comment(const std::string& p_code, uint32_t p_cursor) const;
    uint32_t complete(const std::string& p_code, uint32_t p_cursor, std::vector<ScriptSymbol>& r_items) const;
    ScriptCall call_at(const std::string& p_code, uint32_t p_cursor) const;
};

}
