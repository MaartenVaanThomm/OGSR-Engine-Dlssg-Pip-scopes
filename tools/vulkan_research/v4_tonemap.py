#!/usr/bin/env python3
"""R4's combine_tonemap with ssfx_use_aces on, for the V4 scorer.

Authors: Claude Opus 5.6 (Claude Code), Vulkan lead (the port); Claude Sonnet 5.6 (claude-sonnet-5-6,
Claude Code), worker B (checked against ACES.H and the included LMT files, fixes and file I/O).

Source: gamedata/shaders/r3 combine_tonemap.ps, common_functions.h tonemap(), tonemap_srgb.h, ACES.H,
ACES_Color_Grading.h, ACES_settings.h, ACES_LMT.h, ACES_LMTs/LMT_Contrast_Reduction.h and LMT_Blue_Fix.h.
HLSL mul(M, v) is v @ M.T here; Blue_Fix's mul(v, M) is v @ M.
"""
import re

import numpy as np

from score_v3_r4 import need, read

LINE = re.compile(r"R4DUMP tonemap play=(\d+) aces=(\d+) exposure=(\S+) saturation=(\S+) cg=([^,\s]+),([^,\s]+),([^,\s]+)")


def _matrix(*v):
    return np.array(v, "f8").reshape(3, 3)


SRGB_2_AP0 = _matrix(0.4397010, 0.3829780, 0.1773350, 0.0897923, 0.8134230, 0.0967616, 0.0175440, 0.1115440, 0.8707040)
AP1_2_SRGB = _matrix(1.70505, -0.62179, -0.08326, -0.13026, 1.14080, -0.01055, -0.02400, -0.12897, 1.15297)
AP0_2_AP1 = _matrix(1.4514393161, -0.2365107469, -0.2149285693, -0.0765537734, 1.1762296998, -0.0996759264,
                    0.0083161484, -0.0060324498, 0.9977163014)
AP1_2_AP0 = _matrix(0.6954522414, 0.1406786965, 0.1638690622, 0.0447945634, 0.8596711185, 0.0955343182,
                    -0.0055258826, 0.0040252103, 1.0015006723)
AP1_2_XYZ = _matrix(0.6624541811, 0.1340042065, 0.1561876870, 0.2722287168, 0.6740817658, 0.0536895174,
                    -0.0055746495, 0.0040607335, 1.0103391003)
XYZ_2_AP1 = _matrix(1.6410233797, -0.3248032942, -0.2364246952, -0.6636628587, 1.6153315917, 0.0167563477,
                    0.0117218943, -0.0082844420, 0.9883948585)
BLUE_FIX = _matrix(0.9404372683, 0.0083786969, 0.0005471261, -0.0183068787, 0.8286599939, -0.0008833746,
                   0.0778696104, 0.1629613092, 1.0003362486)
AP1_Y = np.array([0.272229, 0.674082, 0.0536895])
LUMINANCE = np.array([0.2125, 0.7154, 0.0721])  # common_defines.h LUMINANCE_VECTOR
HALF_MAX = 65504.0


def _mul(m, x):
    return x @ m.T


def _to_cc(x):
    x = np.clip(x, 0, HALF_MAX)
    low = (np.log2(0.00001525878 + x * 0.5) + 9.72) / 17.52
    high = (np.log2(np.maximum(x, 1e-30)) + 9.72) / 17.52
    return np.where(x < 0.00003051757, low, high)


def _from_cc(x):
    power = np.exp2(x * 17.52 - 9.72)
    return np.clip(np.where(x < -0.3013698630, (power - 0.00001525878) * 2, power), 0, HALF_MAX)


