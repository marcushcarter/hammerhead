#ifndef RESOLVE_MESH_GLSL
#define RESOLVE_MESH_GLSL

#include "material/eye_surface.glsl"
#include "material/hair_surface.glsl"
#include "material/resolve_surface.glsl"

struct Object {
    vec3 m0;
    vec3 m1;
    vec3 m2;
    vec3 m3;
    vec3 c0;
    vec3 c1;
    vec3 c2;
    vec3 pos_min;
    vec3 pos_extent;
    vec2 uv_min;
    vec2 uv_extent;
    uint transform_id;
    uint slot_base;
    uint slot_count;
    uint mesh_id;
    uint skin_id;
};

struct Triangle {
    vec3 l0;
    vec3 l1;
    vec3 l2;
    vec3 n0;
    vec3 n1;
    vec3 n2;
    uint slot;
};

Object load_object(uint p_inst) {
    Object o;
    const uint mesh_id = pc.instances.data[p_inst].mesh_id;
    o.transform_id = pc.instances.data[p_inst].transform_id;
    o.slot_base = pc.instances.data[p_inst].slot_base;
    o.mesh_id = mesh_id;
    o.skin_id = pc.instances.data[p_inst].skin_id;
    const mat4 mtx = pc.transforms.data[o.transform_id].curr_mtx;
    o.m0 = mtx[0].xyz;
    o.m1 = mtx[1].xyz;
    o.m2 = mtx[2].xyz;
    o.m3 = mtx[3].xyz;
    o.c0 = cross(o.m1, o.m2);
    o.c1 = cross(o.m2, o.m0);
    o.c2 = cross(o.m0, o.m1);
    o.pos_min = pc.geometry.meshes.data[mesh_id].pos_min;
    o.pos_extent = pc.geometry.meshes.data[mesh_id].pos_extent;
    o.uv_min = pc.geometry.meshes.data[mesh_id].uv_min;
    o.uv_extent = pc.geometry.meshes.data[mesh_id].uv_extent;
    o.slot_count = pc.geometry.meshes.data[mesh_id].slot_count;
    return o;
}

uvec3 load_triangle_locals(uint p_meshlet, uint p_tri, out uint r_slot) {
    const uint tri_index = pc.geometry.meshlets.data[p_meshlet].index_base / 3u + p_tri;
    const uint lt = pc.geometry.local_triangles.data[tri_index];
    r_slot = lt >> 24u;
    if (r_slot == LOCAL_TRI_SLOT_OVERFLOW) r_slot = pc.geometry.tri_slots.data[tri_index];
    return uvec3(lt & 0xFFu, (lt >> 8u) & 0xFFu, (lt >> 16u) & 0xFFu);
}

vec3 object_to_world_rel(Object p_o, vec3 p_cam, vec3 p_local) {
    return p_o.m0 * p_local.x + p_o.m1 * p_local.y + p_o.m2 * p_local.z + (p_o.m3 - p_cam);
}

