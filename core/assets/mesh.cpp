#include <core/assets/mesh.h>
#include <core/assets/mesh_internal.h>
#include <core/assets/asset_common.h>
#include <core/base/error.h>
#include <core/io/file_io.h>
#include <meshoptimizer.h>
#include <toml++/toml.hpp>
#include <cstddef>
#include <cstring>
#include <sstream>
#include <vector>
#include <core/base/hash.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/packing.hpp>

namespace hh {

const char* mesh_validate_morphs(const std::vector<uint32_t>& p_words, uint32_t p_vertex_count)
{
    if (p_words.empty()) return nullptr;
    if (p_words.size() < MESH_MORPH_HEADER_WORDS) return "truncated morph header";
    const MeshMorphHeader h = _morph_header(p_words);
    if (h.count == 0 || h.count > MESH_MAX_MORPHS || !(h.scale > 0.0f)) return "bad morphs";
    if (h.entries != (uint64_t)MESH_MORPH_HEADER_WORDS + p_vertex_count + 1 || h.name_bytes % 4) return "bad morph layout";
    if ((uint64_t)h.entries + (uint64_t)h.entry_count * MESH_MORPH_ENTRY_WORDS + h.name_bytes / 4 != p_words.size()) return "morph data out of bounds";
    for (uint32_t base : h.lod_vertex) if (base > p_vertex_count) return "morph lod out of range";
    uint32_t last = 0;
    for (uint32_t v = 0; v <= p_vertex_count; v++) {
        const uint32_t at = p_words[MESH_MORPH_HEADER_WORDS + v];
        if (at < last || at > h.entry_count) return "bad morph offsets";
        last = at;
    }
    for (uint32_t i = 0; i < h.entry_count; i++) if ((p_words[h.entries + (size_t)i * MESH_MORPH_ENTRY_WORDS + 1] >> 16) >= h.count) return "morph index out of range";
    return nullptr;
}

uint32_t mesh_morph_gpu_words(const std::vector<uint32_t>& p_words)
{
    const MeshMorphHeader h = _morph_header(p_words);
    return h.entries + h.entry_count * MESH_MORPH_ENTRY_WORDS;
}

std::vector<std::string> mesh_morph_names(const std::vector<uint32_t>& p_words)
{
    std::vector<std::string> names;
    if (p_words.empty()) return names;
    const MeshMorphHeader h = _morph_header(p_words);
    const char* text = reinterpret_cast<const char*>(p_words.data() + mesh_morph_gpu_words(p_words));
    size_t at = 0;
    for (uint32_t i = 0; i < h.count && at < h.name_bytes; i++) {
        const size_t len = strnlen(text + at, h.name_bytes - at);
        names.emplace_back(text + at, len);
        at += len + 1;
    }
    names.resize(h.count);
    return names;
}

const char* mesh_validate_tables(const MeshData& p_data)
{
    const MeshPayloadHeader& h = p_data.header;
    if (h.slot_count == 0) return "mesh has no material slots";
    if (h.meshlet_count == 0 || h.page_count == 0 || h.lod_count == 0) return "mesh has no meshlets";
    if (h.lod_count > MESH_MAX_LODS) return "too many lods";
    if (p_data.meshlets.size() != h.meshlet_count || p_data.lods.size() != h.lod_count || p_data.pages.size() != h.page_count) return "table sizes disagree with the header";
    if (h.root_page_count == 0 || h.root_page_count > h.page_count) return "bad root page count";

    uint32_t meshlet_at = 0, tri_at = 0, vertex_at = 0;
    for (const MeshPage& page : p_data.pages) {
        if (page.meshlet_first != meshlet_at || page.tri_first != tri_at || page.vertex_first != vertex_at) return "pages are not contiguous";
        if (page.meshlet_count == 0) return "empty page";
        if ((uint64_t)page.meshlet_first + page.meshlet_count > h.meshlet_count || (uint64_t)page.tri_first + page.tri_count > h.tri_count || (uint64_t)page.vertex_first + page.vertex_count > h.vertex_count) return "page range out of bounds";
        const uint32_t page_lod = p_data.meshlets[page.meshlet_first].lod;
        for (uint32_t ci = page.meshlet_first; ci < page.meshlet_first + page.meshlet_count; ci++) {
            const MeshMeshlet& c = p_data.meshlets[ci];
            if (c.tri_count == 0 || c.tri_count > MESH_MESHLET_MAX_TRIS || c.vertex_count > MESH_MESHLET_MAX_VERTS) return "meshlet size out of range";
            if ((uint64_t)c.tri_offset + c.tri_count > page.tri_count || (uint64_t)c.vertex_offset + c.vertex_count > page.vertex_count) return "meshlet range outside its page";
            if (c.lod != page_lod) return "page spans more than one lod";
            if (c.slot != MESH_MESHLET_SLOT_MIXED && c.slot >= h.slot_count) return "meshlet slot out of range";
        }
        meshlet_at += page.meshlet_count;
        tri_at += page.tri_count;
        vertex_at += page.vertex_count;
    }
    if (meshlet_at != h.meshlet_count || tri_at != h.tri_count || vertex_at != h.vertex_count) return "pages do not cover the mesh";

    for (uint32_t l = 0; l < h.lod_count; l++) {
        const MeshLod& lod = p_data.lods[l];
        if (lod.meshlet_count == 0 || lod.page_count == 0) return "empty lod";
        if ((uint64_t)lod.page_first + lod.page_count > h.page_count || (uint64_t)lod.meshlet_first + lod.meshlet_count > h.meshlet_count) return "lod range out of bounds";
        if (p_data.pages[lod.page_first].meshlet_first != lod.meshlet_first) return "lod pages and meshlets disagree";
        const MeshPage& last = p_data.pages[lod.page_first + lod.page_count - 1];
        if (last.meshlet_first + last.meshlet_count != lod.meshlet_first + lod.meshlet_count) return "lod pages and meshlets disagree";
        if (p_data.meshlets[lod.meshlet_first].lod != l) return "lod meshlets carry the wrong lod";
        if (mesh_lod_hair_pages(lod.flags) > lod.page_count) return "bad hair page count";
        if (mesh_lod_hair_far_pages(lod.flags) > mesh_lod_hair_near_pages(lod.flags) || mesh_lod_hair_near_pages(lod.flags) > mesh_lod_hair_pages(lod.flags)) return "bad hair shadow page count";
        if ((lod.flags & MESH_LOD_FLAG_PROXY) && l + 1 != h.lod_count) return "proxy must be the last lod";
    }
    const MeshLod& coarsest = p_data.lods[(p_data.lods.back().flags & MESH_LOD_FLAG_PROXY) && h.lod_count > 1 ? h.lod_count - 2 : h.lod_count - 1];
    if (coarsest.page_first + coarsest.page_count > h.root_page_count) return "coarsest lod is not resident";
    return nullptr;
}

const char* mesh_validate_page(const MeshData& p_tables, uint32_t p_page, const MeshPageData& p_data)
{
    const MeshPayloadHeader& h = p_tables.header;
    if (p_page >= p_tables.pages.size()) return "page out of range";
    const MeshPage& page = p_tables.pages[p_page];
    const bool skinned = p_tables.skinned();
    const bool wide = p_tables.wide_slots();
    if (p_data.tris.size() != page.tri_count || p_data.vertices.size() != page.vertex_count) return "page data size mismatch";
    if (p_data.skin.size() != (skinned ? page.vertex_count : 0u) || p_data.tri_slots.size() != (wide ? page.tri_count : 0u)) return "page stream size mismatch";
    for (uint32_t ci = page.meshlet_first; ci < page.meshlet_first + page.meshlet_count; ci++) {
        const MeshMeshlet& c = p_tables.meshlets[ci];
        for (uint32_t t = c.tri_offset; t < c.tri_offset + c.tri_count; t++) {
            const uint32_t lt = p_data.tris[t];
            if ((lt & 0xFFu) >= c.vertex_count || ((lt >> 8) & 0xFFu) >= c.vertex_count || ((lt >> 16) & 0xFFu) >= c.vertex_count) return "local index out of range";
            const uint32_t slot = lt >> 24;
            if (slot == MESH_LOCAL_SLOT_OVERFLOW) {
                if (!wide || p_data.tri_slots[t] >= h.slot_count) return "triangle slot out of range";
            } else if (slot >= h.slot_count) {
                return "triangle slot out of range";
            }
        }
    }
    return nullptr;
}

const char* mesh_validate(const MeshData& p_data)
{
    if (const char* why = mesh_validate_tables(p_data)) return why;
    const MeshPayloadHeader& h = p_data.header;
    if (!p_data.has_page_data()) return "mesh has no page data";
    if (p_data.skin.size() != (p_data.skinned() ? h.vertex_count : 0u)) return "skin stream size disagrees with the header";
    if (p_data.tri_slots.size() != (p_data.wide_slots() ? h.tri_count : 0u)) return "wide slot table size disagrees with the header";
    MeshPageData page;
    for (uint32_t p = 0; p < h.page_count; p++) {
        mesh_page_slice(p_data, p, page);
        if (const char* why = mesh_validate_page(p_data, p, page)) return why;
    }
    return nullptr;
}

const char* mesh_validate_sdf(const std::vector<uint32_t>& p_words)
{
    if (p_words.empty()) return nullptr;
    const uint64_t total = p_words.size();
    if (total < MESH_SDF_HEADER_WORDS) return "truncated sdf header";
    MeshSdfHeader sh;
    std::memcpy(&sh, p_words.data(), sizeof(sh));
    const uvec3 d = mesh_sdf_unpack_dims(sh.dims);
    if (d.x < 2 || d.y < 2 || d.z < 2 || !(sh.voxel > 0.0f) || !(sh.unit > 0.0f)) return "bad sdf";
    if (sh.data_offset < MESH_SDF_HEADER_WORDS || (uint64_t)sh.data_offset + (uint64_t)d.x * d.y * d.z > total) return "sdf samples out of bounds";
    return nullptr;
}

vec3 mesh_position(const MeshData& p_data, uint32_t p_vertex)
{
    return p_data.header.pos_min + vec3(p_data.vertices[p_vertex].position.position) / 65535.0f * p_data.header.pos_extent;
}

vec3 mesh_normal(const MeshData& p_data, uint32_t p_vertex)
{
    const vec2 e = vec2(p_data.vertices[p_vertex].attributes.normal) / 32767.0f;
    vec3 n(e.x, e.y, 1.0f - std::abs(e.x) - std::abs(e.y));
    if (n.z < 0.0f) {
        const float x = n.x;
        n.x = (1.0f - std::abs(n.y)) * (x < 0.0f ? -1.0f : 1.0f);
        n.y = (1.0f - std::abs(x)) * (n.y < 0.0f ? -1.0f : 1.0f);
    }
    return normalize(n);
}

}