def tonemap(encoded, scale, exposure=1.0, saturation=1.0, cg=(0.5, 0.5, 0.5)):
    """encoded: R4's rt_Generic_0 rgb before the pass; scale: its 1x1 exposure texture."""
    x = np.maximum(encoded, 0).astype("f8") ** 2.2 * scale  # tonemap(); the sRGB round trip is the identity
    x = _mul(AP0_2_AP1, _mul(SRGB_2_AP0, x))
    # Color_Grading in ACEScc: Slope = exposure, Offset 0, Power = 2 * (1 - cg).
    graded = _to_cc(x) * exposure
    graded = np.where(graded >= 0, 1.0, -1.0) * np.abs(graded) ** (2 * (1 - np.asarray(cg, "f8")))
    luma = (graded @ LUMINANCE)[..., None]
    x = _from_cc(luma + saturation * (graded - luma))
    x = np.maximum(x, 0) ** 0.7 * 0.18 / 0.18 ** 0.7  # Contrast_Reduction
    x = _mul(AP1_2_AP0, x) @ BLUE_FIX
    # ACES_RRT: glow
    low, high = x.min(-1), x.max(-1)
    sat = (np.maximum(high, 1e-4) - np.maximum(low, 1e-4)) / np.maximum(high, 1e-2)
    r, g, b = x[..., 0], x[..., 1], x[..., 2]
    yc = (b + g + r + 1.75 * np.sqrt(np.maximum(b * (b - g) + g * (g - r) + r * (r - b), 0))) / 3
    u = (sat - 0.4) / 0.2
    t = np.maximum(1 - np.abs(u / 2), 0)
    gain = 0.05 * (1 + np.sign(u) * (1 - t * t)) / 2
    glow = np.where(yc <= 2 / 3 * 0.08, gain, np.where(yc >= 0.16, 0, gain * (0.08 / np.maximum(yc, 1e-9) - 0.5)))
    x = x * (1 + glow)[..., None]
    # red modifier
    r, g, b = x[..., 0], x[..., 1], x[..., 2]
    hue = np.degrees(np.arctan2(np.sqrt(3) * (g - b), 2 * r - g - b))
    w = np.clip(1 - np.abs(2 * hue / 135), 0, 1)
    w = (w * w * (3 - 2 * w)) ** 2
    x = np.stack([r + w * sat * (0.03 - r) * (1 - 0.82), g, b], -1)
    x = np.maximum(_mul(AP0_2_AP1, np.clip(x, 0, HALF_MAX)), 0)
    luma = (x @ AP1_Y)[..., None]
    x = (luma + 0.96 * (x - luma)) * 1.4  # RRT desaturation, ACESUnity
    x = x * (278.5085 * x + 10.7772) / (x * (293.6045 * x + 88.7122) + 80.6889)
    # ACES_ODT
    z = _mul(AP1_2_XYZ, x)
    divisor = np.maximum(z.sum(-1), 1e-4)
    cx, cy = z[..., 0] / divisor, z[..., 1] / divisor
    yy = np.clip(z[..., 1], 0, HALF_MAX) ** 0.9811
    m = yy / np.maximum(cy, 1e-4)
    x = _mul(XYZ_2_AP1, np.stack([cx * m, yy, (1 - cx - cy) * m], -1))
    luma = (x @ AP1_Y)[..., None]
    x = luma + 0.93 * (x - luma)
    return np.clip(np.maximum(_mul(AP1_2_SRGB, x), 0) ** 0.45454545, 0, 1).astype("f4")


def settings(run, frame):
    """The grading settings R4 logged at its tone map of this frame. Unsupported values are refused."""
    log = run / "game.log"
    need(log.is_file(), f"{run}: no game.log")
    found = [m for m in LINE.findall(log.read_text(encoding="utf-8", errors="replace")) if int(m[0]) == frame]
    need(len(found) == 1, f"{run}: frame {frame} needs exactly one 'R4DUMP tonemap' line, found {len(found)}")
    aces, exposure, saturation = int(found[0][1]), float(found[0][2]), float(found[0][3])
    cg = tuple(float(v) for v in found[0][4:7])
    need(aces == 1, f"{run}: ssfx_use_aces off is not ported")
    need(0.5 <= exposure <= 1.5, f"{run}: ssfx_exposure {exposure} is outside 0.5..1.5")
    need(0.5 <= saturation <= 1.5, f"{run}: ssfx_saturation {saturation} is outside 0.5..1.5")
    need(all(0 <= v <= 1 for v in cg), f"{run}: ssfx_color_grading {cg} is outside 0..1")
    return {"exposure": exposure, "saturation": saturation, "cg": cg}


def inputs(run, frame, shape):
    """R4's pre-tonemap rgb and the 1x1 exposure texture its tone map read on this frame."""
    import json

    found = {}
    for line in (run / "dump" / "manifest.jsonl").read_text().splitlines():
        rec = json.loads(line)
        if rec.get("kind") == "dump" and rec.get("play_frame") == frame and rec.get("view") == "main" \
                and rec.get("stage") == "pre_tonemap":
            need(rec["role"] not in found, f"{run}: duplicate pre_tonemap {rec['role']} for frame {frame}")
            found[rec["role"]] = rec
    need(set(found) == {"scene_color", "exposure"}, f"{run}: frame {frame} lacks the pre_tonemap dumps")
    plane, texel = found["scene_color"], found["exposure"]
    need(plane["format"] == "r16g16b16a16_float" and (plane["height"], plane["width"]) == shape,
         f"{run}: unexpected pre_tonemap plane")
    need(texel["format"] == "r32_float" and (texel["width"], texel["height"]) == (1, 1),
         f"{run}: unexpected exposure texture")
    colour = read(run / "dump" / plane["file"], "<f2", shape + (4,))[..., :3].astype(np.float32)
    scale = float(read(run / "dump" / texel["file"], "<f4", (1,))[0])
    need(np.isfinite(scale) and scale > 0, f"{run}: exposure {scale} is not a positive number")
    return colour, scale
