#pragma once
#include <editor/assets/preview/material_preview_mesh.h>
#include <cstdint>

namespace hh {

enum class PreviewShape : uint8_t { PLANE, SPHERE, CUBE, SHADER_BALL, CLOTH, FLUID, COUNT };

MaterialPreviewMesh preview_shape_load(PreviewShape p_shape);

}