void load_mesh_vertices(Object p_o, uint p_meshlet, uvec3 p_locals, MeshletStreams p_streams, bool p_motion, inout Triangle r_tri, out vec3 r_prev0, out vec3 r_prev1, out vec3 r_prev2) {
    SkinCacheBuffer cache = pc.camera.skin_cache;
    SkinRead read;
    if (p_o.skin_id != SKIN_NONE && skin_cache_lookup(cache, pc.camera.skins.data[p_o.skin_id], pc.geometry.meshlets.data[p_meshlet], read)) {
        r_tri.l0 = skin_cache_position(cache, read, p_locals.x);
        r_tri.l1 = skin_cache_position(cache, read, p_locals.y);
        r_tri.l2 = skin_cache_position(cache, read, p_locals.z);
        r_tri.n0 = skin_cache_normal(cache, read, p_locals.x);
        r_tri.n1 = skin_cache_normal(cache, read, p_locals.y);
        r_tri.n2 = skin_cache_normal(cache, read, p_locals.z);
        r_prev0 = r_tri.l0;
        r_prev1 = r_tri.l1;
        r_prev2 = r_tri.l2;
        if (p_motion) {
            r_prev0 = skin_cache_prev_position(cache, read, p_locals.x);
            r_prev1 = skin_cache_prev_position(cache, read, p_locals.y);
            r_prev2 = skin_cache_prev_position(cache, read, p_locals.z);
        }
    } else {
        r_tri.l0 = stream_position(pc.geometry, p_streams, p_locals.x, p_o.pos_min, p_o.pos_extent);
        r_tri.l1 = stream_position(pc.geometry, p_streams, p_locals.y, p_o.pos_min, p_o.pos_extent);
        r_tri.l2 = stream_position(pc.geometry, p_streams, p_locals.z, p_o.pos_min, p_o.pos_extent);
        r_tri.n0 = oct_decode_unnormalized(stream_normal_oct(pc.geometry, p_streams, p_locals.x));
        r_tri.n1 = oct_decode_unnormalized(stream_normal_oct(pc.geometry, p_streams, p_locals.y));
        r_tri.n2 = oct_decode_unnormalized(stream_normal_oct(pc.geometry, p_streams, p_locals.z));
        r_prev0 = r_tri.l0;
        r_prev1 = r_tri.l1;
        r_prev2 = r_tri.l2;
        if (SKIN_FALLBACK && p_o.skin_id != SKIN_NONE) {
            const SkinInstance skin = pc.camera.skins.data[p_o.skin_id];
            const Meshlet meshlet = pc.geometry.meshlets.data[p_meshlet];
            const uint joint_base = skin.joint_base;
            if (p_motion) {
                vec3 unused = r_tri.n0;
                morph_vertex(pc.camera, pc.geometry, skin, p_streams.skin_format, meshlet.lod, meshlet.vertex_offset + p_locals.x, SKIN_PREV, r_prev0, unused);
                morph_vertex(pc.camera, pc.geometry, skin, p_streams.skin_format, meshlet.lod, meshlet.vertex_offset + p_locals.y, SKIN_PREV, r_prev1, unused);
                morph_vertex(pc.camera, pc.geometry, skin, p_streams.skin_format, meshlet.lod, meshlet.vertex_offset + p_locals.z, SKIN_PREV, r_prev2, unused);
            }
            morph_vertex(pc.camera, pc.geometry, skin, p_streams.skin_format, meshlet.lod, meshlet.vertex_offset + p_locals.x, SKIN_CURR, r_tri.l0, r_tri.n0);
            morph_vertex(pc.camera, pc.geometry, skin, p_streams.skin_format, meshlet.lod, meshlet.vertex_offset + p_locals.y, SKIN_CURR, r_tri.l1, r_tri.n1);
            morph_vertex(pc.camera, pc.geometry, skin, p_streams.skin_format, meshlet.lod, meshlet.vertex_offset + p_locals.z, SKIN_CURR, r_tri.l2, r_tri.n2);
            const SkinRows k0 = skin_vertex_rows(pc.camera, pc.geometry, p_streams, p_locals.x, joint_base, SKIN_CURR);
            const SkinRows k1 = skin_vertex_rows(pc.camera, pc.geometry, p_streams, p_locals.y, joint_base, SKIN_CURR);
            const SkinRows k2 = skin_vertex_rows(pc.camera, pc.geometry, p_streams, p_locals.z, joint_base, SKIN_CURR);
            if (p_motion) {
                r_prev0 = skin_point(skin_vertex_rows(pc.camera, pc.geometry, p_streams, p_locals.x, joint_base, SKIN_PREV), r_prev0);
                r_prev1 = skin_point(skin_vertex_rows(pc.camera, pc.geometry, p_streams, p_locals.y, joint_base, SKIN_PREV), r_prev1);
                r_prev2 = skin_point(skin_vertex_rows(pc.camera, pc.geometry, p_streams, p_locals.z, joint_base, SKIN_PREV), r_prev2);
            }
            r_tri.l0 = skin_point(k0, r_tri.l0);
            r_tri.l1 = skin_point(k1, r_tri.l1);
            r_tri.l2 = skin_point(k2, r_tri.l2);
            r_tri.n0 = skin_direction(k0, r_tri.n0);
            r_tri.n1 = skin_direction(k1, r_tri.n1);
            r_tri.n2 = skin_direction(k2, r_tri.n2);
        }
    }
}

