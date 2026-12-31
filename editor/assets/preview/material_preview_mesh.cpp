#include <editor/assets/preview/material_preview_mesh.h>
#include <core/base/bvh.h>
#include <fstream>
#include <system_error>

namespace hh {

void MaterialPreviewMesh::build()
{
    nodes.clear();
    const size_t count = triangles.size();
    std::vector<vec3> lo(count);
    std::vector<vec3> hi(count);
    for (size_t i = 0; i < count; i++) {
        const Triangle& t = triangles[i];
        const vec3 b = t.origin + t.edge1;
        const vec3 c = t.origin + t.edge2;
        lo[i] = min(t.origin, min(b, c));
        hi[i] = max(t.origin, max(b, c));
    }
    Bvh bvh;
    bvh.build(lo, hi);

    nodes.reserve(bvh.nodes.size());
    for (const Bvh::Node& n : bvh.nodes) {
        const bool leaf = n.left == Bvh::NONE;
        nodes.push_back({ n.min, leaf ? n.first : n.right, n.max, leaf ? n.count : 0u });
    }
    std::vector<Triangle> sorted_triangles(count);
    std::vector<Attributes> sorted_attributes(count);
    for (size_t i = 0; i < count; i++) {
        sorted_triangles[i] = triangles[bvh.order[i]];
        sorted_attributes[i] = attributes[bvh.order[i]];
    }
    triangles = std::move(sorted_triangles);
    attributes = std::move(sorted_attributes);
}

bool MaterialPreviewMesh::save(const std::filesystem::path& p_path) const
{
    std::error_code ec;
    std::filesystem::create_directories(p_path.parent_path(), ec);
    std::filesystem::path staged = p_path;
    staged += ".tmp";
    Header header;
    header.node_count = (uint32_t)nodes.size();
    header.triangle_count = (uint32_t)triangles.size();
    {
        std::ofstream f(staged, std::ios::binary | std::ios::trunc);
        f.write((const char*)&header, sizeof(header));
        f.write((const char*)nodes.data(), (std::streamsize)(nodes.size() * sizeof(Node)));
        f.write((const char*)triangles.data(), (std::streamsize)(triangles.size() * sizeof(Triangle)));
        f.write((const char*)attributes.data(), (std::streamsize)(attributes.size() * sizeof(Attributes)));
        if (!f) return false;
    }
    std::filesystem::rename(staged, p_path, ec);
    return !ec;
}

bool MaterialPreviewMesh::load(const std::filesystem::path& p_path)
{
    *this = {};
    std::ifstream f(p_path, std::ios::binary);
    Header header;
    if (!f.read((char*)&header, sizeof(header)) || header.magic != MAGIC || header.version != VERSION || header.triangle_count == 0) return false;
    std::error_code ec;
    const uint64_t expected = sizeof(Header) + (uint64_t)header.node_count * sizeof(Node) + (uint64_t)header.triangle_count * (sizeof(Triangle) + sizeof(Attributes));
    if (std::filesystem::file_size(p_path, ec) != expected || ec) return false;
    nodes.resize(header.node_count);
    triangles.resize(header.triangle_count);
    attributes.resize(header.triangle_count);
    f.read((char*)nodes.data(), (std::streamsize)(nodes.size() * sizeof(Node)));
    f.read((char*)triangles.data(), (std::streamsize)(triangles.size() * sizeof(Triangle)));
    f.read((char*)attributes.data(), (std::streamsize)(attributes.size() * sizeof(Attributes)));
    if (f) return true;
    *this = {};
    return false;
}

}
