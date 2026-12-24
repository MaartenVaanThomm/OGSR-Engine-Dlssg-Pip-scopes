#!/usr/bin/env python3
"""The V4 "local lit" pixel class: from the R4 G-buffer, R4 colour and the submitted light rows.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)

A pixel counts when removing one light's unshadowed diffuse contribution changes the encoded R4
colour by at least 6/255 in any channel: enc(c) - enc(max(c - contribution, 0)), c being R4
pre_aa/scene_color decoded with pow(x, 2.2). The diffuse term, attenuation, spot cone and omni face
follow PSAccum (level_deferred_shader.h); the spot cookie is not in the rows and is ignored.

"shadowed" is the part where R4's colour is lower than the contribution of a counting light, so R4
cannot hold that light in full. It is a lower bound on the shadowed pixels, reported and not gated.
"""
import numpy as np

import score_v3_r4 as v3

MIN_CHANGE = 6 / 255
LIGHT = np.dtype([("position", "<f4", 3), ("inv_range2", "<f4"), ("direction", "<f4", 3), ("cos_half", "<f4"),
                  ("color", "<f4", 3), ("specular", "<f4"), ("kind", "<u4"), ("shadow", "<u4"), ("range", "<f4"),
                  ("lod", "<f4")])
POINT, SPOT, OMNI_FACE = 1, 2, 3


def read_lights(path):
    """main.lights: "R5LT", count, view[16], projection[16], count rows of level_lighting::Light."""
    data = path.read_bytes()
    v3.need(len(data) >= 136 and data[:4] == b"R5LT", f"{path}: not a light capture")
    count = int(np.frombuffer(data, "<u4", 1, 4)[0])
    v3.need(len(data) == 136 + 64 * count, f"{path}: {len(data)} bytes for {count} lights")
    matrices = np.frombuffer(data, "<f4", 32, 8).reshape(2, 4, 4)
    return {"view": matrices[0], "projection": matrices[1], "rows": np.frombuffer(data, LIGHT, count, 136)}


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-6)


def mix(a, b, t):
    return a + (b - a) * t


def surface(position, albedo, lights):
    """Per pixel: view position, normal, albedo, gloss and material of the R4 G-buffer."""
    h, w = position.shape[:2]
    z = position[..., 2].astype(np.float32)
    proj = lights["projection"]
    y, x = np.mgrid[0:h, 0:w].astype(np.float32) + 0.5
    nx, ny = x / w * 2 - 1, 1 - y / h * 2
    p = np.dstack([(nx * z - z * proj[2, 0] - proj[3, 0]) / proj[0, 0],
                   (ny * z - z * proj[2, 1] - proj[3, 1]) / proj[1, 1], z])
    _, index = v3.hemi_material(position)
    colour = albedo.astype(np.float32) / 255
    return p, v3.normals(position), colour[..., :3], colour[..., 3], index.astype(np.float32) * (4 / 3 / 31)


def pbr_albedo(rgb, gloss, material):
    lum = rgb @ np.array([0.2125, 0.7154, 0.0721], np.float32)
    lift = mix(0.5, 1 - lum, 0.1)[..., None]
    root = np.sqrt(np.maximum(rgb, 0))
    dark = rgb - (1 - 2 * lift) * rgb * (1 - rgb)
    lite = rgb + (2 * lift - 1) * (root - rgb)
    boosted = np.where(lift <= 0.5, dark, lite)  # lerp(lite, dark, step(lift, 0.5))
    band = np.maximum(material * 4 - 0.5, 0) / 4
    edge = 0.125 ** np.exp2(band)
    soft = edge * 0.9
    metal = (material > 0.751) * np.clip((gloss - (edge - soft)) / np.maximum(2 * soft, 1e-6), 0, 1)
    lum = boosted @ np.array([0.2125, 0.7154, 0.0721], np.float32)
    screen = 1 - (1 - boosted) ** 2
    screen = screen - mix(lum[..., None], boosted, 0.5)
    tint = np.maximum(screen, 0) ** 2.2
    return np.clip(mix(np.maximum(boosted, 0) ** 2.2, tint, metal[..., None]), 0, 1), metal


