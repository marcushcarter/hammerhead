#pragma once
#include <sstream>
#include <toml++/toml.hpp>
#include <imgui.h>
#include <string>

namespace hh {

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
