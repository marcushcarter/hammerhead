#include <core/assets/mesh.h>
#include <core/assets/mesh_internal.h>
#include <core/assets/asset_common.h>
#include <core/base/error.h>
#include <core/io/file_io.h>
#include <meshoptimizer.h>
#include <toml++/toml.hpp>
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <sstream>
#include <vector>
#include <glm/gtc/packing.hpp>

namespace hh {

bool mesh_read_morph_names(const std::filesystem::path& p_bin, std::vector<std::string>& r_names)
{
    r_names.clear();
    std::vector<uint8_t> bytes;
    if (!mesh_read_section(p_bin, MeshSectionType::MORPHS, bytes) || bytes.size() % 4 || bytes.size() < sizeof(MeshMorphHeader)) return false;
    std::vector<uint32_t> words(bytes.size() / 4);
    std::memcpy(words.data(), bytes.data(), bytes.size());
    const MeshMorphHeader h = _morph_header(words);
    if (h.count > MESH_MAX_MORPHS || (uint64_t)h.entries + (uint64_t)h.entry_count * MESH_MORPH_ENTRY_WORDS + h.name_bytes / 4 != words.size()) return false;
    r_names = mesh_morph_names(words);
    return true;
}

template <class T>
static void _append(std::vector<uint8_t>& r_out, const T* p_data, size_t p_count)
{
    if (p_count == 0) return;
    const size_t at = r_out.size();
    r_out.resize(at + p_count * sizeof(T));
    std::memcpy(r_out.data() + at, p_data, p_count * sizeof(T));
}

template <class T>
static uint32_t _encode(std::vector<uint8_t>& r_out, const T* p_data, size_t p_count)
{
    static_assert(sizeof(T) % 4 == 0 && sizeof(T) <= 256, "meshopt vertex codec stride");
    if (p_count == 0) return 0;
    const size_t at = r_out.size();
    r_out.resize(at + meshopt_encodeVertexBufferBound(p_count, sizeof(T)));
    const size_t n = meshopt_encodeVertexBufferLevel(r_out.data() + at, r_out.size() - at, p_data, p_count, sizeof(T), 3, 1);
    r_out.resize(at + n);
    return (uint32_t)n;
}

bool mesh_write(const std::filesystem::path& p_bin, Guid p_guid, const MeshData& p_data)
{
    const bool skinned = p_data.skinned();
    const bool wide = p_data.wide_slots();
    if (!p_data.has_page_data()) return false;

    std::string rig_names;
    for (const std::string& n : p_data.rig.joints) {
        rig_names.append(n);
        rig_names.push_back('\0');
    }
    rig_names.resize((rig_names.size() + MESH_RIG_ALIGN - 1) / MESH_RIG_ALIGN * MESH_RIG_ALIGN, '\0');
    const MeshRigHeader rig{ p_data.rig.skeleton, (uint32_t)p_data.rig.joints.size(), (uint32_t)rig_names.size() };
    const size_t rig_bytes = skinned ? mesh_rig_bytes(rig) : 0;

    std::vector<MeshPage> pages = p_data.pages;
    std::vector<uint8_t> blobs;
    for (MeshPage& page : pages) {
        const size_t start = blobs.size();
        page.tri_bytes = _encode(blobs, p_data.local_tris.data() + page.tri_first, page.tri_count);
        page.vertex_bytes = _encode(blobs, p_data.vertices.data() + page.vertex_first, page.vertex_count);
        page.skin_bytes = skinned ? _encode(blobs, p_data.skin.data() + page.vertex_first, page.vertex_count) : 0u;
        if (wide) _encode(blobs, p_data.tri_slots.data() + page.tri_first, page.tri_count);
        page.size = (uint32_t)(blobs.size() - start);
        page.offset = start;
    }

    std::vector<uint8_t> resident;
    _append(resident, p_data.lods.data(), p_data.lods.size());
    const size_t pages_at = resident.size();
    _append(resident, pages.data(), pages.size());
    _append(resident, p_data.meshlets.data(), p_data.meshlets.size());

    const std::vector<MeshJointBox> joint_boxes = skinned ? mesh_build_joint_boxes(p_data) : std::vector<MeshJointBox>{};
    const size_t joint_box_bytes = joint_boxes.size() * sizeof(MeshJointBox);

    MeshPayloadHeader header = p_data.header;
    header.section_count = 9;

    const uint64_t sections_at = sizeof(AssetHeader) + sizeof(MeshPayloadHeader) + rig_bytes;
    const uint64_t resident_at = sections_at + header.section_count * sizeof(MeshSection);
    const uint64_t blobs_at = resident_at + resident.size();
    const uint64_t joint_boxes_at = blobs_at + blobs.size();
    const uint64_t skeleton_at = joint_boxes_at + joint_box_bytes;
    const uint64_t sdf_at = skeleton_at + p_data.skeleton.size();
    const uint64_t sdf_bytes = p_data.sdf.size() * sizeof(uint32_t);
    const uint64_t morphs_at = sdf_at + sdf_bytes;
    const uint64_t morph_bytes = p_data.morphs.size() * sizeof(uint32_t);
    const uint64_t hair_at = morphs_at + morph_bytes;
    const uint64_t hair_bytes = p_data.hair_grid.points.empty() ? 0 : sizeof(MeshHairGridHeader) + p_data.hair_grid.points.size() * sizeof(MeshHairPoint);
    const uint64_t materials_at = hair_at + hair_bytes;
    const uint64_t collision_at = materials_at;
    const uint64_t total = collision_at + p_data.collision.size();
    if (total > UINT32_MAX) {
        log_write("Mesh: '%s' would be over 4 GB.", p_bin.string().c_str());
        return false;
    }
    for (MeshPage& page : pages) page.offset += blobs_at;
    std::memcpy(resident.data() + pages_at, pages.data(), pages.size() * sizeof(MeshPage));

    const MeshSection sections[9] = {
        { MeshSectionType::RASTER_RESIDENT, 0, resident_at, resident.size() },
        { MeshSectionType::RASTER_PAGES, 0, blobs_at, blobs.size() },
        { MeshSectionType::JOINT_BOXES, 0, joint_boxes_at, joint_box_bytes },
        { MeshSectionType::SKELETON, 0, skeleton_at, p_data.skeleton.size() },
        { MeshSectionType::SDF, 0, sdf_at, sdf_bytes },
        { MeshSectionType::MORPHS, 0, morphs_at, morph_bytes },
        { MeshSectionType::HAIR_GRID, 0, hair_at, hair_bytes },
        { MeshSectionType::MATERIALS, 0, materials_at, 0 },
        { MeshSectionType::COLLISION, 0, collision_at, p_data.collision.size() },
    };

    AssetHeader ah{};
    ah.magic = BCON_MAGIC;
    ah.version = MESH_VERSION;
    ah.guid = p_guid;
    ah.type = AssetType::MESH;
    ah.payload_size = (uint32_t)(total - sizeof(AssetHeader));

    std::vector<uint8_t> out;
    out.reserve((size_t)total);
    _append(out, &ah, 1);
    _append(out, &header, 1);
    if (skinned) {
        _append(out, &rig, 1);
        _append(out, p_data.rig.inverse_binds.data(), p_data.rig.inverse_binds.size());
        _append(out, rig_names.data(), rig_names.size());
    }
    _append(out, sections, 9);
    _append(out, resident.data(), resident.size());
    _append(out, blobs.data(), blobs.size());
    _append(out, joint_boxes.data(), joint_boxes.size());
    _append(out, p_data.skeleton.data(), p_data.skeleton.size());
    _append(out, p_data.sdf.data(), p_data.sdf.size());
    _append(out, p_data.morphs.data(), p_data.morphs.size());
    if (hair_bytes) {
        _append(out, &p_data.hair_grid.header, 1);
        _append(out, p_data.hair_grid.points.data(), p_data.hair_grid.points.size());
    }
    _append(out, p_data.collision.data(), p_data.collision.size());
    if (out.size() != total) return false;

    std::error_code ec;
    std::filesystem::create_directories(p_bin.parent_path(), ec);
    return write_file_atomic(p_bin, out.data(), out.size());
}

template <class T>
static bool _read(const std::vector<uint8_t>& p_bytes, size_t& r_at, T* r_data, size_t p_count)
{
    const size_t n = p_count * sizeof(T);
    if (r_at + n > p_bytes.size() || r_at + n < r_at) return false;
    if (n) std::memcpy(r_data, p_bytes.data() + r_at, n);
    r_at += n;
    return true;
}

static bool _counts_sane(const MeshPayloadHeader& p_h)
{
    return p_h.meshlet_count <= (1u << 26) && p_h.tri_count <= (1u << 28) && p_h.vertex_count <= (1u << 28) && p_h.page_count <= (1u << 24) && p_h.lod_count <= MESH_MAX_LODS && p_h.section_count <= 16;
}

static std::vector<uint8_t> _read_range(std::ifstream& r_file, uint64_t p_offset, uint64_t p_size)
{
    std::vector<uint8_t> bytes((size_t)p_size);
    r_file.clear();
    r_file.seekg((std::streamoff)p_offset);
    if (p_size && !r_file.read(reinterpret_cast<char*>(bytes.data()), (std::streamsize)p_size)) bytes.clear();
    return bytes;
}

static const char* _open_streamed(std::ifstream& r_file, uint64_t p_file_size, MeshData& r_data)
{
    const std::vector<uint8_t> head = _read_range(r_file, 0, std::min<uint64_t>(p_file_size, sizeof(AssetHeader) + sizeof(MeshPayloadHeader) + sizeof(MeshRigHeader)));
    size_t at = sizeof(AssetHeader);
    MeshPayloadHeader& h = r_data.header;
    if (!_read(head, at, &h, 1)) return "truncated header";
    if (!_counts_sane(h)) return "counts out of range";

    if (r_data.skinned()) {
        MeshRigHeader rh{};
        if (!_read(head, at, &rh, 1) || rh.joint_count > MESH_MAX_JOINTS) return "bad rig";
        const std::vector<uint8_t> rig = _read_range(r_file, at - sizeof(rh), mesh_rig_bytes(rh));
        if (rig.empty() || !mesh_parse_rig(rig.data(), rig.size(), r_data.rig)) return "bad rig";
        at = at - sizeof(rh) + rig.size();
    }

    const std::vector<uint8_t> table = _read_range(r_file, at, (uint64_t)h.section_count * sizeof(MeshSection));
    r_data.sections.resize(h.section_count);
    size_t t = 0;
    if (!_read(table, t, r_data.sections.data(), h.section_count)) return "truncated section table";

    const MeshSection* resident = nullptr;
    const MeshSection* joint_boxes = nullptr;
    const MeshSection* sdf_section = nullptr;
    const MeshSection* morph_section = nullptr;
    for (const MeshSection& s : r_data.sections) {
        if (s.offset + s.size > p_file_size || s.offset + s.size < s.offset) return "section out of bounds";
        if (s.type == MeshSectionType::RASTER_RESIDENT) resident = &s;
        if (s.type == MeshSectionType::JOINT_BOXES) joint_boxes = &s;
        if (s.type == MeshSectionType::SDF) sdf_section = &s;
        if (s.type == MeshSectionType::MORPHS) morph_section = &s;
    }
    if (!resident) return "no raster section";
    if (sdf_section && sdf_section->size) {
        if (sdf_section->size % sizeof(uint32_t)) return "bad sdf";
        const std::vector<uint8_t> words = _read_range(r_file, sdf_section->offset, sdf_section->size);
        if (words.size() != sdf_section->size) return "truncated sdf";
        r_data.sdf.resize(words.size() / sizeof(uint32_t));
        std::memcpy(r_data.sdf.data(), words.data(), words.size());
        if (const char* why = mesh_validate_sdf(r_data.sdf)) return why;
    }
    if (joint_boxes && joint_boxes->size) {
        if (joint_boxes->size % sizeof(MeshJointBox) || joint_boxes->size / sizeof(MeshJointBox) > MESH_MAX_JOINTS) return "bad joint boxes";
        const std::vector<uint8_t> boxes = _read_range(r_file, joint_boxes->offset, joint_boxes->size);
        if (boxes.size() != joint_boxes->size) return "truncated joint boxes";
        r_data.joint_boxes.resize(boxes.size() / sizeof(MeshJointBox));
        std::memcpy(r_data.joint_boxes.data(), boxes.data(), boxes.size());
    }

    const std::vector<uint8_t> block = _read_range(r_file, resident->offset, resident->size);
    if (block.size() != resident->size) return "truncated raster section";
    size_t b = 0;
    r_data.lods.resize(h.lod_count);
    r_data.pages.resize(h.page_count);
    r_data.meshlets.resize(h.meshlet_count);
    const bool ok = _read(block, b, r_data.lods.data(), r_data.lods.size())
        && _read(block, b, r_data.pages.data(), r_data.pages.size())
        && _read(block, b, r_data.meshlets.data(), r_data.meshlets.size());
    if (!ok) return "truncated raster section";

    for (const MeshPage& page : r_data.pages) {
        if (page.offset + page.size > p_file_size) return "page out of bounds";
        if ((uint64_t)page.tri_bytes + page.vertex_bytes + page.skin_bytes > page.size) return "page streams out of bounds";
    }
    if (const char* why = mesh_validate_tables(r_data)) return why;
    if (morph_section && morph_section->size && r_data.skinned()) {
        if (morph_section->size % sizeof(uint32_t)) return "bad morphs";
        const std::vector<uint8_t> words = _read_range(r_file, morph_section->offset, morph_section->size);
        if (words.size() != morph_section->size) return "truncated morphs";
        r_data.morphs.resize(words.size() / sizeof(uint32_t));
        std::memcpy(r_data.morphs.data(), words.data(), words.size());
        if (const char* why = mesh_validate_morphs(r_data.morphs, h.vertex_count)) return why;
        r_data.morph_radii = mesh_build_morph_radii(r_data);
    }
    return nullptr;
}

bool mesh_open(const std::filesystem::path& p_bin, MeshData& r_tables, uint32_t& r_version, std::string& r_error)
{
    r_tables = {};
    r_version = 0;
    std::ifstream f(p_bin, std::ios::binary | std::ios::ate);
    if (!f) { r_error = "cannot open"; return false; }
    const uint64_t file_size = (uint64_t)f.tellg();
    AssetHeader ah{};
    f.seekg(0);
    if (file_size < sizeof(ah) || !f.read(reinterpret_cast<char*>(&ah), sizeof(ah))) { r_error = "too small"; return false; }
    if (ah.magic != BCON_MAGIC || ah.type != AssetType::MESH) { r_error = "bad asset header"; return false; }
    if (!asset_version_supported(AssetType::MESH, ah.version)) { r_error = "unsupported mesh version"; return false; }
    r_version = ah.version;
    if (const char* why = _open_streamed(f, file_size, r_tables)) {
        r_error = why;
        r_tables = {};
        return false;
    }
    return true;
}

bool mesh_load(const std::filesystem::path& p_bin, MeshData& r_data, std::string& r_error)
{
    r_data = {};
    std::ifstream f(p_bin, std::ios::binary | std::ios::ate);
    if (!f) { r_error = "cannot open"; return false; }
    const uint64_t file_size = (uint64_t)f.tellg();
    AssetHeader ah{};
    f.seekg(0);
    if (file_size < sizeof(ah) || !f.read(reinterpret_cast<char*>(&ah), sizeof(ah))) { r_error = "too small"; return false; }
    if (ah.magic != BCON_MAGIC || ah.type != AssetType::MESH) { r_error = "bad asset header"; return false; }
    if (!asset_version_supported(AssetType::MESH, ah.version)) { r_error = "unsupported mesh version"; return false; }
    if ((uint64_t)ah.payload_size + sizeof(ah) > file_size) { r_error = "truncated payload"; return false; }

    const char* why = _open_streamed(f, file_size, r_data);
    {
        if (!why) {
            const MeshPayloadHeader& h = r_data.header;
            r_data.local_tris.resize(h.tri_count);
            r_data.vertices.resize(h.vertex_count);
            r_data.skin.resize(r_data.skinned() ? h.vertex_count : 0u);
            r_data.tri_slots.resize(r_data.wide_slots() ? h.tri_count : 0u);
            MeshPageData page;
            for (uint32_t i = 0; i < h.page_count && !why; i++) {
                const MeshPage& info = r_data.pages[i];
                const std::vector<uint8_t> blob = _read_range(f, info.offset, info.size);
                if (blob.size() != info.size) { why = "truncated page"; break; }
                why = mesh_decode_page(blob.data(), blob.size(), info, h.flags, page);
                if (why) break;
                std::copy(page.tris.begin(), page.tris.end(), r_data.local_tris.begin() + info.tri_first);
                std::copy(page.vertices.begin(), page.vertices.end(), r_data.vertices.begin() + info.vertex_first);
                if (r_data.skinned()) std::copy(page.skin.begin(), page.skin.end(), r_data.skin.begin() + info.vertex_first);
                if (r_data.wide_slots()) std::copy(page.tri_slots.begin(), page.tri_slots.end(), r_data.tri_slots.begin() + info.tri_first);
            }
            if (!why) why = mesh_validate(r_data);
        }
    }
    if (why) {
        r_error = why;
        r_data = {};
        return false;
    }
    return true;
}

bool mesh_read_stats(const std::filesystem::path& p_bin, MeshStats& r_stats)
{
    r_stats = {};
    std::error_code ec;
    r_stats.disk_size = std::filesystem::file_size(p_bin, ec);
    if (ec) return false;

    std::ifstream f(p_bin, std::ios::binary);
    AssetHeader ah{};
    if (!f.read(reinterpret_cast<char*>(&ah), sizeof(ah))) return false;
    if (ah.magic != BCON_MAGIC || ah.type != AssetType::MESH) return false;

    {
        MeshPayloadHeader h{};
        if (!f.read(reinterpret_cast<char*>(&h), sizeof(h))) return false;
        if (has_flag((MeshFlags)h.flags, MeshFlags::SKINNED)) {
            MeshRigHeader rh{};
            if (f.read(reinterpret_cast<char*>(&rh), sizeof(rh))) r_stats.joints = rh.joint_count;
        }
        r_stats.vertices = h.source_vertex_count;
        r_stats.morphs = h.morph_count;
        r_stats.triangles = h.lod0_tri_count;
        r_stats.hair_triangles = h.hair_tri_count;
        r_stats.slots = h.slot_count;
        r_stats.meshlets = h.meshlet_count;
        r_stats.meshlet_vertices = h.vertex_count;
        r_stats.meshlet_triangles = h.tri_count;
        r_stats.lods = h.lod_count;
        r_stats.size = h.pos_extent;
        r_stats.bounds_min = h.pos_min;
        return true;
    }
}

size_t mesh_rig_bytes(const MeshRigHeader& p_header)
{
    return sizeof(MeshRigHeader) + (size_t)p_header.joint_count * sizeof(mat4) + p_header.name_bytes;
}

static bool _seek_rig(std::fstream& r_file)
{
    AssetHeader ah{};
    if (!r_file.read(reinterpret_cast<char*>(&ah), sizeof(ah))) return false;
    if (ah.magic != BCON_MAGIC || ah.type != AssetType::MESH || ah.version != MESH_VERSION) return false;
    MeshPayloadHeader header{};
    if (!r_file.read(reinterpret_cast<char*>(&header), sizeof(header))) return false;
    return has_flag((MeshFlags)header.flags, MeshFlags::SKINNED);
}

bool mesh_parse_rig(const uint8_t* p_data, size_t p_size, MeshRig& r_rig)
{
    r_rig = {};
    MeshRigHeader rh{};
    if (p_size < sizeof(rh)) return false;
    std::memcpy(&rh, p_data, sizeof(rh));
    if (rh.joint_count > MESH_MAX_JOINTS || p_size < mesh_rig_bytes(rh)) return false;

    const uint8_t* binds = p_data + sizeof(rh);
    const char* text = reinterpret_cast<const char*>(binds + (size_t)rh.joint_count * sizeof(mat4));
    r_rig.skeleton = rh.skeleton;
    r_rig.inverse_binds.resize(rh.joint_count);
    if (rh.joint_count) std::memcpy(r_rig.inverse_binds.data(), binds, (size_t)rh.joint_count * sizeof(mat4));

    size_t at = 0;
    r_rig.joints.resize(rh.joint_count);
    for (uint32_t i = 0; i < rh.joint_count; ++i) {
        const size_t len = strnlen(text + at, rh.name_bytes - at);
        if (at + len >= rh.name_bytes) return false;
        r_rig.joints[i].assign(text + at, len);
        at += len + 1;
    }
    return true;
}

bool mesh_read_info(const std::filesystem::path& p_bin, MeshInfo& r_info)
{
    r_info = {};
    std::ifstream f(p_bin, std::ios::binary);
    AssetHeader ah{};
    MeshPayloadHeader header{};
    if (!f || !f.read(reinterpret_cast<char*>(&ah), sizeof(ah)) || ah.magic != BCON_MAGIC || ah.type != AssetType::MESH || !asset_version_supported(AssetType::MESH, ah.version)) return false;
    if (!f.read(reinterpret_cast<char*>(&header), sizeof(header))) return false;
    r_info.bounds_sphere = header.bounds_sphere;
    if (!has_flag((MeshFlags)header.flags, MeshFlags::SKINNED)) return true;

    MeshRigHeader rh{};
    if (!f.read(reinterpret_cast<char*>(&rh), sizeof(rh)) || rh.joint_count > MESH_MAX_JOINTS) return false;
    const std::vector<uint8_t> block = _read_range(f, sizeof(ah) + sizeof(header), mesh_rig_bytes(rh));
    return !block.empty() && mesh_parse_rig(block.data(), block.size(), r_info.rig);
}

bool mesh_read_rig(const std::filesystem::path& p_bin, MeshRig& r_rig)
{
    r_rig = {};
    std::fstream f(p_bin, std::ios::in | std::ios::binary);
    MeshRigHeader rh{};
    if (!_seek_rig(f) || !f.read(reinterpret_cast<char*>(&rh), sizeof(rh)) || rh.joint_count > MESH_MAX_JOINTS) return false;

    std::vector<uint8_t> block(mesh_rig_bytes(rh));
    std::memcpy(block.data(), &rh, sizeof(rh));
    if (!f.read(reinterpret_cast<char*>(block.data() + sizeof(rh)), (std::streamsize)(block.size() - sizeof(rh)))) return false;
    f.close();
    if (!mesh_parse_rig(block.data(), block.size(), r_rig)) return false;
    return true;
}

static bool _section_table(std::ifstream& r_file, uint64_t p_file_size, uint64_t& r_table_at, MeshPayloadHeader& r_header)
{
    const std::vector<uint8_t> head = _read_range(r_file, 0, std::min<uint64_t>(p_file_size, sizeof(AssetHeader) + sizeof(MeshPayloadHeader) + sizeof(MeshRigHeader)));
    if (head.size() < sizeof(AssetHeader) + sizeof(MeshPayloadHeader)) return false;
    AssetHeader ah;
    std::memcpy(&ah, head.data(), sizeof(ah));
    if (ah.magic != BCON_MAGIC || ah.type != AssetType::MESH || ah.version != MESH_VERSION) return false;
    std::memcpy(&r_header, head.data() + sizeof(ah), sizeof(r_header));
    if (r_header.section_count > 16) return false;
    uint64_t at = sizeof(AssetHeader) + sizeof(MeshPayloadHeader);
    if (r_header.flags & (uint32_t)MeshFlags::SKINNED) {
        if (head.size() < at + sizeof(MeshRigHeader)) return false;
        MeshRigHeader rh;
        std::memcpy(&rh, head.data() + at, sizeof(rh));
        if (rh.joint_count > MESH_MAX_JOINTS) return false;
        at += mesh_rig_bytes(rh);
    }
    if (at + (uint64_t)r_header.section_count * sizeof(MeshSection) > p_file_size) return false;
    r_table_at = at;
    return true;
}

static int _section_entry(std::ifstream& r_file, uint64_t p_file_size, MeshSectionType p_type, uint64_t& r_table_at, MeshSection& r_section, std::vector<MeshSection>* r_all = nullptr)
{
    MeshPayloadHeader h{};
    if (!_section_table(r_file, p_file_size, r_table_at, h)) return -1;
    const std::vector<uint8_t> table = _read_range(r_file, r_table_at, (uint64_t)h.section_count * sizeof(MeshSection));
    if (table.size() != (size_t)h.section_count * sizeof(MeshSection)) return -1;
    if (r_all) {
        r_all->resize(h.section_count);
        if (h.section_count) std::memcpy(r_all->data(), table.data(), table.size());
    }
    int found = -1;
    for (uint32_t i = 0; i < h.section_count && found < 0; i++) {
        std::memcpy(&r_section, table.data() + (size_t)i * sizeof(MeshSection), sizeof(MeshSection));
        if (r_section.type == p_type) found = (int)i;
    }
    return found;
}

static int _collision_entry(std::ifstream& r_file, uint64_t p_file_size, uint64_t& r_table_at, MeshSection& r_section)
{
    return _section_entry(r_file, p_file_size, MeshSectionType::COLLISION, r_table_at, r_section);
}

bool mesh_read_collision(const std::filesystem::path& p_bin, std::vector<uint8_t>& r_collision)
{
    r_collision.clear();
    std::error_code ec;
    const uint64_t size = std::filesystem::file_size(p_bin, ec);
    if (ec) return false;
    std::ifstream f(p_bin, std::ios::binary);
    if (!f) return false;
    uint64_t table_at = 0;
    MeshSection section{};
    if (_collision_entry(f, size, table_at, section) < 0 || section.size == 0 || section.offset + section.size > size) return false;
    r_collision = _read_range(f, section.offset, section.size);
    return r_collision.size() == section.size;
}

bool mesh_has_collision_slot(const std::filesystem::path& p_bin)
{
    std::error_code ec;
    const uint64_t size = std::filesystem::file_size(p_bin, ec);
    if (ec) return false;
    std::ifstream f(p_bin, std::ios::binary);
    if (!f) return false;
    uint64_t table_at = 0;
    MeshSection section{};
    return _collision_entry(f, size, table_at, section) >= 0;
}

MeshCollisionWrite mesh_write_collision(const std::filesystem::path& p_src, const std::filesystem::path& p_dst, const std::vector<uint8_t>& p_collision)
{
    using enum MeshCollisionWrite;
    std::error_code ec;
    const uint64_t size = std::filesystem::file_size(p_src, ec);
    if (ec) return FAILED;
    std::ifstream f(p_src, std::ios::binary);
    if (!f) return FAILED;
    uint64_t table_at = 0;
    MeshSection section{};
    const int index = _collision_entry(f, size, table_at, section);
    if (index < 0) return NO_SLOT;
    if (section.offset + section.size != size) return FAILED;

    std::vector<uint8_t> bytes = _read_range(f, 0, section.offset);
    f.close();
    if (bytes.size() != section.offset) return FAILED;
    if (bytes.size() + p_collision.size() > UINT32_MAX) return FAILED;
    bytes.insert(bytes.end(), p_collision.begin(), p_collision.end());

    section.size = p_collision.size();
    std::memcpy(bytes.data() + table_at + (size_t)index * sizeof(MeshSection), &section, sizeof(section));
    AssetHeader ah;
    std::memcpy(&ah, bytes.data(), sizeof(ah));
    ah.payload_size = (uint32_t)(bytes.size() - sizeof(AssetHeader));
    std::memcpy(bytes.data(), &ah, sizeof(ah));

    std::filesystem::create_directories(p_dst.parent_path(), ec);
    return write_file_atomic(p_dst, bytes.data(), bytes.size()) ? OK : FAILED;
}

bool mesh_read_section(const std::filesystem::path& p_bin, MeshSectionType p_type, std::vector<uint8_t>& r_bytes, Guid* r_guid)
{
    r_bytes.clear();
    std::error_code ec;
    const uint64_t size = std::filesystem::file_size(p_bin, ec);
    if (ec) return false;
    std::ifstream f(p_bin, std::ios::binary);
    if (!f) return false;
    uint64_t table_at = 0;
    MeshSection section{};
    if (_section_entry(f, size, p_type, table_at, section) < 0 || section.size == 0 || section.offset + section.size > size) return false;
    if (r_guid) {
        const std::vector<uint8_t> head = _read_range(f, 0, sizeof(AssetHeader));
        if (head.size() != sizeof(AssetHeader)) return false;
        AssetHeader ah;
        std::memcpy(&ah, head.data(), sizeof(ah));
        *r_guid = ah.guid;
    }
    r_bytes = _read_range(f, section.offset, section.size);
    return r_bytes.size() == section.size;
}

bool mesh_read_hair_grid(const std::filesystem::path& p_bin, MeshHairGrid& r_grid)
{
    r_grid = {};
    std::vector<uint8_t> bytes;
    if (!mesh_read_section(p_bin, MeshSectionType::HAIR_GRID, bytes) || bytes.size() < sizeof(MeshHairGridHeader)) return false;
    size_t at = 0;
    if (!_read(bytes, at, &r_grid.header, 1)) return false;
    const uint64_t count = (uint64_t)r_grid.header.dims.x * r_grid.header.dims.y * r_grid.header.dims.z;
    if (count == 0 || (bytes.size() - at) % sizeof(MeshHairPoint) || (bytes.size() - at) / sizeof(MeshHairPoint) != count) return false;
    r_grid.points.resize((size_t)count);
    return _read(bytes, at, r_grid.points.data(), r_grid.points.size());
}

bool mesh_replace_section(const std::filesystem::path& p_bin, MeshSectionType p_type, const std::vector<uint8_t>& p_bytes)
{
    std::error_code ec;
    const uint64_t size = std::filesystem::file_size(p_bin, ec);
    if (ec) return false;
    std::ifstream f(p_bin, std::ios::binary);
    if (!f) return false;
    uint64_t table_at = 0;
    MeshSection target{};
    std::vector<MeshSection> all;
    const int index = _section_entry(f, size, p_type, table_at, target, &all);
    if (index < 0 || target.offset + target.size > size) return false;

    uint64_t span_end = size;
    for (size_t i = (size_t)index + 1; i < all.size(); i++) {
        const MeshSection& s = all[i];
        if (s.offset < target.offset) return false;
        if (s.type == MeshSectionType::RASTER_RESIDENT || s.type == MeshSectionType::RASTER_PAGES) return false;
        span_end = std::min(span_end, s.offset);
    }
    if (span_end < target.offset + target.size) return false;

    std::vector<uint8_t> bytes = _read_range(f, 0, size);
    f.close();
    if (bytes.size() != size) return false;
    const int64_t delta = (int64_t)p_bytes.size() - (int64_t)(span_end - target.offset);
    if ((int64_t)size + delta > (int64_t)UINT32_MAX) return false;

    std::vector<uint8_t> out;
    out.reserve((size_t)((int64_t)size + delta));
    out.insert(out.end(), bytes.begin(), bytes.begin() + (ptrdiff_t)target.offset);
    out.insert(out.end(), p_bytes.begin(), p_bytes.end());
    out.insert(out.end(), bytes.begin() + (ptrdiff_t)span_end, bytes.end());

    for (size_t i = 0; i < all.size(); i++) {
        MeshSection s = all[i];
        if ((int)i == index) s.size = p_bytes.size();
        else if ((int)i > index) s.offset = (uint64_t)((int64_t)s.offset + delta);
        std::memcpy(out.data() + table_at + i * sizeof(MeshSection), &s, sizeof(s));
    }
    AssetHeader ah;
    std::memcpy(&ah, out.data(), sizeof(ah));
    ah.payload_size = (uint32_t)(out.size() - sizeof(AssetHeader));
    std::memcpy(out.data(), &ah, sizeof(ah));
    return write_file_atomic(p_bin, out.data(), out.size());
}

bool mesh_read_materials(const std::filesystem::path& p_bin, std::vector<Guid>& r_materials, Guid* r_guid)
{
    r_materials.clear();
    std::vector<uint8_t> bytes;
    if (!mesh_read_section(p_bin, MeshSectionType::MATERIALS, bytes, r_guid) || bytes.size() % sizeof(Guid)) return false;
    r_materials.resize(bytes.size() / sizeof(Guid));
    std::memcpy(r_materials.data(), bytes.data(), bytes.size());
    return true;
}

bool mesh_write_materials(const std::filesystem::path& p_bin, const std::vector<Guid>& p_materials)
{
    std::vector<Guid> current;
    mesh_read_materials(p_bin, current);
    if (current == p_materials) return true;
    std::vector<uint8_t> bytes(p_materials.size() * sizeof(Guid));
    if (!bytes.empty()) std::memcpy(bytes.data(), p_materials.data(), bytes.size());
    return mesh_replace_section(p_bin, MeshSectionType::MATERIALS, bytes);
}

bool mesh_asset_materials(const std::filesystem::path& p_mesh_asset, Guid& r_guid, std::vector<Guid>& r_materials, std::vector<std::string>* r_slot_names)
{
    r_materials.clear();
    if (r_slot_names) r_slot_names->clear();
    toml::table tbl;
    try { tbl = toml::parse_file(p_mesh_asset.string()); }
    catch (const toml::parse_error&) { return false; }
    if (asset_type_from_u32((uint32_t)tbl["asset"]["type"].value_or<int64_t>(0)) != AssetType::MESH) return false;
    r_guid = Guid::from_string(tbl["asset"]["guid"].value_or(std::string{}));
    if (const toml::array* arr = tbl[asset_type_section(AssetType::MESH)]["materials"].as_array()) {
        for (const toml::node& n : *arr) r_materials.push_back(Guid::from_string(n.value_or(std::string{})));
    }
    const toml::array* names = r_slot_names ? tbl[asset_type_section(AssetType::MESH)]["slot_names"].as_array() : nullptr;
    if (names) for (const toml::node& n : *names) r_slot_names->push_back(n.value_or(std::string{}));
    return r_guid.valid();
}

std::string mesh_slot_label(const std::vector<std::string>& p_slot_names, uint32_t p_slot)
{
    if (p_slot < p_slot_names.size() && !p_slot_names[p_slot].empty()) return p_slot_names[p_slot];
    return "Slot " + std::to_string(p_slot);
}

bool mesh_save_asset_materials(const std::filesystem::path& p_mesh_asset, const std::vector<Guid>& p_materials)
{
    toml::table tbl;
    try { tbl = toml::parse_file(p_mesh_asset.string()); }
    catch (const toml::parse_error&) { return false; }
    toml::table* mesh = tbl[asset_type_section(AssetType::MESH)].as_table();
    if (!mesh) {
        tbl.insert_or_assign(std::string(asset_type_section(AssetType::MESH)), toml::table{});
        mesh = tbl[asset_type_section(AssetType::MESH)].as_table();
    }
    toml::array slots;
    for (Guid m : p_materials) slots.push_back(m.valid() ? m.to_string() : std::string{});
    mesh->insert_or_assign("materials", std::move(slots));
    std::ostringstream ss;
    ss << tbl;
    return write_file_atomic(p_mesh_asset, ss.str());
}

}
