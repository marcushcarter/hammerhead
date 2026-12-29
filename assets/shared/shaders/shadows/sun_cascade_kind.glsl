#ifndef SUN_CASCADE_KIND_GLSL
#define SUN_CASCADE_KIND_GLSL

#include "geometry/geometry.glsl"
#include "geometry/compact_draw.glsl"
#include "shadows/sun_cascade_common.glsl"

uint sun_cascade_kind(GeometryBuffer p_geometry, uint p_entry, bool p_mixed, bool p_solid) {
    const uint bin = slot_bin(p_entry);
    if ((bin & RASTER_BIN_TRANSLUCENT) != 0u) return SUN_CASCADE_KINDS;
    if ((p_geometry.materials.data[slot_material(p_entry)].flags & MATERIAL_FLAG_NO_SHADOW) != 0u) return SUN_CASCADE_KINDS;
    if (p_solid) return SUN_CASCADE_TWO_SIDED;
    if ((bin & RASTER_BIN_MASKED) != 0u) return p_mixed ? SUN_CASCADE_MIXED : SUN_CASCADE_MASKED;
    if ((bin & RASTER_BIN_TWO_SIDED) != 0u) return SUN_CASCADE_TWO_SIDED;
    return SUN_CASCADE_OPAQUE;
}

#endif
