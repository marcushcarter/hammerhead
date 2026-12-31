#pragma once
#include <core/assets/mesh.h>
#include <cstring>
#include <vector>
#include <glm/gtc/packing.hpp>

namespace hh {

static inline MeshMorphHeader _morph_header(const std::vector<uint32_t>& p_words)
{
    MeshMorphHeader h{};
    if (p_words.size() >= MESH_MORPH_HEADER_WORDS) std::memcpy(&h, p_words.data(), sizeof(h));
    return h;
}

}
