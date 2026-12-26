#pragma once
#include <sstream>
#include <toml++/toml.hpp>
#include <imgui.h>
#include <string>

namespace hh {

toml::array to_toml(const ImVec4& v);
ImVec4 from_toml(const toml::node_view<const toml::node>& n, ImVec4 fallback);

std::string to_toml(std::string_view s);
std::string from_toml(const toml::node_view<const toml::node>& n, std::string_view fallback);

inline std::string toml_text(const toml::table& p_table)
{
    std::ostringstream text;
    text << p_table;
    try { if (toml::parse(text.str()) == p_table) return text.str(); }
    catch (const toml::parse_error&) {}
    std::ostringstream escaped;
    escaped << toml::toml_formatter{ p_table, toml::toml_formatter::default_flags & ~toml::format_flags::allow_literal_strings };
    return escaped.str();
}

}
