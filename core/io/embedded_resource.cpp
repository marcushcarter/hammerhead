#include <core/io/embedded_resource.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <cwchar>
#endif

namespace hh {

static const EmbeddedResource::Table* g_tables = nullptr;

EmbeddedResource::Table::Table(const Entry* p_entries, size_t p_count) : entries(p_entries), count(p_count), next(g_tables)
{
    g_tables = this;
}

EmbeddedResource::Blob EmbeddedResource::load(const wchar_t* p_resource_name)
{
#ifdef _WIN32
    HMODULE mod = GetModuleHandleW(nullptr);
    HRSRC res = FindResourceW(mod, p_resource_name, RT_RCDATA);
    if (!res) return {};
    HGLOBAL mem = LoadResource(mod, res);
    if (!mem) return {};
    return { LockResource(mem), SizeofResource(mod, res) };
#else
    for (const Table* table = g_tables; table; table = table->next) {
        for (size_t i = 0; i < table->count; i++) {
            const Entry& entry = table->entries[i];
            if (std::wcscmp(entry.name, p_resource_name) == 0) return { entry.data, (size_t)*entry.size };
        }
    }
    return {};
#endif
}

}
