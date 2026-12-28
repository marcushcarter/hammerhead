import argparse
import itertools
import json
import os
import struct
from collections import defaultdict
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from scipy.spatial import cKDTree

ADULT_AGE = 0.67
ICT_SCALE = 0.01
CUT_RING = 6
BLEND_RINGS = 12
SEAM_GAP = 0.008
SEAM_SMOOTH = 12
IRIS_UV_RADIUS = 0.23
EYE_IRIS_SLOPE = 0.45
MORPH_MIN_MOVE = 1e-5
MORPH_MIN_TURN = 0.01
PHENOTYPE = dict(gender=0.5, age=ADULT_AGE, muscle=0.5, weight=0.5, height=0.5, proportions=0.6)
PHENOTYPE_ANCHORS = dict(gender=(0, 1), age=(2 / 3, 1), muscle=(0, 0.5, 1), weight=(0, 0.5, 1), height=(0, 1), proportions=(0, 1))
SHAPE_MAGIC = 0x48505348
SHAPE_VERSION = 2
SHAPE_MAX_ERROR = 3e-4
SHAPE_MIN_MOVE = 1e-5
CHEST_MAX_ERROR = 1e-4
CHEST_STEPS = [c for c in itertools.product((0.0, 0.5, 1.0), repeat=2) if c != (0.5, 0.5)]
SOLE_HEIGHT = 0.004
HEAD_FIT_DROP = 0.08
HEAD_REACH = 0.15


def both(name, amount=1.0):
    return {"l-" + name: amount, "r-" + name: amount}


BODY_PARTS = {
    "neck_length": {"measure-neck-height-incr": 1.0},
    "neck_thickness": {"measure-neck-circ-incr": 1.0},
    "shoulders": {"measure-shoulder-dist-incr": 1.0},
    "torso_length": {"torso-scale-vert-incr": 1.0},
    "torso_depth": {"torso-scale-depth-incr": 1.0},
    "torso_taper": {"torso-vshape-incr": 1.0},
    "waist": {"measure-waist-circ-incr": 1.0},
    "belly": {"stomach-pregnant-incr": 1.0},
    "hips": {"hip-scale-horiz-incr": 1.0},
    "buttocks": {"buttocks-volume-incr": 1.0},
    "arm_length": {"measure-upperarm-length-incr": 1.0, "measure-lowerarm-length-incr": 1.0},
    "arm_thickness": {**both("upperarm-fat-incr"), **both("lowerarm-fat-incr")},
    "hands": both("hand-scale-incr"),
    "leg_length": {"upperlegs-height-incr": 1.0, "lowerlegs-height-incr": 1.0},
    "thighs": both("upperleg-fat-incr"),
    "calves": {"measure-calf-circ-incr": 1.0},
    "feet": both("foot-scale-incr"),
}
KEPT_FACE_BONES = ("eye.L", "eye.R")
ICT_PARTS = {"M_Face": "Face", "M_BackHead": "Head", "M_GumsTongue": "Mouth", "M_Teeth": "Teeth"}
ICT_SKIN_FACES = 11144
ICT_EYES = (("eye.L", "M_ScleraLeft"), ("eye.R", "M_ScleraRight"))


def y_up(v):
    return np.stack([v[..., 0], v[..., 2], -v[..., 1]], -1)


def normalized(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)


def load_anny(cache):
    path = os.path.join(cache, "anny_body.npz")
    if not os.path.exists(path):
        import torch
        from anny import Anny
        torch.set_grad_enabled(False)
        model = Anny(rig="makehuman", topology="anny", phenotype_blendshapes="original").to(torch.float32)
        out = model(phenotype_kwargs=PHENOTYPE)
        np.savez(path,
                 v=out["rest_vertices"][0].numpy(), pose=out["rest_bone_poses"][0].numpy(),
                 f=np.asarray(model.faces), uv=np.asarray(model.texture_coordinates), fuv=np.asarray(model.face_texture_coordinate_indices),
                 w=np.asarray(model.vertex_bone_weights), j=np.asarray(model.vertex_bone_indices),
                 bones=np.array(model.bone_labels), parents=np.array([-1 if p is None else p for p in model.bone_parents]))
    return dict(np.load(path))


