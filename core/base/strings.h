#pragma once
#include <core/base/printf_format.h>
#include <cstdint>
#include <string>
#include <string_view>

namespace hh {

void str_lower(std::string& r_text);
std::string str_lowered(std::string_view p_text);
void str_appendf(std::string& r_out, PRINTF_FORMAT const char* p_fmt, ...);
const char* fmt_bytes(uint64_t p_bytes);
const char* fmt_count(uint64_t p_value);
std::string local_time_text(const char* p_format);

}
