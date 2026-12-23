#pragma once
#include <glm/glm.hpp>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace hh {

using namespace glm;

struct TraceMesh
{
    static constexpr uint32_t MAGIC = 0x4352544Cu;
    static constexpr uint32_t VERSION = 1;

    struct Header {
        uint32_t magic = MAGIC;
        uint32_t version = VERSION;
        uint32_t node_count = 0;
        uint32_t triangle_count = 0;
    };

    struct Node {
        vec3 min;
        uint32_t next;
        vec3 max;
        uint32_t count;
    };

    struct Triangle {
        vec3 origin;
        vec3 edge1;
        vec3 edge2;
    };

    struct Attributes {
        vec3 normals[3];
        vec2 uvs[3];
        uint32_t slot;
    };

    std::vector<Node> nodes;
    std::vector<Triangle> triangles;
    std::vector<Attributes> attributes;

    bool empty() const { return triangles.empty(); }
    void build();
    bool save(const std::filesystem::path& p_path) const;
    bool load(const std::filesystem::path& p_path);
};

static_assert(sizeof(TraceMesh::Node) == 32, "must match the Node layout in path_trace.comp");
static_assert(sizeof(TraceMesh::Triangle) == 36, "must match the Triangle layout in path_trace.comp");
static_assert(sizeof(TraceMesh::Attributes) == 64, "must match the Attributes layout in path_trace.comp");

}
