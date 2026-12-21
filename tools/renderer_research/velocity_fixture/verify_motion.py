"""Independent per-pixel motion verifier for the velocity fixture (N8 M1 1C).
Truth comes from PIXELS (id/depth/velocity/colour dumps, logged LEVELIVE view
rows, optional VFIX script lines), never from the main.rigid / main.skin
receipts written by the bridge under test. Qualifying samples are decided by
MASK-ONLY truth (>= 400 px on both plays AND mask centroid/bbox-edge shift
>= 2 px); the dumped velocity is only the thing being checked, never the
qualification.
Usage:
  verify_motion.py --run <dir> --pair <N-1>,<N> --class <rigid|skin|hands|static|occlusion>
                   [--expect <motion|still>] [--out <dir>] [--require-vfix] [--id <hex>]
                   [--vfix-name <s>] [--vfix-frame-offset <int>]
  verify_motion.py --measure-equal --run <dir> --pair <N-1>,<N> [--class <hands|skin|rigid>]
                   [--id <hex>] [--vfix-name <s>] [--out <dir>] [--vfix-frame-offset <int>]
  verify_motion.py --measure-hud --run <dir> --pair <N-1>,<N> [--out <dir>]
  verify_motion.py --selftest [--out <dir>] [--g14 <dir>]
Exit 0 pass, 1 fail (2 for --measure-equal when camera is still / ambiguous /
not decisive, matching stdlib argparse exit 2; 3 for --selftest when g14 is
missing / SELFTEST INCOMPLETE). One COUNTS line (per class: qualifying ids:px,
or class-wide:px, static px N-1/N, occlusion object area N-1/N) is ALWAYS printed
in verification mode, even on load or verification errors, and one
"VELOCITY FAIL: <reason>" line per failure. Zero qualifying samples in the
required class is a FAIL, never inconclusive.
STILL mode (--expect still, object classes rigid/skin/hands): requires at least
one id (or class-wide mask) with >= 400 visible px on both plays AND mask shift
< 2 px; fails if the object is absent, if any id >= 400 px appears on only one
play (id-only-A/id-only-B), if --id/--vfix-name is given and missing, if its
mask shifted >= 2 px, or if its own velocity exceeds
STAT_TOL (2e-3 NDC) in mean, on > 0.1% of visible pixels (need >= 99.9%),
exceeds STILL_MAX_TOL (4e-3 NDC) at any visible pixel, or has mean pixel
displacement >= DISP_PX (2.0 px). Own velocity subtracts the world camera field
for rigid/skin and the logged projection-center (jitter) delta for hands.
EQUAL-FALLBACK measurement (--measure-equal): first validates the camera field
via the global static-pixel (>= 400 px), sky, and NaN/Inf invariants (exit 1 if
invalid). Then independently measures EQUAL-depth fallback on visible HANDS
(0xE0000000..0xEFFFFFFF) and EQUIPMENT (>= 0xF0000000) pixels of frame N (no
pass/fail threshold; exit 0 when decisive, 1 on invalid/missing/zero-visible,
2 when not decisive). Each visible pixel is classified mutually exclusively
using STAT_TOL (2e-3 NDC), cam = camera_field(depth, vp_cur, vp_prev), and
vlock = (0, 0) NDC:
  UNCLASSIFIED    : non-finite vel, or finite pixel matching neither bucket
  AMBIGUOUS       : finite pixel where max(|cam|) <= STAT_TOL, OR both
                    max(|vel - cam|) <= STAT_TOL and max(|vel - vlock|) <= STAT_TOL
  FALLBACK        : finite, not ambiguous, max(|vel - cam|) <= STAT_TOL and
                    max(|vel - vlock|) > STAT_TOL
  OBJECT-VELOCITY : finite, not ambiguous, max(|vel - vlock|) <= STAT_TOL
decisive=no (exit 2) when any class has AMBIGUOUS > 20%, UNCLASSIFIED > 25%,
or median camera/object separation <= 2 * STAT_TOL. The explained percentage
includes all pixels assigned to a bucket other than UNCLASSIFIED.
Empty HUD streams are reported separately in both measurement modes; a combined
HUD with only equipment pixels can be measured. Both streams empty is exit 1.
HUD measurement (--measure-hud) reports frame-B counts per class and draw ID.
HUD depth is used only for visibility. The camera reference projects rays at
infinity through the current and previous world VPs (rotation, with projection
and jitter changes; no translation/parallax). ZERO_LOCKED matches the jitter
delta within STAT_TOL (max-component NDC), CAMERA_LIKE matches the camera
reference within STAT_TOL after giving ZERO_LOCKED priority, and OTHER is
everything else. Measured mask shift is the independent A-to-B centroid delta.
Nearest-pixel RGB warp errors for zero, reported, and mask shift share the same
in-bounds frame-B textured samples, using same-mask neighboring RGB gradients.
Photometric error and shift are informational (n/a when unavailable); clipping,
animation, shading, and occlusion can bias them. Camera-like agreement cannot
identify the cause or count EQUAL-depth rejects. Exit 0 for a decisive
measurement, 2 when median jitter-subtracted HUD camera magnitude is at most
2 * STAT_TOL, and 1 on missing inputs, invalid pair/reference, or no HUD pixels.
--out marks camera-like pixels in magenta and outlines the HUD in cyan.
Dumps per play N in <run>/l/f{N}/: main.id.raw u32 LE (rigid = 0x80000000|ordinal,
skin = 0xC0000000|ordinal, hands = 0xE0000000|ordinal, equipment = 0xF0000000|ordinal,
static = 0<id<0x40000000, 0 = none/sky; 0x40000000..0x80000000 is grass per
r5_native_meadow.h kGrassDrawId, not static), main.depth.raw f32 (1.0 = sky),
main.velocity.raw f16x2 (vx,vy NDC = current NDC minus previous NDC, NDC y
flipped), main.color.raw RGBA8. Log rows "LEVELIVE view <n> <frame> main ...
2560 1440 <draws> <digest16> <16 hex words>" (VP = last 16 words); rows are
matched by full identity (view, frame, main) and the previous matrix is the
previous MAIN row in log order (PiP rows share frame numbers, never used).
Checks (object classes, per exact id when the id sets match, else class-wide):
counts (mask truth); mask-shift on ALL pairs (centroid NDC shift vs mean mask
velocity, tol max(class tol, 0.15*|shift|); SKIPPED, never counted as passed,
when the mask touches the screen border within 2 px — warp-IoU and photometric
are required instead); still-mask velocity (velocity must not claim motion on a
still mask); warp-IoU (mask on N warped back by the dumped velocity vs mask on
N-1); rim consistency (mean velocity of the 6 px rim band vs the eroded
interior, tol max(class tol, 0.25*|shift|), 2x for skin); photometric (velocity
warp must beat zero-velocity and camera-only warps by >= 10% mean abs RGB error
on the same pixel set; if the max per-channel colour variance inside the N-1
mask < 4.0 (0-255 units) it is "not informative (textureless)" and never counts
as a pass — mask-shift, rim consistency and warp-IoU must all pass instead);
optional VFIX truth (projected position difference vs mean mask velocity).
HUD VFIX rows can establish presence, but carry no usable world position.
Static, also a global invariant on every run: >= 99.9% of static pixels within
2e-3 of the camera field from depth + the two VPs, sky velocity exactly zero,
no NaN/Inf velocity anywhere. Occlusion (masks + depth + pre-AA albedo): object area change >= 20% with
>= 400 px on both plays AND a hidden boundary adjacent to nearer static pixels;
boundary object pixels must carry object velocity, verified against
main.albedo.raw (native RGBA8 RGB, required exact valid file; untextured valid
albedo retains the unoccluded-edge fallback). The original main.color.raw
estimator is reported as diagnostic only (never gating; explicit absent when
missing).
Tolerances, never loosened: static 2e-3 at 99.9%; rigid/hands 4e-3, warp-IoU
floor 0.90; skin 8e-3, floor 0.80; photometric margin 10%.
SENSITIVITY LIMITS (measured facts on the selftest scenes, rigid class; stated, not
parsed): the camera field is reproduced only to the logged VPs, so previous-VP
errors below ~2.5 px (x) / 1.4 px (y) (2e-3 NDC) are NOT detectable by the static
gate (control e2: a uniform 0.5 px previous-VP error is accepted). A constant NDC
bias added to the object velocity is accepted up to 3.5e-3 (X) / 4.1e-3 (Y) on a
still camera and 3.2e-3 (X) / 4.4e-3 (Y) under a pan (the 4e-3 mask-shift base
tolerance dominates). A relative error on the object's own motion is accepted up
to >= 50% (still) and 26% under a pan (first rejected at 27%, control scale73;
control scale80 at 20% is a known limit). The rim consistency check assumes
translation-dominated objects — large rotation can make rim and interior
velocities differ legitimately. Control (e) perturbs row 3 of the previous VP
(depth-amplified, ~7 px at near static pixels, ~1.3 px at the object depth).
By Mistral 5 Flash (mistral-5-0-flash), 18 December 2026.
Contributions by Gemini Helium (High) and GPT-6.2 Sol (Codex).
Occlusion pre-AA main.albedo.raw alignment update by Gemini Helium (High), 21 December 2026.
"""
import argparse
import re
import struct
import sys
from pathlib import Path

import numpy as np

W, H = 2560, 1440
MIN_PIX = 400                 # min mask pixels per play
DISP_PX = 2.0                 # displacement threshold, px-equivalent
STAT_TOL, STAT_FRAC = 2e-3, 0.999
TOL = {"rigid": 4e-3, "hands": 4e-3, "skin": 8e-3}
IOU_FLOOR = {"rigid": 0.90, "hands": 0.90, "skin": 0.80}
PHOT_MARGIN = 0.90            # velocity warp must be >= 10% lower error
TEX_VAR_MIN = 4.0             # in-mask colour variance below this = textureless
OCC_DROP = 0.20               # occlusion mask area drop
OCC_BOUNDARY_MIN = 40         # min nearer-static boundary px for occlusion (brief gives no count)
G14_RUN = Path("V:/BzExcluded/R5-Archive/DX12/GA-20261217/g14")
CLASSES = ("rigid", "skin", "hands", "static", "occlusion")
EXPECT_MODES = ("motion", "still")
STILL_TOL = STAT_TOL          # 2e-3 NDC for rigid/skin/hands in still mode
STILL_FRAC_MIN = STAT_FRAC    # 99.9% of visible still pixels within STILL_TOL
STILL_MAX_TOL = 4e-3          # max single-pixel own-velocity cap in still mode
EQUAL_AMBIG_MAX_PCT = 20.0    # decisive=no when AMBIGUOUS share exceeds 20%
EQUAL_UNCLASS_MAX_PCT = 25.0  # decisive=no when UNCLASSIFIED share exceeds 25%
EQUAL_INJECT_TOL_PP = 0.5     # selftest tolerance for injected fallback %, +/- pp
_NDC = None


def ndc_grids():
    global _NDC
    if _NDC is None:
        ys, xs = np.mgrid[0:H, 0:W]
        _NDC = (((xs + 0.5) / W * 2 - 1).astype(np.float32),
                (1 - (ys + 0.5) / H * 2).astype(np.float32))
    return _NDC


def class_mask(ids, cls):
    if cls == "rigid":
        return (ids >= 0x80000000) & (ids < 0xC0000000)
    if cls == "skin":
        return (ids >= 0xC0000000) & (ids < 0xE0000000)
    if cls == "hands":       # hands + equipment (contract groups them)
        return ids >= 0xE0000000
    if cls == "static":
        return (ids > 0) & (ids < 0x40000000)
    raise ValueError(cls)


def hands_only_mask(ids):
    return (ids >= 0xE0000000) & (ids < 0xF0000000)


def equipment_mask(ids):
    return ids >= 0xF0000000


def visible(depth):
    return depth < 0.99999


def camera_field(depth, vp_cur, vp_prev):
    """Camera-only velocity (NDC) from depth + current/previous VP. Row-vector
    convention as in the old verifier: clip = world @ VP, world =
    [ndc_x, ndc_y, depth, 1] @ inv(VP) normalised by w."""
    nx, ny = ndc_grids()
    inv, vpp = np.linalg.inv(vp_cur).astype(np.float32), vp_prev.astype(np.float32)
    out = np.zeros((H, W, 2), np.float32)
    sky = ~visible(depth)
    for r0 in range(0, H, 240):                      # row chunks, float32
        r1 = min(r0 + 240, H)
        d = depth[r0:r1].reshape(-1)
        clip = np.stack([nx[r0:r1].reshape(-1), ny[r0:r1].reshape(-1), d,
                         np.ones_like(d)], axis=1)
        world = clip @ inv
        ok = np.abs(world[:, 3]) > 1e-8
        world = world[:, :3] / np.where(ok, world[:, 3], 1.0)[:, None]
        pc = np.concatenate([world, np.ones((len(world), 1), np.float32)], 1) @ vpp
        okp = np.abs(pc[:, 3]) > 1e-8
        pndc = pc[:, :2] / np.where(okp, pc[:, 3], 1.0)[:, None]
        cam = np.stack([nx[r0:r1].reshape(-1), ny[r0:r1].reshape(-1)], 1) - pndc
        cam[sky[r0:r1].reshape(-1) | ~ok | ~okp] = 0
        out[r0:r1] = cam.reshape(r1 - r0, W, 2)
    return out


def project(pts, vp):
    """World points (N,3) -> NDC (N,2) with a row-convention VP."""
    pts = np.atleast_2d(np.asarray(pts, np.float64))
    clip = np.concatenate([pts, np.ones((len(pts), 1))], axis=1) @ vp
    ok = np.abs(clip[:, 3]) > 1e-12
    return clip[:, :2] / np.where(ok, clip[:, 3], 1.0)[:, None]


def dilate(m):
    d = m.copy()
    d[1:, :] |= m[:-1, :]; d[:-1, :] |= m[1:, :]
    d[:, 1:] |= m[:, :-1]; d[:, :-1] |= m[:, 1:]
    return d


def erode(m):
    e = m.copy()
    e[0, :] = False; e[-1, :] = False; e[:, 0] = False; e[:, -1] = False
    e[1:, :] &= m[:-1, :]; e[:-1, :] &= m[1:, :]
    e[:, 1:] &= m[:, :-1]; e[:, :-1] &= m[:, 1:]
    return e


def shift_min(a):
    out = a.copy()
    out[1:, :] = np.minimum(out[1:, :], a[:-1, :])
    out[:-1, :] = np.minimum(out[:-1, :], a[1:, :])
    out[:, 1:] = np.minimum(out[:, 1:], a[:, :-1])
    out[:, :-1] = np.minimum(out[:, :-1], a[:, 1:])
    return out


# ------------------------------------------------------------- log parsing

MAIN_RE = re.compile(r".*LEVELIVE view (\d+) (\d+) main (.*)$")


def parse_main_rows(text):
    """All MAIN LEVELIVE view rows in log order: (view, frame, vp 4x4).
    VP words are sliced from the END of the row (last 16 tokens)."""
    rows = []
    for line in text.splitlines():
        m = MAIN_RE.match(line)
        if not m:
            continue
        tail = m.group(3).split()
        if len(tail) < 22 or tail[2] != "2560" or tail[3] != "1440":
            continue
        vp = np.array([struct.unpack("<f", struct.pack("<I", int(w, 16)))[0]
                       for w in tail[-16:]], dtype=np.float64).reshape(4, 4)
        rows.append((int(m.group(1)), int(m.group(2)), vp))
    return rows


VFIX_RE = re.compile(r"VFIX play=\d+ frame=(\d+) cls=(\w+) name=(\S+) "
                     r"pos=([-\d.eE+]+),([-\d.eE+]+),([-\d.eE+]+) "
                     r"dir=([-\d.eE+]+),([-\d.eE+]+),([-\d.eE+]+)")


def parse_vfix(text):
    out = {}
    for line in text.splitlines():
        m = VFIX_RE.search(line)
        if m:
            out.setdefault(int(m.group(1)), []).append(
                dict(cls=m.group(2), name=m.group(3),
                     pos=[float(m.group(i)) for i in (4, 5, 6)]))
    return out


def load_play(run: Path, play: int, rows, vfix, offset=0, require_albedo=False):
    d = run / "l" / f"f{play}"

    def read(name, dt, exact_bytes=None):
        p = d / name
        try:
            raw = p.read_bytes()
        except OSError as e:
            raise ValueError(f"cannot read {p} ({e.strerror or e})")
        if exact_bytes is not None and len(raw) != exact_bytes:
            raise ValueError(f"invalid size for {p}: got {len(raw)} bytes, "
                             f"expected {exact_bytes} ({H}x{W} RGBA8)")
        return np.frombuffer(raw, dt)
    ids = read("main.id.raw", "<u4").reshape(H, W)
    depth = read("main.depth.raw", "<f4").reshape(H, W)
    vel = read("main.velocity.raw", "<f2").reshape(H, W, 2).astype(np.float32)
    color = None
    if (d / "main.color.raw").exists():
        color = read("main.color.raw", np.uint8).reshape(H, W, 4)
    albedo = None
    if require_albedo:
        albedo = read("main.albedo.raw", np.uint8, exact_bytes=H * W * 4).reshape(H, W, 4)
    cand = [i for i, r in enumerate(rows) if r[1] == play]
    if not cand:
        raise ValueError(f"no main LEVELIVE view row for play {play}")
    if len(cand) > 1:
        raise ValueError(f"ambiguous main LEVELIVE rows for play {play} "
                         f"(views {[rows[i][0] for i in cand]})")
    idx = cand[0]
    prev = rows[idx - 1] if idx > 0 else None
    if prev is not None and prev[0] != rows[idx][0] - 1:
        raise ValueError(f"non-consecutive main view before play {play} "
                         f"(prev view {prev[0]}, current view {rows[idx][0]})")
    return dict(play=play, ids=ids, depth=depth, vel=vel, color=color, albedo=albedo,
                vp=rows[idx][2], vp_prev=prev[2] if prev else None,
                row=(rows[idx][0], rows[idx][1]),
                prev_row=(prev[0], prev[1]) if prev else None,
                vfix=vfix.get(rows[idx][0] + offset, []), folder=d)


def validate_pair_consecutive(pa, pb):
    """Ensure play numbers and logged main view rows are strictly consecutive."""
    if pb["play"] != pa["play"] + 1:
        raise ValueError(f"non-consecutive pair {pa['play']},{pb['play']} "
                         f"(expected play {pa['play'] + 1} after {pa['play']})")
    if pa["row"] is not None and pb["row"] is not None:
        if pb["row"][0] != pa["row"][0] + 1:
            raise ValueError(f"non-consecutive main views for pair {pa['play']},{pb['play']} "
                             f"(view {pa['row'][0]} then {pb['row'][0]})")
    if pa["row"] is not None and pb["prev_row"] is not None:
        if pb["prev_row"][0] != pa["row"][0]:
            raise ValueError(f"non-consecutive log before play {pb['play']} "
                             f"(expected prev view {pa['row'][0]}, got {pb['prev_row'][0]})")


def receipt_info(folder: Path):
    """Informational only: receipt draw counts, never used as truth."""
    parts = []
    r = folder / "main.rigid"
    if r.exists():
        w = np.frombuffer(r.read_bytes(), "<u4")
        parts.append(f"main.rigid {len(w) // 46 if len(w) % 46 == 0 else '?'} draws")
    s = folder / "main.skin"
    if s.exists():
        w = np.frombuffer(s.read_bytes(), "<u4")
        off = draws = hist = 0
        while off + 47 <= len(w):
            hist += int(bool(w[off + 13])); draws += 1
            off += 47 + 24 * int(w[off + 12])
        parts.append(f"main.skin {draws} draws ({hist} with history)")
    return ", ".join(parts) if parts else "none"


# ------------------------------------------------------------- verification

def _px_disp(vel):
    return np.maximum(np.abs(vel[..., 0]) * (W / 2), np.abs(vel[..., 1]) * (H / 2))


def _to_pixel(nx, ny):
    ix = np.floor((nx + 1) * 0.5 * W).astype(np.int64)
    iy = np.floor((1 - ny) * 0.5 * H).astype(np.int64)
    return ix, iy, (ix >= 0) & (ix < W) & (iy >= 0) & (iy < H)


def mask_shift(mA, mB, nx, ny):
    """Mask-only screen motion: centroid NDC shift, max px shift (centroid or
    bbox edge) and the bbox-edge shift vector (NDC) of the largest edge move."""
    ysA, xsA = np.nonzero(mA)
    ysB, xsB = np.nonzero(mB)
    if not len(ysA) or not len(ysB):
        return np.zeros(2), 0.0, np.zeros(2)
    shift = np.array([nx[ysB, xsB].mean() - nx[ysA, xsA].mean(),
                      ny[ysB, xsB].mean() - ny[ysA, xsA].mean()])
    cen_px = max(abs(shift[0]) * W / 2, abs(shift[1]) * H / 2)
    dxl = int(xsB.min()) - int(xsA.min())
    dxr = int(xsB.max()) - int(xsA.max())
    dyt = int(ysB.min()) - int(ysA.min())
    dyb = int(ysB.max()) - int(ysA.max())
    edge_px = max(abs(dxl), abs(dxr), abs(dyt), abs(dyb))
    cand = [(abs(dxl), np.array([dxl * 2.0 / W, 0.0])),
            (abs(dxr), np.array([dxr * 2.0 / W, 0.0])),
            (abs(dyt), np.array([0.0, -dyt * 2.0 / H])),
            (abs(dyb), np.array([0.0, -dyb * 2.0 / H]))]
    edge_vec = max(cand, key=lambda c: c[0])[1]
    return shift, max(cen_px, float(edge_px)), edge_vec


def touches_edge(m, band=2):
    """True if any mask pixel is within `band` px of the screen border."""
    return bool(m[:band, :].any() or m[-band:, :].any() or
                m[:, :band].any() or m[:, -band:].any())


def make_entry(oid, mA, mB, nx, ny):
    pxA, pxB = int(mA.sum()), int(mB.sum())
    if pxA and pxB:
        shift, shift_px, edge_vec = mask_shift(mA, mB, nx, ny)
    else:
        shift, shift_px, edge_vec = np.zeros(2), 0.0, np.zeros(2)
    return dict(id=oid, mA=mA, mB=mB, pxA=pxA, pxB=pxB, shift=shift,
                shift_px=shift_px, edge_vec=edge_vec,
                qual=pxA >= MIN_PIX and pxB >= MIN_PIX and shift_px >= DISP_PX)