def face(d):
    a = np.abs(d)
    x = (a[..., 0] >= a[..., 1]) & (a[..., 0] >= a[..., 2])
    y = ~x & (a[..., 1] >= a[..., 2])
    axis = np.where(x, 0, np.where(y, 1, 2))
    value = np.where(x, d[..., 0], np.where(y, d[..., 1], d[..., 2]))
    return axis * 2 + (value < 0)


def contribution(light, view, p, n, rgb, gloss, material):
    """One light's unshadowed diffuse term in linear light, as PSAccum adds it."""
    pref = p if light["kind"] == POINT else p + n * 0.015
    l2p = pref - light["position"]
    true2 = (l2p * l2p).sum(axis=-1)
    att = np.clip(1 - np.maximum(true2, 0.1) * light["inv_range2"], 0, 1) ** 2.2
    to_light = -l2p / np.sqrt(np.maximum(true2, 1e-12))[..., None]
    gate = true2 >= 1e-12
    if light["kind"] == SPOT:
        gate &= (-to_light * light["direction"]).sum(axis=-1) >= light["cos_half"]
    elif light["kind"] == OMNI_FACE:
        world = view[:3, :3].T  # N7ToWorld: mul(d, transpose(view))
        gate &= face(l2p @ world) == face(light["direction"] @ world)
    flora = np.abs(material - 0.15) <= 0.05
    normal = np.where(flora[..., None], to_light, n)
    gloss = np.where(flora, gloss * 0.3, gloss)
    material = np.where(np.abs(material - 0.95) <= 0.04, 0, material)
    albedo, metal = pbr_albedo(rgb, gloss, material)
    shine = np.maximum(gloss, 0) ** (1 - metal * 0.25)
    sharp = 0.5 / max(0.001, 1 - float(light["specular"]))
    rough = np.clip((np.maximum(mix(1, 0.5, shine), 0) ** sharp) ** 2, 0, 1)
    eye = unit(-pref)
    half = unit(eye + to_light)
    n_l = np.clip((normal * to_light).sum(axis=-1), 0, 1)
    n_v = np.maximum((normal * eye).sum(axis=-1), 1e-5)
    fd90 = 0.5 + 2 * np.clip((eye * half).sum(axis=-1), 0, 1) ** 2 * rough
    scatter = mix(1, fd90, np.clip(1 - n_l, 0, 1) ** 5) * mix(1, fd90, np.clip(1 - n_v, 0, 1) ** 5)
    # Burley / PI and the BRDF's PI cancel.
    scale = gate * att * scatter * n_l ** 2
    return albedo * scale[..., None] * np.maximum(light["color"], 0) ** 2.2


def per_light(position, albedo, scene_color, lights):
    """For each row: (counting pixels, the shadowed ones among them)."""
    p, n, rgb, gloss, material = surface(position, albedo, lights)
    geometry = position[..., 2] != 0
    encoded = np.maximum(scene_color[..., :3].astype(np.float32), 0)
    linear = encoded ** 2.2
    out = []
    for light in lights["rows"]:
        added = contribution(light, lights["view"], p, n, rgb, gloss, material)
        change = encoded - np.maximum(linear - added, 0) ** (1 / 2.2)
        counts = geometry[..., None] & (change >= MIN_CHANGE)
        out.append((counts.any(axis=-1), (counts & (linear < added)).any(axis=-1)))
    return out


def local_lit(position, albedo, scene_color, lights):
    """The class mask, its shadowed part and the planted check.

    planted_pixels is the class size without the row that alone holds the most pixels; the caller
    refuses a non-empty class where that does not shrink it.
    """
    each = per_light(position, albedo, scene_color, lights)
    empty = np.zeros(position.shape[:2], bool)
    mask = np.logical_or.reduce([empty] + [counts for counts, _ in each])
    shadowed = np.logical_or.reduce([empty] + [dark for _, dark in each])
    cover = sum((counts.astype(np.int32) for counts, _ in each), np.zeros(position.shape[:2], np.int32))
    alone = [int((counts & (cover == 1)).sum()) for counts, _ in each]
    return {"mask": mask, "shadowed": shadowed, "planted_pixels": int(mask.sum()) - max(alone, default=0)}
