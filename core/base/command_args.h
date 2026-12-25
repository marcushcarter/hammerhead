#pragma once
#include <cstdint>

namespace hh {

struct CommandArgs
{
    enum class Kind : uint8_t { NONE, DRAW, DRAW_INDEXED, DRAW_INDIRECT, DRAW_MESH_TASKS, DISPATCH, DISPATCH_INDIRECT, TRANSFER };

    Kind kind = Kind::NONE;
    bool gpu_count = false;
    const char* type = "";
    uint32_t count = 0;
    uint32_t instances = 0;
    uint32_t first = 0;
    int32_t base_vertex = 0;
    uint32_t first_instance = 0;
    uint32_t max_draws = 0;
    uint32_t stride = 0;
    uint32_t groups[3] = {};
    uint32_t local_size[3] = {};
    uint64_t offset = 0;
    uint64_t bytes = 0;
};

}