def load_corners(cache):
    path = os.path.join(cache, "anny_corners.npz")
    if not os.path.exists(path):
        import torch
        from anny import Anny
        torch.set_grad_enabled(False)
        model = Anny(rig="makehuman", topology="anny", phenotype_blendshapes="original").to(torch.float32)
        rest = [PHENOTYPE] + [dict(zip(PHENOTYPE_ANCHORS, c)) for c in itertools.product(*PHENOTYPE_ANCHORS.values())]
        out = [model(phenotype_kwargs=k) for k in rest]
        v = np.stack([o["rest_vertices"][0].numpy() for o in out])
        b = np.stack([o["rest_bone_poses"][0, :, :3, 3].numpy() for o in out])
        np.savez(path, v=v[1:] - v[0], b=b[1:] - b[0])
    return dict(np.load(path))


def load_body(cache):
    path = os.path.join(cache, "anny_parts.npz")
    if not os.path.exists(path):
        import torch
        from anny import Anny
        torch.set_grad_enabled(False)

        def rest(model, rows):
            out = [model(**row) for row in rows]
            return np.stack([o["rest_vertices"][0].numpy() for o in out]), np.stack([o["rest_bone_poses"][0, :, :3, 3].numpy() for o in out])

        model = Anny(rig="makehuman", topology="anny", phenotypes="all", phenotype_blendshapes="original").to(torch.float32)
        rows = [dict(phenotype_kwargs=dict(gender=1.0, age=a, muscle=m, weight=w, height=0.5, proportions=0.5, cupsize=c, firmness=f))
                for a, m, w in itertools.product(*(PHENOTYPE_ANCHORS[k] for k in ("age", "muscle", "weight")))
                for c, f in [(0.5, 0.5)] + CHEST_STEPS]
        v, b = rest(model, rows)
        steps = len(CHEST_STEPS) + 1
        v, b = v.reshape(-1, steps, *v.shape[1:]), b.reshape(-1, steps, *b.shape[1:])
        chest_v, chest_b = (v[:, 1:] - v[:, :1]).reshape(-1, *v.shape[2:]), (b[:, 1:] - b[:, :1]).reshape(-1, *b.shape[2:])
        model = Anny(rig="makehuman", topology="anny", local_changes="all", phenotype_blendshapes="original").to(torch.float32)
        rows = [dict(phenotype_kwargs=PHENOTYPE)]
        for part in BODY_PARTS.values():
            rows += [dict(phenotype_kwargs=PHENOTYPE, local_changes_kwargs={k: sign * s for k, s in part.items()}) for sign in (1.0, -1.0)]
        v, b = rest(model, rows)
        np.savez(path, chest_v=chest_v, chest_b=chest_b, part_v=v[1:] - v[0], part_b=b[1:] - b[0])
    return dict(np.load(path))


def fit_shapes(moves, joints, head, centered, tolerance):
    corners = len(moves)
    pull = np.sqrt(moves.shape[1] / 4) * np.array([1, 1, 1, HEAD_REACH])
    flat = np.concatenate([moves.reshape(corners, -1), joints.reshape(corners, -1), head * pull], 1)
    units = np.concatenate([np.ones(flat.shape[1] - 4), pull / [1, 1, 1, HEAD_REACH]])
    center = flat.mean(0) if centered else np.zeros(flat.shape[1])
    u, s, basis = np.linalg.svd(flat - center, full_matrices=False)
    for count in range(1, corners + 1):
        error = (np.abs(u[:, :count] * s[:count] @ basis[:count] + center - flat).max(0) / units).max()
        if error < tolerance:
            break
    weights = u[:, :count] * s[:count]
    reach = np.maximum(np.ptp(weights, axis=0), 1e-12)
    weights, basis = weights / reach, basis[:count] * reach[:, None]
    n = moves.shape[1] * 3
    print("%d corners in %d shapes, worst error %.3f mm" % (corners, count, error * 1000))
    return weights, basis[:, :n].reshape(count, -1, 3), basis[:, n:-4].reshape(count, -1, 3), basis[:, -4:] / pull


