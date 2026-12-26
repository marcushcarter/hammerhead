#pragma once
#include <cstdint>
#include <string_view>
#include <vector>

namespace hh {

struct ParticleProgram
{
    static constexpr uint32_t API_VERSION = 2;

    uint64_t source_hash = 0;
    std::vector<uint32_t> spawn;
    std::vector<uint32_t> update;

    static uint64_t hash(std::string_view p_code);
    static const char* default_code();
    bool empty() const { return spawn.empty() || update.empty(); }
    bool matches(std::string_view p_code) const { return p_code.empty() ? empty() : !empty() && source_hash == hash(p_code); }
};

}
