#pragma once
#include <cstddef>
#include <cstdint>

namespace hh {

struct EmbeddedResource
{
    struct Blob {
        const void* data = nullptr;
        size_t size = 0;
        explicit operator bool() const { return data != nullptr; }
    };

    struct Entry {
        const wchar_t* name;
        const unsigned char* data;
        const uint64_t* size;
    };

    struct Table {
        const Entry* entries;
        size_t count;
        const Table* next;

        Table(const Entry* p_entries, size_t p_count);
    };

    static Blob load(const wchar_t* p_resource_name);
};

}

#ifdef __APPLE__
#define EMBED_SECTION ".section __DATA,__const\n"
#define EMBED_SYMBOL "_"
#else
#define EMBED_SECTION ".section .rodata\n"
#define EMBED_SYMBOL ""
#endif

#define EMBED_FILE(m_name, m_path) \
    __asm__(EMBED_SECTION \
        ".globl " EMBED_SYMBOL "embed_" #m_name "\n" \
        ".globl " EMBED_SYMBOL "embed_" #m_name "_size\n" \
        ".balign 16\n" \
        EMBED_SYMBOL "embed_" #m_name ":\n" \
        ".incbin \"" m_path "\"\n" \
        "Lembed_" #m_name "_end:\n" \
        ".byte 0\n" \
        ".balign 8\n" \
        EMBED_SYMBOL "embed_" #m_name "_size:\n" \
        ".quad Lembed_" #m_name "_end - " EMBED_SYMBOL "embed_" #m_name "\n" \
        ".text\n"); \
    extern "C" const unsigned char embed_##m_name[]; \
    extern "C" const uint64_t embed_##m_name##_size;

#define EMBED_ENTRY(m_name) { L"" #m_name, embed_##m_name, &embed_##m_name##_size },