def select_objects(pa, pb, cls, id_arg, visA, visB, nx, ny, still=False):
    """Evaluate the INTERSECTION of ids with >= MIN_PIX px on both plays;
    class-wide only when that intersection is empty. Ids with >= MIN_PIX px on
    one play only are listed as id-only-A / id-only-B (and FAIL when still=True).
    Returns (mode, entries, notes, fails)."""
    notes, fails = [], []

    def id_counts(p, vis):
        m = class_mask(p["ids"], cls) & vis
        u, c = np.unique(p["ids"][m], return_counts=True)
        return dict(zip(u.tolist(), c.tolist()))
    cA, cB = id_counts(pa, visA), id_counts(pb, visB)
    if id_arg is not None:
        mA = (pa["ids"] == id_arg) & visA
        mB = (pb["ids"] == id_arg) & visB
        if not mA.any() or not mB.any():
            fails.append(f"selected id {id_arg:#x} not visible on both plays "
                         f"(play {pa['play']}: {int(mA.sum())} px, play {pb['play']}: {int(mB.sum())} px)")
            return "single-id", [], notes, fails
        return "single-id", [make_entry(id_arg, mA, mB, nx, ny)], notes, fails
    common = sorted(i for i in cA if i in cB and cA[i] >= MIN_PIX and cB[i] >= MIN_PIX)
    onlyA = sorted(i for i in cA if cA[i] >= MIN_PIX and cB.get(i, 0) < MIN_PIX)
    onlyB = sorted(i for i in cB if cB[i] >= MIN_PIX and cA.get(i, 0) < MIN_PIX)
    if onlyA:
        msg = (f"{cls}: id-only-A (>= {MIN_PIX} px on play {pa['play']} only): "
               f"{[hex(i) for i in onlyA]}")
        if still:
            fails.append(f"still-mode: {msg}")
        else:
            notes.append(msg)
    if onlyB:
        msg = (f"{cls}: id-only-B (>= {MIN_PIX} px on play {pb['play']} only): "
               f"{[hex(i) for i in onlyB]}")
        if still:
            fails.append(f"still-mode: {msg}")
        else:
            notes.append(msg)
    small = sum(1 for i in set(cA) | set(cB)
                if cA.get(i, 0) < MIN_PIX and cB.get(i, 0) < MIN_PIX)
    if small:
        notes.append(f"{cls}: {small} id(s) below {MIN_PIX} px on both plays ignored")
    if common:
        entries = [make_entry(i, (pa["ids"] == i) & visA, (pb["ids"] == i) & visB, nx, ny)
                   for i in common]
        return "per-id", entries, notes, fails
    mclsA = class_mask(pa["ids"], cls) & visA
    mclsB = class_mask(pb["ids"], cls) & visB
    if set(cA) != set(cB) or not common:
        notes.append(f"{cls}: no common id with >= {MIN_PIX} px on both plays; evaluated class-wide")
    return "class-wide", [make_entry(None, mclsA, mclsB, nx, ny)], notes, fails


def fmt_counts(mode, entries, still=False):
    if still:
        qual = [e for e in entries if e["pxA"] >= MIN_PIX and e["pxB"] >= MIN_PIX and e["shift_px"] < DISP_PX]
    else:
        qual = [e for e in entries if e["qual"]]
    px = sum(e["pxB"] for e in qual)
    if mode == "per-id":
        return f"{len(qual)}:{px}"
    if mode == "single-id" and entries:
        return f"id{entries[0]['id']:#x}:{px}"
    return f"class-wide:{px}"


def entry_label(e):
    return f"[id {e['id']:#x}]" if e["id"] is not None else "[class-wide]"


def validate_camera_invariants(pa, pb):
    """Validate global velocity finiteness, previous main VP presence,
    static-pixel camera-field agreement (>= MIN_PIX px), and zero sky velocity.
    Returns (fails, notes, camA, camB)."""
    fails, notes = [], []
    # D: non-finite velocity anywhere in the frame (f16 overflow = Inf)
    for tag, p in (("N-1", pa), ("N", pb)):
        nf = int((~np.isfinite(p["vel"])).sum())
        if nf:
            fails.append(f"non-finite velocity on play {tag} ({nf} NaN/Inf values)")
    camA = camera_field(pa["depth"], pa["vp"], pa["vp_prev"]) if pa["vp_prev"] is not None else None
    if pb["vp_prev"] is None:
        fails.append(f"no previous main view row before play {pb['play']}")
        camB = np.zeros((H, W, 2), np.float32)
    else:
        camB = camera_field(pb["depth"], pb["vp"], pb["vp_prev"])
    # Global invariant: static pixels match the camera field, sky velocity zero.
    for tag, p, cam in (("N-1", pa, camA), ("N", pb, camB)):
        if cam is None:
            notes.append(f"note: static and sky gates on play {tag} skipped (first main row, no previous VP)")
            continue
        st = class_mask(p["ids"], "static") & visible(p["depth"])
        n_static = int(st.sum())
        if n_static >= MIN_PIX:
            frac = float((np.abs(p["vel"] - cam).max(axis=2)[st] <= STAT_TOL).mean())
            if frac < STAT_FRAC:
                fails.append(f"static pixels deviate from camera field on play {tag} "
                             f"({frac:.4f} within {STAT_TOL}, need {STAT_FRAC})")
        else:
            notes.append(f"note: static gate on play {tag} skipped ({n_static} px, need >= {MIN_PIX})")
        sky = ~visible(p["depth"])
        n_sky = int(sky.sum())
        if n_sky <= 1000:
            notes.append(f"note: sky gate on play {tag} skipped ({n_sky} px, need > 1000)")
        elif float(np.abs(p["vel"][sky]).max()) > 0:
            fails.append(f"sky velocity not zero on play {tag}")
    return fails, notes, camA, camB


def oid_vfix_class(oid):
    """Map an object id to its VFIX cls= label."""
    if oid is None or (0x80000000 <= oid < 0xC0000000):
        return "rigid"
    if 0xC0000000 <= oid < 0xE0000000:
        return "skin"
    return "hands"


def select_occlusion_object(pa, pb, visA, visB, id_arg=None):
    """Select the single moving object for --class occlusion.
    Honours --id when provided; otherwise picks the largest id >= 0x80000000
    with >= MIN_PIX px on at least one play, noting all other ids ignored.
    Returns (oid, mA, mB, notes, fails)."""
    notes, fails = [], []
    if id_arg is not None:
        mA = (pa["ids"] == id_arg) & visA
        mB = (pb["ids"] == id_arg) & visB
        if not mA.any() or not mB.any():
            fails.append(f"selected id {id_arg:#x} not visible on both plays "
                         f"(play {pa['play']}: {int(mA.sum())} px, play {pb['play']}: {int(mB.sum())} px)")
            return None, mA, mB, notes, fails
        notes.append(f"occlusion: selected id {id_arg:#x} ({int(mA.sum())}/{int(mB.sum())} px)")
        return id_arg, mA, mB, notes, fails
    m_all_A = (pa["ids"] >= 0x80000000) & visA
    m_all_B = (pb["ids"] >= 0x80000000) & visB
    uA, cntA = np.unique(pa["ids"][m_all_A], return_counts=True)
    uB, cntB = np.unique(pb["ids"][m_all_B], return_counts=True)
    cA = dict(zip(uA.tolist(), cntA.tolist()))
    cB = dict(zip(uB.tolist(), cntB.tolist()))
    all_ids = sorted(set(cA) | set(cB))
    big = [i for i in all_ids if max(cA.get(i, 0), cB.get(i, 0)) >= MIN_PIX]
    if not big:
        if all_ids:
            notes.append(f"occlusion: no single id >= {MIN_PIX} px; "
                         f"ids present: {[hex(i) for i in all_ids]}")
        return None, m_all_A, m_all_B, notes, fails
    oid = max(big, key=lambda i: (max(cA.get(i, 0), cB.get(i, 0)), -i))
    others = [i for i in all_ids if i != oid]
    if others:
        notes.append(f"occlusion: selected id {oid:#x} ({cA.get(oid, 0)}/{cB.get(oid, 0)} px); "
                     f"ignored {len(others)} other object id(s): {[hex(i) for i in others]}")
    else:
        notes.append(f"occlusion: selected id {oid:#x} ({cA.get(oid, 0)}/{cB.get(oid, 0)} px)")
    return oid, (pa["ids"] == oid) & visA, (pb["ids"] == oid) & visB, notes, fails


def _unoccluded_edge_shift(pa, pb, mA, mB, visA, visB):
    """Fallback occlusion shift using only bbox edges NOT touching a nearer
    static occluder on either play."""
    def occ_side(p, m, vis):
        st = class_mask(p["ids"], "static") & vis
        ring = dilate(m) & ~m & st
        nmin = shift_min(np.where(m, p["depth"], np.inf))
        nearer = ring & np.isfinite(nmin) & (p["depth"] < nmin)
        return m & dilate(nearer)

    ysA, xsA = np.nonzero(mA); ysB, xsB = np.nonzero(mB)
    if not len(ysA) or not len(ysB):
        return np.zeros(2)
    occA, occB = occ_side(pa, mA, visA), occ_side(pb, mB, visB)
    xlA, xrA, ytA, ybA = int(xsA.min()), int(xsA.max()), int(ysA.min()), int(ysA.max())
    xlB, xrB, ytB, ybB = int(xsB.min()), int(xsB.max()), int(ysB.min()), int(ysB.max())
    xs_grid = np.arange(W)[None, :]
    ys_grid = np.arange(H)[:, None]
    dxs, dys = [], []
    if not ((mA & (xs_grid <= xlA + 1) & occA).any() or (mB & (xs_grid <= xlB + 1) & occB).any()):
        dxs.append((xlB - xlA) * 2.0 / W)
    if not ((mA & (xs_grid >= xrA - 1) & occA).any() or (mB & (xs_grid >= xrB - 1) & occB).any()):
        dxs.append((xrB - xrA) * 2.0 / W)
    if not ((mA & (ys_grid <= ytA + 1) & occA).any() or (mB & (ys_grid <= ytB + 1) & occB).any()):
        dys.append(-(ytB - ytA) * 2.0 / H)
    if not ((mA & (ys_grid >= ybA - 1) & occA).any() or (mB & (ys_grid >= ybB - 1) & occB).any()):
        dys.append(-(ybB - ybA) * 2.0 / H)
    return np.array([float(np.mean(dxs)) if dxs else 0.0,
                     float(np.mean(dys)) if dys else 0.0])


def _validate_rgba8(arr, label, play):
    """Return an error string if arr is not a valid (H, W, 4) uint8 image."""
    if arr is None:
        return f"{label} missing on play {play}"
    if not isinstance(arr, np.ndarray):
        return f"{label} invalid type ({type(arr).__name__}) on play {play}"
    if arr.dtype != np.uint8:
        return f"{label} invalid dtype ({arr.dtype}, expected uint8) on play {play}"
    if arr.shape != (H, W, 4):
        return f"{label} invalid shape ({arr.shape}, expected {(H, W, 4)}) on play {play}"
    return None


def _fft_occlusion_shift(imgA, imgB, pa, pb, mA, mB, visA, visB):
    """FFT RGB-template alignment over visible masks for a validated RGBA8 pair;
    falls back to unoccluded bbox-edge shifts when untextured or overlap < 50%."""
    hid_b = int(mB.sum()) <= int(mA.sum())
    img_sm, m_sm = (imgB, mB) if hid_b else (imgA, mA)
    img_lg, m_lg = (imgA, mA) if hid_b else (imgB, mB)
    ch_var = img_sm[:, :, :3][m_sm].astype(np.float32).var(axis=0)
    if float(ch_var.max()) >= TEX_VAR_MIN:
        ysA, xsA = np.nonzero(mA); ysB, xsB = np.nonzero(mB)
        y0 = max(0, min(int(ysA.min()), int(ysB.min())) - 2)
        y1 = min(H, max(int(ysA.max()), int(ysB.max())) + 3)
        x0 = max(0, min(int(xsA.min()), int(xsB.min())) - 2)
        x1 = min(W, max(int(xsA.max()), int(xsB.max())) + 3)
        ms = m_sm[y0:y1, x0:x1]
        ml = m_lg[y0:y1, x0:x1]
        cs = img_sm[y0:y1, x0:x1, :3].astype(np.float32)
        cl = img_lg[y0:y1, x0:x1, :3].astype(np.float32)
        mu = cs[ms].mean(axis=0)
        a = (cs - mu) * ms[..., None]
        b = (cl - mu) * ml[..., None]
        h, w = ms.shape
        fh, fw = 1 << (h * 2).bit_length(), 1 << (w * 2).bit_length()
        fa = np.fft.rfft2(ms.astype(np.float32), (fh, fw))
        fb = np.fft.rfft2(ml.astype(np.float32), (fh, fw))
        ov = np.fft.fftshift(np.fft.irfft2(fb * np.conj(fa), (fh, fw)))
        a2 = np.fft.rfft2((a ** 2).sum(axis=2), (fh, fw))
        b2 = np.fft.rfft2((b ** 2).sum(axis=2), (fh, fw))
        num = np.fft.fftshift(
            np.fft.irfft2(b2 * np.conj(fa), (fh, fw)) +
            np.fft.irfft2(fb * np.conj(a2), (fh, fw))
        )
        for c in range(3):
            fc_a = np.fft.rfft2(a[..., c], (fh, fw))
            fc_b = np.fft.rfft2(b[..., c], (fh, fw))
            num -= 2.0 * np.fft.fftshift(np.fft.irfft2(fc_b * np.conj(fc_a), (fh, fw)))
        valid = ov >= 0.5 * float(ms.sum())
        if valid.any():
            mse = np.where(valid, np.maximum(num, 0.0) / np.maximum(ov, 1.0), np.inf)
            iy, ix = np.unravel_index(int(np.argmin(mse)), mse.shape)
            dy, dx = iy - fh // 2, ix - fw // 2
            if hid_b:
                dx, dy = -dx, -dy
            return np.array([dx * 2.0 / W, -dy * 2.0 / H]), "rgb-fft-align"
    vec = _unoccluded_edge_shift(pa, pb, mA, mB, visA, visB)
    return vec, "unoccluded-edge"


def occlusion_shift(pa, pb, mA, mB, visA, visB, nx, ny):
    """Independent translation vector (NDC, frame N-1 -> N) for an occluded
    object, never reading main.velocity.raw or VP matrices.
    Uses pre-AA main.albedo.raw (native RGBA8 RGB) for FFT RGB-template
    alignment; requires exact valid albedo and never silently falls back to
    final colour. Falls back to unoccluded bbox-edge shifts only when valid
    albedo is untextured or lacks >= 50% overlap."""
    errs = [e for e in (_validate_rgba8(pa.get("albedo"), "main.albedo.raw", pa["play"]),
                        _validate_rgba8(pb.get("albedo"), "main.albedo.raw", pb["play"])) if e]
    if errs:
        raise ValueError(f"occlusion requires valid main.albedo.raw ({'; '.join(errs)}; "
                         f"final colour is never used as fallback)")
    if not mA.any() or not mB.any():
        return np.zeros(2), "empty"
    return _fft_occlusion_shift(pa["albedo"], pb["albedo"], pa, pb, mA, mB, visA, visB)


def _occlusion_color_diagnostic(pa, pb, mA, mB, visA, visB, mv, base_tol):
    """Diagnostic-only report of the original final-colour (main.color.raw)
    occlusion estimator. Never gates pass/fail."""
    cA, cB = pa.get("color"), pb.get("color")
    if cA is None or cB is None:
        missing = [str(p["play"]) for p in (pa, pb) if p.get("color") is None]
        return (f"occlusion diagnostic (diagnostic only, non-gating, main.color.raw): "
                f"absent (missing on play {', '.join(missing)})")
    errs = [e for e in (_validate_rgba8(cA, "main.color.raw", pa["play"]),
                        _validate_rgba8(cB, "main.color.raw", pb["play"])) if e]
    if errs:
        return (f"occlusion diagnostic (diagnostic only, non-gating, main.color.raw): "
                f"invalid ({'; '.join(errs)})")
    cvec, cmethod = _fft_occlusion_shift(cA, cB, pa, pb, mA, mB, visA, visB)
    ctol = max(base_tol, 0.15 * float(np.abs(cvec).max()))
    cerr = float(np.abs(mv - cvec).max())
    cverdict = "would-pass" if cerr <= ctol else "would-fail"
    return (f"occlusion diagnostic (diagnostic only, non-gating, main.color.raw): "
            f"method={cmethod} shift=({cvec[0]:.5f},{cvec[1]:.5f}) "
            f"err={cerr:.5f} tol={ctol:.5f} {cverdict}")


