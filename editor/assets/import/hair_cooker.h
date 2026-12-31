#pragma once
#include <editor/assets/import/mesh_cooker_internal.h>
#include <vector>

namespace hh {

std::vector<std::vector<uint32_t>> hair_rank_cards(const std::vector<SrcVert>& p_verts, const std::vector<uint32_t>& p_hair);
bool hair_unbury(const std::vector<SrcVert>& p_verts, const std::vector<uint32_t>& p_body, const GatheredMesh& p_src, const ImportStep& p_step, std::vector<uint32_t>& r_hair);
float hair_lod(const std::vector<SrcVert>& p_verts, const std::vector<std::vector<uint32_t>>& p_cards, size_t p_tri_count, size_t p_source_tris, uint32_t p_lod, LodParts& r_parts);

}
