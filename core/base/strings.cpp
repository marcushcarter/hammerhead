#include <core/base/strings.h>
#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <ctime>

namespace hh {

void str_lower(std::string& r_text)
{
    for (char& c : r_text) c = (char)std::tolower((unsigned char)c);
}

std::string str_lowered(std::string_view p_text)
{
    std::string out(p_text);
    str_lower(out);
    return out;
}

void str_appendf(std::string& r_out, const char* p_fmt, ...)
{
    char buf[512];
    va_list args;
    va_start(args, p_fmt);
    const int n = std::vsnprintf(buf, sizeof(buf), p_fmt, args);
    va_end(args);
    if (n > 0) r_out.append(buf, (size_t)std::min(n, (int)sizeof(buf) - 1));
}

const char* fmt_bytes(uint64_t p_bytes)
{
    thread_local char pool[8][24];
    thread_local uint32_t next = 0;
    char* buf = pool[next++ & 7];
    if (p_bytes >= (1ull << 30)) std::snprintf(buf, 24, "%.2f GiB", double(p_bytes) / double(1ull << 30));
    else if (p_bytes >= (1ull << 20)) std::snprintf(buf, 24, "%.1f MiB", double(p_bytes) / double(1ull << 20));
    else if (p_bytes >= (1ull << 10)) std::snprintf(buf, 24, "%.0f KiB", double(p_bytes) / double(1ull << 10));
    else std::snprintf(buf, 24, "%llu B", (unsigned long long)p_bytes);
    return buf;
}

const char* fmt_count(uint64_t p_value)
{
    thread_local char pool[8][32];
    thread_local uint32_t next = 0;
    char* buf = pool[next++ & 7];
    char raw[24];
    const int n = std::snprintf(raw, sizeof(raw), "%llu", (unsigned long long)p_value);
    size_t o = 0;
    for (int i = 0; i < n; ++i) {
        if (i > 0 && (n - i) % 3 == 0) buf[o++] = ',';
        buf[o++] = raw[i];
    }
    buf[o] = '\0';
    return buf;
}

std::string local_time_text(const char* p_format)
{
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char text[64];
    return std::string(text, std::strftime(text, sizeof(text), p_format, &local));
}

}
