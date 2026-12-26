#include <editor/tools/script_editor/script_language.h>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <sstream>

namespace hh {

static constexpr const char* KEYWORDS[] = {
    "if", "else", "for", "while", "do", "return", "break", "continue", "discard", "switch", "case", "default",
    "const", "in", "out", "inout", "struct", "true", "false",
};

static constexpr const char* TYPES[] = {
    "void", "bool", "int", "uint", "float", "vec2", "vec3", "vec4", "ivec2", "ivec3", "ivec4",
    "uvec2", "uvec3", "uvec4", "bvec2", "bvec3", "bvec4", "mat2", "mat3", "mat4",
};

static constexpr const char* BUILTINS =
    "float radians(float degrees)\nfloat degrees(float radians)\n"
    "float sin(float angle)\nfloat cos(float angle)\nfloat tan(float angle)\n"
    "float asin(float x)\nfloat acos(float x)\nfloat atan(float y, float x)\n"
    "float pow(float x, float y)\nfloat exp(float x)\nfloat log(float x)\nfloat exp2(float x)\nfloat log2(float x)\n"
    "float sqrt(float x)\nfloat inversesqrt(float x)\nfloat abs(float x)\nfloat sign(float x)\n"
    "float floor(float x)\nfloat ceil(float x)\nfloat round(float x)\nfloat trunc(float x)\nfloat fract(float x)\n"
    "float mod(float x, float y)\nfloat min(float a, float b)\nfloat max(float a, float b)\n"
    "float clamp(float x, float low, float high)\nfloat mix(float a, float b, float t)\n"
    "float step(float edge, float x)\nfloat smoothstep(float low, float high, float x)\n"
    "float length(vec3 v)\nfloat distance(vec3 a, vec3 b)\nfloat dot(vec3 a, vec3 b)\n"
    "vec3 cross(vec3 a, vec3 b)\nvec3 normalize(vec3 v)\nvec3 reflect(vec3 direction, vec3 normal)\n"
    "vec3 refract(vec3 direction, vec3 normal, float ratio)\nvec3 faceforward(vec3 n, vec3 i, vec3 reference)\n"
    "bool isnan(float x)\nbool isinf(float x)\nbool any(bvec3 v)\nbool all(bvec3 v)\nbvec3 not(bvec3 v)\n"
    "bvec3 lessThan(vec3 a, vec3 b)\nbvec3 lessThanEqual(vec3 a, vec3 b)\nbvec3 greaterThan(vec3 a, vec3 b)\n"
    "bvec3 greaterThanEqual(vec3 a, vec3 b)\nbvec3 equal(vec3 a, vec3 b)\nbvec3 notEqual(vec3 a, vec3 b)\n"
    "float fma(float a, float b, float c)\nuint floatBitsToUint(float x)\nfloat uintBitsToFloat(uint x)\n"
    "mat3 transpose(mat3 m)\nmat3 inverse(mat3 m)\nfloat determinant(mat3 m)\n";

static bool _word_start(char p_c)
{
    return std::isalpha((unsigned char)p_c) || p_c == '_';
}

static bool _word(char p_c)
{
    return std::isalnum((unsigned char)p_c) || p_c == '_';
}

static std::string _read(const std::filesystem::path& p_path)
{
    std::ifstream in(p_path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

static bool _contains(const std::string& p_text, const std::string& p_part)
{
    const auto same = [](char a, char b) { return std::tolower((unsigned char)a) == std::tolower((unsigned char)b); };
    return std::search(p_text.begin(), p_text.end(), p_part.begin(), p_part.end(), same) != p_text.end();
}

static bool _starts(const std::string& p_text, const std::string& p_part)
{
    if (p_text.size() < p_part.size()) return false;
    for (size_t i = 0; i < p_part.size(); i++) if (std::tolower((unsigned char)p_text[i]) != std::tolower((unsigned char)p_part[i])) return false;
    return true;
}

static std::string_view _slice(const std::string& p_code, const ScriptToken& p_token)
{
    return std::string_view(p_code).substr(p_token.begin, p_token.end - p_token.begin);
}

void ScriptLanguage::_add(ScriptSymbol p_symbol)
{
    if (lookup.contains(p_symbol.name)) return;
    lookup[p_symbol.name] = symbols.size();
    symbols.push_back(std::move(p_symbol));
}

void ScriptLanguage::_add_functions(const char* p_list)
{
    std::istringstream in(p_list);
    std::string line;
    while (std::getline(in, line)) {
        const size_t space = line.find(' ');
        const size_t open = line.find('(');
        _add({ line.substr(space + 1, open - space - 1), line, line.substr(0, space), ScriptTokenKind::BUILTIN, true });
    }
}

void ScriptLanguage::_load_structs(const std::string& p_text, const std::unordered_map<std::string, std::string>& p_names)
{
    const std::vector<ScriptToken> scanned = _scan(p_text);
    for (size_t i = 0; i + 2 < scanned.size(); i++) {
        if (_slice(p_text, scanned[i]) != "struct" || _slice(p_text, scanned[i + 2]) != "{") continue;
        const auto it = p_names.find(std::string(_slice(p_text, scanned[i + 1])));
        if (it == p_names.end() || fields.contains(it->second)) continue;
        std::vector<ScriptSymbol>& list = fields[it->second];
        for (size_t t = i + 3; t + 2 < scanned.size() && _slice(p_text, scanned[t]) != "}"; t += 3) {
            const std::string type(_slice(p_text, scanned[t]));
            list.push_back({ std::string(_slice(p_text, scanned[t + 1])), type, type, ScriptTokenKind::TEXT, false });
        }
        _add({ it->second, "struct", it->second, ScriptTokenKind::TYPE, false });
    }
}

void ScriptLanguage::_load_api(const std::string& p_text, const std::filesystem::path& p_root)
{
    std::unordered_map<std::string, std::string> names;
    std::vector<std::string> sources;
    std::istringstream in(p_text);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string first, second, third;
        words >> first >> second >> third;
        if (first == "#define" && !third.empty()) names[third] = second;
        if (first == "struct") names[second] = second;
        if (first == "#include" && second.size() > 2) sources.push_back(_read(p_root / second.substr(1, second.size() - 2)));
    }
    _load_structs(p_text, names);
    for (const std::string& source : sources) _load_structs(source, names);

    in.clear();
    in.seekg(0);
    while (std::getline(in, line)) {
        while (!line.empty() && std::isspace((unsigned char)line.back())) line.pop_back();
        const size_t space = line.find(' ');
        if (space == std::string::npos || !_word_start(line[0])) continue;
        const std::string type = line.substr(0, space);
        if (!is_type(type)) continue;
        const size_t open = line.find('(');
        const size_t close = line.rfind(')');
        if (line.back() == '{' && open != std::string::npos && close != std::string::npos) {
            const std::string name = line.substr(space + 1, open - space - 1);
            if (!name.starts_with("api_")) _add({ name, line.substr(0, close + 1), type, ScriptTokenKind::HELPER, true });
        } else if (line.back() == ';' && fields.contains(type)) {
            const std::string name = line.substr(space + 1, line.size() - space - 2);
            if (!name.starts_with("g_")) _add({ name, type, type, ScriptTokenKind::HELPER, false });
        }
    }
}

static std::string _short_call(const std::string& p_signature, const std::string& p_name)
{
    std::string out = p_name + "(";
    size_t at = p_signature.find('(') + 1;
    while (at < p_signature.size()) {
        const size_t end = std::min(p_signature.find_first_of(",)", at), p_signature.size());
        const size_t space = p_signature.rfind(' ', end);
        if (space != std::string::npos && space >= at) out += (out.back() == '(' ? "" : ", ") + p_signature.substr(space + 1, end - space - 1);
        at = end + 1;
    }
    return out + ")";
}

void ScriptLanguage::_load_help(const std::string& p_text)
{
    std::istringstream in(p_text);
    std::string line;
    std::string group;
    std::vector<std::string> described;
    const auto add_function = [&](const ScriptSymbol& p_symbol, const std::string& p_group, const std::string& p_description) {
        help.push_back({ p_group, _short_call(p_symbol.detail, p_symbol.name), p_symbol.name + "(", p_symbol.detail, p_description });
    };
    while (std::getline(in, line)) {
        while (!line.empty() && std::isspace((unsigned char)line.back())) line.pop_back();
        if (line.size() > 2 && line.front() == '[' && line.back() == ']') {
            group = line.substr(1, line.size() - 2);
            continue;
        }
        const size_t equals = line.find(" = ");
        if (equals == std::string::npos) continue;
        const std::string name = line.substr(0, equals);
        const std::string text = line.substr(equals + 3);
        const size_t dot = name.find('.');
        if (dot == std::string::npos) {
            const ScriptSymbol* s = find(name);
            if (!s || !s->function) continue;
            described.push_back(name);
            add_function(*s, group, text);
            continue;
        }
        const std::string owner = name.substr(0, dot);
        const ScriptSymbol* s = find(owner);
        const auto it = fields.find(owner == "p" ? "Particle" : s ? s->type : "");
        if (it == fields.end()) continue;
        for (const ScriptSymbol& f : it->second) if (f.name == name.substr(dot + 1)) help.push_back({ group, name, name, f.type + " " + name, text });
    }
    for (const ScriptSymbol& s : symbols) {
        if (s.kind == ScriptTokenKind::HELPER && s.function && std::find(described.begin(), described.end(), s.name) == described.end()) add_function(s, "Other", "");
    }
}

void ScriptLanguage::load(const std::filesystem::path& p_root)
{
    if (loaded) return;
    loaded = true;
    for (const char* k : KEYWORDS) _add({ k, "", "", ScriptTokenKind::KEYWORD, false });
    for (const char* t : TYPES) _add({ t, "type", t, ScriptTokenKind::TYPE, false });
    for (const char* prefix : { "", "i", "u", "b" }) {
        const std::string scalar = *prefix == 'i' ? "int" : *prefix == 'u' ? "uint" : *prefix == 'b' ? "bool" : "float";
        for (int n = 2; n <= 4; n++) {
            std::vector<ScriptSymbol>& list = fields[std::string(prefix) + "vec" + std::to_string(n)];
            for (int i = 0; i < n; i++) list.push_back({ std::string(1, "xyzw"[i]), scalar, scalar, ScriptTokenKind::TEXT, false });
            for (int i = 2; i < n; i++) {
                const std::string type = std::string(prefix) + "vec" + std::to_string(i);
                list.push_back({ std::string("xyzw").substr(0, (size_t)i), type, type, ScriptTokenKind::TEXT, false });
            }
            if (n >= 3) {
                const std::string type = std::string(prefix) + "vec2";
                list.push_back({ "xz", type, type, ScriptTokenKind::TEXT, false });
            }
        }
    }
    _load_api(_read(p_root / "simulation/particles/particle_api.glsl"), p_root);
    _add_functions(BUILTINS);
    _load_help(_read(p_root / "simulation/particles/particle_api.txt"));
}

std::vector<ScriptToken> ScriptLanguage::_scan(std::string_view p_code)
{
    std::vector<ScriptToken> out;
    const uint32_t n = (uint32_t)p_code.size();
    bool line_start = true;
    for (uint32_t i = 0; i < n;) {
        const char c = p_code[i];
        if (std::isspace((unsigned char)c)) {
            line_start |= c == '\n';
            i++;
            continue;
        }
        ScriptToken t{ i, i + 1, ScriptTokenKind::TEXT };
        const char next = i + 1 < n ? p_code[i + 1] : '\0';
        if (c == '/' && next == '/') {
            t.kind = ScriptTokenKind::COMMENT;
            t.end = (uint32_t)std::min((size_t)n, p_code.find('\n', i));
        } else if (c == '/' && next == '*') {
            t.kind = ScriptTokenKind::COMMENT;
            const size_t close = p_code.find("*/", i + 2);
            t.end = close == std::string_view::npos ? n : (uint32_t)close + 2;
        } else if (c == '#' && line_start) {
            t.kind = ScriptTokenKind::PREPROCESSOR;
            while (t.end < n && _word(p_code[t.end])) t.end++;
        } else if (std::isdigit((unsigned char)c) || (c == '.' && std::isdigit((unsigned char)next))) {
            t.kind = ScriptTokenKind::NUMBER;
            const bool hex = c == '0' && (next == 'x' || next == 'X');
            while (t.end < n) {
                const char d = p_code[t.end];
                const char before = p_code[t.end - 1];
                const bool exponent = !hex && (d == '+' || d == '-') && (before == 'e' || before == 'E');
                if (!_word(d) && d != '.' && !exponent) break;
                t.end++;
            }
        } else if (_word_start(c)) {
            while (t.end < n && _word(p_code[t.end])) t.end++;
        }
        line_start = false;
        i = t.end;
        out.push_back(t);
    }
    return out;
}

const ScriptSymbol* ScriptLanguage::find(std::string_view p_name) const
{
    for (auto it = locals.rbegin(); it != locals.rend(); ++it) if (it->name == p_name) return &*it;
    const auto it = lookup.find(std::string(p_name));
    return it == lookup.end() ? nullptr : &symbols[it->second];
}

bool ScriptLanguage::is_type(std::string_view p_name) const
{
    const ScriptSymbol* s = find(p_name);
    return s && s->kind == ScriptTokenKind::TYPE;
}

void ScriptLanguage::analyze(const std::string& p_code)
{
    locals.clear();
    tokens = _scan(p_code);
    const auto symbol = [&](size_t p_index) { return p_index < tokens.size() ? _slice(p_code, tokens[p_index]) : std::string_view(); };

    for (size_t i = 0; i + 1 < tokens.size(); i++) {
        if (tokens[i].kind != ScriptTokenKind::TEXT || tokens[i + 1].kind != ScriptTokenKind::TEXT) continue;
        const std::string_view name = symbol(i + 1);
        if (!_word_start(name[0]) || !is_type(symbol(i))) continue;
        const std::string type(symbol(i));
        if (symbol(i + 2) != "(") {
            locals.push_back({ std::string(name), type, type, ScriptTokenKind::TEXT, false });
            size_t t = i + 2;
            for (int depth = 0; t < tokens.size(); t++) {
                const std::string_view s = symbol(t);
                if (s == ";" || s == "{" || s == "}" || (s == ")" && depth == 0)) break;
                if (s == "(") depth++;
                if (s == ")") depth--;
                if (s != "," || depth != 0 || t + 1 >= tokens.size()) continue;
                const std::string_view more = symbol(t + 1);
                if (!_word_start(more[0]) || is_type(more) || lookup.contains(std::string(more))) break;
                locals.push_back({ std::string(more), type, type, ScriptTokenKind::TEXT, false });
            }
            continue;
        }
        size_t close = i + 3;
        while (close < tokens.size() && symbol(close) != ")" && symbol(close) != "{" && symbol(close) != ";") close++;
        if (symbol(close) != ")") continue;
        std::string detail = p_code.substr(tokens[i].begin, tokens[close].end - tokens[i].begin);
        std::replace(detail.begin(), detail.end(), '\n', ' ');
        locals.push_back({ std::string(name), std::move(detail), type, ScriptTokenKind::TEXT, true });
    }

    for (size_t i = 0; i < tokens.size(); i++) {
        if (tokens[i].kind != ScriptTokenKind::TEXT || !_word_start(p_code[tokens[i].begin])) continue;
        if (i > 0 && symbol(i - 1) == ".") continue;
        if (const ScriptSymbol* s = find(symbol(i))) tokens[i].kind = s->kind;
    }
}

int ScriptLanguage::_token_before(uint32_t p_cursor) const
{
    const auto it = std::lower_bound(tokens.begin(), tokens.end(), p_cursor, [](const ScriptToken& t, uint32_t c) { return t.end <= c; });
    return (int)(it - tokens.begin()) - 1;
}

std::string ScriptLanguage::_type_of(const std::string& p_code, int p_token) const
{
    if (p_token < 0) return {};
    int at = p_token;
    if (_slice(p_code, tokens[at]) == ")") {
        int depth = 0;
        for (; at >= 0; at--) {
            const std::string_view s = _slice(p_code, tokens[at]);
            if (s == ")") depth++;
            if (s == "(" && --depth == 0) break;
        }
        at--;
        if (at < 0) return {};
    }
    const std::string_view name = _slice(p_code, tokens[at]);
    if (!_word_start(name[0])) return {};
    if (at >= 2 && _slice(p_code, tokens[at - 1]) == ".") {
        const auto it = fields.find(_type_of(p_code, at - 2));
        if (it == fields.end()) return {};
        for (const ScriptSymbol& f : it->second) if (f.name == name) return f.type;
        return {};
    }
    const ScriptSymbol* s = find(name);
    return s ? s->type : std::string();
}

bool ScriptLanguage::in_comment(const std::string& p_code, uint32_t p_cursor) const
{
    for (const ScriptToken& t : tokens) {
        if (t.kind != ScriptTokenKind::COMMENT || t.begin >= p_cursor || p_cursor > t.end) continue;
        if (p_cursor < t.end || p_code.compare(t.begin, 2, "//") == 0 || p_code.compare(t.end - 2, 2, "*/") != 0) return true;
    }
    return false;
}

uint32_t ScriptLanguage::complete(const std::string& p_code, uint32_t p_cursor, std::vector<ScriptSymbol>& r_items) const
{
    r_items.clear();
    if (p_cursor > p_code.size()) return 0;
    if (in_comment(p_code, p_cursor)) return 0;
    for (const ScriptToken& t : tokens) if (t.kind == ScriptTokenKind::NUMBER && t.begin < p_cursor && p_cursor <= t.end) return 0;
    uint32_t begin = p_cursor;
    while (begin > 0 && _word(p_code[begin - 1])) begin--;
    if (begin < p_code.size() && begin < p_cursor && !_word_start(p_code[begin])) return 0;
    const std::string prefix = p_code.substr(begin, p_cursor - begin);
    const int before = _token_before(begin);
    const std::string_view last = before >= 0 ? _slice(p_code, tokens[before]) : std::string_view();

    std::vector<ScriptSymbol> partial;
    const auto offer = [&](const ScriptSymbol& p_symbol) {
        const auto same = [&](const ScriptSymbol& s) { return s.name == p_symbol.name; };
        if (std::any_of(r_items.begin(), r_items.end(), same) || std::any_of(partial.begin(), partial.end(), same)) return;
        if (_starts(p_symbol.name, prefix)) r_items.push_back(p_symbol);
        else if (prefix.size() > 1 && _contains(p_symbol.name, prefix)) partial.push_back(p_symbol);
    };

    if (last == ".") {
        const auto it = fields.find(_type_of(p_code, before - 1));
        if (it != fields.end()) for (const ScriptSymbol& f : it->second) offer(f);
    } else {
        if (prefix.empty() || (before >= 0 && is_type(last)) || (begin > 0 && p_code[begin - 1] == '#')) return 0;
        for (auto it = locals.rbegin(); it != locals.rend(); ++it) offer(*it);
        for (const ScriptTokenKind kind : { ScriptTokenKind::HELPER, ScriptTokenKind::TYPE, ScriptTokenKind::KEYWORD, ScriptTokenKind::BUILTIN }) {
            for (const ScriptSymbol& s : symbols) if (s.kind == kind) offer(s);
        }
    }
    std::stable_partition(r_items.begin(), r_items.end(), [&](const ScriptSymbol& s) { return s.name == prefix; });
    r_items.insert(r_items.end(), partial.begin(), partial.end());
    if (r_items.size() == 1 && r_items[0].name == prefix) r_items.clear();
    if (r_items.size() > MAX_COMPLETIONS) r_items.resize(MAX_COMPLETIONS);
    return (uint32_t)prefix.size();
}

ScriptCall ScriptLanguage::call_at(const std::string& p_code, uint32_t p_cursor) const
{
    ScriptCall call;
    int depth = 0;
    for (int i = _token_before(p_cursor); i > 0; i--) {
        const std::string_view s = _slice(p_code, tokens[i]);
        if (tokens[i].kind == ScriptTokenKind::COMMENT) continue;
        if (s == ";" || s == "{" || s == "}") return {};
        if (s == ")") depth++;
        else if (s == "," && depth == 0) call.parameter++;
        else if (s == "(") {
            if (depth-- > 0) continue;
            const ScriptSymbol* f = find(_slice(p_code, tokens[i - 1]));
            if (f && f->function) {
                call.symbol = f;
                call.begin = tokens[i - 1].begin;
                return call;
            }
            depth = 0;
            call.parameter = 0;
        }
    }
    return {};
}

}