const float PORE_TILES_MAX = 255.0;
const float SKIN_PORE_NEAR = 0.00012;
const float SKIN_PORE_FAR = 0.0007;
const float SKIN_PORE_FADE = 0.8;
const float SKIN_PORE_ROUGHNESS = 0.02;
const float SKIN_WIDE_TILES = 0.47;
const float SKIN_WIDE_RELIEF = 1.1;
const float SKIN_PORE_SHADE = 0.45;
const float SKIN_PORE_DRY = 0.25;

struct MeshUv {
    vec2 uv;
    vec2 dx;
    vec2 dy;
};

vec4 sample_uv(uint p_tex, MeshUv p_uv) { return sample_grad(p_tex, p_uv.uv, p_uv.dx, p_uv.dy); }

float skin_face(Material p_m, uint p_face, MeshUv p_uv, inout Surface r_s) {
    const vec4 live = unpackUnorm4x8(p_face);
    const vec4 mask = sample_uv(p_m.model_data, p_uv);
    const vec4 tint = unpackUnorm4x8(p_m.model_color);
    r_s.albedo *= mix(vec3(1.0), srgb_to_linear(tint.rgb), live.x * mask.r * tint.a);
    return p_m.model_extra != TEXTURE_NONE ? min(dot(mask.gba, live.yzw), 1.0) * unpackUnorm4x8(p_m.model_params).z : 0.0;
}

void skin_pores(Material p_m, vec4 p_skin, MeshUv p_uv, float p_scale, inout vec4 r_bump, inout Surface r_s) {
    const float tiles = floor(unpackUnorm4x8(p_m.model_params).w * PORE_TILES_MAX + 0.5);
    const float relief = material_metallic(p_m) * min(p_skin.a * 2.0, 2.0);
    const vec4 pores = sample_grad(p_m.metallic_tex, p_uv.uv * tiles, p_uv.dx * tiles, p_uv.dy * tiles);
    const float wide_tiles = tiles * SKIN_WIDE_TILES;
    const vec4 wide = sample_grad(p_m.metallic_tex, p_uv.uv.yx * wide_tiles, p_uv.dx.yx * wide_tiles, p_uv.dy.yx * wide_tiles);
    const float wide_relief = material_metallic(p_m) * SKIN_WIDE_RELIEF * smoothstep(0.35, 0.95, p_skin.a);
    r_bump.rg += ((pores.rg - 0.5) * relief + (wide.gr - 0.5) * wide_relief) / max(p_scale, 1.0 / 255.0);
    const float cavity = clamp(1.0 - (1.0 - pores.a) * relief - (1.0 - wide.a) * wide_relief, 0.0, 1.0);
    r_bump.a *= cavity;
    r_s.ao *= mix(1.0, cavity, SKIN_PORE_SHADE);
    r_s.roughness = min(r_s.roughness + (1.0 - cavity) * SKIN_PORE_DRY, 1.0);
}

