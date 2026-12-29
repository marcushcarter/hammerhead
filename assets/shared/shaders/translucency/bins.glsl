#ifndef TRANSLUCENCY_BINS_GLSL
#define TRANSLUCENCY_BINS_GLSL

#include "translucency/common.glsl"
#include "geometry/compact_draw.glsl"

bool bin_drawn(uint p_entry, uint p_bins, bool p_all_slots) {
    const uint bin = slot_bin(p_entry);
    return (p_all_slots || (bin & RASTER_BIN_TRANSLUCENT) != 0u) && ((p_bins >> (bin & TRANSLUCENCY_BIN_MASK)) & 1u) != 0u;
}

#endif