def write_shapes(path, base, pivot, top, names, body, chest, parts):
    body = fit_shapes(*body, True, SHAPE_MAX_ERROR)
    chest = fit_shapes(*chest, False, CHEST_MAX_ERROR)
    move, joint, head = (np.concatenate([body[k], chest[k], parts[k - 1]]) for k in (1, 2, 3))
    scale = np.maximum(np.abs(move).max((1, 2)), 1e-9)
    packed = np.round(move / scale[:, None, None] * 32767).astype("<i2")
    dense = len(body[1])
    spots = [np.flatnonzero((np.linalg.norm(m, axis=1) > SHAPE_MIN_MOVE) & k.any(1)) for m, k in zip(move[dense:], packed[dense:])]
    text = b"".join(str(name).encode() + b"\0" for name in names)
    text += b"\0" * (-len(text) % 4)
    with open(path, "wb") as file:
        file.write(struct.pack("<12I4f", SHAPE_MAGIC, SHAPE_VERSION, len(body[0]), dense, len(base), len(names), len(text), len(chest[0]), len(chest[1]), len(parts[0]),
                               sum(map(len, spots)), 0, *pivot, top))
        for block in (body[0], chest[0], scale, head, joint, base):
            file.write(np.ascontiguousarray(block).astype("<f4").tobytes())
        file.write(text)
        file.write(np.array([len(k) for k in spots], "<u4").tobytes())
        file.write(packed[:dense].transpose(1, 0, 2).tobytes())
        file.write(np.concatenate([packed[dense + i][k] for i, k in enumerate(spots)]).tobytes())
        file.write(np.concatenate(spots).astype("<u2").tobytes())
    print("%d shapes, %d moving vertices, %.2f MB" % (len(move), len(base), os.path.getsize(path) / 1048576))


def read_vertices(path):
    with open(path) as file:
        return np.array([line.split()[1:4] for line in file if line.startswith("v ")], np.float64)


def load_ict(folder, cache):
    path = os.path.join(cache, "ict_head.npz")
    if not os.path.exists(path):
        uv, faces, face_uv, slot, slots = [], [], [], [], []
        neutral = os.path.join(folder, "generic_neutral_mesh.obj")
        with open(neutral) as file:
            for line in file:
                p = line.split()
                if not p:
                    continue
                if p[0] == "vt":
                    uv.append([float(p[1]), float(p[2])])
                elif p[0] == "usemtl":
                    slots.append(p[1])
                elif p[0] == "f":
                    c = [x.split("/") for x in p[1:]]
                    for k in range(1, len(c) - 1):
                        t = (c[0], c[k], c[k + 1])
                        faces.append([int(x[0]) - 1 for x in t])
                        face_uv.append([int(x[1]) - 1 for x in t])
                        slot.append(len(slots) - 1)
        with open(os.path.join(ict_folder, "vertex_indices.json")) as file:
            names = json.load(file)["expressions"]
        v = read_vertices(neutral)
        with ProcessPoolExecutor(min(6, os.cpu_count() or 1)) as pool:
            shapes = np.stack(list(pool.map(read_vertices, [os.path.join(folder, n + ".obj") for n in names]))) - v
        np.savez(path, v=v, uv=np.array(uv), f=np.array(faces), fuv=np.array(face_uv), slot=np.array(slot), slots=slots, names=names, shapes=shapes)
    return dict(np.load(path))


def boundary_loops(faces):
    count = defaultdict(int)
    for a, b, c in faces:
        for e in ((a, b), (b, c), (c, a)):
            count[e] += 1
    after = {a: b for (a, b) in count if (b, a) not in count}
    loops = []
    while after:
        start, at = next(iter(after.items()))
        loop = [start]
        del after[start]
        while at != start and at in after:
            loop.append(at)
            at = after.pop(at)
        loops.append(loop)
    return sorted(loops, key=len, reverse=True)


def neighbours(faces, count):
    out = [set() for _ in range(count)]
    for a, b, c in faces:
        out[a].update((b, c))
        out[b].update((a, c))
        out[c].update((a, b))
    return out


def ring_distance(start, near, count):
    ring = np.full(count, 1 << 20)
    ring[list(start)] = 0
    front, level = set(start), 0
    while front:
        level += 1
        front = {n for v in front for n in near[v] if ring[n] > level}
        ring[list(front)] = level
    return ring


