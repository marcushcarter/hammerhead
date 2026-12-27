#ifndef MATERIAL_PARTICLE_GLSL
#define MATERIAL_PARTICLE_GLSL

bool resolve_particle(uint p_vis, vec2 p_ndc, vec3 p_dir, vec3 p_ddx, vec3 p_ddy, bool p_motion, out Surface r_s) {
    surface_defaults(r_s, DEFAULT_ROUGHNESS);
    if (all(equal(uvec2(pc.particles), uvec2(0u)))) return false;

    const Particle p = pc.particles.particles.data[vis_particle(p_vis)];
    const ParticleType type = pc.particles.types.data[p.type];
    const ParticleCell cell = pc.particles.cells.data[p.cell];
    const uint tri = vis_triangle(p_vis);
    const ParticleVertex v0 = particle_vertex(type.segments, p.bend, cell, tri, 0u);
    const ParticleVertex v1 = particle_vertex(type.segments, p.bend, cell, tri, 1u);
    const ParticleVertex v2 = particle_vertex(type.segments, p.bend, cell, tri, 2u);

    const vec3 origin = p.position - pc.camera.position.xyz;
    const vec3 p0 = origin + particle_orient(pc.camera, type, p.position, p.rotation, v0.position * p.size);
    const vec3 p1 = origin + particle_orient(pc.camera, type, p.position, p.rotation, v1.position * p.size);
    const vec3 p2 = origin + particle_orient(pc.camera, type, p.position, p.rotation, v2.position * p.size);
    const vec3 e1 = p1 - p0;
    const vec3 e2 = p2 - p0;
    const vec3 edge_d = cross(e2, e1);
    const vec3 edge_u = cross(p0, e2);
    const vec3 edge_v = cross(e1, p0);
    const vec3 hit = vec3(dot(p_dir, edge_d), dot(p_dir, edge_u), dot(p_dir, edge_v));
    if (abs(hit.x) < 1e-20) return false;
    const vec2 bary = hit.yz / hit.x;
    const vec3 b = vec3(1.0 - bary.x - bary.y, bary);

    const vec3 local_n = v0.normal * b.x + v1.normal * b.y + v2.normal * b.z;
    const vec3 n = normalize(particle_orient(pc.camera, type, p.position, p.rotation, local_n));
    const bool flip = hit.x * dot(edge_d, n) > 0.0;
    const vec3 side_n = flip ? -n : n;
    r_s.normal = side_n;

    if (p_motion) {
        const vec3 local = (v0.position * b.x + v1.position * b.y + v2.position * b.z) * p.size;
        const vec3 prev_world = p.prev_position + particle_orient(pc.camera, type, p.prev_position, p.prev_rotation, local);
        const vec4 prev_clip = pc.camera.prev_view_proj * vec4(prev_world, 1.0);
        if (prev_clip.w > 0.0) r_s.motion = ((p_ndc - pc.camera.jitter.xy) - (prev_clip.xy / prev_clip.w - pc.camera.jitter.zw)) * 0.5;
    }

    const Material m = pc.geometry.materials.data[type.material];
    const uint source_model = material_model(m);
    const bool plain = (pc.flags & RESOLVE_PLAIN) != 0u;
    const bool foliage = source_model == MODEL_FOLIAGE && !plain;
    const uint model = foliage || source_model == MODEL_UNLIT ? source_model : MODEL_DEFAULT_LIT;
    r_s.bits = model & GB_MODEL_MASK;
    if (plain) return true;
    if ((type.flags & PARTICLE_SHOW_STATE) != 0u) {
        r_s.bits = MODEL_UNLIT & GB_MODEL_MASK;
        r_s.albedo = srgb_to_linear(unpackUnorm4x8(p.tint).rgb);
        return true;
    }

    r_s.albedo = srgb_to_linear(unpackUnorm4x8(p.tint).rgb) * srgb_to_linear(unpackUnorm4x8(m.color).rgb);
    r_s.roughness = material_roughness(m);
    r_s.metallic = material_metallic(m);
    vec3 backlight = vec3(0.0);
    if (foliage) {
        const vec4 tint = unpackUnorm4x8(m.model_color);
        backlight = srgb_to_linear(tint.rgb) * tint.a;
    }

    if (material_has(m, MATERIAL_FLAG_UV)) {
        const vec2 d1 = v1.uv - v0.uv;
        const vec2 d2 = v2.uv - v0.uv;
        const vec2 uv = v0.uv + d1 * bary.x + d2 * bary.y;
        const vec3 hit_dx = hit + vec3(dot(p_ddx, edge_d), dot(p_ddx, edge_u), dot(p_ddx, edge_v));
        const vec3 hit_dy = hit + vec3(dot(p_ddy, edge_d), dot(p_ddy, edge_u), dot(p_ddy, edge_v));
        const vec2 bary_dx = abs(hit_dx.x) < 1e-20 ? vec2(0.0) : hit_dx.yz / hit_dx.x - bary;
        const vec2 bary_dy = abs(hit_dy.x) < 1e-20 ? vec2(0.0) : hit_dy.yz / hit_dy.x - bary;
        const vec2 uv_dx = d1 * bary_dx.x + d2 * bary_dx.y;
        const vec2 uv_dy = d1 * bary_dy.x + d2 * bary_dy.y;

        request_texture(m.mask_tex, uv_dx, uv_dy);
        if (m.base_tex != TEXTURE_NONE) r_s.albedo *= sample_grad(m.base_tex, uv, uv_dx, uv_dy).rgb;
        uint cached_tex = TEXTURE_NONE;
        vec4 cached = vec4(1.0);
        if (m.roughness_tex != TEXTURE_NONE) r_s.roughness *= sample_channel(m.roughness_tex, material_roughness_channel(m), uv, uv_dx, uv_dy, cached_tex, cached);
        if (m.metallic_tex != TEXTURE_NONE) r_s.metallic *= sample_channel(m.metallic_tex, material_metallic_channel(m), uv, uv_dx, uv_dy, cached_tex, cached);
        if (m.ao_tex != TEXTURE_NONE) r_s.ao = mix(1.0, sample_channel(m.ao_tex, material_ao_channel(m), uv, uv_dx, uv_dy, cached_tex, cached), material_ao_scale(m));
        if (foliage && m.model_data != TEXTURE_NONE) backlight *= sample_channel(m.model_data, m.model_params, uv, uv_dx, uv_dy, cached_tex, cached);

        vec3 t, bt;
        if (m.normal_tex != TEXTURE_NONE && material_tangents(e1, e2, d1, d2, n, t, bt)) {
            const float footprint = material_footprint(uv_dx, uv_dy) * pc.mip_scale;
            const float scale = material_normal_scale(m);
            const float a = r_s.roughness * r_s.roughness;
            const float detail = source_model == MODEL_EYE || source_model == MODEL_SKIN ? 0.0 : uintBitsToFloat(m.model_extra);
            r_s.roughness = sqrt(sqrt(min(a * a + detail * scale * scale * material_normal_lost(footprint), 1.0)));
            const float fade = material_lod_fade(MATERIAL_LOD_NORMAL, footprint);
            if (fade < 1.0) {
                const vec3 mapped = material_normal(sample_grad(m.normal_tex, uv, uv_dx, uv_dy).rg, scale * (1.0 - fade), t, bt, n);
                r_s.normal = flip ? -mapped : mapped;
            }
        }
    }
    if (foliage) r_s.custom = gbuffer_pack_rgb9e5(backlight);
    return true;
}

#endif
