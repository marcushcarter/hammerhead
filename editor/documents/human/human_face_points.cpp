#include <editor/documents/human/human_face_points.h>
#include <core/base/debug_draw.h>
#include <editor/assets/human_face_points.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <iterator>
#include <string>

namespace hh {

struct FaceChain
{
    uint32_t first;
    uint32_t last;
    bool closed;
};

static constexpr FaceChain CHAINS[] = {
    { 0, 16, false }, { 17, 21, false }, { 22, 26, false }, { 27, 30, false }, { 31, 35, false },
    { 36, 41, true }, { 42, 47, true }, { 48, 59, true }, { 60, 67, true },
};
static_assert(std::size(HUMAN_FACE_POINTS) == 68);

static vec3 _normal(i16vec2 p_packed)
{
    const vec2 e = vec2(p_packed) / 32767.0f;
    vec3 n(e.x, e.y, 1.0f - std::abs(e.x) - std::abs(e.y));
    if (n.z < 0.0f) {
        const float x = n.x;
        n.x = (1.0f - std::abs(n.y)) * (x < 0.0f ? -1.0f : 1.0f);
        n.y = (1.0f - std::abs(x)) * (n.y < 0.0f ? -1.0f : 1.0f);
    }
    return normalize(n);
}

bool HumanFacePoints::load(const std::filesystem::path& p_bin)
{
    points.clear();
    MeshData data;
    std::string error;
    if (!mesh_load(p_bin, data, error) || data.lods.empty() || !data.skinned() || data.morphs.size() < MESH_MORPH_HEADER_WORDS) return false;

    const MeshLod& lod = data.lods.front();
    const uint32_t first = data.pages[lod.page_first].vertex_first;
    const MeshPage& tail = data.pages[lod.page_first + lod.page_count - 1];
    const uint32_t end = tail.vertex_first + tail.vertex_count;

    uint32_t match[std::size(HUMAN_FACE_POINTS)];
    float best[std::size(HUMAN_FACE_POINTS)];
    std::fill(std::begin(best), std::end(best), FLT_MAX);
    for (uint32_t v = first; v < end; v++) {
        const vec3 p = data.header.pos_min + vec3(data.vertices[v].position.position) / 65535.0f * data.header.pos_extent;
        for (size_t i = 0; i < std::size(HUMAN_FACE_POINTS); i++) {
            const float d = distance(p, HUMAN_FACE_POINTS[i].position);
            if (d >= best[i] || d > MATCH_MAX_DISTANCE) continue;
            const float score = d + MATCH_NORMAL_WEIGHT * (1.0f - dot(_normal(data.vertices[v].attributes.normal), HUMAN_FACE_POINTS[i].normal));
            if (score >= best[i]) continue;
            best[i] = score;
            match[i] = v;
        }
    }
    for (const float b : best) if (b == FLT_MAX) return false;

    MeshMorphHeader morphs;
    std::memcpy(&morphs, data.morphs.data(), sizeof(morphs));
    const auto axis = [&](uint32_t p_bits) { return (float)(int16_t)(uint16_t)p_bits / 32767.0f * morphs.scale; };
    for (const uint32_t v : match) {
        Point& point = points.emplace_back();
        point.position = data.header.pos_min + vec3(data.vertices[v].position.position) / 65535.0f * data.header.pos_extent;
        point.skin = data.skin[v];
        for (uint32_t i = data.morphs[MESH_MORPH_HEADER_WORDS + v]; i < data.morphs[MESH_MORPH_HEADER_WORDS + v + 1]; i++) {
            const uint32_t* e = data.morphs.data() + morphs.entries + (size_t)i * MESH_MORPH_ENTRY_WORDS;
            point.moves.push_back({ e[1] >> 16, vec3(axis(e[0]), axis(e[0] >> 16), axis(e[1])) });
        }
    }
    return true;
}

std::vector<vec3> HumanFacePoints::positions(const std::vector<mat4>& p_skin, const std::vector<float>& p_morphs) const
{
    std::vector<vec3> out;
    for (const Point& point : points) {
        vec3 p = point.position;
        for (const Move& m : point.moves) if (m.morph < p_morphs.size()) p += m.offset * p_morphs[m.morph];
        vec4 posed(0.0f);
        for (int i = 0; i < 4; i++) {
            if (point.skin.weights[i] && point.skin.joints[i] < p_skin.size()) posed += p_skin[point.skin.joints[i]] * vec4(p, 1.0f) * (float)point.skin.weights[i];
        }
        out.push_back(posed.w > 0.0f ? vec3(posed) / posed.w : p);
    }
    return out;
}

void HumanFacePoints::draw(DebugDraw& r_draw, const std::vector<mat4>& p_skin, const std::vector<float>& p_morphs) const
{
    if (points.empty()) return;
    const std::vector<vec3> at = positions(p_skin, p_morphs);
    for (const FaceChain& c : CHAINS) {
        for (uint32_t i = c.first; i <= c.last; i++) {
            r_draw.point(at[i], POINT_RADIUS_PX, { .color = DebugDraw::CYAN, .category = DebugCategory::BONES, .xray = true });
            if (i == c.last && !c.closed) break;
            r_draw.line(at[i], at[i == c.last ? c.first : i + 1], { .color = DebugDraw::CYAN, .category = DebugCategory::BONES, .xray = true, .width = 1.0f });
        }
    }
}

}