void hair_direction(Material p_m, vec4 p_flow, float p_tilt, MeshUv p_uv, bool p_tangents, vec3 p_n, vec3 p_t, vec3 p_b, inout Surface r_s) {
    const vec4 params = unpackUnorm4x8(p_m.model_params);
    vec2 direction = hair_flow_direction(p_flow);
    float strength = 1.0;
    if (p_m.model_color != TEXTURE_NONE) {
        const vec4 anisotropy = sample_uv(p_m.model_color, p_uv);
        direction = hair_anisotropy_direction(anisotropy);
        strength = anisotropy.b;
    }
    r_s.roughness = hair_anisotropy_roughness(p_m, strength, r_s.roughness);
    const vec3 strand = p_tangents ? hair_tangent(direction, p_tilt, p_n, p_t, p_b) : normalize(cross(p_n, abs(p_n.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
    r_s.metallic = params.z;
    r_s.model_value = params.w;
    r_s.custom = gbuffer_pack_custom(strand, p_flow.z);
}

bool resolve_surface(uint p_vis, vec2 p_ndc, vec3 p_dir, vec3 p_ddx, vec3 p_ddy, bool p_motion, out Surface r_s) {
    surface_defaults(r_s, DEFAULT_ROUGHNESS);

    const uint ref_index = vis_meshlet_ref(p_vis);
    const uvec2 ref = pc.meshlet_refs.data[ref_index];
    r_s.albedo = srgb_to_linear(unpackUnorm4x8(pc.instances.data[ref.x].tint).rgb);
    const Object o = load_object(ref.x);
    Triangle tri;
    const uvec3 lv = load_triangle_locals(ref.y, vis_triangle(p_vis), tri.slot);
    const MeshletStreams streams = meshlet_streams(pc.geometry, ref.y);
    vec3 prev0, prev1, prev2;
    load_mesh_vertices(o, ref.y, lv, streams, p_motion, tri, prev0, prev1, prev2);

    const vec3 cam = pc.camera.position.xyz;
    const vec3 p0 = object_to_world_rel(o, cam, tri.l0);
    const vec3 p1 = object_to_world_rel(o, cam, tri.l1);
    const vec3 p2 = object_to_world_rel(o, cam, tri.l2);

    const vec3 e1 = p1 - p0;
    const vec3 e2 = p2 - p0;
    const vec3 edge_d = cross(e2, e1);
    const vec3 edge_u = cross(p0, e2);
    const vec3 edge_v = cross(e1, p0);
    const vec3 hit = vec3(dot(p_dir, edge_d), dot(p_dir, edge_u), dot(p_dir, edge_v));
    if (abs(hit.x) < 1e-20) return false;
    const vec2 bary = hit.yz / hit.x;
    const vec3 b = vec3(1.0 - bary.x - bary.y, bary);

    const vec3 local_n = tri.n0 * b.x + tri.n1 * b.y + tri.n2 * b.z;
    vec3 n = normalize(o.c0 * local_n.x + o.c1 * local_n.y + o.c2 * local_n.z);

    if (p_motion) {
        const vec3 local = prev0 * b.x + prev1 * b.y + prev2 * b.z;
        const vec4 prev_world = pc.transforms.data[o.transform_id].prev_mtx * vec4(local, 1.0);
        const vec4 prev_clip = pc.camera.prev_view_proj * prev_world;
        if (prev_clip.w > 0.0) r_s.motion = ((p_ndc - pc.camera.jitter.xy) - (prev_clip.xy / prev_clip.w - pc.camera.jitter.zw)) * 0.5;
    }

    const uint material_index = (o.slot_base == 0u || tri.slot >= o.slot_count) ? MATERIAL_DEFAULT : slot_material(pc.geometry.slot_table.data[o.slot_base + tri.slot]);
    const Material m = pc.geometry.materials.data[material_index];
    bool flip = false;
    if (material_two_sided(m)) {
        flip = hit.x * dot(edge_d, n) > 0.0;
    }

    const vec3 side_n = flip ? -n : n;
    r_s.normal = side_n;
    const bool plain = (pc.flags & RESOLVE_PLAIN) != 0u;
    const uint model = plain && gbuffer_has_payload(material_model(m)) ? MODEL_DEFAULT_LIT : material_model(m);
    if (plain) {
        r_s.albedo = vec3(1.0);
    } else {
        const bool flow = model == MODEL_HAIR && m.model_data != TEXTURE_NONE;
        if (model != MODEL_EYE) r_s.albedo *= srgb_to_linear(unpackUnorm4x8(m.color).rgb);
        r_s.roughness = material_roughness(m);
        r_s.metallic = material_metallic(m);
        if (model == MODEL_SKIN) {
            const vec4 params = unpackUnorm4x8(m.model_params);
            r_s.metallic = params.y;
            r_s.model_value = params.x;
            r_s.custom = gbuffer_pack_custom(side_n, 1.0);
        }
        vec3 backlight = vec3(0.0);
        if (model == MODEL_FOLIAGE) {
            const vec4 tint = unpackUnorm4x8(m.model_color);
            backlight = srgb_to_linear(tint.rgb) * tint.a;
        }
        if (material_has(m, MATERIAL_FLAG_UV)) {
            float eye_ao = 1.0;
            vec4 hair_flow = vec4(0.5, 1.0, 0.5, 1.0);
            float hair_tilt = 0.5;
            float hair_open = HAIR_PLAIN_OPEN;
            const vec2 uv0 = stream_uv(pc.geometry, streams, lv.x, o.uv_min, o.uv_extent);
            const vec2 uv1 = stream_uv(pc.geometry, streams, lv.y, o.uv_min, o.uv_extent);
            const vec2 uv2 = stream_uv(pc.geometry, streams, lv.z, o.uv_min, o.uv_extent);
            const vec2 d1 = uv1 - uv0;
            const vec2 d2 = uv2 - uv0;
            const vec2 uv = uv0 + d1 * bary.x + d2 * bary.y;
            const vec3 hit_dx = hit + vec3(dot(p_ddx, edge_d), dot(p_ddx, edge_u), dot(p_ddx, edge_v));
            const vec3 hit_dy = hit + vec3(dot(p_ddy, edge_d), dot(p_ddy, edge_u), dot(p_ddy, edge_v));
            const vec2 bary_dx = abs(hit_dx.x) < 1e-20 ? vec2(0.0) : hit_dx.yz / hit_dx.x - bary;
            const vec2 bary_dy = abs(hit_dy.x) < 1e-20 ? vec2(0.0) : hit_dy.yz / hit_dy.x - bary;
            const vec2 uv_dx = d1 * bary_dx.x + d2 * bary_dx.y;
            const vec2 uv_dy = d1 * bary_dy.x + d2 * bary_dy.y;
            const MeshUv at = MeshUv(uv, uv_dx, uv_dy);
            request_texture(m.mask_tex, uv_dx, uv_dy);
            if (model == MODEL_EYE) {
                const EyeSurface eye = eye_surface(m, EyeTriangle(uv0, uv1, uv2, e1, e2), uv, uv_dx, uv_dy, normalize(p_dir), side_n);
                r_s.albedo *= eye.albedo;
                r_s.normal = eye.normal;
                r_s.roughness = eye.roughness;
                r_s.metallic = eye.fiber * 0.5 + 0.5;
                r_s.model_value = unpackUnorm4x8(m.model_extra).x;
                r_s.custom = eye.custom;
                eye_ao = eye.ao;
            } else if (flow) {
                hair_flow = sample_uv(m.model_data, at);
                const vec3 base = material_has(m, MATERIAL_FLAG_HAIR_STRIPS) ? sample_uv(m.base_tex, at).rgb : vec3(1.0);
                const HairSample hair = hair_sample(m, hair_flow, base);
                r_s.albedo *= hair.color;
                hair_open = hair.open;
                hair_tilt = hair.tilt;
            } else if (m.base_tex != TEXTURE_NONE) {
                r_s.albedo *= sample_uv(m.base_tex, at).rgb;
            }

            const uint face = model == MODEL_SKIN && m.model_data != TEXTURE_NONE && o.skin_id != SKIN_NONE ? pc.camera.skins.data[o.skin_id].face : 0u;
            float wrinkle = 0.0;
            if (face != 0u) wrinkle = skin_face(m, face, at, r_s);

            vec4 skin = SKIN_PLAIN;
            if (model == MODEL_SKIN) {
                if (m.skin_tex != TEXTURE_NONE) skin = skin_map(sample_uv(m.skin_tex, at), m.skin_params);
                r_s.albedo = skin_pigment(r_s.albedo, skin, m.skin_params);
                r_s.roughness = min(r_s.roughness * skin_shine(skin, m.skin_params), 1.0);
                r_s.model_value *= skin_scatter(skin);
            }

            uint cached_tex = TEXTURE_NONE;
            vec4 cached = vec4(1.0);
            if (m.roughness_tex != TEXTURE_NONE) r_s.roughness *= sample_channel(m.roughness_tex, material_roughness_channel(m), uv, uv_dx, uv_dy, cached_tex, cached);
            if (m.metallic_tex != TEXTURE_NONE && model != MODEL_SKIN) r_s.metallic *= sample_channel(m.metallic_tex, material_metallic_channel(m), uv, uv_dx, uv_dy, cached_tex, cached);
            if (m.ao_tex != TEXTURE_NONE) r_s.ao = mix(1.0, sample_channel(m.ao_tex, material_ao_channel(m), uv, uv_dx, uv_dy, cached_tex, cached), material_ao_scale(m));
            r_s.ao *= model == MODEL_HAIR ? hair_open : eye_ao;
            if (model == MODEL_FOLIAGE && m.model_data != TEXTURE_NONE) backlight *= sample_channel(m.model_data, m.model_params, uv, uv_dx, uv_dy, cached_tex, cached);
            vec3 t, bt;
            const bool pored = model == MODEL_SKIN && m.metallic_tex != TEXTURE_NONE;
            const bool tangents = (m.normal_tex != TEXTURE_NONE || pored || model == MODEL_HAIR || wrinkle > 0.0) && material_tangents(e1, e2, d1, d2, n, t, bt);
            if (model == MODEL_HAIR) hair_direction(m, hair_flow, hair_tilt, at, tangents, side_n, t, bt, r_s);
            float normal_fade = 0.0;
            if (m.normal_tex != TEXTURE_NONE && model != MODEL_EYE && model != MODEL_SKIN) {
                const float footprint = material_footprint(uv_dx, uv_dy) * pc.mip_scale;
                const float scale = material_normal_scale(m);
                const float a = r_s.roughness * r_s.roughness;
                normal_fade = material_lod_fade(MATERIAL_LOD_NORMAL, footprint);
                r_s.roughness = sqrt(sqrt(min(a * a + uintBitsToFloat(m.model_extra) * scale * scale * material_normal_lost(footprint), 1.0)));
            }
            vec3 base_n = n;
            if (tangents && wrinkle > 0.0) {
                base_n = material_normal(sample_uv(m.model_extra, at).rg, wrinkle, t, bt, n);
                r_s.normal = flip ? -base_n : base_n;
                r_s.custom = gbuffer_pack_custom(r_s.normal, 1.0);
            }
            if (tangents && (m.normal_tex != TEXTURE_NONE || pored) && normal_fade < 1.0) {
                vec4 bump = vec4(0.5, 0.5, 1.0, 1.0);
                float scale = 1.0;
                if (m.normal_tex != TEXTURE_NONE) {
                    bump = sample_uv(m.normal_tex, at);
                    scale = material_normal_scale(m) * (1.0 - normal_fade);
                }
                if (pored) skin_pores(m, skin, at, scale, bump, r_s);
                if (model == MODEL_SKIN) {
                    const float pixel = length(p0 * b.x + p1 * b.y + p2 * b.z) * length(p_ddx) / length(p_dir);
                    const float fade = smoothstep(SKIN_PORE_NEAR, SKIN_PORE_FAR, pixel);
                    scale *= 1.0 - SKIN_PORE_FADE * fade;
                    const vec3 smoothed = material_normal(bump.rg, scale * SKIN_DIFFUSE_NORMAL, t, bt, base_n);
                    r_s.custom = gbuffer_pack_custom(flip ? -smoothed : smoothed, bump.a);
                    const float a = r_s.roughness * r_s.roughness;
                    r_s.roughness = sqrt(sqrt(min(a * a + SKIN_PORE_ROUGHNESS * fade, 1.0)));
                }
                const vec3 mapped = material_normal(bump.rg, scale, t, bt, base_n);
                r_s.normal = flip ? -mapped : mapped;
            }
        }
        if (model == MODEL_FOLIAGE) r_s.custom = gbuffer_pack_rgb9e5(backlight);
    }
    r_s.bits = model & GB_MODEL_MASK;
    if (!gbuffer_has_payload(model) && max(r_s.emissive.r, max(r_s.emissive.g, r_s.emissive.b)) > 0.0) r_s.bits |= GB_FLAG_EMISSIVE;
    if (o.skin_id != SKIN_NONE) r_s.bits |= GB_FLAG_SKINNED;
    return true;
}

#endif
