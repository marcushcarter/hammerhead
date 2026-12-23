#pragma once
#include <core/rendering/trace_mesh.h>
#include <cstdint>

namespace hh {

enum class PreviewShape : uint8_t { PLANE, SPHERE, CUBE, SHADER_BALL, CLOTH, FLUID, COUNT };

TraceMesh preview_shape_load(PreviewShape p_shape);

}
