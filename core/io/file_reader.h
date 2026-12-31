#pragma once
#include <cstdint>
#include <filesystem>

namespace hh {

struct FileReader
{
    static constexpr intptr_t CLOSED = -1;

    intptr_t handle = CLOSED;

    bool open(const std::filesystem::path& p_path);
    bool read(uint64_t p_offset, void* r_data, size_t p_size);
    void close();
    bool is_open() const { return handle != CLOSED; }

    ~FileReader() { close(); }
};

}