def verify_pair(pa, pb, cls, require_vfix=False, id_arg=None, vfix_name=None, expect="motion"):
    """Verify one consecutive pair (pa = play N-1, pb = play N). Returns
    (failures, counts, notes); counts maps class -> formatted string."""
    fails, notes, counts = [], [], {}
    if expect not in EXPECT_MODES:
        raise ValueError(f"unknown expect mode: {expect}")
    nx, ny = ndc_grids()
    visA, visB = visible(pa["depth"]), visible(pb["depth"])
    inv_fails, inv_notes, camA, camB = validate_camera_invariants(pa, pb)
    fails.extend(inv_fails); notes.extend(inv_notes)
    # Select occlusion object before VFIX lookup so VFIX uses its real class (e.g. rigid)
    occ_oid, occA, occB, occ_notes, occ_fails = None, None, None, [], []
    if cls == "occlusion":
        occ_oid, occA, occB, occ_notes, occ_fails = select_occlusion_object(pa, pb, visA, visB, id_arg)
        notes.extend(occ_notes); fails.extend(occ_fails)
        vfix_cls = oid_vfix_class(occ_oid)
    else:
        vfix_cls = cls
    # VFIX presence / ambiguity (all classes; comparison below for object/occlusion classes)
    def vlines(p):
        ls = [l for l in p["vfix"] if l["cls"] == vfix_cls]
        if vfix_name:
            ls = [l for l in ls if l["name"] == vfix_name]
        return ls
    lA, lB = vlines(pa), vlines(pb)
    va = vb = None
    if len(lA) > 1 or len(lB) > 1:
        fails.append(f"ambiguous vfix for class {vfix_cls} (play {pa['play']}: {len(lA)} lines, "
                     f"play {pb['play']}: {len(lB)} lines; use --vfix-name)")
    elif lA and lB:
        if vfix_cls == "hands":
            notes.append("vfix: HUD presence confirmed; placeholder position comparison skipped")
        else:
            va, vb = lA[0], lB[0]
    elif require_vfix:
        fails.append(f"vfix required but absent for class {vfix_cls} "
                     f"(play {pa['play']}: {'ok' if lA else 'missing'}, "
                     f"play {pb['play']}: {'ok' if lB else 'missing'})")
    elif expect == "still" and vfix_name:
        fails.append(f"still-mode: vfix-name '{vfix_name}' missing "
                     f"(play {pa['play']}: {'ok' if lA else 'missing'}, "
                     f"play {pb['play']}: {'ok' if lB else 'missing'})")
    else:
        notes.append("vfix: absent")
    # COUNTS for every class (mask-truth qualifying, per-id when sets match)
    obj_info = {}
    for c in ("rigid", "skin", "hands"):
        mode, entries, n2, f2 = select_objects(pa, pb, c, id_arg if c == cls else None,
                                               visA, visB, nx, ny,
                                               still=(expect == "still" and c == cls))
        notes.extend(n2); fails.extend(f2)
        obj_info[c] = (mode, entries)
        counts[c] = fmt_counts(mode, entries, still=(expect == "still" and c == cls))
    counts["static"] = (f"{int((class_mask(pa['ids'], 'static') & visA).sum())}/"
                        f"{int((class_mask(pb['ids'], 'static') & visB).sum())}")
    if cls == "occlusion":
        objA, objB = occA, occB
    else:
        objA = (pa["ids"] >= 0x80000000) & visA
        objB = (pb["ids"] >= 0x80000000) & visB
    counts["occlusion"] = f"{int(objA.sum())}/{int(objB.sum())}"
    if expect == "still" and cls not in ("rigid", "skin", "hands"):
        fails.append(f"--expect still is only supported for object classes "
                     f"(rigid, skin, hands), not {cls}")
        return fails, counts, notes
    if cls == "static":
        for tag, v in (("N-1", visA), ("N", visB)):
            c = int((class_mask((pa if tag == "N-1" else pb)["ids"], "static") & v).sum())
            if c < MIN_PIX:
                fails.append(f"zero qualifying static pixels on play {tag} ({c}, need >= {MIN_PIX})")
        return fails, counts, notes
    if cls == "occlusion":
        albedo_errs = [e for e in (_validate_rgba8(pa.get("albedo"), "main.albedo.raw", pa["play"]),
                                   _validate_rgba8(pb.get("albedo"), "main.albedo.raw", pb["play"])) if e]
        if albedo_errs:
            for e in albedo_errs:
                fails.append(f"occlusion: invalid/missing {e} "
                             f"(required; final colour is never used as fallback)")
            return fails, counts, notes
        if occ_fails:
            return fails, counts, notes
        areaA, areaB = int(objA.sum()), int(objB.sum())
        drop = abs(areaB - areaA) / max(areaA, areaB, 1)
        hid_b = areaB <= areaA                     # play where part is hidden
        p, obj, vis = (pb, objB, visB) if hid_b else (pa, objA, visA)
        static_m = class_mask(p["ids"], "static") & vis
        ring = dilate(obj) & ~obj & static_m
        objd = np.where(obj, p["depth"], np.inf)
        nmin = shift_min(objd)
        nearer = ring & np.isfinite(nmin) & (p["depth"] < nmin)
        nb = int(nearer.sum())
        if areaA == 0 and areaB == 0:
            fails.append("zero qualifying occlusion samples (empty object mask: 0/0 px)")
        elif not (drop >= OCC_DROP and areaA >= MIN_PIX and areaB >= MIN_PIX and nb >= OCC_BOUNDARY_MIN):
            fails.append(f"no occlusion in pair (area drop {drop:.3f} vs >= {OCC_DROP}, areas "
                         f"{areaA}/{areaB} (need >= {MIN_PIX} each), nearer-static boundary "
                         f"{nb} px (need >= {OCC_BOUNDARY_MIN}))")
        else:
            tag = "N" if hid_b else "N-1"
            cam = camB if hid_b else camA
            notes.append(f"occlusion: area drop {drop:.3f}, nearer-static boundary {nb} px on play {tag}")
            # local static gate on a 12 px band of nearer static pixels around
            # the hole boundary (the global gate can miss a local leak)
            band = nearer
            for _ in range(12):
                band = dilate(band) & static_m
            if int(band.sum()) >= OCC_BOUNDARY_MIN and cam is not None:
                frac = float((np.abs(p["vel"] - cam).max(axis=2)[band] <= STAT_TOL).mean())
                if frac < STAT_FRAC:
                    fails.append(f"occlusion: nearer static band leak on play {tag} "
                                 f"({frac:.4f} within {STAT_TOL} on {int(band.sum())} band px, "
                                 f"need {STAT_FRAC})")
                else:
                    notes.append(f"occlusion: local static band gate ok on play {tag} "
                                 f"({int(band.sum())} px, {frac:.4f} within {STAT_TOL})")
            else:
                notes.append(f"occlusion: local static band gate skipped on play {tag} "
                             f"(band {int(band.sum())} px < {OCC_BOUNDARY_MIN})")
            # object pixels next to the hole must carry the object's motion:
            # compare against independent pre-AA main.albedo.raw alignment shift
            # (handles diagonal edges; final colour is diagnostic only)
            bobj = obj & dilate(nearer)
            if int(bobj.sum()):
                mv = p["vel"][bobj].mean(axis=0)
                evec, smethod = occlusion_shift(pa, pb, objA, objB, visA, visB, nx, ny)
                tolv = max(TOL[vfix_cls], 0.15 * float(np.abs(evec).max()))
                verr = float(np.abs(mv - evec).max())
                if verr > tolv:
                    fails.append(f"occlusion: boundary object velocity ({mv[0]:.5f},{mv[1]:.5f}) "
                                 f"does not match the object mask-shift ({evec[0]:.5f},{evec[1]:.5f}) "
                                 f"via {smethod} (main.albedo.raw) on play {tag}, tol {tolv:.5f}")
                else:
                    notes.append(f"occlusion: boundary object velocity matches mask-shift via {smethod} "
                                 f"(main.albedo.raw) on play {tag} (({mv[0]:.5f},{mv[1]:.5f}) vs "
                                 f"({evec[0]:.5f},{evec[1]:.5f}), err {verr:.5f}, tol {tolv:.5f})")
                notes.append(_occlusion_color_diagnostic(pa, pb, objA, objB, visA, visB,
                                                         mv, TOL[vfix_cls]))
            if va is not None and vb is not None and obj.any():
                exp = project(vb["pos"], pb["vp"])[0] - project(va["pos"], pa["vp"])[0]
                mv_obj = p["vel"][obj].mean(axis=0)
                if float(np.abs(exp - mv_obj).max()) > TOL[vfix_cls]:
                    fails.append(f"vfix: expected NDC displacement ({exp[0]:.5f},{exp[1]:.5f}) vs mean "
                                 f"mask velocity ({mv_obj[0]:.5f},{mv_obj[1]:.5f}), tol {TOL[vfix_cls]}")
                else:
                    notes.append(f"vfix: ok expected=({exp[0]:.5f},{exp[1]:.5f}) "
                                 f"mean_vel=({mv_obj[0]:.5f},{mv_obj[1]:.5f}) name={vb['name']}")
        return fails, counts, notes
    # ---- object classes: rigid, skin, hands ----
    mode, entries = obj_info[cls]
    if expect == "still":
        hud_jitter = None
        if cls == "hands" and pb["vp_prev"] is not None:
            # The view-locked reference needs only the jitter delta, with no rays to reproject.
            _, hud_jitter = hud_camera_reference(np.empty((0, 2)), pb["vp"], pb["vp_prev"])
        still_qual = []
        for e in entries:
            lab = entry_label(e)
            if e["pxA"] < MIN_PIX or e["pxB"] < MIN_PIX:
                continue
            if e["shift_px"] >= DISP_PX:
                fails.append(f"still-mode: mask shifted {e['shift_px']:.2f} px >= {DISP_PX} px {lab}")
                continue
            still_qual.append(e)
            reference = hud_jitter if hud_jitter is not None else camB[e["mB"]]
            own = pb["vel"][e["mB"]] - reference
            mean_vec = own.mean(axis=0)
            mean_err = float(np.abs(mean_vec).max())
            mean_px = float(_px_disp(mean_vec))
            frac_ok = float((np.abs(own).max(axis=1) <= STILL_TOL).mean())
            max_err = float(np.abs(own).max())
            if mean_err > STILL_TOL:
                fails.append(f"still-mode: object own velocity nonzero {lab} "
                             f"mean=({mean_vec[0]:.5f},{mean_vec[1]:.5f}) > tol {STILL_TOL}")
            elif mean_px >= DISP_PX:
                fails.append(f"still-mode: object own velocity mean {mean_px:.2f} px >= {DISP_PX} px {lab}")
            elif frac_ok < STILL_FRAC_MIN:
                fails.append(f"still-mode: object own velocity exceeds tol {STILL_TOL} on "
                             f"{100.0 * (1.0 - frac_ok):.2f}% of visible pixels {lab} "
                             f"(max={max_err:.5f}, need >= {100.0 * STILL_FRAC_MIN:.1f}% within tol)")
            elif max_err > STILL_MAX_TOL:
                fails.append(f"still-mode: object own velocity max spike {max_err:.5f} > cap "
                             f"{STILL_MAX_TOL} {lab}")
            else:
                notes.append(f"still-mode: ok {lab} shift={e['shift_px']:.2f}px "
                             f"own_mean=({mean_vec[0]:.5f},{mean_vec[1]:.5f}) "
                             f"own_mean_px={mean_px:.2f} "
                             f"within_tol={100.0 * frac_ok:.2f}% max={max_err:.5f} tol={STILL_TOL}")
        if not still_qual:
            max_a = max((e["pxA"] for e in entries), default=0)
            max_b = max((e["pxB"] for e in entries), default=0)
            big = sum(1 for e in entries if e["pxA"] >= MIN_PIX and e["pxB"] >= MIN_PIX)
            if max_a == 0 and max_b == 0:
                fails.append(f"zero qualifying still pixels in class {cls} "
                             f"(empty mask: 0 px on both plays)")
            elif big == 0:
                fails.append(f"zero qualifying still pixels in class {cls} "
                             f"(mask below {MIN_PIX} px on at least one play: max {max_a}/{max_b} px)")
            else:
                fails.append(f"zero qualifying still pixels in class {cls} "
                             f"(mask truth: {big} id(s) with >= {MIN_PIX} px, none with shift < {DISP_PX} px)")
        if va is not None and vb is not None and entries:
            union = np.zeros((H, W), bool)
            for e in entries:
                union |= e["mB"]
            if union.any():
                exp = project(vb["pos"], pb["vp"])[0] - project(va["pos"], pa["vp"])[0]
                mv = pb["vel"][union].mean(axis=0)
                if float(np.abs(exp - mv).max()) > TOL[cls]:
                    fails.append(f"vfix: expected NDC displacement ({exp[0]:.5f},{exp[1]:.5f}) vs mean "
                                 f"mask velocity ({mv[0]:.5f},{mv[1]:.5f}), tol {TOL[cls]}")
                else:
                    notes.append(f"vfix: ok expected=({exp[0]:.5f},{exp[1]:.5f}) "
                                 f"mean_vel=({mv[0]:.5f},{mv[1]:.5f}) name={vb['name']}")
        return fails, counts, notes
    for e in entries:
        _entry_checks(e, pa, pb, cls, camB, nx, ny, fails, notes)
    qual = [e for e in entries if e["qual"]]
    if not qual:
        max_a = max((e["pxA"] for e in entries), default=0)
        max_b = max((e["pxB"] for e in entries), default=0)
        big = sum(1 for e in entries if e["pxA"] >= MIN_PIX and e["pxB"] >= MIN_PIX)
        if max_a == 0 and max_b == 0:
            fails.append(f"zero qualifying samples in class {cls} "
                         f"(empty mask: 0 px on both plays)")
        elif big == 0:
            fails.append(f"zero qualifying samples in class {cls} "
                         f"(mask below {MIN_PIX} px on at least one play: max {max_a}/{max_b} px)")
        else:
            fails.append(f"zero qualifying samples in class {cls} (mask truth: {big} id(s) with "
                         f">= {MIN_PIX} px on both plays, none with mask shift >= {DISP_PX} px)")
    if va is not None and vb is not None and entries:
        union = np.zeros((H, W), bool)
        for e in entries:
            union |= e["mB"]
        if union.any():
            exp = project(vb["pos"], pb["vp"])[0] - project(va["pos"], pa["vp"])[0]
            mv = pb["vel"][union].mean(axis=0)
            if float(np.abs(exp - mv).max()) > TOL[cls]:
                fails.append(f"vfix: expected NDC displacement ({exp[0]:.5f},{exp[1]:.5f}) vs mean "
                             f"mask velocity ({mv[0]:.5f},{mv[1]:.5f}), tol {TOL[cls]}")
            else:
                notes.append(f"vfix: ok expected=({exp[0]:.5f},{exp[1]:.5f}) "
                             f"mean_vel=({mv[0]:.5f},{mv[1]:.5f}) name={vb['name']}")
    return fails, counts, notes


def _entry_checks(e, pa, pb, cls, camB, nx, ny, fails, notes):
    """Velocity checks for one object entry (mask >= 400 px on both plays)."""
    mB, mA = e["mB"], e["mA"]
    lab = entry_label(e)
    ys, xs = np.nonzero(mB)
    if not len(ys):
        return
    vel = pb["vel"]
    mean_vel = vel[ys, xs].mean(axis=0)
    shift = e["shift"]
    # 1. mask-shift on ALL pairs, unless the mask touches the screen edge
    #    (centroid/bbox shift is biased by the crop; never counted as passed)
    if touches_edge(mA) or touches_edge(mB):
        notes.append(f"mask-shift: skipped (mask touches screen edge) {lab}; "
                     f"warp-IoU and photometric (if textured) are required instead")
    else:
        tol1 = max(TOL[cls], 0.15 * float(np.abs(shift).max()))
        if float(np.abs(mean_vel - shift).max()) > tol1:
            fails.append(f"mask-shift mismatch {lab}: centroid shift ({shift[0]:.5f},{shift[1]:.5f}) "
                         f"vs mean mask velocity ({mean_vel[0]:.5f},{mean_vel[1]:.5f}), tol {tol1:.5f}")
        else:
            notes.append(f"mask-shift: ok {lab} shift=({shift[0]:.5f},{shift[1]:.5f}) "
                         f"mean_vel=({mean_vel[0]:.5f},{mean_vel[1]:.5f}) tol={tol1:.5f}")
    # 2. still mask must not carry motion
    mean_disp = float(_px_disp(vel[ys, xs]).mean())
    if e["shift_px"] < DISP_PX and mean_disp >= DISP_PX:
        fails.append(f"velocity claims motion on a still mask {lab} (mean |vel| {mean_disp:.1f} px "
                     f">= {DISP_PX} px, mask shift {e['shift_px']:.1f} px)")
    # 3. warp-IoU
    ix, iy, ok = _to_pixel(nx[ys, xs] - vel[ys, xs, 0], ny[ys, xs] - vel[ys, xs, 1])
    warped = np.zeros((H, W), bool)
    warped[iy[ok], ix[ok]] = True
    inter, union = int((warped & mA).sum()), int((warped | mA).sum())
    iou = inter / union if union else 0.0
    if iou < IOU_FLOOR[cls]:
        fails.append(f"warp-IoU {iou:.3f} < floor {IOU_FLOOR[cls]} {lab}")
    else:
        notes.append(f"warp-IoU: {iou:.3f} >= {IOU_FLOOR[cls]} {lab}")
    # 4. rim consistency: mean velocity of the 6 px rim band must equal the
    #    interior's (catches halo / zero-rim corruption, also under a pan).
    #    Assumption: translation-dominated objects; large rotation may break it.
    inner = mB
    for _ in range(6):
        inner = erode(inner)
    rim = mB & ~inner
    if int(inner.sum()) >= 50 and int(rim.sum()) >= 50:
        rim_mean = vel[rim].mean(axis=0)
        in_mean = vel[inner].mean(axis=0)
        base = TOL[cls] * (2.0 if cls == "skin" else 1.0)
        tolr = max(base, 0.25 * float(np.abs(shift).max()) * (2.0 if cls == "skin" else 1.0))
        if float(np.abs(rim_mean - in_mean).max()) > tolr:
            fails.append(f"rim consistency mismatch {lab}: rim mean vel ({rim_mean[0]:.5f},"
                         f"{rim_mean[1]:.5f}) vs interior mean vel ({in_mean[0]:.5f},"
                         f"{in_mean[1]:.5f}), tol {tolr:.5f}")
        else:
            notes.append(f"rim consistency: ok {lab} rim=({rim_mean[0]:.5f},{rim_mean[1]:.5f}) "
                         f"interior=({in_mean[0]:.5f},{in_mean[1]:.5f}) tol={tolr:.5f}")
    else:
        notes.append(f"rim consistency: skipped (mask too small for a 6 px interior) {lab}")
    # 5. photometric (same pixel set for all three warps; textureless = not informative)
    if pa["color"] is None or pb["color"] is None:
        fails.append(f"photometric: main.color.raw missing {lab}")
        return
    colA = pa["color"][:, :, :3]
    ch_var = colA[mA].astype(np.float32).var(axis=0)   # per-channel variance
    tvar = float(ch_var.max())
    if tvar < TEX_VAR_MIN:
        notes.append(f"photometric: not informative (textureless, var={tvar:.2f} < {TEX_VAR_MIN}) "
                     f"{lab}; mask-shift (unless edge-cropped), rim consistency and warp-IoU "
                     f"must all pass (they are checked above)")
        return
    cB = pb["color"][ys, xs, :3].astype(np.float32)
    cA_img = colA.astype(np.float32)
    ixv, iyv, okv = _to_pixel(nx[ys, xs] - vel[ys, xs, 0], ny[ys, xs] - vel[ys, xs, 1])
    ixc, iyc, okc = _to_pixel(nx[ys, xs] - camB[ys, xs, 0], ny[ys, xs] - camB[ys, xs, 1])
    valid = okv & okc
    if int(valid.sum()) < 0.5 * len(ys):
        fails.append(f"photometric: warps mostly off-screen {lab}")
        return
    idx = np.nonzero(valid)[0]
    e_vel = float(np.abs(cB[idx] - cA_img[iyv[idx], ixv[idx]]).mean())
    e_zero = float(np.abs(cB[idx] - cA_img[ys[idx], xs[idx]]).mean())
    e_cam = float(np.abs(cB[idx] - cA_img[iyc[idx], ixc[idx]]).mean())
    if e_zero < 1e-6 and e_vel < 1e-6:
        notes.append(f"photometric: not informative (no motion signal) {lab}")
    elif not (e_vel <= PHOT_MARGIN * e_zero and e_vel <= PHOT_MARGIN * e_cam):
        fails.append(f"photometric: velocity warp err {e_vel:.3f} not >= 10% below zero warp "
                     f"{e_zero:.3f} and camera warp {e_cam:.3f} {lab}")
    else:
        notes.append(f"photometric: ok {lab} vel={e_vel:.3f} zero={e_zero:.3f} cam={e_cam:.3f}")


def counts_line(pa, pb, cls, counts):
    return (f"COUNTS pair={pa['play']},{pb['play']} class={cls} "
            f"rigid={counts['rigid']} skin={counts['skin']} hands={counts['hands']} "
            f"static={counts['static']} occlusion={counts['occlusion']}")


# ------------------------------------------------------------- overlays

def _hsv_rgb(h, v):
    i = np.floor(h * 6).astype(np.int64) % 6
    f = h * 6 - np.floor(h * 6)
    q, t = v * (1 - f), v * f
    return np.stack([np.choose(i, [v, q, 0, 0, t, v]), np.choose(i, [t, v, v, q, 0, 0]),
                     np.choose(i, [0, 0, t, v, v, q])], axis=-1)


def _field_panel(field, mask, er):
    """HSV panel (hue = direction, value = magnitude) with mask outline.
    Magnitude is normalized against max(field max, 2 px) so sub-pixel noise
    is not amplified to full brightness."""
    f = np.nan_to_num(field, nan=0.0, posinf=0.0, neginf=0.0)
    mag = np.hypot(f[..., 0], f[..., 1])
    hue = (np.arctan2(f[..., 1], f[..., 0]) % (2 * np.pi)) / (2 * np.pi)
    vmax = max(float(mag.max()) if mag.size else 0.0, 2.0 * 2.0 / W)
    rgb = _hsv_rgb(hue, np.clip(mag / vmax, 0, 1)) * 255
    panel = np.full(mag.shape + (3,), 24, np.float32)
    show = mag > 1e-6
    panel[show] = rgb[show] * 0.8 + panel[show] * 0.2
    panel[mask & ~er] = (255, 255, 0)
    return panel