def closest_on_mesh(points, v, f):
    centers = v[f].mean(1)
    _, picks = cKDTree(centers).query(points, k=24)
    best = np.full(len(points), np.inf)
    where = np.zeros((len(points), 3))
    tri = np.zeros(len(points), int)
    bary = np.zeros((len(points), 3))
    for k in range(picks.shape[1]):
        t = f[picks[:, k]]
        a, b, c = v[t[:, 0]], v[t[:, 1]], v[t[:, 2]]
        ab, ac, ap = b - a, c - a, points - a
        d00, d01, d11 = (ab * ab).sum(1), (ab * ac).sum(1), (ac * ac).sum(1)
        d20, d21 = (ap * ab).sum(1), (ap * ac).sum(1)
        den = np.maximum(d00 * d11 - d01 * d01, 1e-20)
        y = (d11 * d20 - d01 * d21) / den
        z = (d00 * d21 - d01 * d20) / den
        w = np.clip(np.stack([1 - y - z, y, z], 1), 0, None)
        w /= w.sum(1, keepdims=True)
        p = a * w[:, :1] + b * w[:, 1:2] + c * w[:, 2:]
        d = ((p - points) ** 2).sum(1)
        better = d < best
        best[better], where[better], tri[better], bary[better] = d[better], p[better], picks[better, k], w[better]
    return where, tri, bary


def angle_around(p, center):
    return np.arctan2(p[:, 0] - center[0], p[:, 2] - center[2])


def stitch(v, upper, lower, center):
    def ordered(loop):
        a = angle_around(v[loop], center)
        if np.unwrap(np.append(a, a[0]))[-1] < a[0]:
            loop, a = loop[::-1], a[::-1]
        first = int(np.argmin(a))
        loop, a = np.roll(loop, -first), np.unwrap(np.roll(a, -first))
        return np.append(loop, loop[0]), np.append(a, a[0] + 2 * np.pi)

    up, up_angle = ordered(np.array(upper))
    low, low_angle = ordered(np.array(lower))
    faces, i, k = [], 0, 0
    while i < len(up) - 1 or k < len(low) - 1:
        take_up = k == len(low) - 1 or (i < len(up) - 1 and up_angle[i + 1] <= low_angle[k + 1])
        if take_up:
            faces.append((up[i], low[k], up[i + 1]))
            i += 1
        else:
            faces.append((up[i], low[k], low[k + 1]))
            k += 1
    return np.array(faces)


def vertex_normals(v, f):
    n = np.cross(v[f[:, 1]] - v[f[:, 0]], v[f[:, 2]] - v[f[:, 0]])
    out = np.zeros_like(v)
    for k in range(3):
        np.add.at(out, f[:, k], n)
    return normalized(out)


def eye_mesh(v, f):
    center = (v.min(0) + v.max(0)) * 0.5
    d = v - center
    tip = normalized(d[np.argmax(d[:, 2])])
    axis = np.cross(tip, [0.0, 0.0, 1.0])
    s, c = np.linalg.norm(axis), tip[2]
    k = np.array([[0, -axis[2], axis[1]], [axis[2], 0, -axis[0]], [-axis[1], axis[0], 0]])
    turn = np.eye(3) + k + k @ k * ((1 - c) / max(s * s, 1e-12))
    d = d @ turn.T
    n = normalized(d)
    side = np.linalg.norm(n[:, :2], axis=1)
    reach = np.where(n[:, 2] >= 0, side, 2.0 - side) / EYE_IRIS_SLOPE
    flat = n[:, :2] / np.maximum(side[:, None], 1e-9) * reach[:, None]
    uv = np.stack([0.5 + flat[:, 0] * IRIS_UV_RADIUS, 0.5 - flat[:, 1] * IRIS_UV_RADIUS], 1)
    return center, center + d, vertex_normals(d, f), uv


class Glb:
    def __init__(self):
        self.data = bytearray()
        self.json = {"asset": {"version": "2.0", "generator": "make_human.py"}, "scene": 0, "scenes": [{"nodes": []}],
                     "nodes": [], "meshes": [], "materials": [], "skins": [], "accessors": [], "bufferViews": []}

    def view(self, array):
        while len(self.data) % 4:
            self.data.append(0)
        raw = array.tobytes()
        self.json["bufferViews"].append({"buffer": 0, "byteOffset": len(self.data), "byteLength": len(raw)})
        self.data += raw
        return len(self.json["bufferViews"]) - 1

    def accessor(self, array, kind, component, bounds=False, **extra):
        a = {"bufferView": self.view(array), "componentType": component, "count": len(array), "type": kind, **extra}
        if bounds:
            a["min"], a["max"] = array.min(0).tolist(), array.max(0).tolist()
        self.json["accessors"].append(a)
        return len(self.json["accessors"]) - 1

    def sparse(self, array, moved, bounds=False):
        at = np.flatnonzero(moved)
        if not len(at):
            at = np.array([0])
        a = {"componentType": 5126, "count": len(array), "type": "VEC3",
             "sparse": {"count": len(at), "indices": {"bufferView": self.view(at.astype(np.uint32)), "componentType": 5125},
                        "values": {"bufferView": self.view(array[at].astype(np.float32))}}}
        if bounds:
            full = np.zeros_like(array)
            full[at] = array[at]
            a["min"], a["max"] = full.min(0).astype(float).tolist(), full.max(0).astype(float).tolist()
        self.json["accessors"].append(a)
        return len(self.json["accessors"]) - 1

    def write(self, path):
        while len(self.data) % 4:
            self.data.append(0)
        self.json["buffers"] = [{"byteLength": len(self.data)}]
        text = json.dumps(self.json, separators=(",", ":")).encode()
        text += b" " * (-len(text) % 4)
        with open(path, "wb") as file:
            file.write(struct.pack("<III", 0x46546C67, 2, 28 + len(text) + len(self.data)))
            file.write(struct.pack("<II", len(text), 0x4E4F534A) + text)
            file.write(struct.pack("<II", len(self.data), 0x004E4942) + self.data)


def primitive(glb, material, v, n, corners, corner_uv, uv, joints, weights, shapes):
    keys = np.stack([corners.ravel(), corner_uv.ravel()], 1)
    unique, index = np.unique(keys, axis=0, return_inverse=True)
    vi = unique[:, 0]
    glb.json["materials"].append({"name": material})
    out = {"material": len(glb.json["materials"]) - 1, "attributes": {
        "POSITION": glb.accessor(v[vi].astype(np.float32), "VEC3", 5126, True),
        "NORMAL": glb.accessor(n[vi].astype(np.float32), "VEC3", 5126),
        "TEXCOORD_0": glb.accessor(uv[unique[:, 1]].astype(np.float32), "VEC2", 5126),
        "JOINTS_0": glb.accessor(joints[vi].astype(np.uint16), "VEC4", 5123),
        "WEIGHTS_0": glb.accessor(weights[vi].astype(np.float32), "VEC4", 5126)},
        "indices": glb.accessor(index.ravel().astype(np.uint32), "SCALAR", 5125)}
    if shapes is not None:
        out["targets"] = []
        for move, turn in shapes:
            m, t = move[vi], turn[vi]
            moved = np.linalg.norm(m, axis=1) > MORPH_MIN_MOVE
            turned = moved | (np.linalg.norm(t, axis=1) > MORPH_MIN_TURN)
            out["targets"].append({"POSITION": glb.sparse(m, moved, True), "NORMAL": glb.sparse(t, turned)})
    return out


def shape_name(name):
    return name.replace("_L", "Left").replace("_R", "Right")