def write_overlay_pair(path, pa, pb, mA, mB, camB, expected_vec=None, draw_prev_outline=False):
    """Two side-by-side 1280x720 panels: left = colour + mask outline (yellow;
    optional frame N-1 mask outline in orange) + dumped-velocity HSV field +
    arrows at the mask centroid (actual mean velocity red, expected shift cyan);
    right = camera-only field."""
    from PIL import Image, ImageDraw
    nx, ny = ndc_grids()
    hs = 2
    vel = np.nan_to_num(pb["vel"], nan=0.0, posinf=0.0, neginf=0.0)
    img = Image.fromarray(pb["color"][:, :, :3]).resize((W // hs, H // hs), Image.BILINEAR)
    arr = np.asarray(img).astype(np.float32).copy()
    m = mB.reshape(H // hs, hs, W // hs, hs).max(axis=(1, 3))   # max-pooled mask
    er = m.copy()
    er[1:, :] &= m[:-1, :]; er[:-1, :] &= m[1:, :]
    er[:, 1:] &= m[:, :-1]; er[:, :-1] &= m[:, 1:]
    vsmall = vel[::hs, ::hs]                                     # stride-pooled velocity
    mag = np.hypot(vsmall[..., 0], vsmall[..., 1])
    hue = (np.arctan2(vsmall[..., 1], vsmall[..., 0]) % (2 * np.pi)) / (2 * np.pi)
    vmax = max(float(mag[m].max()) if m.any() else 0.0, 2.0 * 2.0 / W)
    rgb = _hsv_rgb(hue, np.clip(mag / vmax, 0, 1)) * 255
    arr[m] = arr[m] * 0.55 + rgb[m] * 0.45             # velocity HSV field (blend first)
    if draw_prev_outline and mA.any():
        mp = mA.reshape(H // hs, hs, W // hs, hs).max(axis=(1, 3))
        erp = erode(mp)
        arr[mp & ~erp] = (255, 160, 0)                 # frame N-1 mask outline (orange)
    arr[m & ~er] = (255, 255, 0)                       # frame N outline after blend (yellow)
    left = Image.fromarray(arr.astype(np.uint8))
    dr = ImageDraw.Draw(left)
    if mB.any():
        cB = np.array([nx[mB].mean(), ny[mB].mean()])
        cx, cy = float((cB[0] + 1) * 0.5 * (W // hs)), float((1 - cB[1]) * 0.5 * (H // hs))

        def arrow(vec, col):
            dx, dy = vec[0] * (W // hs) / 2 * 6.0, -vec[1] * (H // hs) / 2 * 6.0
            dr.line([cx, cy, cx + dx, cy + dy], fill=col, width=3)
            dr.ellipse([cx + dx - 4, cy + dy - 4, cx + dx + 4, cy + dy + 4], fill=col)
        arrow(vel[mB].mean(axis=0), (255, 60, 60))     # actual
        if expected_vec is not None:
            arrow(expected_vec, (60, 220, 255))        # explicit independent expected shift
        elif mA.any():                                 # expected mask-shift
            arrow(np.array([nx[mB].mean() - nx[mA].mean(), ny[mB].mean() - ny[mA].mean()]),
                  (60, 220, 255))
        dr.ellipse([cx - 3, cy - 3, cx + 3, cy + 3], fill=(255, 255, 255))
    right = _field_panel(camB[::hs, ::hs], m, er)       # camera-only field panel
    full = np.concatenate([np.asarray(left), right.astype(np.uint8)], axis=1)
    Image.fromarray(full).save(path)


# ------------------------------------------------------------- equal-fallback

def measure_equal_pair(pa, pb):
    """Independently measure EQUAL-depth fallback on visible HANDS and EQUIPMENT
    pixels of frame N (pb). First validates the camera field with the global
    static-pixel (>= MIN_PIX), sky, and NaN/Inf invariants.
    Returns (exit_code, results, notes).
    Exit codes: 0 decisive measurement, 1 camera-field invariant failed /
    missing vp_prev / both streams empty, 2 NOT DECISIVE
    (AMBIGUOUS > 20%, UNCLASSIFIED > 25%, or median |cam| <= 2 * STAT_TOL).
    Pixel classification (mutually exclusive, exhaustive, tol = STAT_TOL):
      UNCLASSIFIED    : non-finite vel, or finite matching neither bucket
      AMBIGUOUS       : finite and (|cam| <= STAT_TOL, or within STAT_TOL of both)
      FALLBACK        : finite, not ambiguous, |vel - cam| <= STAT_TOL and |vel - 0| > STAT_TOL
      OBJECT-VELOCITY : finite, not ambiguous, |vel - 0| <= STAT_TOL
    """
    inv_fails, inv_notes, _, camB = validate_camera_invariants(pa, pb)
    if inv_fails:
        return 1, [], inv_notes + [f"VELOCITY FAIL: {f}" for f in inv_fails]
    notes = list(inv_notes)
    visB = visible(pb["depth"])
    results = []
    zero_classes = []
    indecisive_reasons = []
    for name, mfn in (("HANDS", hands_only_mask), ("EQUIPMENT", equipment_mask)):
        m = mfn(pb["ids"]) & visB
        N = int(m.sum())
        if N == 0:
            zero_classes.append(name)
            line = (f"{name} pair={pa['play']},{pb['play']} N=0 "
                    f"fallback=0 (0.00%) object=0 (0.00%) "
                    f"ambiguous=0 (0.00%) unclassified=0 (0.00%) decisive=no")
            results.append(dict(cls=name, N=0, fallback=0, object=0, ambiguous=0, unclassified=0,
                                fb_pct=0.0, obj_pct=0.0, amb_pct=0.0, unc_pct=0.0,
                                sep_med=0.0, sep_p05=0.0, sep_max=0.0, nonfinite=0,
                                decisive=False, m=m,
                                is_fb=np.zeros((H, W), bool),
                                is_amb=np.zeros((H, W), bool),
                                is_unc=np.zeros((H, W), bool), line=line))
            continue
        vel = pb["vel"][m]
        cam = camB[m]
        fin = np.isfinite(vel).all(axis=1)
        nf = int((~fin).sum())
        with np.errstate(invalid="ignore"):
            d_cam = np.abs(vel - cam).max(axis=1)
            d_obj = np.abs(vel).max(axis=1)
            sep = np.abs(cam).max(axis=1)
            amb_v = fin & ((sep <= STAT_TOL) | ((d_cam <= STAT_TOL) & (d_obj <= STAT_TOL)))
            fb_v = fin & ~amb_v & (d_cam <= STAT_TOL) & (d_obj > STAT_TOL)
            obj_v = fin & ~amb_v & (d_obj <= STAT_TOL)
            unc_v = ~amb_v & ~fb_v & ~obj_v
        k_fb, k_obj, k_amb, k_unc = int(fb_v.sum()), int(obj_v.sum()), int(amb_v.sum()), int(unc_v.sum())
        fb_pct = 100.0 * k_fb / N
        obj_pct = 100.0 * k_obj / N
        amb_pct = 100.0 * k_amb / N
        unc_pct = 100.0 * k_unc / N
        sep_med = float(np.median(sep))
        sep_p05 = float(np.quantile(sep, 0.05))
        sep_max = float(sep.max())
        reasons = []
        if sep_med <= STAT_TOL:
            reasons.append(f"camera still med|cam|={sep_med:.5f} <= {STAT_TOL:.5f}")
        elif sep_med <= 2.0 * STAT_TOL:
            reasons.append(f"overlap zone med|cam|={sep_med:.5f} in ({STAT_TOL:.5f}, {2.0 * STAT_TOL:.5f}]")
        if amb_pct > EQUAL_AMBIG_MAX_PCT:
            reasons.append(f"ambiguous {amb_pct:.2f}% > {EQUAL_AMBIG_MAX_PCT:.1f}%")
        if unc_pct > EQUAL_UNCLASS_MAX_PCT:
            reasons.append(f"unclassified {unc_pct:.2f}% > {EQUAL_UNCLASS_MAX_PCT:.1f}%")
        notes.append(f"{name} explained={100.0 - unc_pct:.2f}%")
        decisive = not reasons
        if not decisive:
            indecisive_reasons.append(f"{name} ({'; '.join(reasons)})")
        line = (f"{name} pair={pa['play']},{pb['play']} N={N} "
                f"fallback={k_fb} ({fb_pct:.2f}%) "
                f"object={k_obj} ({obj_pct:.2f}%) "
                f"ambiguous={k_amb} ({amb_pct:.2f}%) "
                f"unclassified={k_unc} ({unc_pct:.2f}%) "
                f"sep_med={sep_med:.5f} decisive={'yes' if decisive else 'no'}")
        is_fb = np.zeros((H, W), bool)
        is_amb = np.zeros((H, W), bool)
        is_unc = np.zeros((H, W), bool)
        is_fb[m] = fb_v
        is_amb[m] = amb_v
        is_unc[m] = unc_v
        if nf:
            notes.append(f"note: {name} has {nf} non-finite velocity pixel(s) counted as UNCLASSIFIED")
        results.append(dict(cls=name, N=N, fallback=k_fb, object=k_obj, ambiguous=k_amb, unclassified=k_unc,
                            fb_pct=fb_pct, obj_pct=obj_pct, amb_pct=amb_pct, unc_pct=unc_pct,
                            sep_med=sep_med, sep_p05=sep_p05, sep_max=sep_max, nonfinite=nf,
                            decisive=decisive, m=m, is_fb=is_fb, is_amb=is_amb, is_unc=is_unc, line=line))
    if len(zero_classes) == len(results):
        for z in zero_classes:
            notes.append(f"VELOCITY FAIL: zero visible {z.lower()} pixels on play {pb['play']}")
        return 1, results, notes
    for z in zero_classes:
        detail = "combined HUD" if z == "HANDS" else "measuring HANDS separately"
        notes.append(f"{z} stream empty (0 px): {detail}")
    if indecisive_reasons:
        notes.append(f"NOT DECISIVE: {'; '.join(indecisive_reasons)}")
        return 2, results, notes
    return 0, results, notes


def hud_camera_reference(ndc, vp_cur, vp_prev):
    """Reproject current screen rays as world directions (homogeneous w=0)."""
    cur = vp_cur[:3, [0, 1, 3]]
    prev = vp_prev[:3, [0, 1, 3]]
    if not (np.isfinite(cur).all() and np.isfinite(prev).all()) or not prev[:, 2].any():
        raise ValueError("invalid HUD camera reference")
    try:
        ray_transform = np.linalg.solve(cur, prev)
    except np.linalg.LinAlgError as e:
        raise ValueError("singular HUD camera reference") from e
    prev_clip = np.column_stack((ndc, np.ones(len(ndc)))) @ ray_transform
    prev_ndc = np.divide(prev_clip[:, :2], prev_clip[:, 2, None],
                         out=np.full_like(ndc, np.inf), where=prev_clip[:, 2, None] > 1e-8)
    # In a perspective VP, the x/w and y/w values of the optical axis give
    # the projection center offset, including temporal jitter.
    jit_cur = cur[:, 2] @ cur[:, :2] / (cur[:, 2] @ cur[:, 2])
    jit_prev = prev[:, 2] @ prev[:, :2] / (prev[:, 2] @ prev[:, 2])
    return ndc - prev_ndc, jit_cur - jit_prev


def hud_photometric(pa, pb, mB, shift, nx, ny):
    """Zero, reported, and mask-warp mean absolute RGB errors on common samples."""
    if shift is None:
        return "n/a", "n/a", "n/a"
    ys, xs = np.nonzero(mB)
    colB = pb["color"][:, :, :3]
    cB = colB[ys, xs].astype(np.int16)
    textured = np.zeros(len(ys), bool)
    for dy, dx in ((0, -1), (0, 1), (-1, 0), (1, 0)):
        yn, xn = np.clip(ys + dy, 0, H - 1), np.clip(xs + dx, 0, W - 1)
        textured |= mB[yn, xn] & (np.abs(cB - colB[yn, xn]).max(axis=1) >= 2)
    vel = pb["vel"][ys, xs]
    valid = textured & np.isfinite(vel).all(axis=1)
    ys, xs, cB, vel = ys[valid], xs[valid], cB[valid], vel[valid]
    x, y = nx[ys, xs], ny[ys, xs]
    ixv, iyv, okv = _to_pixel(x - vel[:, 0], y - vel[:, 1])
    ixm, iym, okm = _to_pixel(x - shift[0], y - shift[1])
    valid = okv & okm
    if not valid.any():
        return "n/a", "n/a", "n/a"
    colA = pa["color"][:, :, :3]
    cB = cB[valid]
    return tuple(f"{np.abs(cB - colA[ry[valid], rx[valid]]).mean():.3f}"
                 for ry, rx in ((ys, xs), (iyv, ixv), (iym, ixm)))


def measure_hud_pair(pa, pb):
    """Return exit code, output lines, and the full-resolution HUD overlay masks."""
    for p in (pa, pb):
        if p["color"] is None:
            raise ValueError(f"main.color.raw missing for play {p['play']} (needed for HUD photometry)")
    if pb["vp_prev"] is None:
        raise ValueError(f"no previous main view row before play {pb['play']}")

    hudA = class_mask(pa["ids"], "hands") & visible(pa["depth"])
    hudB = class_mask(pb["ids"], "hands") & visible(pb["depth"])
    classes = (("HANDS", hands_only_mask), ("EQUIPMENT", equipment_mask))
    lines = []
    has_hud = hudB.any()
    for (name, mfn), (other, _) in zip(classes, reversed(classes)):
        if not (hudB & mfn(pb["ids"])).any():
            action = f"{other} measured separately" if has_hud else f"{other} also empty"
            prefix = "" if has_hud else "VELOCITY FAIL: "
            lines.append(f"{prefix}zero visible {name.lower()} pixels on play {pb['play']}; {action}")
    if not has_hud:
        return 1, lines, hudB, hudB

    nx, ny = ndc_grids()
    ndc = np.column_stack((nx[hudB], ny[hudB]))
    camera, jitter = hud_camera_reference(ndc, pb["vp"], pb["vp_prev"])
    vel = pb["vel"][hudB]
    zero_vals = np.abs(vel - jitter).max(axis=1) <= STAT_TOL
    with np.errstate(invalid="ignore"):
        camera_vals = ~zero_vals & (np.abs(vel - camera).max(axis=1) <= STAT_TOL)
    zero_locked = np.zeros_like(hudB)
    camera_like = np.zeros_like(hudB)
    zero_locked[hudB] = zero_vals
    camera_like[hudB] = camera_vals

    scale = np.array([W / 2, -H / 2])
    for name, mfn in classes:
        mA, mB = hudA & mfn(pa["ids"]), hudB & mfn(pb["ids"])
        if not mB.any():
            continue
        draw_ids = np.unique(pb["ids"][mB])
        for oid in (None, *draw_ids):
            a, b = (mA, mB) if oid is None else (mA & (pa["ids"] == oid), mB & (pb["ids"] == oid))
            N = int(b.sum())
            n_zero = int(zero_locked[b].sum())
            n_cam = int(camera_like[b].sum())
            n_other = N - n_zero - n_cam
            shift = mask_shift(a, b, nx, ny)[0] if a.any() else None
            shift_px = "n/a" if shift is None else "({:.2f},{:.2f})".format(*(shift * scale))
            vel_px = pb["vel"][b].mean(axis=0) * scale
            e_zero, e_vel, e_mask = hud_photometric(pa, pb, b, shift, nx, ny)
            id_label = "all" if oid is None else f"{oid:#010x}"
            lines.append(f"HUD {name} id={id_label} pair={pa['play']},{pb['play']} N={N} "
                         f"zero_locked={n_zero} ({100 * n_zero / N:.2f}%) "
                         f"camera_like={n_cam} ({100 * n_cam / N:.2f}%) "
                         f"other={n_other} ({100 * n_other / N:.2f}%) "
                         f"mask_shift_px={shift_px} vel_mean_px=({vel_px[0]:.2f},{vel_px[1]:.2f}) "
                         f"phot_zero={e_zero} phot_reported={e_vel} phot_mask={e_mask}")
    sep = float(np.median(np.abs(camera - jitter).max(axis=1)))
    if sep <= 2 * STAT_TOL:
        lines.append(f"NOT DECISIVE: camera still (HUD rotation median={sep:.5f} <= {2 * STAT_TOL:.5f} NDC)")
        return 2, lines, hudB, camera_like
    return 0, lines, hudB, camera_like


def write_hud_overlay(path, pb, hud_mask, camera_like):
    from PIL import Image, ImageDraw
    rgb = pb["color"][:, :, :3].copy()
    rgb[camera_like] = (rgb[camera_like] * 0.25 + np.array([255, 30, 120]) * 0.75).astype(np.uint8)
    rgb[hud_mask & ~erode(hud_mask)] = (0, 220, 255)
    out = Image.fromarray(rgb)
    draw = ImageDraw.Draw(out)
    draw.rectangle((0, 0, 330, 22), fill=(0, 0, 0))
    draw.text((8, 5), "HUD: magenta = camera-like, cyan = visible outline", fill=(255, 255, 255))
    out.save(path)


def measure_equal_moving_pair(pa, pb, cls, id_arg=None, vfix_name=None):
    """Independently measure EQUAL-depth camera-field fallback on a moving class
    (skin or rigid) on frame N (pb). First validates the camera field via
    validate_camera_invariants (exit 1 if invalid).
    Independent object expectation (never read from main.velocity.raw):
      uses unambiguous VFIX projected position shift if available, else
      visible-pixel mask-shift between plays A and B.
    Also splits fallback counts into edge band (within 3 px of mask boundary)
    vs interior. Returns (exit_code, results, notes)."""
    inv_fails, inv_notes, _, camB = validate_camera_invariants(pa, pb)
    if inv_fails:
        return 1, [], inv_notes + [f"VELOCITY FAIL: {f}" for f in inv_fails]
    notes = list(inv_notes)
    nx, ny = ndc_grids()
    visA, visB = visible(pa["depth"]), visible(pb["depth"])
    mode, entries, s_notes, s_fails = select_objects(pa, pb, cls, id_arg, visA, visB, nx, ny)
    notes.extend(s_notes)
    if s_fails or not entries:
        return 1, [], notes + [f"VELOCITY FAIL: {f}" for f in (s_fails or [f"zero visible {cls} pixels on play {pb['play']}"])]
    e = max(entries, key=lambda x: (x["pxB"], x["pxA"]))
    if len(entries) > 1:
        others = [hex(x["id"]) for x in entries if x is not e and x["id"] is not None]
        notes.append(f"note: {cls} selected largest id {entry_label(e)} ({e['pxB']} px); ignored {others}")
    mB = e["mB"]
    N = int(mB.sum())
    name = cls.upper()
    if N == 0:
        line = (f"{name} pair={pa['play']},{pb['play']} N=0 "
                f"fallback=0 (0.00%) object=0 (0.00%) ambiguous=0 (0.00%) "
                f"unclassified=0 (0.00%) decisive=no")
        res = dict(cls=name, N=0, fallback=0, object=0, ambiguous=0, unclassified=0,
                   fb_pct=0.0, obj_pct=0.0, amb_pct=0.0, unc_pct=0.0,
                   sep_med=0.0, sep_p05=0.0, sep_max=0.0, nonfinite=0,
                   decisive=False, m=mB, exp_src="none",
                   edge_N=0, edge_fb=0, edge_fb_pct=0.0,
                   int_N=0, int_fb=0, int_fb_pct=0.0,
                   is_fb=np.zeros((H, W), bool), is_amb=np.zeros((H, W), bool),
                   is_unc=np.zeros((H, W), bool), line=line, split_line="")
        return 1, [res], notes + [f"VELOCITY FAIL: zero visible {cls} pixels on play {pb['play']}"]

    # Independent object expectation: VFIX if unambiguous, else mask-shift
    def _vl(p):
        ls = [l for l in p["vfix"] if l["cls"] == cls]
        if vfix_name:
            ls = [l for l in ls if l["name"] == vfix_name]
        return ls
    lA, lB = _vl(pa), _vl(pb)
    if len(lA) == 1 and len(lB) == 1:
        exp = project(lB[0]["pos"], pb["vp"])[0] - project(lA[0]["pos"], pa["vp"])[0]
        exp_src = "vfix"
    else:
        exp = e["shift"]
        exp_src = "mask-shift"

    vel = pb["vel"][mB]
    cam = camB[mB]
    exp_arr = np.asarray(exp, np.float32)
    fin = np.isfinite(vel).all(axis=1)
    nf = int((~fin).sum())
    with np.errstate(invalid="ignore"):
        d_cam = np.abs(vel - cam).max(axis=1)
        d_obj = np.abs(vel - exp_arr).max(axis=1)
        sep = np.abs(cam - exp_arr).max(axis=1)
        amb_v = fin & ((sep <= STAT_TOL) | ((d_cam <= STAT_TOL) & (d_obj <= STAT_TOL)))
        fb_v = fin & ~amb_v & (d_cam <= STAT_TOL) & (d_obj > STAT_TOL)
        obj_v = fin & ~amb_v & (d_obj <= STAT_TOL)
        unc_v = ~amb_v & ~fb_v & ~obj_v
    k_fb, k_obj, k_amb, k_unc = int(fb_v.sum()), int(obj_v.sum()), int(amb_v.sum()), int(unc_v.sum())
    fb_pct = 100.0 * k_fb / N
    obj_pct = 100.0 * k_obj / N
    amb_pct = 100.0 * k_amb / N
    unc_pct = 100.0 * k_unc / N
    sep_med = float(np.median(sep))
    sep_p05 = float(np.quantile(sep, 0.05))
    sep_max = float(sep.max())
    reasons = []
    if sep_med <= STAT_TOL:
        reasons.append(f"camera/object coincide med|cam-exp|={sep_med:.5f} <= {STAT_TOL:.5f}")
    elif sep_med <= 2.0 * STAT_TOL:
        reasons.append(f"overlap zone med|cam-exp|={sep_med:.5f} in ({STAT_TOL:.5f}, {2.0 * STAT_TOL:.5f}]")
    if amb_pct > EQUAL_AMBIG_MAX_PCT:
        reasons.append(f"ambiguous {amb_pct:.2f}% > {EQUAL_AMBIG_MAX_PCT:.1f}%")
    if unc_pct > EQUAL_UNCLASS_MAX_PCT:
        reasons.append(f"unclassified {unc_pct:.2f}% > {EQUAL_UNCLASS_MAX_PCT:.1f}%")
    notes.append(f"{name} explained={100.0 - unc_pct:.2f}%")
    decisive = not reasons

    # Edge band (within 3 px of the mask boundary) vs interior
    inner = mB.copy()
    for _ in range(3):
        inner = erode(inner)
    edge_v = (mB & ~inner)[mB]
    int_v = ~edge_v
    edge_N, int_N = int(edge_v.sum()), int(int_v.sum())
    edge_fb, int_fb = int(fb_v[edge_v].sum()), int(fb_v[int_v].sum())
    edge_fb_pct = (100.0 * edge_fb / edge_N) if edge_N else 0.0
    int_fb_pct = (100.0 * int_fb / int_N) if int_N else 0.0

    line = (f"{name} pair={pa['play']},{pb['play']} N={N} "
            f"fallback={k_fb} ({fb_pct:.2f}%) "
            f"object={k_obj} ({obj_pct:.2f}%) "
            f"ambiguous={k_amb} ({amb_pct:.2f}%) "
            f"unclassified={k_unc} ({unc_pct:.2f}%) "
            f"sep_med={sep_med:.5f} decisive={'yes' if decisive else 'no'} "
            f"exp_src={exp_src} exp=({exp_arr[0]:.5f},{exp_arr[1]:.5f})")
    split_line = (f"{name} split pair={pa['play']},{pb['play']} "
                  f"edge3px={edge_fb}/{edge_N} ({edge_fb_pct:.2f}%) "
                  f"interior={int_fb}/{int_N} ({int_fb_pct:.2f}%)")
    is_fb = np.zeros((H, W), bool)
    is_amb = np.zeros((H, W), bool)
    is_unc = np.zeros((H, W), bool)
    is_fb[mB] = fb_v
    is_amb[mB] = amb_v
    is_unc[mB] = unc_v
    if nf:
        notes.append(f"note: {name} has {nf} non-finite velocity pixel(s) counted as UNCLASSIFIED")
    res = dict(cls=name, N=N, fallback=k_fb, object=k_obj, ambiguous=k_amb, unclassified=k_unc,
               fb_pct=fb_pct, obj_pct=obj_pct, amb_pct=amb_pct, unc_pct=unc_pct,
               sep_med=sep_med, sep_p05=sep_p05, sep_max=sep_max, nonfinite=nf,
               decisive=decisive, m=mB, exp_src=exp_src,
               edge_N=edge_N, edge_fb=edge_fb, edge_fb_pct=edge_fb_pct,
               int_N=int_N, int_fb=int_fb, int_fb_pct=int_fb_pct,
               is_fb=is_fb, is_amb=is_amb, is_unc=is_unc, line=line, split_line=split_line)
    if not decisive:
        notes.append(f"NOT DECISIVE: {name} ({'; '.join(reasons)})")
        return 2, [res], notes
    return 0, [res], notes


def write_equal_overlay(path, pb, res):
    """Write half-resolution PNG showing main.color with EQUAL-fallback overlay:
    green tint = object-velocity, blue-violet = ambiguous, magenta = fallback,
    yellow = unclassified, cyan = class mask outline."""
    from PIL import Image, ImageDraw
    hs = 2
    img = Image.fromarray(pb["color"][:, :, :3]).resize((W // hs, H // hs), Image.BILINEAR)
    arr = np.asarray(img).astype(np.float32).copy()
    m = res["m"].reshape(H // hs, hs, W // hs, hs).max(axis=(1, 3))
    fb = res["is_fb"].reshape(H // hs, hs, W // hs, hs).max(axis=(1, 3))
    amb = res["is_amb"].reshape(H // hs, hs, W // hs, hs).max(axis=(1, 3))
    unc = res["is_unc"].reshape(H // hs, hs, W // hs, hs).max(axis=(1, 3))
    obj = m & ~fb & ~amb & ~unc
    er = erode(m)
    arr[obj] = arr[obj] * 0.75 + np.array([60, 200, 80], np.float32) * 0.25
    arr[amb] = arr[amb] * 0.35 + np.array([130, 140, 255], np.float32) * 0.65
    arr[unc] = arr[unc] * 0.30 + np.array([255, 220, 0], np.float32) * 0.70
    arr[fb] = arr[fb] * 0.15 + np.array([255, 30, 120], np.float32) * 0.85
    arr[m & ~er] = (0, 220, 255)
    out = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
    dr = ImageDraw.Draw(out)
    dr.rectangle([0, 0, out.width, 22], fill=(0, 0, 0))
    dr.text((8, 5), f"{res['line']}  [magenta=fb, violet=ambig, yellow=unclass, green=obj]",
            fill=(255, 255, 255))
    out.save(path)


# ------------------------------------------------------------- selftest

FOV_Y = np.deg2rad(50.0)
NEAR, FAR = 0.1, 120.0


def build_vp(pos, yaw, pitch, jitter=(0.0, 0.0)):
    """Row-convention VP (clip = world @ VP), D3D depth [0,1], optional
    constant-NDC jitter given in px."""
    tx, ty = np.tan(FOV_Y / 2) * W / H, np.tan(FOV_Y / 2)
    f = np.array([np.sin(yaw) * np.cos(pitch), np.sin(pitch), np.cos(yaw) * np.cos(pitch)])
    r = np.array([np.cos(yaw), 0.0, -np.sin(yaw)])
    R = np.stack([r, np.cross(f, r), f])
    V = np.eye(4)
    V[:3, :3], V[:3, 3] = R, -R @ np.asarray(pos, float)
    P = np.zeros((4, 4))
    P[0, 0], P[1, 1] = 1 / tx, 1 / ty
    P[2, 2], P[2, 3], P[3, 2] = FAR / (FAR - NEAR), -NEAR * FAR / (FAR - NEAR), 1.0
    vp = (P @ V).T
    vp[:, 0] += jitter[0] * 2 / W * vp[:, 3]
    vp[:, 1] += jitter[1] * 2 / H * vp[:, 3]
    return vp


def _tex(p, k, seed):
    """Smooth procedural RGB texture of world/material points (N,3)."""
    x, y, z = p[:, 0], p[:, 1], p[:, 2]
    return np.clip(np.stack([128 + 70 * np.sin(k * x + seed) * np.sin(k * y + 0.7 + seed),
                             128 + 70 * np.sin(k * (y + z) + 1.3 + seed),
                             128 + 70 * np.sin(k * (z - x) + 2.1 + seed)], 1), 0, 255)


def render_frame(cam, cam_prev, objects, skins=None, noise=0, seed=0):
    """Render one synthetic frame (float32). cam = (pos, yaw, pitch, jitter_px);
    objects = box dicts (c, c_prev, half, id, seed, optional flat RGB);
    skins = wave-quad dicts (z, x0range, yrange, amp, k, w, phase, t, t_prev, id)."""
    nx, ny = ndc_grids()
    N = H * W
    nxf, nyf = nx.reshape(-1), ny.reshape(-1)
    pos, yaw, pitch, jit = cam
    vp, vp_prev = build_vp(*cam), build_vp(*cam_prev)
    tx, ty = np.tan(FOV_Y / 2) * W / H, np.tan(FOV_Y / 2)
    f = np.array([np.sin(yaw) * np.cos(pitch), np.sin(pitch), np.cos(yaw) * np.cos(pitch)])
    r = np.array([np.cos(yaw), 0.0, -np.sin(yaw)])
    R = np.stack([r, np.cross(f, r), f]).astype(np.float32)
    d = (np.stack([nxf * tx, nyf * ty, np.ones(N, np.float32)], 1) @ R).astype(np.float32)
    C = np.asarray(pos, np.float32)
    best_t = np.full(N, np.inf, np.float32)
    surf = np.zeros(N, np.int8)      # 0 sky 1 ground 2 wall 3 box 4 skin
    oidx = np.full(N, -1, np.int64)
    sidx = np.full(N, -1, np.int64)
    hit = np.zeros((N, 3), np.float32)
    sx0 = np.zeros(N, np.float32)

    def consider(t, s, oi=-1, si=-1, x0=None):
        ok = np.isfinite(t) & (t > 1e-6) & (t < best_t)
        if not ok.any():
            return
        best_t[ok], surf[ok] = t[ok], s
        oidx[ok], sidx[ok] = oi, si
        hit[ok] = C + t[ok, None] * d[ok]
        if x0 is not None:
            sx0[ok] = x0[ok]

    with np.errstate(divide="ignore", invalid="ignore"):
        t = np.where(d[:, 1] < -1e-9, -C[1] / d[:, 1], np.inf)   # ground y=0
    p = C + np.where(np.isfinite(t), t, 0)[:, None] * d
    consider(np.where(np.isfinite(t) & (p[:, 2] > 0.5) & (p[:, 2] < 70) &
                      (np.abs(p[:, 0]) < 80), t, np.inf), 1)
    with np.errstate(divide="ignore", invalid="ignore"):
        t = np.where(d[:, 2] > 1e-9, (70 - C[2]) / d[:, 2], np.inf)  # wall z=70
    p = C + np.where(np.isfinite(t), t, 0)[:, None] * d
    consider(np.where(np.isfinite(t) & (p[:, 1] > 0) & (p[:, 1] < 40) &
                      (np.abs(p[:, 0]) < 80), t, np.inf), 2)
    for oi, o in enumerate(objects):                            # boxes
        tmin = np.full(N, -np.inf, np.float32)
        tmax = np.full(N, np.inf, np.float32)
        for a in range(3):
            with np.errstate(divide="ignore", invalid="ignore"):
                t1 = (o["c"][a] - o["half"][a] - C[a]) / d[:, a]
                t2 = (o["c"][a] + o["half"][a] - C[a]) / d[:, a]
            tmin = np.maximum(tmin, np.minimum(t1, t2))
            tmax = np.minimum(tmax, np.maximum(t1, t2))
        consider(np.where((tmax > np.maximum(tmin, 1e-6)) & (tmin > 1e-6), tmin, np.inf), 3, oi)
    for si, sk in enumerate(skins or []):                       # wave quads
        with np.errstate(divide="ignore", invalid="ignore"):
            t = np.where(np.abs(d[:, 2]) > 1e-9, (sk["z"] - C[2]) / d[:, 2], np.inf)
        p = C + np.where(np.isfinite(t), t, 0)[:, None] * d
        x0 = p[:, 0] - sk["amp"] * np.sin(sk["k"] * p[:, 0] + sk["w"] * sk["t"] + sk["phase"])
        inq = (np.isfinite(t) & (t > 1e-6) & (x0 > sk["x0range"][0]) &
               (x0 < sk["x0range"][1]) & (p[:, 1] > sk["yrange"][0]) &
               (p[:, 1] < sk["yrange"][1]))
        consider(np.where(inq, t, np.inf), 4, si=si, x0=x0)
    ids = np.zeros(N, np.uint32)
    depth = np.ones(N, np.float32)
    color = np.zeros((N, 4), np.uint8)
    color[:, 3] = 255
    vel = np.zeros((N, 2), np.float32)
    sky = surf == 0
    color[sky, :3] = np.clip(90 + 60 * nyf[sky, None], 0, 255).astype(np.uint8)
    for s, sid, k, seedv in ((1, 1, 6.0, 0.0), (2, 2, 6.0, 1.0)):
        sel = surf == s
        ids[sel] = sid
        color[sel, :3] = _tex(hit[sel], k, seedv).astype(np.uint8)
    for oi, o in enumerate(objects):
        sel = (surf == 3) & (oidx == oi)
        ids[sel] = o["id"]
        if "flat" in o:
            color[sel, :3] = np.asarray(o["flat"], np.uint8)
        else:
            color[sel, :3] = _tex(hit[sel] - np.asarray(o["c"]), 9.0, o["seed"]).astype(np.uint8)
    for si, sk in enumerate(skins or []):
        sel = (surf == 4) & (sidx == si)
        ids[sel] = sk["id"]
        mat = np.stack([sx0[sel], hit[sel, 1], np.full(int(sel.sum()), sk["z"])], 1)
        color[sel, :3] = _tex(mat, 9.0, 2.0 + si).astype(np.uint8)
    if noise:
        rng = np.random.default_rng(seed)
        color[:, :3] = np.clip(color[:, :3].astype(np.int16) +
                               rng.integers(-noise, noise + 1, (N, 3)), 0, 255).astype(np.uint8)
    vis = ~sky
    if vis.any():
        clip = np.concatenate([hit[vis], np.ones((int(vis.sum()), 1), np.float32)], 1) @ vp
        depth[vis] = (clip[:, 2] / clip[:, 3]).astype(np.float32)
        Pprev = hit.copy()
        for oi, o in enumerate(objects):
            sel = (surf == 3) & (oidx == oi)
            Pprev[sel] -= np.asarray(o["c"], np.float32) - np.asarray(o["c_prev"], np.float32)
        for si, sk in enumerate(skins or []):
            sel = (surf == 4) & (sidx == si)
            x0 = sx0[sel]
            Pprev[sel, 0] = x0 + sk["amp"] * np.sin(sk["k"] * x0 + sk["w"] * sk["t_prev"] + sk["phase"])
        prev_ndc = project(Pprev[vis], vp_prev)
        vel[vis] = (np.stack([nxf[vis], nyf[vis]], 1) - prev_ndc).astype(np.float32)
    vel = vel.astype(np.float16).astype(np.float32)   # realistic f16 storage
    color_img = color.reshape(H, W, 4)
    return dict(ids=ids.reshape(H, W), depth=depth.reshape(H, W),
                vel=vel.reshape(H, W, 2), color=color_img, albedo=color_img.copy())


def build_pair(kind):
    """Render plays 1 and 2 (the pair) of a synthetic variant."""
    C0, pitch = (0.0, 1.7, 0.0), np.deg2rad(-12)

    def box(cx, cy, cz, vx, vy, t, oid, seed, half=0.6, flat=None, vz=0.0):
        o = dict(c=np.array([cx + vx * t, cy + vy * t, cz + vz * t]),
                 c_prev=np.array([cx + vx * (t - 1), cy + vy * (t - 1), cz + vz * (t - 1)]),
                 half=(half, half, half) if np.isscalar(half) else half, id=oid, seed=seed)
        if flat is not None:
            o["flat"] = flat
        return o

    def quad(xc, t, oid, amp=0.06, phase=0.0):
        return dict(z=14.0, x0range=(xc - 0.7, xc + 0.7), yrange=(0.3, 1.7), amp=amp,
                    k=6.0, w=2.0, phase=phase, t=t, t_prev=t - 1, id=oid)

    still = [(C0, 0.0, pitch, (0, 0))] * 3
    pan = [(C0, np.deg2rad(0.3 * t), pitch, [(0.3, -0.2), (-0.1, 0.4), (0.2, 0.1)][t])
           for t in (0, 1, 2)]
    if kind == "still":
        cams, objs, skins, noise = still, {t: [box(0.6, 1.0, 14.0, 0.08, 0, t, 0x80000001, 0.0)]
                                           for t in (0, 1, 2)}, None, 0
    elif kind == "pan":
        cams, objs, skins, noise = pan, {t: [box(0.6, 1.0, 14.0, 0.2, 0, t, 0x80000001, 0.0)]
                                         for t in (0, 1, 2)}, None, 0
    elif kind == "noisy":   # subpixel jitter + non-integer motion + colour noise
        cams = [(C0, np.deg2rad(0.02 * t), pitch, [(0.37, -0.23), (-0.11, 0.41), (0.29, 0.07)][t])
                for t in (0, 1, 2)]
        objs = {t: [box(0.6, 1.0, 14.0, 0.083, 0, t, 0x80000001, 0.0)] for t in (0, 1, 2)}
        skins, noise = None, 2
    elif kind == "sym":     # symmetric textureless object
        cams, objs, skins, noise = still, {t: [box(0.6, 1.0, 14.0, 0.08, 0, t, 0x80000001, 0.0,
                                                  flat=(128, 128, 128))] for t in (0, 1, 2)}, None, 0
    elif kind == "symcolor":   # flat NON-gray textureless object (200,80,80)
        cams, objs, skins, noise = still, {t: [box(0.6, 1.0, 14.0, 0.08, 0, t, 0x80000001, 0.0,
                                                  flat=(200, 80, 80))] for t in (0, 1, 2)}, None, 0
    elif kind == "crop":    # object cropped by the right screen edge (still cam)
        cams, objs, skins, noise = still, {t: [box(11.9, 1.0, 14.0, 0.08, 0, t, 0x80000001, 0.0,
                                                   half=0.8)] for t in (0, 1, 2)}, None, 0
    elif kind == "approach":   # object approaching the camera under a pan
        cams, objs, skins, noise = pan, {t: [box(0.5, 1.0, 8.0, 0, 0, t, 0x80000001, 0.0, vz=-1.5)]
                                         for t in (0, 1, 2)}, None, 0
    elif kind == "skin":
        cams, objs, noise = still, {t: [] for t in (0, 1, 2)}, 0
        skins = {t: [quad(0.0, t, 0xC0000001, phase=0.0), quad(1.8, t, 0xC0000002, phase=1.7)]
                 for t in (0, 1, 2)}
    elif kind == "skinpan":
        cams, objs, noise = pan, {t: [] for t in (0, 1, 2)}, 0
        skins = {t: [quad(0.0, t, 0xC0000001, phase=0.0), quad(1.8, t, 0xC0000002, phase=1.7)]
                 for t in (0, 1, 2)}
    elif kind == "skinstill":
        cams, objs, noise = still, {t: [] for t in (0, 1, 2)}, 0
        skins = {t: [quad(0.0, t, 0xC0000001, amp=0.0), quad(1.8, t, 0xC0000002, amp=0.0)]
                 for t in (0, 1, 2)}
    elif kind == "hands":
        cams = still
        objs = {t: [box(0.6, 1.0, 14.0, 0.08, 0, t, 0xE0000001, 0.0),
                    box(-1.4, 1.0, 16.0, 0, 0.06, t, 0xE0000002, 3.0, 0.5)] for t in (0, 1, 2)}
        skins, noise = None, 0
    elif kind == "handspan":
        cams = pan
        objs = {t: [box(0.6, 1.0, 14.0, 0.08, 0, t, 0xE0000001, 0.0),
                    box(-1.4, 1.0, 16.0, 0, 0.06, t, 0xE0000002, 3.0, 0.5)] for t in (0, 1, 2)}
        skins, noise = None, 0
    elif kind == "handstill":
        cams = still
        objs = {t: [box(0.6, 1.0, 14.0, 0, 0, t, 0xE0000001, 0.0),
                    box(-1.4, 1.0, 16.0, 0, 0, t, 0xE0000002, 3.0, 0.5)] for t in (0, 1, 2)}
        skins, noise = None, 0
    elif kind == "two":
        cams = still
        objs = {t: [box(0.6, 1.0, 14.0, 0.08, 0, t, 0x80000001, 0.0),
                    box(-1.4, 1.0, 16.0, 0, 0.08, t, 0x80000002, 3.0, 0.5)] for t in (0, 1, 2)}
        skins, noise = None, 0
    elif kind == "twopan":
        cams = pan
        objs = {t: [box(0.6, 1.0, 14.0, 0.2, 0, t, 0x80000001, 0.0),
                    box(-1.4, 1.0, 16.0, 0, 0.10, t, 0x80000002, 3.0, 0.5)] for t in (0, 1, 2)}
        skins, noise = None, 0
    elif kind in ("occl", "occlpan"):   # object passes behind a nearer static block (id 3)
        cams = still if kind == "occl" else pan
        objs = {t: [box(-0.3, 1.0, 14.0, 0.7, 0, t, 0x80000001, 0.0),
                    box(1.2, 1.0, 12.0, 0, 0, t, 3, 5.0, half=(0.5, 0.8, 0.3))] for t in (0, 1, 2)}
        skins, noise = None, 0
    elif kind == "heldstill":
        cams, objs, skins, noise = still, {t: [box(0.6, 1.0, 14.0, 0, 0, t, 0x80000001, 0.0)]
                                           for t in (0, 1, 2)}, None, 0
    elif kind == "noobj":
        cams, objs, skins, noise = still, {t: [] for t in (0, 1, 2)}, None, 0
    elif kind == "stillobj":   # world-static object, panning camera
        cams = [(C0, np.deg2rad(0.3 * t), pitch, (0, 0)) for t in (0, 1, 2)]
        objs = {t: [box(0.6, 1.0, 14.0, 0, 0, t, 0x80000001, 0.0)] for t in (0, 1, 2)}
        skins, noise = None, 0
    else:
        raise ValueError(kind)
    vps = [build_vp(*c) for c in cams]
    plays = {}
    for t in (1, 2):
        p = render_frame(cams[t], cams[t - 1], objs[t], skins[t] if skins else None,
                         noise=noise, seed=100 + t)
        p.update(play=t, vp=vps[t], vp_prev=vps[t - 1], vfix=[], folder=None,
                 row=None, prev_row=None)
        plays[t] = p
    return plays[1], plays[2]


def selftest_hud(still_a, still_b, inject_frac, report):
    """Keep the rendered HUD fixed while changing the logged world camera."""
    pa, pb = dict(still_a), dict(still_b)
    hud = class_mask(pb["ids"], "hands")
    hands, equip = hands_only_mask(pb["ids"]), equipment_mask(pb["ids"])
    yaw, pitch = np.deg2rad(1.0), 0.0
    jA, jB = (-0.15, 0.40), (2.85, 0.10)  # 3 px in x, beyond STAT_TOL in NDC.
    pos = np.array([0.0, 0.0, -10.0])
    pa["vp"] = build_vp(pos, 0.0, pitch, jA)
    pa["vp_prev"] = pa["vp"]
    pb["vp"] = build_vp(pos, yaw, pitch, jB)
    pb["vp_prev"] = pa["vp"]
    for p in (pa, pb):
        p["depth"] = p["depth"].copy()
        p["depth"][hud] = 0.0198   # Remapped HUD depth from a different projection.
    pb["vel"] = pb["vel"].copy()
    jitter = (np.array(jB) - jA) * [2 / W, 2 / H]
    pb["vel"][hud] = jitter.astype(np.float16)

    # Build points on a virtual background plane in the current camera's
    # coordinate system and forward-project through both independently built VPs.
    nx, ny = ndc_grids()
    tx, ty = np.tan(FOV_Y / 2) * W / H, np.tan(FOV_Y / 2)
    forward = np.array([np.sin(yaw), 0.0, np.cos(yaw)])
    right = np.array([np.cos(yaw), 0.0, -np.sin(yaw)])
    x = (nx[hud] - jB[0] * 2 / W) * tx
    y = (ny[hud] - jB[1] * 2 / H) * ty
    points = pos + 80 * (forward + x[:, None] * right + y[:, None] * [0, 1, 0])
    fwd = np.zeros_like(pb["vel"])
    fwd[hud] = (project(points, pb["vp"]) - project(points, pa["vp"])).astype(np.float16)

    # Keep the unrelated static gate valid. The HUD uses independently
    # constructed jitter and forward-projected camera velocity above.
    st = class_mask(pb["ids"], "static")
    pb["vel"][st] = camera_field(pb["depth"], pb["vp"], pb["vp_prev"])[st]
    pa["vfix"] = pb["vfix"] = [dict(cls="hands", name="hud", pos=(0, 0, 0))]
    report("still-mode hands view-locked under pan", pa, pb, "hands", "pass",
           expect_mode="still", require_vfix=True)
    fault = dict(pb, vel=pb["vel"].copy())
    fault["vel"][hud] = fwd[hud]
    report("still-mode hands EQUAL fallback under pan", pa, fault, "hands", "reject",
           expect_mode="still", require_vfix=True,
           expect_substr="still-mode: object own velocity nonzero")
    del fault

    total, ok = 0, True

    def check(tag, passed, lines):
        nonlocal total, ok
        total += 1
        ok &= passed
        print(f"selftest HUD {tag}: {'PASS' if passed else 'FAIL'}")
        for line in lines:
            print(f"  {line}")

    rc, lines, _, marked = measure_hud_pair(pa, pb)
    check("view-locked pan", rc == 0 and not marked.any() and len(lines) == 4 and
          all("zero_locked=" in line and "(100.00%) camera_like=0" in line and
              "mask_shift_px=(0.00,-0.00)" in line and
              "phot_zero=0.000" in line and "phot_mask=0.000" in line and
              float(line.split("phot_reported=")[1].split()[0]) > 0 for line in lines), lines)

    inject_frac(pb, hands, 0.05, fwd)
    inject_frac(pb, equip, 0.05, fwd)
    rc, lines, _, marked = measure_hud_pair(pa, pb)
    check("5% forward-projected camera with jitter", rc == 0 and
          all(abs(100 * marked[mask].mean() - 5) <= EQUAL_INJECT_TOL_PP for mask in (hands, equip)) and
          all("camera_like=" in line and "other=0 (0.00%)" in line for line in lines), lines)

    pb["vel"][hud] = fwd[hud]
    rc, lines, _, marked = measure_hud_pair(pa, pb)
    check("camera-velocity corruption", rc == 0 and np.array_equal(marked, hud) and
          all("(100.00%) other=0" in line and "phot_zero=0.000" in line and
              float(line.split("phot_reported=")[1].split()[0]) > 1 for line in lines), lines)

    pb["vel"][hud] = (0.2, 0.2)
    rc, lines, _, marked = measure_hud_pair(pa, pb)
    check("unrelated velocity", rc == 0 and not marked.any() and
          all("camera_like=0 (0.00%)" in line and "(100.00%) mask_shift_px=" in line for line in lines), lines)

    still_vp = build_vp((1, 0, 0), 0.0, pitch, jB)
    rc, lines, _, _ = measure_hud_pair(pa, dict(pb, vp=still_vp))
    check("no rotation despite translation and jitter", rc == 2 and
          any("NOT DECISIVE: camera still" in line for line in lines), lines)

    ids = pb["ids"].copy()
    ids[hands] = 0
    rc, lines, _, _ = measure_hud_pair(pa, dict(pb, ids=ids))
    check("equipment only", rc == 0 and
          any("zero visible hands pixels" in line and "EQUIPMENT measured separately" in line for line in lines) and
          any("HUD EQUIPMENT id=all" in line for line in lines), lines)

    ids[equip] = 0
    rc, lines, _, _ = measure_hud_pair(pa, dict(pb, ids=ids, vp=still_vp))
    check("empty HUD", rc == 1 and
          all(any(f"VELOCITY FAIL: zero visible {cls} pixels" in line for line in lines)
              for cls in ("hands", "equipment")), lines)

    for fault, expected in (({"color": None}, "main.color.raw missing"),
                            ({"vp_prev": None}, "no previous main view row"),
                            ({"vp": np.zeros((4, 4))}, "singular HUD camera reference"),
                            ({"vp_prev": np.zeros((4, 4))}, "invalid HUD camera reference")):
        try:
            measure_hud_pair(pa, dict(pb, **fault))
        except ValueError as e:
            check(expected, expected in str(e), [str(e)])
        else:
            check(expected, False, ["expected HUD input error"])
    return ok, total


def selftest(out_dir, g14: Path):
    import tempfile
    ok = True
    n_pass = 0
    n_reject = 0
    n_limit = 0
    n_custom = 0
    out = Path(out_dir) if out_dir else None
    if out:
        out.mkdir(parents=True, exist_ok=True)
    print("selftest coverage — rigid: positives still/pan/noisy/sym/symcolor/crop/approach/"
          "twopan(per-id); controls a,b,c,c2,d,e,e2(known-limit),f,g,h,half,i,nan,scale80(known-limit),scale73,"
          "split-lr,split-mean,halo-still-6,halo-still-24,halo-pan-6,halo-pan-24,crop-zero,"
          "vfix-ok,vfix-bad,vfix-ambiguous,vfix-missing,perid-camonly,perid-zero2,perid-spurious,"
          "rigid-small | "
          "still-mode: rigid/skin/hands ok+fault+absent+moved+split+limb-1%+2.5px-x+2.5px-y+"
          "max-spike+only-A+vfix-name-missing+id-missing+vfix-missing | "
          "skin: positive + skinpan positive + a,b (still and pan),c,d,g,h,vfix-missing | "
          "hands: positive + handspan positive + a,b (still and pan),c,d,g,h,vfix-missing | "
          "occlusion: positive + occlpan positive + leak-still + leak-pan + hole-vel-zero + "
          "occl-g + occl-vfix-missing + occl-albedo-vs-color(disagree both ways) + "
          "occl-color-absent + occl-albedo-untextured + occl-albedo-missing/malformed(unit+CLI) | "
          "static: g14 real pair 250,251 + static-g + static-500-bad + "
          "static-vfix-missing | pair-load: missing-log,missing-dump,equal-missing-dump,"
          "non-consecutive-same,non-consecutive-gap | equal-fallback (forward-projected truth): "
          "0%, 5%/7%, jitter 5%/7%, unclass-10%, bad-static(exit 1), overlap(exit 2), "
          "still(exit 2), absent(exit 1), combined HUD | HUD camera rotation, "
          "view-lock, 5% with jitter, full camera corruption, other, still, empty, equipment-only, invalid inputs")

    def clone_play(p):
        c = dict(p)
        c["ids"] = p["ids"].copy()
        c["depth"] = p["depth"].copy()
        c["vel"] = p["vel"].copy()
        c["vfix"] = list(p["vfix"])
        c["vp"] = p["vp"].copy() if p["vp"] is not None else None
        c["vp_prev"] = p["vp_prev"].copy() if p["vp_prev"] is not None else None
        return c

    def report(tag, pa, pb, cls, expect, overlay=None, require_vfix=False, id_arg=None,
               vfix_name=None, expect_mode="motion", expect_substr=None):
        nonlocal ok, n_pass, n_reject, n_limit
        fails, counts, notes = verify_pair(pa, pb, cls, require_vfix=require_vfix,
                                           id_arg=id_arg, vfix_name=vfix_name,
                                           expect=expect_mode)
        print(counts_line(pa, pb, cls, counts))
        print(f"selftest {tag}: {'PASS' if not fails else 'FAIL'}")
        for n in notes:
            print(f"  note: {n}")
        for f in fails:
            print(f"  VELOCITY FAIL: {f}")
        if expect == "pass":
            n_pass += 1
            if fails:
                ok = False
        elif expect == "reject":
            n_reject += 1
            if not fails:
                print(f"  CONTROL NOT REJECTED (verifier bug): {tag}")
                ok = False
            elif expect_substr is None:
                print(f"  MISSING expect_substr IN SELFTEST (bug): {tag}")
                ok = False
            elif not any(expect_substr in f for f in fails):
                print(f"  WRONG REJECTION REASON: expected {expect_substr!r}, got {fails}")
                ok = False
            else:
                matched = next(f for f in fails if expect_substr in f)
                print(f"  rejected by: {matched}")
        elif expect == "known-limit":
            n_limit += 1
            if fails:
                print(f"  known-limit control FAILED (unexpected): {fails[0]}")
                ok = False
            else:
                print("  known sensitivity limit: not detectable (accepted as expected)")
        if out and overlay and pb["color"] is not None and cls != "occlusion":
            mB = class_mask(pb["ids"], cls) & visible(pb["depth"])
            mA = class_mask(pa["ids"], cls) & visible(pa["depth"])
            if mB.any():
                camB = camera_field(pb["depth"], pb["vp"], pb["vp_prev"])
                write_overlay_pair(out / overlay, pa, pb, mA, mB, camB)
        return fails

    def cmask(p, cls):
        return class_mask(p["ids"], cls) & visible(p["depth"])

    def m_camonly(pa, pb, cls, only_id=None):
        for p in (pa, pb):
            cam = camera_field(p["depth"], p["vp"], p["vp_prev"])
            m = cmask(p, cls) if only_id is None else (p["ids"] == only_id) & visible(p["depth"])
            p["vel"][m] = cam[m]

    def m_zero(pa, pb, cls, only_id=None):
        for p in (pa, pb):
            m = cmask(p, cls) if only_id is None else (p["ids"] == only_id) & visible(p["depth"])
            p["vel"][m] = 0

    def m_flip(pa, pb, cls):
        for p in (pa, pb):
            p["vel"][cmask(p, cls)] *= -1

    def m_swap(pa, pb, cls, id1, id2):
        for p in (pa, pb):
            m1 = (p["ids"] == id1) & visible(p["depth"])
            m2 = (p["ids"] == id2) & visible(p["depth"])
            if m2.any():
                p["vel"][m1] = p["vel"][m2].mean(axis=0)

    def m_claim(pa, pb, cls, vec):
        for p in (pa, pb):
            p["vel"][cmask(p, cls)] = vec

    def m_half(pa, pb, cls):
        for p in (pa, pb):
            cam = camera_field(p["depth"], p["vp"], p["vp_prev"])
            m = cmask(p, cls)
            p["vel"][m] = cam[m] + 0.5 * (p["vel"][m] - cam[m])

    def m_nan(pa, pb, cls):
        for p in (pa, pb):
            p["vel"][cmask(p, cls)] = np.nan

    def m_vp_near(pa, pb):     # (e) ~7 px at near static pixels, depth-amplified
        bad = pb["vp_prev"].copy()
        bad[3, 0] += (1.3 * 2 / W) * 13.85
        bad[3, 1] += (1.3 * 2 / H) * 13.85
        pb["vp_prev"] = bad

    def m_vp_small(pa, pb):    # (e2) uniform 0.5 px, below the 2e-3 gate
        bad = pb["vp_prev"].copy()
        bad[:, 0] += (0.5 * 2 / W) * bad[:, 3]
        bad[:, 1] += (0.5 * 2 / H) * bad[:, 3]
        pb["vp_prev"] = bad

    def m_pip(pa, pb):
        pb["vp_prev"] = build_vp((0.0, 1.7, 0.0), np.deg2rad(20), np.deg2rad(-12))

    def m_scale(pa, pb, cls, alpha):   # vel = cam + alpha*(true - cam)
        for p in (pa, pb):
            cam = camera_field(p["depth"], p["vp"], p["vp_prev"])
            m = cmask(p, cls)
            p["vel"][m] = (cam[m] + alpha * (p["vel"][m] - cam[m])).astype(np.float16).astype(np.float32)

    def m_halo(pa, pb, cls, r):       # zero velocity on the r px rim band
        for p in (pa, pb):
            m = cmask(p, cls)
            inner = m
            for _ in range(r):
                inner = erode(inner)
            p["vel"][m & ~inner] = 0.0

    def m_split_lr(pa, pb, cls):     # left half true velocity, right half camera-only
        for p in (pa, pb):
            cam = camera_field(p["depth"], p["vp"], p["vp_prev"])
            m = cmask(p, cls)
            ys, xs = np.nonzero(m)
            right = np.zeros_like(m)
            right[ys[xs >= np.median(xs)], xs[xs >= np.median(xs)]] = True
            p["vel"][right] = cam[right]

    def m_split_mean(pa, pb, cls, k):  # exact-mean split: left (1+k)v, right (1-k)v
        for p in (pa, pb):
            m = cmask(p, cls)
            ys, xs = np.nonzero(m)
            order = np.argsort(xs, kind="stable")
            half = len(order) // 2
            li = (ys[order[:half]], xs[order[:half]])
            ri = (ys[order[half:]], xs[order[half:]])
            p["vel"][li] = ((1 + k) * p["vel"][li]).astype(np.float16).astype(np.float32)
            p["vel"][ri] = ((1 - k) * p["vel"][ri]).astype(np.float16).astype(np.float32)

    def m_band_leak(pa, pb, vec):    # corrupt the nearer static band around the hole
        for p in (pa, pb):
            vis = visible(p["depth"])
            obj = (p["ids"] >= 0x80000000) & vis
            static_m = class_mask(p["ids"], "static") & vis
            ring = dilate(obj) & ~obj & static_m
            objd = np.where(obj, p["depth"], np.inf)
            nmin = shift_min(objd)
            nearer = ring & np.isfinite(nmin) & (p["depth"] < nmin)
            band = nearer
            for _ in range(12):
                band = dilate(band) & static_m
            p["vel"][band] = vec

    def vfix_lines(pa, pb, bad=False, amb=False):
        pa["vfix"] = [dict(cls="rigid", name="box", pos=[0.6 + 0.08, 1.0, 14.0])]
        pb["vfix"] = [dict(cls="rigid", name="box",
                           pos=[0.6 + 0.16 + (0.5 if bad else 0.0), 1.0, 14.0])]
        if amb:
            pa["vfix"].append(dict(cls="rigid", name="box2", pos=[0.0, 0.0, 0.0]))
            pb["vfix"].append(dict(cls="rigid", name="box2", pos=[0.0, 0.0, 0.0]))

    # ---- positives ----
    pa, pb = build_pair("still")
    report("positive rigid still-camera", pa, pb, "rigid", "pass", "overlay-selftest-still-rigid-1-2.png")
    pa, pb = build_pair("pan")
    report("positive rigid panning-camera", pa, pb, "rigid", "pass", "overlay-selftest-pan-rigid-1-2.png")
    pa, pb = build_pair("noisy")
    report("positive rigid noisy subpixel", pa, pb, "rigid", "pass")
    pa, pb = build_pair("sym")
    report("positive rigid symmetric textureless", pa, pb, "rigid", "pass")
    pa, pb = build_pair("symcolor")
    report("positive rigid flat non-gray (200,80,80) textureless", pa, pb, "rigid", "pass")
    pa, pb = build_pair("crop")
    report("positive rigid cropped by screen edge", pa, pb, "rigid", "pass")
    pa, pb = build_pair("approach")
    report("positive rigid approaching camera under pan", pa, pb, "rigid", "pass")
    pa, pb = build_pair("twopan")
    report("positive rigid per-id two objects (pan)", pa, pb, "rigid", "pass")
    pa, pb = build_pair("skin")
    report("positive skin palette-only wave", pa, pb, "skin", "pass", "overlay-selftest-skin-1-2.png")
    pa, pb = build_pair("skinpan")
    report("positive skin palette-only wave under pan", pa, pb, "skin", "pass")
    pa, pb = build_pair("hands")
    report("positive hands (id 0xE..)", pa, pb, "hands", "pass")
    pa, pb = build_pair("handspan")
    report("positive hands under pan", pa, pb, "hands", "pass")
    pa, pb = build_pair("occl")
    report("positive occlusion (object behind nearer static block)", pa, pb, "occlusion", "pass")
    pa, pb = build_pair("occlpan")
    report("positive occlusion under pan", pa, pb, "occlusion", "pass")

    # ---- rigid controls ----
    pa, pb = build_pair("pan"); m_camonly(pa, pb, "rigid")
    report("control (a) camera-only velocity on object", pa, pb, "rigid", "reject",
           expect_substr="mask-shift mismatch")
    pa, pb = build_pair("still"); m_zero(pa, pb, "rigid")
    report("control (b) zeroed velocity on object", pa, pb, "rigid", "reject",
           expect_substr="mask-shift mismatch")
    pa, pb = build_pair("still"); m_flip(pa, pb, "rigid")
    report("control (c) sign-flipped velocity", pa, pb, "rigid", "reject",
           expect_substr="mask-shift mismatch")
    pa, pb = build_pair("sym"); m_flip(pa, pb, "rigid")
    report("control (c2) mirrored warp on symmetric textureless object", pa, pb, "rigid", "reject",
           expect_substr="mask-shift mismatch")
    pa, pb = build_pair("two"); m_swap(pa, pb, "rigid", 0x80000001, 0x80000002)
    report("control (d) swapped previous transform (other object's motion)", pa, pb, "rigid", "reject",
           expect_substr="mask-shift mismatch")
    pa, pb = build_pair("pan"); m_vp_near(pa, pb)
    report("control (e) previous VP error ~7 px at near static (depth-amplified)", pa, pb, "rigid", "reject",
           expect_substr="static pixels deviate from camera field")
    pa, pb = build_pair("pan"); m_vp_small(pa, pb)
    report("control (e2) previous VP error 0.5 px uniform (below the 2e-3 gate)", pa, pb, "rigid",
           "known-limit")
    pa, pb = build_pair("pan"); m_pip(pa, pb)
    report("control (f) PiP-row matrix as main previous", pa, pb, "rigid", "reject",
           expect_substr="static pixels deviate from camera field")
    pa, pb = build_pair("noobj")
    report("control (g) object removed (zero qualifying pixels)", pa, pb, "rigid", "reject",
           expect_substr="zero qualifying samples in class rigid")
    pa, pb = build_pair("heldstill")
    ra, rb = build_pair("still")
    claim = rb["vel"][cmask(rb, "rigid")].mean(axis=0)
    m_claim(pa, pb, "rigid", claim)
    report("control (h) held-still object, velocity claims motion", pa, pb, "rigid", "reject",
           expect_substr="mask-shift mismatch")
    pa, pb = build_pair("pan"); m_half(pa, pb, "rigid")
    report("control (half) vel = cam + 0.5*(true - cam) under pan", pa, pb, "rigid", "reject",
           expect_substr="mask-shift mismatch")
    pa, pb = build_pair("stillobj"); m_zero(pa, pb, "rigid")
    report("control (i) moved-on-screen object with zeroed velocity", pa, pb, "rigid", "reject",
           expect_substr="mask-shift mismatch")
    pa, pb = build_pair("still"); m_nan(pa, pb, "rigid")
    report("control (nan) NaN velocity on object", pa, pb, "rigid", "reject",
           expect_substr="non-finite velocity")
    pa, pb = build_pair("still"); vfix_lines(pa, pb)
    report("control (vfix-ok) script truth present and correct", pa, pb, "rigid", "pass",
           require_vfix=True)
    pa, pb = build_pair("still"); vfix_lines(pa, pb, bad=True)
    report("control (vfix-bad) corrupted script position", pa, pb, "rigid", "reject",
           require_vfix=True, expect_substr="vfix: expected NDC displacement")
    pa, pb = build_pair("still"); vfix_lines(pa, pb, amb=True)
    report("control (vfix-ambiguous) two lines for one class/play", pa, pb, "rigid", "reject",
           require_vfix=True, expect_substr="ambiguous vfix")
    pa, pb = build_pair("twopan"); m_camonly(pa, pb, "rigid", only_id=0x80000002)
    report("control (perid-camonly) second object has camera-only velocity", pa, pb, "rigid", "reject",
           expect_substr="mask-shift mismatch [id 0x80000002]")
    pa, pb = build_pair("pan"); m_scale(pa, pb, "rigid", 0.8)
    report("control (scale80) vel = cam + 0.8*(true - cam) under pan (20% own-motion error)",
           pa, pb, "rigid", "known-limit")
    pa, pb = build_pair("pan"); m_scale(pa, pb, "rigid", 0.73)
    report("control (scale73) vel = cam + 0.73*(true - cam) under pan (27% own-motion error)",
           pa, pb, "rigid", "reject", expect_substr="mask-shift mismatch")
    pa, pb = build_pair("pan"); m_split_lr(pa, pb, "rigid")
    report("control (split-lr) left half true, right half camera-only", pa, pb, "rigid", "reject",
           expect_substr="mask-shift mismatch")
    pa, pb = build_pair("still"); m_split_mean(pa, pb, "rigid", 1.0)
    report("control (split-mean) exact-mean left 2v / right 0", pa, pb, "rigid", "reject",
           expect_substr="warp-IoU")
    for r in (6, 24):
        pa, pb = build_pair("still"); m_halo(pa, pb, "rigid", r)
        report(f"control (halo-still-{r}) zero velocity on {r} px rim", pa, pb, "rigid", "reject",
               expect_substr="warp-IoU")
        pa, pb = build_pair("pan"); m_halo(pa, pb, "rigid", r)
        report(f"control (halo-pan-{r}) zero velocity on {r} px rim under pan", pa, pb, "rigid", "reject",
               expect_substr="warp-IoU" if r == 6 else "mask-shift mismatch")
    pa, pb = build_pair("crop"); m_zero(pa, pb, "rigid")
    report("control (crop-zero) zero velocity on cropped object", pa, pb, "rigid", "reject",
           expect_substr="photometric: velocity warp err")
    pa, pb = build_pair("twopan"); m_zero(pa, pb, "rigid", only_id=0x80000002)
    report("control (perid-zero2) second object zeroed (per-id)", pa, pb, "rigid", "reject",
           expect_substr="mask-shift mismatch [id 0x80000002]")
    pa, pb = build_pair("twopan"); m_zero(pa, pb, "rigid", only_id=0x80000002)
    pb["ids"][1000, 1000] = 0x80000099   # spurious 1 px id on play N only
    report("control (perid-spurious) zeroed object + 1 px id mismatch", pa, pb, "rigid", "reject",
           expect_substr="mask-shift mismatch [id 0x80000002]")

    # ---- skin controls ----
    pa, pb = build_pair("skin"); m_camonly(pa, pb, "skin")
    report("control (skin-a) camera-only velocity on skin", pa, pb, "skin", "reject",
           expect_substr="photometric: velocity warp err")
    pa, pb = build_pair("skin"); m_zero(pa, pb, "skin")
    report("control (skin-b) zeroed velocity on skin", pa, pb, "skin", "reject",
           expect_substr="photometric: velocity warp err")
    pa, pb = build_pair("skin"); m_flip(pa, pb, "skin")
    report("control (skin-c) sign-flipped velocity on skin", pa, pb, "skin", "reject",
           expect_substr="warp-IoU")
    pa, pb = build_pair("skin"); m_swap(pa, pb, "skin", 0xC0000001, 0xC0000002)
    report("control (skin-d) swapped previous transform on skin", pa, pb, "skin", "reject",
           expect_substr="photometric: velocity warp err")
    pa, pb = build_pair("noobj")
    report("control (skin-g) skin object removed", pa, pb, "skin", "reject",
           expect_substr="zero qualifying samples in class skin")
    pa, pb = build_pair("skinstill")
    m_claim(pa, pb, "skin", claim * 2.0)
    report("control (skin-h) still skin, velocity claims motion", pa, pb, "skin", "reject",
           expect_substr="mask-shift mismatch")
    pa, pb = build_pair("skinpan"); m_camonly(pa, pb, "skin")
    report("control (skinpan-a) camera-only velocity on skin under pan", pa, pb, "skin", "reject",
           expect_substr="photometric: velocity warp err")
    pa, pb = build_pair("skinpan"); m_zero(pa, pb, "skin")
    report("control (skinpan-b) zeroed velocity on skin under pan", pa, pb, "skin", "reject",
           expect_substr="photometric: velocity warp err")

    # ---- hands controls ----
    pa, pb = build_pair("hands"); m_camonly(pa, pb, "hands")
    report("control (hands-a) camera-only velocity on hands", pa, pb, "hands", "reject",
           expect_substr="mask-shift mismatch")
    pa, pb = build_pair("hands"); m_zero(pa, pb, "hands")
    report("control (hands-b) zeroed velocity on hands", pa, pb, "hands", "reject",
           expect_substr="mask-shift mismatch")
    pa, pb = build_pair("hands"); m_flip(pa, pb, "hands")
    report("control (hands-c) sign-flipped velocity on hands", pa, pb, "hands", "reject",
           expect_substr="mask-shift mismatch")
    pa, pb = build_pair("hands"); m_swap(pa, pb, "hands", 0xE0000001, 0xE0000002)
    report("control (hands-d) swapped previous transform on hands", pa, pb, "hands", "reject",
           expect_substr="mask-shift mismatch")
    pa, pb = build_pair("noobj")
    report("control (hands-g) hands object removed", pa, pb, "hands", "reject",
           expect_substr="zero qualifying samples in class hands")
    pa, pb = build_pair("handstill")
    m_claim(pa, pb, "hands", claim)
    report("control (hands-h) still hands, velocity claims motion", pa, pb, "hands", "reject",
           expect_substr="mask-shift mismatch")
    pa, pb = build_pair("handspan"); m_camonly(pa, pb, "hands")
    report("control (handspan-a) camera-only velocity on hands under pan", pa, pb, "hands", "reject",
           expect_substr="mask-shift mismatch")
    pa, pb = build_pair("handspan"); m_zero(pa, pb, "hands")
    report("control (handspan-b) zeroed velocity on hands under pan", pa, pb, "hands", "reject",
           expect_substr="photometric: velocity warp err")

    # ---- occlusion controls ----
    oc_a, oc_b = build_pair("occl")
    pa, pb = clone_play(oc_a), clone_play(oc_b)
    for p in (pa, pb):
        p["vel"][(p["ids"] >= 0x80000000) & visible(p["depth"])] = 0
    report("control (occl) velocity zero on object near the hole", pa, pb, "occlusion", "reject",
           expect_substr="occlusion: boundary object velocity")
    # Defect A: occlusion --require-vfix looks up VFIX by object's real class (rigid)
    pa, pb = clone_play(oc_a), clone_play(oc_b)
    pa["vfix"] = [dict(cls="rigid", name="box", pos=[-0.3 + 0.7, 1.0, 14.0])]
    pb["vfix"] = [dict(cls="rigid", name="box", pos=[-0.3 + 1.4, 1.0, 14.0])]
    report("control (occl-vfix-ok) rigid VFIX line satisfies --require-vfix", pa, pb, "occlusion",
           "pass", require_vfix=True)
    pa, pb = clone_play(oc_a), clone_play(oc_b)
    pa["vfix"] = [dict(cls="rigid", name="box", pos=[-0.3 + 0.7, 1.0, 14.0])]
    pb["vfix"] = [dict(cls="rigid", name="box", pos=[-0.3 + 2.5, 1.0, 14.0])]
    report("control (occl-vfix-bad) corrupted rigid VFIX line rejected", pa, pb, "occlusion",
           "reject", require_vfix=True, expect_substr="vfix: expected NDC displacement")
    # Defect B: distant stationary object (<400 px) must NOT dilute boundary velocity; --id honoured
    pa, pb = clone_play(oc_a), clone_play(oc_b)
    for p in (pa, pb):
        p["ids"][1300:1308, 100:108] = 0x80000005    # 64 distant stationary village px
        p["depth"][1300:1308, 100:108] = 0.90
        p["vel"][1300:1308, 100:108] = 0.0
    report("control (occl-ignore-distant) 64 distant px ignored", pa, pb, "occlusion", "pass")
    report("control (occl-id-missing) --id honoured on occlusion", clone_play(oc_a), clone_play(oc_b),
           "occlusion", "reject", id_arg=0x80000099, expect_substr="selected id")
    # Defect C: vertical motion behind a diagonal nearer static occluder wedge
    def _build_diag_occl():
        # Vertical-moving box behind a diagonal static wedge placed from the box's own bbox
        C0, pitch = (0.0, 1.7, 0.0), np.deg2rad(-12)
        cam = (C0, 0.0, pitch, (0.0, 0.0))
        vp = build_vp(*cam)
        res = {}
        yy, xx = np.mgrid[0:H, 0:W]
        wedge_mask = None
        for t in (1, 2):
            box = dict(c=np.array([0.0, 0.6 + 0.35 * t, 14.0]),
                       c_prev=np.array([0.0, 0.6 + 0.35 * (t - 1), 14.0]),
                       half=(0.6, 0.6, 0.6), id=0x80000001, seed=1.0)
            p = render_frame(cam, cam, [box], None, noise=0, seed=300 + t)
            if wedge_mask is None:
                m0 = (p["ids"] == 0x80000001) & visible(p["depth"])
                ys0, xs0 = np.nonzero(m0)
                xc = int(np.median(xs0))
                yc = int(np.median(ys0))
                # Diagonal nearer static wedge covering bottom-right half of frame-1 box
                wedge_mask = ((xx - (xc - 20)) + (yy - (yc + 10)) > 0)
                wedge_mask &= (xx >= int(xs0.min()) - 40) & (xx <= int(xs0.max()) + 80)
                wedge_mask &= (yy >= int(ys0.min()) - 10) & (yy <= int(ys0.max()) + 80)
            p["ids"][wedge_mask] = 3
            p["depth"][wedge_mask] = 0.50
            p["vel"][wedge_mask] = 0.0
            p["color"][wedge_mask, :3] = (90, 95, 100)
            p["albedo"][wedge_mask, :3] = (90, 95, 100)
            p.update(play=t, vp=vp, vp_prev=vp, vfix=[], folder=None, row=None, prev_row=None)
            res[t] = p
        return res[1], res[2]
    da, db = _build_diag_occl()
    report("positive occlusion diagonal edge (vertical motion)", clone_play(da), clone_play(db),
           "occlusion", "pass")
    pa, pb = clone_play(da), clone_play(db)
    for p in (pa, pb):
        p["vel"][(p["ids"] == 0x80000001) & visible(p["depth"])] = 0
    report("control (occl-diag-zero) diagonal occlusion object zeroed", pa, pb, "occlusion",
           "reject", expect_substr="occlusion: boundary object velocity")
    pa, pb = clone_play(oc_a), clone_play(oc_b); m_band_leak(pa, pb, (0.1, 0.0))
    report("control (occl-leak-still) wrong velocity leaked into nearer static band", pa, pb,
           "occlusion", "reject", expect_substr="occlusion: nearer static band leak")
    pa, pb = build_pair("occlpan"); m_band_leak(pa, pb, (0.0, 0.0))
    report("control (occl-leak-pan) zero velocity on nearer static band under pan", pa, pb,
           "occlusion", "reject", expect_substr="occlusion: nearer static band leak")
    pa, pb = build_pair("occlpan")
    for p in (pa, pb):
        p["vel"][(p["ids"] >= 0x80000000) & visible(p["depth"])] = 0
    report("control (occlpan) velocity zero on object near the hole under pan", pa, pb,
           "occlusion", "reject", expect_substr="occlusion: boundary object velocity")

    # Disagreement controls: pre-AA main.albedo.raw gates, main.color.raw is diagnostic only
    def _make_shifted_color_pair(dx_fake_px, dy_fake_px=0):
        """Copy occl pair and replace final colour on the object mask with a crisp
        2D RGB pattern shifted by (dx_fake_px, dy_fake_px) while keeping albedo valid."""
        p1, p2 = clone_play(oc_a), clone_play(oc_b)
        rng = np.random.default_rng(12345)
        pat = rng.integers(0, 256, (H, W, 3), dtype=np.uint8)
        pat_shifted = np.roll(pat, (dy_fake_px, dx_fake_px), axis=(0, 1))
        m1 = (p1["ids"] == 0x80000001) & visible(p1["depth"])
        m2 = (p2["ids"] == 0x80000001) & visible(p2["depth"])
        c1 = p1["color"].copy()
        c2 = p2["color"].copy()
        c1[m1, :3] = pat[m1]
        c2[m2, :3] = pat_shifted[m2]
        p1["color"], p2["color"] = c1, c2
        return p1, p2, m1, m2

    # 1. Real motion passes on albedo, final-colour estimator disagrees and would-fail
    pa, pb, m1_d, m2_d = _make_shifted_color_pair(dx_fake_px=50)
    fails_d, _, notes_d = verify_pair(pa, pb, "occlusion")
    n_custom += 1
    p_ok = (not fails_d and
            any("main.albedo.raw" in n and "rgb-fft-align" in n for n in notes_d) and
            any("diagnostic only" in n and "main.color.raw" in n and
                "method=rgb-fft-align" in n and "would-fail" in n for n in notes_d))
    print(f"selftest control (occl-albedo-pass-color-would-fail): {'PASS' if p_ok else 'FAIL'}")
    for n in notes_d:
        if "occlusion" in n:
            print(f"  note: {n}")
    for f in fails_d:
        print(f"  VELOCITY FAIL: {f}")
    if not p_ok:
        ok = False
    # 2. Final-colour estimator would-pass on fake velocity, real albedo verifier fails
    pa, pb, m1_d, m2_d = _make_shifted_color_pair(dx_fake_px=50)
    fake_vel = np.array([50.0 * 2.0 / W, 0.0], dtype=np.float32)
    for p, m in ((pa, m1_d), (pb, m2_d)):
        p["vel"][m] = fake_vel
    fails_d, _, notes_d = verify_pair(pa, pb, "occlusion")
    n_custom += 1
    p_ok = (any("occlusion: boundary object velocity" in f and "main.albedo.raw" in f for f in fails_d) and
            any("diagnostic only" in n and "main.color.raw" in n and
                "method=rgb-fft-align" in n and "would-pass" in n for n in notes_d))
    print(f"selftest control (occl-albedo-fail-color-would-pass): {'PASS' if p_ok else 'FAIL'}")
    for n in notes_d:
        if "occlusion" in n:
            print(f"  note: {n}")
    for f in fails_d:
        print(f"  VELOCITY FAIL: {f}")
    if not p_ok:
        ok = False
    # 3. Final colour absent -> passes on valid albedo and reports explicit absent diagnostic
    pa, pb = clone_play(oc_a), clone_play(oc_b)
    pa["color"] = None
    pb["color"] = None
    fails_d, _, notes_d = verify_pair(pa, pb, "occlusion")
    n_custom += 1
    p_ok = (not fails_d and
            any("main.albedo.raw" in n and "rgb-fft-align" in n for n in notes_d) and
            any("diagnostic only" in n and "main.color.raw" in n and "absent" in n for n in notes_d))
    print(f"selftest control (occl-color-absent): {'PASS' if p_ok else 'FAIL'}")
    for n in notes_d:
        if "occlusion" in n:
            print(f"  note: {n}")
    for f in fails_d:
        print(f"  VELOCITY FAIL: {f}")
    if not p_ok:
        ok = False
    # 4. Valid untextured albedo retains unoccluded-edge fallback (never uses main.color.raw)
    pa, pb, m1_d, m2_d = _make_shifted_color_pair(dx_fake_px=50)
    a1, a2 = pa["albedo"].copy(), pb["albedo"].copy()
    a1[m1_d, :3] = (128, 128, 128)
    a2[m2_d, :3] = (128, 128, 128)
    pa["albedo"], pb["albedo"] = a1, a2
    fails_d, _, notes_d = verify_pair(pa, pb, "occlusion")
    n_custom += 1
    p_ok = (not fails_d and
            any("via unoccluded-edge (main.albedo.raw)" in n for n in notes_d) and
            any("diagnostic only" in n and "main.color.raw" in n and "would-fail" in n for n in notes_d))
    print(f"selftest control (occl-albedo-untextured-fallback): {'PASS' if p_ok else 'FAIL'}")
    for n in notes_d:
        if "occlusion" in n:
            print(f"  note: {n}")
    for f in fails_d:
        print(f"  VELOCITY FAIL: {f}")
    if not p_ok:
        ok = False
    # 5. Missing / malformed albedo in-memory MUST fail (even with valid color)
    for tag, bad_val in (("missing", None),
                         ("wrong-shape", np.zeros((16, 16, 4), dtype=np.uint8)),
                         ("wrong-dtype", np.zeros((H, W, 4), dtype=np.float32))):
        pa, pb = clone_play(oc_a), clone_play(oc_b)
        pb["albedo"] = bad_val
        fails_d, _, _ = verify_pair(pa, pb, "occlusion")
        n_custom += 1
        p_ok = any("main.albedo.raw" in f for f in fails_d)
        print(f"selftest control (occl-albedo-{tag}-verify): {'PASS' if p_ok else 'FAIL'}")
        if not p_ok:
            print(f"  got fails={fails_d}")
            ok = False
        # Also ensure direct occlusion_shift refuses to fall back to color
        n_custom += 1
        raised = False
        try:
            nx_t, ny_t = ndc_grids()
            mA_t = (pa["ids"] == 0x80000001) & visible(pa["depth"])
            mB_t = (pb["ids"] == 0x80000001) & visible(pb["depth"])
            occlusion_shift(pa, pb, mA_t, mB_t, visible(pa["depth"]), visible(pb["depth"]), nx_t, ny_t)
        except ValueError as e:
            raised = "main.albedo.raw" in str(e)
        print(f"selftest control (occl-albedo-{tag}-shift-raises): {'PASS' if raised else 'FAIL'}")
        if not raised:
            ok = False

    # ---- STILL mode controls (reusing rendered pairs) ----
    hs_a, hs_b = build_pair("heldstill")
    no_a, no_b = build_pair("noobj")
    st_a, st_b = build_pair("still")
    sks_a, sks_b = build_pair("skinstill")
    hds_a, hds_b = build_pair("handstill")
    report("still-mode rigid ok", clone_play(hs_a), clone_play(hs_b), "rigid", "pass",
           expect_mode="still")
    pa, pb = clone_play(hs_a), clone_play(hs_b); m_claim(pa, pb, "rigid", claim)
    report("still-mode rigid fault (nonzero velocity)", pa, pb, "rigid", "reject",
           expect_mode="still", expect_substr="still-mode: object own velocity nonzero")
    report("still-mode rigid absent", clone_play(no_a), clone_play(no_b), "rigid", "reject",
           expect_mode="still", expect_substr="zero qualifying still pixels in class rigid")
    report("still-mode rigid moved (shift >= 2 px)", clone_play(st_a), clone_play(st_b),
           "rigid", "reject", expect_mode="still", expect_substr="still-mode: mask shifted")
    pa, pb = clone_play(hs_a), clone_play(hs_b)
    m_r = cmask(pb, "rigid"); ys_r, xs_r = np.nonzero(m_r)
    ord_r = np.argsort(xs_r, kind="stable"); half_r = len(ord_r) // 2
    pb["vel"][ys_r[ord_r[:half_r]], xs_r[ord_r[:half_r]]] = np.array([0.02, 0.0], np.float32)
    pb["vel"][ys_r[ord_r[half_r:]], xs_r[ord_r[half_r:]]] = np.array([-0.02, 0.0], np.float32)
    report("still-mode rigid split fault (balanced +/-)", pa, pb, "rigid", "reject",
           expect_mode="still", expect_substr="exceeds tol")
    # 1% limb at 0.02 NDC
    pa, pb = clone_play(hs_a), clone_play(hs_b)
    m_r = cmask(pb, "rigid"); ys_r, xs_r = np.nonzero(m_r)
    k_limb = max(1, int(round(0.01 * len(ys_r))))
    pb["vel"][ys_r[:k_limb], xs_r[:k_limb]] = np.array([0.02, 0.0], np.float32)
    report("still-mode rigid limb 0.02 NDC on 1%", pa, pb, "rigid", "reject",
           expect_mode="still", expect_substr="exceeds tol")
    # 2.5 px per frame error (horizontal 0.001953 NDC < STAT_TOL, vertical 0.003472 NDC > STAT_TOL)
    pa, pb = clone_play(hs_a), clone_play(hs_b)
    m_claim(pa, pb, "rigid", np.array([2.5 * 2.0 / W, 0.0], np.float32))
    report("still-mode rigid 2.5 px/frame X error", pa, pb, "rigid", "reject",
           expect_mode="still", expect_substr="px >= 2.0 px")
    pa, pb = clone_play(hs_a), clone_play(hs_b)
    m_claim(pa, pb, "rigid", np.array([0.0, 2.5 * 2.0 / H], np.float32))
    report("still-mode rigid 2.5 px/frame Y error", pa, pb, "rigid", "reject",
           expect_mode="still", expect_substr="still-mode: object own velocity nonzero")
    # Single-pixel spike above STILL_MAX_TOL (4e-3 NDC) while >= 99.9% are within STAT_TOL
    pa, pb = clone_play(hs_a), clone_play(hs_b)
    m_r = cmask(pb, "rigid"); ys_r, xs_r = np.nonzero(m_r)
    pb["vel"][ys_r[0], xs_r[0]] = np.array([0.01, 0.0], np.float32)
    report("still-mode rigid single-pixel max spike", pa, pb, "rigid", "reject",
           expect_mode="still", expect_substr="max spike")
    # Two hands objects, delete one on play N -> must FAIL with id-only-A
    pa, pb = clone_play(hds_a), clone_play(hds_b)
    del_m = (pb["ids"] == 0xE0000002) & visible(pb["depth"])
    pb["ids"][del_m] = 0
    pb["depth"][del_m] = 1.0
    pb["vel"][del_m] = 0.0
    report("still-mode hands id-only-A (deleted on N)", pa, pb, "hands", "reject",
           expect_mode="still", expect_substr="id-only-A")
    report("still-mode rigid vfix-name missing", clone_play(hs_a), clone_play(hs_b), "rigid",
           "reject", vfix_name="missing_obj", expect_mode="still", expect_substr="vfix-name")
    report("still-mode rigid id missing", clone_play(hs_a), clone_play(hs_b), "rigid",
           "reject", id_arg=0x80000099, expect_mode="still", expect_substr="selected id")
    report("still-mode rigid vfix-missing", clone_play(hs_a), clone_play(hs_b), "rigid",
           "reject", require_vfix=True, expect_mode="still", expect_substr="vfix required but absent")
    report("still-mode skin ok", clone_play(sks_a), clone_play(sks_b), "skin", "pass",
           expect_mode="still")
    pa, pb = clone_play(sks_a), clone_play(sks_b); m_claim(pa, pb, "skin", claim * 2.0)
    report("still-mode skin fault (nonzero velocity)", pa, pb, "skin", "reject",
           expect_mode="still", expect_substr="still-mode: object own velocity nonzero")
    report("still-mode skin absent", clone_play(no_a), clone_play(no_b), "skin", "reject",
           expect_mode="still", expect_substr="zero qualifying still pixels in class skin")
    report("still-mode hands ok", clone_play(hds_a), clone_play(hds_b), "hands", "pass",
           expect_mode="still")
    pa, pb = clone_play(hds_a), clone_play(hds_b); m_claim(pa, pb, "hands", claim)
    report("still-mode hands fault (nonzero velocity)", pa, pb, "hands", "reject",
           expect_mode="still", expect_substr="still-mode: object own velocity nonzero")
    report("still-mode hands absent", clone_play(no_a), clone_play(no_b), "hands", "reject",
           expect_mode="still", expect_substr="zero qualifying still pixels in class hands")

    # ---- zero-sample / missing / static-gate controls ----
    report("control (vfix-missing) rigid requires vfix", clone_play(st_a), clone_play(st_b),
           "rigid", "reject", require_vfix=True, expect_substr="vfix required but absent")
    report("control (skin-vfix-missing) skin requires vfix", clone_play(no_a), clone_play(no_b),
           "skin", "reject", require_vfix=True, expect_substr="vfix required but absent")
    report("control (hands-vfix-missing) hands requires vfix", clone_play(no_a), clone_play(no_b),
           "hands", "reject", require_vfix=True, expect_substr="vfix required but absent")
    report("control (occl-vfix-missing) occlusion requires vfix", clone_play(no_a), clone_play(no_b),
           "occlusion", "reject", require_vfix=True, expect_substr="vfix required but absent")
    report("control (static-vfix-missing) static requires vfix", clone_play(no_a), clone_play(no_b),
           "static", "reject", require_vfix=True, expect_substr="vfix required but absent")
    report("control (occl-g) occlusion empty object mask", clone_play(no_a), clone_play(no_b),
           "occlusion", "reject", expect_substr="zero qualifying occlusion samples")
    pa, pb = clone_play(no_a), clone_play(no_b)
    pa["ids"][class_mask(pa["ids"], "static")] = 0
    pb["ids"][class_mask(pb["ids"], "static")] = 0
    report("control (static-g) static empty mask", pa, pb, "static", "reject",
           expect_substr="zero qualifying static pixels")
    # 500 static px with bad velocity (0.3 NDC) -> must FAIL static gate (closed 400..999 gap)
    pa, pb = clone_play(no_a), clone_play(no_b)
    for p in (pa, pb):
        sm = class_mask(p["ids"], "static") & visible(p["depth"])
        ys_s, xs_s = np.nonzero(sm)
        drop_s = (ys_s[500:], xs_s[500:])
        p["ids"][drop_s] = 0
        p["depth"][drop_s] = 1.0
        p["vel"][drop_s] = 0.0
    sm_b = class_mask(pb["ids"], "static") & visible(pb["depth"])
    pb["vel"][sm_b] = np.array([0.3, 0.0], np.float32)
    report("control (static-500-bad) 500 static px with 0.3 NDC velocity", pa, pb, "static",
           "reject", expect_substr="static pixels deviate from camera field")
    # rigid-small: convert excess rigid pixels to consistent sky so static gate does NOT fire
    pa, pb = clone_play(st_a), clone_play(st_b)
    for p in (pa, pb):
        m_r = cmask(p, "rigid"); ys_r, xs_r = np.nonzero(m_r)
        drop_r = (ys_r[100:], xs_r[100:])
        p["ids"][drop_r] = 0
        p["depth"][drop_r] = 1.0
        p["vel"][drop_r] = 0.0
    rb_fails = report("control (rigid-small) rigid mask below 400 px", pa, pb, "rigid", "reject",
                      expect_substr="mask below 400 px")
    if any("static pixels deviate" in f for f in rb_fails):
        print("  UNEXPECTED STATIC GATE FIRE in control (rigid-small)")
        ok = False

    # CLI missing-file & non-consecutive pair checks (must exit 1, distinct message, AND print COUNTS)
    import io, contextlib
    def _write_fake_row(view, frame, vp):
        words = " ".join(f"{struct.unpack('<I', struct.pack('<f', float(x)))[0]:08x}" for x in vp.reshape(-1))
        return f"LEVELIVE view {view} {frame} main 0 0 2560 1440 1 0000000000000000 {words}\n"

    with tempfile.TemporaryDirectory() as td:
        td_p = Path(td)
        # 1. missing game.log
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            rc = main(["--run", str(td_p), "--pair", "1,2", "--class", "rigid"])
        out_txt = buf.getvalue()
        n_custom += 1
        passed = (rc == 1 and "cannot read" in out_txt and
                  any(l.startswith("COUNTS ") for l in out_txt.splitlines()))
        print(f"selftest control (missing-log): {'PASS' if passed else 'FAIL'} (rc={rc})")
        if not passed:
            print(out_txt); ok = False
        # 2. game.log present, dump files missing
        (td_p / "game.log").write_text("")
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            rc = main(["--run", str(td_p), "--pair", "1,2", "--class", "rigid"])
        out_txt = buf.getvalue()
        n_custom += 1
        passed = (rc == 1 and "cannot read" in out_txt and
                  any(l.startswith("COUNTS ") for l in out_txt.splitlines()))
        print(f"selftest control (missing-dump): {'PASS' if passed else 'FAIL'} (rc={rc})")
        if not passed:
            print(out_txt); ok = False
        # 3. Missing dump files in measurement modes -> exit 1.
        for mode in ("equal", "hud"):
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                rc = main([f"--measure-{mode}", "--run", str(td_p), "--pair", "1,2"])
            out_txt = buf.getvalue()
            n_custom += 1
            passed = rc == 1 and "cannot read" in out_txt and "main.id.raw" in out_txt
            print(f"selftest control ({mode}-missing-dump): {'PASS' if passed else 'FAIL'} (rc={rc})")
            if not passed:
                print(out_txt); ok = False
        # 4. --pair 141,141 (non-consecutive same play) -> exit 1 + COUNTS
        vp0 = np.eye(4, dtype=np.float32)
        (td_p / "game.log").write_text(
            _write_fake_row(396, 140, vp0) + _write_fake_row(397, 141, vp0)
        )
        d141 = td_p / "l" / "f141"
        d141.mkdir(parents=True, exist_ok=True)
        (d141 / "main.id.raw").write_bytes(np.zeros(H * W, dtype="<u4").tobytes())
        (d141 / "main.depth.raw").write_bytes(np.ones(H * W, dtype="<f4").tobytes())
        (d141 / "main.velocity.raw").write_bytes(np.zeros(H * W * 2, dtype="<f2").tobytes())
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            rc = main(["--run", str(td_p), "--pair", "141,141", "--class", "rigid"])
        out_txt = buf.getvalue()
        n_custom += 1
        passed = (rc == 1 and "non-consecutive pair 141,141" in out_txt and
                  any(l.startswith("COUNTS ") for l in out_txt.splitlines()))
        print(f"selftest control (non-consecutive-same 141,141): {'PASS' if passed else 'FAIL'} (rc={rc})")
        if not passed:
            print(out_txt); ok = False
        # 5. gap in game.log main view numbers (view 396 then 398) -> exit 1 + COUNTS
        (td_p / "game.log").write_text(
            _write_fake_row(396, 140, vp0) + _write_fake_row(398, 141, vp0)
        )
        d140 = td_p / "l" / "f140"
        d140.mkdir(parents=True, exist_ok=True)
        (d140 / "main.id.raw").write_bytes(np.zeros(H * W, dtype="<u4").tobytes())
        (d140 / "main.depth.raw").write_bytes(np.ones(H * W, dtype="<f4").tobytes())
        (d140 / "main.velocity.raw").write_bytes(np.zeros(H * W * 2, dtype="<f2").tobytes())
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            rc = main(["--run", str(td_p), "--pair", "140,141", "--class", "rigid"])
        out_txt = buf.getvalue()
        n_custom += 1
        passed = (rc == 1 and "non-consecutive main view" in out_txt and
                  any(l.startswith("COUNTS ") for l in out_txt.splitlines()))
        print(f"selftest control (non-consecutive-gap in log): {'PASS' if passed else 'FAIL'} (rc={rc})")
        if not passed:
            print(out_txt); ok = False

        (td_p / "game.log").write_text(
            _write_fake_row(397, 140, vp0) + _write_fake_row(398, 141, np.zeros_like(vp0))
        )
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            rc = main(["--run", str(td_p), "--pair", "140,141", "--class", "rigid"])
        out_txt = buf.getvalue()
        n_custom += 1
        expect_substr = "VELOCITY FAIL: Singular matrix"
        count_lines = [line for line in out_txt.splitlines() if line.startswith("COUNTS ")]
        passed = (rc == 1 and expect_substr in out_txt and len(count_lines) == 1 and
                  "status=verify-error" in count_lines[0])
        print(f"selftest control (singular VP): {'PASS' if passed else 'FAIL'} (rc={rc})")
        if not passed:
            print(out_txt); ok = False

        # 6. CLI occlusion requires exact valid main.albedo.raw (missing & wrong-size fail)
        for case, setup in (
            ("missing", lambda p: p.unlink(missing_ok=True)),
            ("truncated", lambda p: p.write_bytes(b"\x00" * (H * W * 4 - 4))),
            ("oversized", lambda p: p.write_bytes(b"\x00" * (H * W * 4 + 4))),
        ):
            # Restore valid base dumps for both frames (including valid main.color.raw)
            for dd in (d140, d141):
                (dd / "main.color.raw").write_bytes(b"\x00" * (H * W * 4))
                (dd / "main.albedo.raw").write_bytes(b"\x00" * (H * W * 4))
            setup(d141 / "main.albedo.raw")
            (td_p / "game.log").write_text(
                _write_fake_row(397, 140, vp0) + _write_fake_row(398, 141, vp0)
            )
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                rc = main(["--run", str(td_p), "--pair", "140,141", "--class", "occlusion"])
            out_txt = buf.getvalue()
            n_custom += 1
            count_lines = [line for line in out_txt.splitlines() if line.startswith("COUNTS ")]
            passed = (rc == 1 and "main.albedo.raw" in out_txt and
                      len(count_lines) == 1 and "status=load-error" in count_lines[0])
            print(f"selftest control (cli-occl-albedo-{case}): {'PASS' if passed else 'FAIL'} (rc={rc})")
            if not passed:
                print(out_txt); ok = False

    # ---- EQUAL-fallback (--measure-equal) controls (independent forward-projected truth) ----
    def build_hands_eq(yaw_step_deg=1.0, jitter_seq=None):
        C0, pitch = (0.0, 1.7, 0.0), np.deg2rad(-12)
        jits = jitter_seq if jitter_seq is not None else [(0.0, 0.0)] * 3
        cams = [(C0, np.deg2rad(yaw_step_deg * t), pitch, jits[t]) for t in (0, 1, 2)]
        objs = [dict(c=np.array([0.8, 1.0, 12.0]), c_prev=np.array([0.8, 1.0, 12.0]),
                     half=(0.6, 0.6, 0.6), id=0xE0000001, seed=1.0),
                dict(c=np.array([-1.0, 1.0, 12.0]), c_prev=np.array([-1.0, 1.0, 12.0]),
                     half=(0.6, 0.6, 0.6), id=0xF0000001, seed=4.0)]
        vps = [build_vp(*c) for c in cams]
        plays = {}
        fwd_fields = {}
        for t in (1, 2):
            p = render_frame(cams[t], cams[t - 1], objs, None, noise=0, seed=200 + t)
            p.update(play=t, vp=vps[t], vp_prev=vps[t - 1], vfix=[], folder=None,
                     row=None, prev_row=None)
            # Save the independent forward-projected truth computed by render_frame
            # BEFORE overwriting hands/equipment to view-locked 0.0.
            fwd_fields[t] = p["vel"].copy()
            he = (p["ids"] >= 0xE0000000) & visible(p["depth"])
            p["vel"][he] = 0.0
            plays[t] = p
        return plays[1], plays[2], fwd_fields[2]

    def inject_frac(p, mask, frac, val_or_field):
        ys, xs = np.nonzero(mask)
        k = int(round(frac * len(ys)))
        sel = (ys[:k], xs[:k])
        if np.ndim(val_or_field) == 3:
            p["vel"][sel] = val_or_field[sel].astype(np.float16).astype(np.float32)
        else:
            p["vel"][sel] = np.asarray(val_or_field, np.float32)

    eq_pa, eq_pb, eq_fwd = build_hands_eq(yaw_step_deg=1.0)
    # 0% fallback
    rc, res, ns = measure_equal_pair(eq_pa, eq_pb)
    n_custom += 1
    p_ok = (rc == 0 and res[0]["decisive"] and res[1]["decisive"] and
            abs(res[0]["fb_pct"]) <= EQUAL_INJECT_TOL_PP and
            abs(res[1]["fb_pct"]) <= EQUAL_INJECT_TOL_PP and
            res[0]["ambiguous"] == 0 and res[1]["ambiguous"] == 0 and
            res[0]["unclassified"] == 0 and res[1]["unclassified"] == 0)
    print(f"selftest equal-fallback 0%: {'PASS' if p_ok else 'FAIL'} (rc={rc})")
    for r in res:
        print(f"  {r['line']}")
    if not p_ok:
        ok = False
    # 5% hands / 7% equipment injected from render_frame's independent forward truth
    pb_inj = clone_play(eq_pb)
    inject_frac(pb_inj, hands_only_mask(pb_inj["ids"]) & visible(pb_inj["depth"]), 0.05, eq_fwd)
    inject_frac(pb_inj, equipment_mask(pb_inj["ids"]) & visible(pb_inj["depth"]), 0.07, eq_fwd)
    rc, res, ns = measure_equal_pair(eq_pa, pb_inj)
    n_custom += 1
    p_ok = (rc == 0 and res[0]["decisive"] and res[1]["decisive"] and
            abs(res[0]["fb_pct"] - 5.0) <= EQUAL_INJECT_TOL_PP and
            abs(res[1]["fb_pct"] - 7.0) <= EQUAL_INJECT_TOL_PP)
    print(f"selftest equal-fallback 5%/7% (fwd truth): {'PASS' if p_ok else 'FAIL'} (rc={rc})")
    for r in res:
        print(f"  {r['line']}")
    if out and pb_inj["color"] is not None:
        for r in res:
            write_equal_overlay(out / f"overlay-selftest-equal-{r['cls'].lower()}-1-2.png",
                                pb_inj, r)
    if not p_ok:
        ok = False
    # 5%/7% with TAA jitter in the VPs (independent forward-projected truth)
    eq_ja, eq_jb, eq_jfwd = build_hands_eq(
        yaw_step_deg=1.0, jitter_seq=[(0.35, -0.25), (-0.15, 0.40), (0.25, 0.10)]
    )
    inject_frac(eq_jb, hands_only_mask(eq_jb["ids"]) & visible(eq_jb["depth"]), 0.05, eq_jfwd)
    inject_frac(eq_jb, equipment_mask(eq_jb["ids"]) & visible(eq_jb["depth"]), 0.07, eq_jfwd)
    rc, res, ns = measure_equal_pair(eq_ja, eq_jb)
    n_custom += 1
    p_ok = (rc == 0 and res[0]["decisive"] and res[1]["decisive"] and
            abs(res[0]["fb_pct"] - 5.0) <= EQUAL_INJECT_TOL_PP and
            abs(res[1]["fb_pct"] - 7.0) <= EQUAL_INJECT_TOL_PP)
    print(f"selftest equal-fallback 5%/7% (TAA jitter, fwd truth): {'PASS' if p_ok else 'FAIL'} (rc={rc})")
    for r in res:
        print(f"  {r['line']}")
    if not p_ok:
        ok = False
    # 10% unclassified (neither 0 nor cam)
    pb_unc = clone_play(eq_pb)
    inject_frac(pb_unc, hands_only_mask(pb_unc["ids"]) & visible(pb_unc["depth"]), 0.10, (0.05, 0.05))
    inject_frac(pb_unc, equipment_mask(pb_unc["ids"]) & visible(pb_unc["depth"]), 0.10, (0.05, 0.05))
    rc, res, ns = measure_equal_pair(eq_pa, pb_unc)
    n_custom += 1
    p_ok = (rc == 0 and res[0]["decisive"] and res[1]["decisive"] and
            abs(res[0]["unc_pct"] - 10.0) <= EQUAL_INJECT_TOL_PP and
            abs(res[1]["unc_pct"] - 10.0) <= EQUAL_INJECT_TOL_PP and
            abs(res[0]["fb_pct"]) <= EQUAL_INJECT_TOL_PP and
            abs(res[1]["fb_pct"]) <= EQUAL_INJECT_TOL_PP)
    print(f"selftest equal-fallback 10% unclassified: {'PASS' if p_ok else 'FAIL'} (rc={rc})")
    for r in res:
        print(f"  {r['line']}")
    if not p_ok:
        ok = False
    # Combined HUD with mostly unclassified pixels and no object matches.
    ids = eq_pb["ids"].copy()
    ids[hands_only_mask(ids)] = 0
    pb_unc = dict(eq_pb, ids=ids, vel=eq_pb["vel"].copy())
    equip = equipment_mask(ids) & visible(pb_unc["depth"])
    pb_unc["vel"][equip] = eq_fwd[equip]
    inject_frac(pb_unc, equip, 0.70, (0.05, 0.05))
    rc, res, ns = measure_equal_pair(eq_pa, pb_unc)
    expect_substr = "NOT DECISIVE: EQUIPMENT (unclassified"
    p_ok = (rc == 2 and res[0]["N"] == 0 and not res[1]["decisive"] and
            res[1]["object"] == 0 and abs(res[1]["unc_pct"] - 70) <= EQUAL_INJECT_TOL_PP and
            any(expect_substr in n for n in ns) and
            f"EQUIPMENT explained={100.0 - res[1]['unc_pct']:.2f}%" in ns)
    n_custom += 1
    print(f"selftest equal-fallback equipment mostly unclassified: {'PASS' if p_ok else 'FAIL'} (rc={rc})")
    print(*ns, sep="\n")
    if not p_ok:
        ok = False
    # Corrupted static field -> camera-field validation fails with exit 1
    pb_badst = clone_play(eq_pb)
    sm_eq = class_mask(pb_badst["ids"], "static") & visible(pb_badst["depth"])
    pb_badst["vel"][sm_eq] = np.array([0.2, 0.0], np.float32)
    rc, res, ns = measure_equal_pair(eq_pa, pb_badst)
    n_custom += 1
    p_ok = (rc == 1 and any("static pixels deviate from camera field" in n for n in ns))
    print(f"selftest equal-fallback bad static gate: {'PASS' if p_ok else 'FAIL'} (rc={rc})")
    for n in ns:
        print(f"  {n}")
    if not p_ok:
        ok = False
    # Overlap zone (med|cam| in 2e-3..4e-3) -> decisive=no, exit 2
    eq_oa, eq_ob, _ = build_hands_eq(yaw_step_deg=0.14)
    rc, res, ns = measure_equal_pair(eq_oa, eq_ob)
    n_custom += 1
    p_ok = (rc == 2 and (not res[0]["decisive"]) and
            any("NOT DECISIVE" in n and "overlap zone" in n for n in ns))
    print(f"selftest equal-fallback overlap zone: {'PASS' if p_ok else 'FAIL'} (rc={rc})")
    for r in res:
        print(f"  {r['line']}")
    for n in ns:
        print(f"  {n}")
    if not p_ok:
        ok = False
    # Still camera -> AMBIGUOUS 100%, decisive=no, NOT DECISIVE exit 2
    eq_sa, eq_sb, _ = build_hands_eq(yaw_step_deg=0.0)
    rc, res, ns = measure_equal_pair(eq_sa, eq_sb)
    n_custom += 1
    p_ok = (rc == 2 and res[0]["amb_pct"] == 100.0 and res[1]["amb_pct"] == 100.0 and
            (not res[0]["decisive"]) and any("NOT DECISIVE:" in n and "camera still" in n for n in ns))
    print(f"selftest equal-fallback camera still: {'PASS' if p_ok else 'FAIL'} (rc={rc})")
    for r in res:
        print(f"  {r['line']}")
    for n in ns:
        print(f"  {n}")
    if not p_ok:
        ok = False
    # Zero visible hands/equipment -> exit 1
    rc, res, ns = measure_equal_pair(no_a, no_b)
    n_custom += 1
    p_ok = (rc == 1 and all(any(f"zero visible {cls} pixels" in n for n in ns)
                            for cls in ("hands", "equipment")))
    print(f"selftest equal-fallback zero visible: {'PASS' if p_ok else 'FAIL'} (rc={rc})")
    for n in ns:
        print(f"  {n}")
    if not p_ok:
        ok = False

    for pa_eq, pb_eq, expected in ((eq_pa, eq_pb, 0), (eq_sa, eq_sb, 2)):
        equipment_only = dict(pb_eq, ids=pb_eq["ids"].copy())
        equipment_only["ids"][hands_only_mask(equipment_only["ids"])] = 0
        rc, res, ns = measure_equal_pair(pa_eq, equipment_only)
        p_ok = (rc == expected and res[0]["N"] == 0 and res[1]["N"] > 0 and
                any("HANDS stream empty (0 px): combined HUD" in line for line in ns) and
                (expected == 0 or any("NOT DECISIVE: EQUIPMENT (camera still" in line for line in ns)))
        n_custom += 1
        print(f"selftest equal-fallback equipment only (expect {expected}): {'PASS' if p_ok else 'FAIL'} (rc={rc})")
        if not p_ok:
            print(*ns, sep="\n")
            ok = False

    hud_ok, hud_total = selftest_hud(eq_sa, eq_sb, inject_frac, report)
    ok &= hud_ok
    n_custom += hud_total

    # ---- EQUAL-fallback moving class (--measure-equal --class rigid/skin) ----
    # Build synthetic moving rigid pair (camera still, object moving right) and
    # save the independent forward-projected camera-only truth on the object mask
    def _build_moving_eq(moving=True):
        C0, pitch = (0.0, 1.7, 0.0), np.deg2rad(-12)
        cam = (C0, 0.0, pitch, (0.0, 0.0))
        vp = build_vp(*cam)
        plays = {}
        cam_truth = {}
        for t in (1, 2):
            vx = 0.25 if moving else 0.0
            o_mv = dict(c=np.array([0.0 + vx * t, 1.0, 12.0]),
                        c_prev=np.array([0.0 + vx * (t - 1), 1.0, 12.0]),
                        half=(0.7, 0.7, 0.7), id=0x80000001, seed=2.0)
            p = render_frame(cam, cam, [o_mv], None, noise=0, seed=400 + t)
            # Independent forward-projected static field at same depth (0 on still camera)
            cam_truth[t] = np.zeros((H, W, 2), np.float32)
            p.update(play=t, vp=vp, vp_prev=vp, vfix=[], folder=None, row=None, prev_row=None)
            plays[t] = p
        return plays[1], plays[2], cam_truth[2]

    mv_a, mv_b, mv_cam = _build_moving_eq(moving=True)
    # 0% injected fallback on moving rigid object
    rc, res, ns = measure_equal_moving_pair(mv_a, mv_b, "rigid")
    n_custom += 1
    p_ok = (rc == 0 and res[0]["decisive"] and abs(res[0]["fb_pct"]) <= EQUAL_INJECT_TOL_PP)
    print(f"selftest equal-moving 0%: {'PASS' if p_ok else 'FAIL'} (rc={rc})")
    for r in res:
        print(f"  {r['line']}")
        print(f"  {r['split_line']}")
    if not p_ok:
        ok = False
    # 5% injected edge fallback on moving rigid object (from independent forward truth)
    mv_inj = clone_play(mv_b)
    m_mv = (mv_inj["ids"] == 0x80000001) & visible(mv_inj["depth"])
    inner_mv = m_mv.copy()
    for _ in range(3):
        inner_mv = erode(inner_mv)
    edge_mv = m_mv & ~inner_mv
    k_edge = int(round(0.05 * int(m_mv.sum())))
    ey, ex = np.nonzero(edge_mv)
    sel_e = (ey[:k_edge], ex[:k_edge])
    mv_inj["vel"][sel_e] = mv_cam[sel_e]
    rc, res, ns = measure_equal_moving_pair(mv_a, mv_inj, "rigid")
    n_custom += 1
    p_ok = (rc == 0 and res[0]["decisive"] and
            abs(res[0]["fb_pct"] - 5.0) <= EQUAL_INJECT_TOL_PP and
            res[0]["edge_fb"] > res[0]["int_fb"])
    print(f"selftest equal-moving 5% edge (fwd truth): {'PASS' if p_ok else 'FAIL'} (rc={rc})")
    for r in res:
        print(f"  {r['line']}")
        print(f"  {r['split_line']}")
    if not p_ok:
        ok = False
    # Still camera + still object -> NOT DECISIVE exit 2
    ms_a, ms_b, _ = _build_moving_eq(moving=False)
    rc, res, ns = measure_equal_moving_pair(ms_a, ms_b, "rigid")
    n_custom += 1
    p_ok = (rc == 2 and (not res[0]["decisive"]) and
            any("NOT DECISIVE:" in n for n in ns))
    print(f"selftest equal-moving still camera/object: {'PASS' if p_ok else 'FAIL'} (rc={rc})")
    for r in res:
        print(f"  {r['line']}")
    for n in ns:
        print(f"  {n}")
    if not p_ok:
        ok = False

    # ---- real g14 pair, class static (expected pass; SKIPPED -> exit 3) ----
    incomplete = False
    try:
        text = (g14 / "game.log").read_text(errors="replace")
        rows = parse_main_rows(text)
        vfix = parse_vfix(text)
        ga = load_play(g14, 250, rows, vfix)
        gb = load_play(g14, 251, rows, vfix)
    except (OSError, ValueError) as e:
        print(f"g14 real pair: SKIPPED ({e})")
        incomplete = True
    else:
        report("g14 real pair 250,251 class static", ga, gb, "static", "pass",
               "overlay-g14-static-250-251.png")
        print(f"g14 receipts (informational only): f250 {receipt_info(ga['folder'])}; "
              f"f251 {receipt_info(gb['folder'])}")
    print(f"selftest totals: positives={n_pass} reject_controls={n_reject} "
          f"known_limits={n_limit} extra_checks={n_custom} "
          f"total={n_pass + n_reject + n_limit + n_custom}")
    if incomplete:
        print("SELFTEST INCOMPLETE")
        return 3
    print("SELFTEST OK" if ok else "SELFTEST FAIL")
    return 0 if ok else 1


# ------------------------------------------------------------- CLI

def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--run", help="run dir containing l/ and game.log")
    ap.add_argument("--pair", help="consecutive plays, e.g. 250,251")
    ap.add_argument("--class", dest="cls", choices=CLASSES)
    ap.add_argument("--expect", choices=EXPECT_MODES, default="motion",
                    help="motion (default) or still (object classes only)")
    modes = ap.add_mutually_exclusive_group()
    modes.add_argument("--measure-equal", action="store_true",
                       help="independently measure EQUAL-depth fallback for hands and equipment")
    modes.add_argument("--measure-hud", action="store_true",
                       help="measure view-locked HUD motion against screen and camera references")
    ap.add_argument("--out", help="dir for overlay PNGs")
    ap.add_argument("--require-vfix", action="store_true")
    ap.add_argument("--id", help="exact object id, hex (e.g. 0x80000001)")
    ap.add_argument("--vfix-name", help="choose the VFIX line by object name")
    ap.add_argument("--vfix-frame-offset", type=int, default=0,
                    help="frame = vfix play + offset (default 0)")
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--g14", default=str(G14_RUN))
    args = ap.parse_args(argv)
    if args.selftest:
        return selftest(args.out, Path(args.g14))
    if args.measure_equal or args.measure_hud:
        if not (args.run and args.pair):
            ap.error(f"--run and --pair are required with {'--measure-hud' if args.measure_hud else '--measure-equal'}")
        if args.measure_equal and args.cls is not None and args.cls not in ("hands", "skin", "rigid"):
            ap.error("--measure-equal supports --class hands (default), skin, or rigid")
        try:
            n1, n2 = (int(x) for x in args.pair.split(","))
        except ValueError:
            ap.error("--pair must be <int>,<int>, e.g. 250,251")
        try:
            id_arg = int(args.id, 16) if args.id else None
        except ValueError:
            ap.error("--id must be a hex value, e.g. 0x80000001")
        run = Path(args.run)
        try:
            text = (run / "game.log").read_text(errors="replace")
        except OSError as e:
            print(f"VELOCITY FAIL: cannot read {run / 'game.log'} ({e.strerror or e})")
            return 1
        rows = parse_main_rows(text)
        vfix = {} if args.measure_hud else parse_vfix(text)
        try:
            pa = load_play(run, n1, rows, vfix, args.vfix_frame_offset)
            pb = load_play(run, n2, rows, vfix, args.vfix_frame_offset)
            validate_pair_consecutive(pa, pb)
            if args.measure_hud:
                rc, lines, hud_mask, camera_like = measure_hud_pair(pa, pb)
        except ValueError as e:
            print(f"VELOCITY FAIL: {e}")
            return 1
        if args.measure_hud:
            for line in lines:
                print(line)
            if args.out and hud_mask.any():
                out = Path(args.out)
                out.mkdir(parents=True, exist_ok=True)
                png = out / f"overlay-hud-{n1}-{n2}.png"
                write_hud_overlay(png, pb, hud_mask, camera_like)
                print(f"overlay written: {png}")
            return rc
        if args.cls in ("skin", "rigid"):
            rc, results, notes = measure_equal_moving_pair(pa, pb, args.cls,
                                                           id_arg=id_arg, vfix_name=args.vfix_name)
        else:
            rc, results, notes = measure_equal_pair(pa, pb)
        for r in results:
            print(r["line"])
            if r.get("split_line"):
                print(r["split_line"])
        for n in notes:
            print(n)
        if args.out:
            if pb["color"] is None:
                print(f"VELOCITY FAIL: main.color.raw missing for play {n2} (needed for overlay PNG)")
                return 1
            out = Path(args.out)
            out.mkdir(parents=True, exist_ok=True)
            for r in results:
                if r["N"] > 0:
                    png = out / f"equal-fallback-{r['cls'].lower()}-{n1}-{n2}.png"
                    write_equal_overlay(png, pb, r)
                    print(f"overlay written: {png}")
        return rc
    if not (args.run and args.pair and args.cls):
        ap.error("--run, --pair and --class are required unless --selftest, --measure-equal, or --measure-hud")
    try:
        n1, n2 = (int(x) for x in args.pair.split(","))
    except ValueError:
        ap.error("--pair must be <int>,<int>, e.g. 250,251")
    try:
        id_arg = int(args.id, 16) if args.id else None
    except ValueError:
        ap.error("--id must be a hex value, e.g. 0x80000001")
    run = Path(args.run)
    try:
        text = (run / "game.log").read_text(errors="replace")   # read once
    except OSError as e:
        print(f"COUNTS pair={n1},{n2} class={args.cls} rigid=0:0 skin=0:0 hands=0:0 "
              f"static=0/0 occlusion=0/0 status=load-error")
        print(f"VELOCITY FAIL: cannot read {run / 'game.log'} ({e.strerror or e})")
        return 1
    rows = parse_main_rows(text)
    vfix = parse_vfix(text)
    print(f"vfix frame offset: {args.vfix_frame_offset} (VFIX device frame = LEVELIVE view number + offset; dump N is view 257+N on the fixture route)")
    try:
        need_albedo = (args.cls == "occlusion")
        pa = load_play(run, n1, rows, vfix, args.vfix_frame_offset, require_albedo=need_albedo)
        pb = load_play(run, n2, rows, vfix, args.vfix_frame_offset, require_albedo=need_albedo)
        validate_pair_consecutive(pa, pb)
    except ValueError as e:
        print(f"COUNTS pair={n1},{n2} class={args.cls} rigid=0:0 skin=0:0 hands=0:0 "
              f"static=0/0 occlusion=0/0 status=load-error")
        print(f"VELOCITY FAIL: {e}")
        return 1

    def rowstr(p):
        r = f"view {p['row'][0]} frame {p['row'][1]}"
        pr = (f"view {p['prev_row'][0]} frame {p['prev_row'][1]}") if p["prev_row"] else "none"
        return f"main row {r}, previous main row {pr}"
    print(f"matrices: play {n1} {rowstr(pa)}; play {n2} {rowstr(pb)}")
    try:
        fails, counts, notes = verify_pair(pa, pb, args.cls, require_vfix=args.require_vfix,
                                           id_arg=id_arg, vfix_name=args.vfix_name,
                                           expect=args.expect)
    except (ValueError, np.linalg.LinAlgError) as e:
        print(f"COUNTS pair={n1},{n2} class={args.cls} rigid=0:0 skin=0:0 hands=0:0 "
              f"static=0/0 occlusion=0/0 status=verify-error")
        print(f"VELOCITY FAIL: {e}")
        return 1
    print(counts_line(pa, pb, args.cls, counts))
    for n in notes:
        print(n)
    for f in fails:
        print(f"VELOCITY FAIL: {f}")
    print(f"receipts (informational only, not used as truth): f{n1} "
          f"{receipt_info(pa['folder'])}; f{n2} {receipt_info(pb['folder'])}")
    if args.out and pb["color"] is not None:
        out = Path(args.out)
        out.mkdir(parents=True, exist_ok=True)
        expected_vec = None
        draw_prev_outline = False
        if args.cls == "occlusion":
            visA, visB = visible(pa["depth"]), visible(pb["depth"])
            _, mA, mB, _, _ = select_occlusion_object(pa, pb, visA, visB, id_arg)
            if mA.any() and mB.any():
                nx, ny = ndc_grids()
                expected_vec, _ = occlusion_shift(pa, pb, mA, mB, visA, visB, nx, ny)
            draw_prev_outline = True
        elif id_arg is not None:
            mA = (pa["ids"] == id_arg) & visible(pa["depth"])
            mB = (pb["ids"] == id_arg) & visible(pb["depth"])
        else:
            mA = class_mask(pa["ids"], args.cls) & visible(pa["depth"])
            mB = class_mask(pb["ids"], args.cls) & visible(pb["depth"])
        png = out / f"overlay-{args.cls}-{n1}-{n2}.png"
        if mB.any():
            camB = camera_field(pb["depth"], pb["vp"], pb["vp_prev"]) \
                if pb["vp_prev"] is not None else np.zeros((H, W, 2), np.float32)
            write_overlay_pair(png, pa, pb, mA, mB, camB,
                               expected_vec=expected_vec, draw_prev_outline=draw_prev_outline)
            print(f"overlay written: {png}")
        else:
            print(f"overlay not written (empty mask): expected name {png}")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