def build(ict_folder, cache, out_path, points_path=None, shapes_path=None):
    body = load_anny(cache)
    head = load_ict(ict_folder, cache)

    turn = np.eye(4)
    turn[:3, :3] = [[1, 0, 0], [0, 0, 1], [0, -1, 0]]
    body_v = y_up(body["v"].astype(np.float64))
    floor = body_v[:, 1].min()
    body_v[:, 1] -= floor
    poses = turn @ body["pose"].astype(np.float64)
    poses[:, 1, 3] -= floor
    names = list(body["bones"])
    parents = body["parents"]
    body_f = body["f"]

    slots = list(head["slots"])
    slot = head["slot"]
    eye_vertices = {bone: np.unique(head["f"][slot == slots.index(part)]) for bone, part in ICT_EYES}
    eye_center = {bone: (head["v"][i].min(0) + head["v"][i].max(0)) * 0.5 for bone, i in eye_vertices.items()}
    ict_eyes = sum(eye_center.values()) * 0.5
    eyes = sum(poses[names.index(bone), :3, 3] for bone in KEPT_FACE_BONES) * 0.5
    head_v = (head["v"] - ict_eyes) * ICT_SCALE + eyes
    shapes = head["shapes"].astype(np.float64) * ICT_SCALE

    skin = np.isin(slot, [slots.index("M_Face"), slots.index("M_BackHead")])
    skin_f = head["f"][skin]
    near = neighbours(skin_f, len(head_v))
    outer = max(boundary_loops(skin_f), key=lambda loop: np.ptp(head_v[loop][:, 0]))
    ring = ring_distance(outer, near, len(head_v))
    blend = np.clip((CUT_RING + BLEND_RINGS - ring) / BLEND_RINGS, 0.0, 1.0)
    blend = blend * blend * (3.0 - 2.0 * blend)
    band = np.flatnonzero(blend > 0)
    target, _, _ = closest_on_mesh(head_v[band], body_v, body_f)
    push = np.zeros_like(head_v)
    push[band] = target - head_v[band]
    for _ in range(3):
        push[band] = np.array([push[[n for n in near[i] if blend[n] > 0] or [i]].mean(0) for i in band])
    exact = ring[band] <= CUT_RING + 1
    push[band[exact]] = (target - head_v[band])[exact]
    head_v = head_v + push * blend[:, None]
    shapes = shapes * (1.0 - blend)[None, :, None]
    for i in eye_vertices.values():
        shapes[:, i] = 0.0

    kept = ring[head["f"]].min(1) >= CUT_RING
    kept_skin = skin & kept
    cut = max(boundary_loops(head["f"][kept_skin]), key=lambda loop: np.ptp(head_v[loop][:, 0]))
    center = head_v[cut].mean(0)
    cut_angle = angle_around(head_v[cut], center)
    order = np.argsort(cut_angle)
    cut_height = np.interp(angle_around(body_v, center), cut_angle[order], head_v[cut][order, 1], period=2 * np.pi)
    below = body_v[:, 1] < cut_height - SEAM_GAP
    body_keep = below[body_f].all(1)
    group = np.arange(len(body_v))
    while True:
        low = group[body_f[body_keep]].min(1)
        before = group.copy()
        for k in range(3):
            np.minimum.at(group, body_f[body_keep][:, k], low)
        if np.array_equal(before, group):
            break
    foot = group[np.argmin(body_v[:, 1])]
    body_keep &= group[body_f[:, 0]] == foot
    body_loops = boundary_loops(body_f[body_keep])
    neck_loop = min(body_loops, key=lambda loop: np.linalg.norm(body_v[loop].mean(0) - center))

    base = len(head_v)
    v = np.concatenate([head_v, body_v])
    strip = stitch(v, cut, np.array(neck_loop) + base, center)
    out = v[strip].mean(1) - center
    facing = np.cross(v[strip[:, 1]] - v[strip[:, 0]], v[strip[:, 2]] - v[strip[:, 0]])
    if (facing * out * [1, 0, 1]).sum() < 0:
        strip = strip[:, [0, 2, 1]]

    skin_all = np.concatenate([head["f"][kept_skin], body_f[body_keep] + base, strip])
    near_all = neighbours(skin_all, len(v))
    seam = ring_distance(set(strip.ravel()), near_all, len(v))
    soft = np.flatnonzero(seam <= 4)
    strength = np.clip(1.0 - seam[soft] / 5.0, 0.0, 1.0)[:, None] * 0.5
    for _ in range(SEAM_SMOOTH):
        for sign in (1.0, -1.02):
            mean = np.array([v[list(near_all[i])].mean(0) for i in soft])
            v[soft] += (mean - v[soft]) * strength * sign
    normals = vertex_normals(v, np.concatenate([skin_all, head["f"][~skin]]))

    def folded(i):
        chain, at = [], i
        while at >= 0:
            chain.append(at)
            at = parents[at]
        h = names.index("head")
        return h if h in chain and names[i] not in KEPT_FACE_BONES else i

    fold = np.array([folded(i) for i in range(len(names))])
    used = [i for i in range(len(names)) if fold[i] == i]
    joint_of = {b: k for k, b in enumerate(used)}
    dense = np.zeros((len(body_v), len(used)))
    for k in range(body["w"].shape[1]):
        np.add.at(dense, (np.arange(len(body_v)), [joint_of[b] for b in fold[body["j"][:, k]]]), body["w"][:, k])
    all_w = np.zeros((len(v), len(used)))
    all_w[base:] = dense
    head_joint = joint_of[names.index("head")]
    all_w[:base, head_joint] = 1.0
    _, tri, bary = closest_on_mesh(v[band], body_v, body_f)
    sampled = (dense[body_f[tri]] * bary[:, :, None]).sum(1)
    sampled[:, [joint_of[names.index(b)] for b in KEPT_FACE_BONES]] = 0.0
    neck = np.clip(blend[band] * 1.6, 0.0, 1.0)[:, None]
    all_w[band] = all_w[band] * (1.0 - neck) + sampled * neck
    for bone, i in eye_vertices.items():
        all_w[i] = 0.0
        all_w[i, joint_of[names.index(bone)]] = 1.0
    joints = np.argsort(-all_w, axis=1)[:, :4]
    weights = np.take_along_axis(all_w, joints, 1)
    weights /= np.maximum(weights.sum(1, keepdims=True), 1e-9)
    joints = np.where(weights > 0, joints, 0)

    if shapes_path:
        fit = (dense[:, head_joint] > 0.99) & (body_v[:, 1] > eyes[1] - HEAD_FIT_DROP)
        sole = body_v[:, 1] < SOLE_HEIGHT
        shown = np.zeros(len(v), bool)
        shown[skin_all.ravel()] = True
        free = np.zeros(len(v), bool)
        free[band] = True
        free[base:] = True
        free &= shown

        def carried(moved, bones):
            moved, bones = y_up(moved.astype(np.float64)), y_up(bones.astype(np.float64))
            lift = moved[:, sole, 1].mean(1)
            moved[:, :, 1] -= lift[:, None]
            bones[:, :, 1] -= lift[:, None]
            arm = body_v[fit] - eyes
            middle = arm - arm.mean(0)
            size = (moved[:, fit] * middle).sum((1, 2)) / (middle ** 2).sum()
            shift = moved[:, fit].mean(1) - size[:, None] * arm.mean(0)
            full = np.zeros((len(moved), len(v), 3))
            full[:, :base] = shift[:, None] + size[:, None, None] * (v[:base] - eyes)
            near_neck = (moved[:, body_f[tri]] * bary[None, :, :, None]).sum(2)
            full[:, band] += (near_neck - full[:, band]) * blend[band][None, :, None]
            full[:, base:] = moved
            bones = bones[:, used]
            for bone in KEPT_FACE_BONES:
                arm = (eye_center[bone] - ict_eyes) * ICT_SCALE
                bones[:, joint_of[names.index(bone)]] = shift + size[:, None] * arm
            return full[:, free], bones, np.concatenate([shift, size[:, None]], 1)

        corners, extra = load_corners(cache), load_body(cache)
        write_shapes(shapes_path, v[free], eyes, v[shown, 1].max(), [names[b] for b in used], carried(corners["v"], corners["b"]),
                     carried(extra["chest_v"], extra["chest_b"]), carried(extra["part_v"], extra["part_b"]))
        np.savez(os.path.join(cache, "shape_check.npz"), v=v, f=skin_all, eyes=eyes, free=free)

    glb = Glb()
    nodes = glb.json["nodes"]
    for bone in KEPT_FACE_BONES:
        i = names.index(bone)
        poses[i, :3, 3] = (eye_center[bone] - ict_eyes) * ICT_SCALE + eyes
    for b in used:
        parent = parents[b]
        while parent >= 0 and fold[parent] != parent:
            parent = fold[parent]
        local = poses[b] if parent < 0 else np.linalg.inv(poses[parent]) @ poses[b]
        nodes.append({"name": str(names[b]), "matrix": local.T.ravel().tolist()})
        if parent < 0:
            glb.json["scenes"][0]["nodes"].append(joint_of[b])
        else:
            nodes[joint_of[parent]].setdefault("children", []).append(joint_of[b])
    binds = np.array([np.linalg.inv(poses[b]).T for b in used], np.float32).reshape(-1, 16)
    glb.json["skins"].append({"joints": list(range(len(used))), "inverseBindMatrices": glb.accessor(binds, "MAT4", 5126)})

    def add_mesh(name, primitives, targets=None):
        mesh = {"name": name, "primitives": primitives}
        if targets:
            mesh["weights"] = [0.0] * len(targets)
            mesh["extras"] = {"targetNames": targets}
        glb.json["meshes"].append(mesh)
        nodes.append({"name": name, "mesh": len(glb.json["meshes"]) - 1, "skin": 0})
        glb.json["scenes"][0]["nodes"].append(len(nodes) - 1)

    moves = []
    solid = np.concatenate([skin_all, head["f"][~skin]])
    for s in shapes:
        full = np.zeros_like(v)
        full[:base] = s
        moves.append((full, vertex_normals(v + full, solid) - normals))

    head_uv = head["uv"].copy()
    parts = []
    for part, label in ICT_PARTS.items():
        pick = (slot == slots.index(part)) & kept
        ids = np.unique(head["fuv"][pick])
        head_uv[ids] -= np.floor(head_uv[ids].mean(0))
        flipped = np.stack([head_uv[:, 0], 1.0 - head_uv[:, 1]], 1)
        parts.append(primitive(glb, label, v, normals, head["f"][pick], head["fuv"][pick], flipped, joints, weights, moves))
        print(label, "uv", flipped[ids].min(0).round(3), flipped[ids].max(0).round(3), "tris", int(pick.sum()))
    add_mesh("Head", parts, [shape_name(str(n)) for n in head["names"]])

    body_uv = np.stack([body["uv"][:, 0], 1.0 - body["uv"][:, 1]], 1)
    uv_of = {}
    for t, u in zip(body_f[body_keep] + base, body["fuv"][body_keep]):
        for a, b in zip(t, u):
            uv_of.setdefault(int(a), int(b))
    low_loop = np.array(neck_loop) + base
    tree = cKDTree(v[low_loop])
    for i in cut:
        uv_of[int(i)] = uv_of[int(low_loop[tree.query(v[i])[1]])]
    strip_uv = np.array([[uv_of[int(i)] for i in t] for t in strip])
    add_mesh("Body", [primitive(glb, "Body", v, normals, np.concatenate([body_f[body_keep] + base, strip]),
                                np.concatenate([body["fuv"][body_keep], strip_uv]), body_uv, joints, weights, None)])

    eye_v, eye_n, eye_uv, eye_f, eye_j = [], [], [], [], []
    at = 0
    for bone, part in ICT_EYES:
        ids = eye_vertices[bone]
        local = np.searchsorted(ids, head["f"][slot == slots.index(part)])
        _, p, n, uv = eye_mesh(head_v[ids], local)
        eye_v.append(p), eye_n.append(n), eye_uv.append(uv), eye_f.append(local + at)
        eye_j.append(np.tile([joint_of[names.index(bone)], 0, 0, 0], (len(ids), 1)))
        at += len(ids)
    eye_f = np.concatenate(eye_f)
    add_mesh("Eyes", [primitive(glb, "Eyes", np.concatenate(eye_v), np.concatenate(eye_n), eye_f, eye_f, np.concatenate(eye_uv),
                                np.concatenate(eye_j), np.tile([1.0, 0, 0, 0], (at, 1)), None)])
    if points_path:
        with open(os.path.join(ict_folder, "vertex_indices.json")) as file:
            marks = np.array(json.load(file)["idx_to_landmark_verts"])
        with open(points_path, "w", newline="\n") as file:
            file.write("#pragma once\n#include <glm/vec3.hpp>\n\nnamespace hh {\n\nstruct HumanFacePoint\n{\n    glm::vec3 position;\n    glm::vec3 normal;\n};\n\n")
            file.write("static constexpr HumanFacePoint HUMAN_FACE_POINTS[] = {\n")
            for p, n in zip(v[marks], normals[marks]):
                file.write("    { { %.5ff, %.5ff, %.5ff }, { %.3ff, %.3ff, %.3ff } },\n" % (*p, *n))
            file.write("};\n\n}\n")
    glb.write(out_path)

    edge = v[strip]
    print("height %.3f m, %d joints, %d shapes, seam %d+%d vertices, longest seam edge %.1f mm, %.2f MB" % (
        v[skin_all][:, :, 1].max(), len(used), len(shapes), len(cut), len(neck_loop),
        1000 * max(np.linalg.norm(edge[:, a] - edge[:, b], axis=1).max() for a, b in ((0, 1), (1, 2), (2, 0))),
        os.path.getsize(out_path) / 1048576))
    loops = [len(loop) for loop in boundary_loops(skin_all)]
    print("open edges left in skin:", loops)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("ict", help="ICT-FaceKit/FaceXModel folder")
    parser.add_argument("out", help="output .glb")
    parser.add_argument("--points", help="output header with the 68 face landmarks")
    parser.add_argument("--shapes", help="output file with the body shapes behind the phenotype sliders")
    parser.add_argument("--cache", default=".", help="folder for converted source data")
    args = parser.parse_args()
    build(args.ict, args.cache, args.out, args.points, args.shapes)
