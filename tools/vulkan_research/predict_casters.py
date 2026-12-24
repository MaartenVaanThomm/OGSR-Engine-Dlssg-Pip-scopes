"""Predicts, from geometry alone, which sun casters a scored frame can lose visibly.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)

Inputs: a Vulkan run folder (captured caster lists, main.issued, main.lights, main.vp, the
LEVELSUN cascade matrices in game.log), the R4 position planes of the viewpoint and the
unpacked level (level, level.geom, level.geomx) with its DDS textures. No colour is read.

A candidate is the first static record of a visual in one cascade: what the removed-caster
control drops. Its count is the visible sun-facing pixels that only it shadows: removing it
changes no other pixel. Cutout tree records count the same way, and all cutout casters of one
kind (static or tree) are also counted together, over all cascades. Pixels take the first cascade that contains them. Skinned and rigid
casters and tree wind are left out, and view depth under --near (the hands) is not counted.
"""
import argparse
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "renderer_research" / "level_catalog"))
import level_catalog as lc  # noqa: E402

TRIANGLE = np.dtype([("p", "<f4", 9), ("uv", "<f4", 6), ("id", "<i4"), ("texture", "<i4"), ("alpha_ref", "<f4")])
CUTOUT = 2  # level_shadow::Mode::Cutout
SHORT2, SHORT4, TEXCOORD = 6, 7, 5


def records(folder, cascade):
    """Static records and tree batches of one captured cascade."""
    statics = np.fromfile(folder / f"main.sun{cascade}.issued", "<u4").reshape(-1, 16)
    words = np.fromfile(folder / f"main.sun{cascade}.trees", "<u4")
    trees, at = [], 0
    while at < len(words):
        record, count = words[at:at + 16], int(words[at + 17])
        matrices = words[at + 18:at + 18 + 16 * count].view("<f4").reshape(count, 4, 4)
        trees.append((record, matrices))
        at += 18 + 16 * count
    return statics, trees


def cascade_matrix(log, play, cascade):
    for line in log.read_text(encoding="utf-8", errors="replace").splitlines():
        at = line.find("LEVELSUN ")
        if at < 0:
            continue
        words = line[at:].split()
        if words[2] == str(play) and words[3] == "main" and words[4] == str(cascade):
            raw = bytes.fromhex("".join(w[6:] + w[4:6] + w[2:4] + w[:2] for w in words[-16:]))
            return np.frombuffer(raw, "<f4").reshape(4, 4).astype(np.float64)
    raise SystemExit(f"{log}: no LEVELSUN line for play {play} cascade {cascade}")


class Level:
    def __init__(self, folder, textures):
        level = lc.chunk_map((folder / "level").read_bytes(), "level")
        self.shaders = level[lc.FS_L_SHADERS][4:].split(b"\0")
        self.sets = [lc.parse_buffers(folder / "level.geom", False), lc.parse_buffers(folder / "level.geomx", True)]
        self.textures = textures
        self.alpha, self.index = [], {}

    def texture_name(self, material):
        return self.shaders[material].decode("latin1").split("/", 1)[1].split(",")[0]

    def mesh(self, record):
        """Positions, texture coordinates (None without them) and triangle indices of a record."""
        _, _, _, vb, ib, stride, base, count, first, indices = (int(w) for w in record[:10])
        vbs, ibs, _ = self.sets[int(record[11])]
        buffer = vbs[vb]
        assert buffer["stride"] == stride, "stride differs from the level buffer"
        raw = np.frombuffer(buffer["raw"], "u1").reshape(-1, stride)[base:base + count]
        position = raw[:, :12].copy().view("<f4").reshape(-1, 3).astype(np.float64)
        uv = None
        for _, offset, kind, _, usage, usage_index in buffer["elems"]:
            if usage == TEXCOORD and usage_index == 0 and kind in (SHORT2, SHORT4):
                uv = raw[:, offset:offset + 4].copy().view("<i2").reshape(-1, 2).astype(np.float32)
                uv /= 2048 if kind == SHORT4 else 1024
        order = np.asarray(ibs[ib]["raw"], dtype=np.int64)[first:first + indices].reshape(-1, 3)
        return position, uv, order

    def texture(self, material):
        name = self.texture_name(material)
        if name not in self.index:
            path = self.textures / (name.replace("\\", "/") + ".dds")
            self.index[name] = -1
            if path.is_file():
                self.index[name] = len(self.alpha)
                self.alpha.append(dds_alpha(path))
        return self.index[name]


def dds_alpha(path):
    data = path.read_bytes()
    height, width = struct.unpack_from("<II", data, 12)
    fourcc = data[84:88]
    blocks_x, blocks_y = (width + 3) // 4, (height + 3) // 4
    if fourcc not in (b"DXT1", b"DXT3", b"DXT5"):
        assert struct.unpack_from("<I", data, 88)[0] == 32, f"{path}: unsupported format {fourcc}"
        return np.frombuffer(data, "u1", width * height * 4, 128)[3::4].reshape(height, width).copy()
    size = 8 if fourcc == b"DXT1" else 16
    block = np.frombuffer(data, "u1", blocks_x * blocks_y * size, 128).reshape(-1, size)
    if fourcc == b"DXT1":
        colour = block[:, :4].copy().view("<u2")
        bits = block[:, 4:8].copy().view("<u4")[:, 0]
        pick = (bits[:, None] >> (2 * np.arange(16, dtype=np.uint32))) & 3
        clear = (colour[:, 0] <= colour[:, 1])[:, None] & (pick == 3)
        alpha = np.where(clear, 0, 255)
    elif fourcc == b"DXT3":
        nibbles = np.stack([block[:, :8] & 15, block[:, :8] >> 4], axis=2).reshape(-1, 16)
        alpha = nibbles * 17
    else:
        a0, a1 = block[:, 0].astype(np.int32), block[:, 1].astype(np.int32)
        bits = np.zeros(len(block), np.uint64)
        for i in range(6):
            bits |= block[:, 2 + i].astype(np.uint64) << np.uint64(8 * i)
        pick = ((bits[:, None] >> (np.uint64(3) * np.arange(16, dtype=np.uint64))) & np.uint64(7)).astype(np.int64)
        table = np.zeros((len(block), 8), np.int32)
        table[:, 0], table[:, 1] = a0, a1
        for i in range(1, 7):
            table[:, i + 1] = ((7 - i) * a0 + i * a1) // 7
        short = a0 <= a1
        for i in range(1, 5):
            table[short, i + 1] = ((5 - i) * a0[short] + i * a1[short]) // 5
        table[short, 6], table[short, 7] = 0, 255
        alpha = np.take_along_axis(table, pick, 1)
    grid = alpha.astype(np.uint8).reshape(blocks_y, blocks_x, 4, 4).swapaxes(1, 2)
    return grid.reshape(blocks_y * 4, blocks_x * 4)[:height, :width].copy()


def triangles(level, record, matrix, identity, instances=None):
    position, uv, order = level.mesh(record)
    cut = int(record[12]) == CUTOUT and uv is not None
    texture = level.texture(int(record[2])) if cut else -1
    alpha_ref = struct.unpack("<f", struct.pack("<I", int(record[14])))[0]
    worlds = [position]
    if instances is not None:
        worlds = [position @ m[:3, :3].T + m[:3, 3] for m in instances]
    for world in worlds:
        clip = world @ matrix[:3, :3] + matrix[3, :3]
        corner = clip[order]
        low, high = corner.min(axis=1), corner.max(axis=1)
        keep = (high[:, 0] >= -1) & (low[:, 0] <= 1) & (high[:, 1] >= -1) & (low[:, 1] <= 1)
        out = np.zeros(int(keep.sum()), TRIANGLE)
        out["p"] = corner[keep].reshape(-1, 9)
        if texture >= 0:
            out["uv"] = uv[order][keep].reshape(-1, 6)
        out["id"], out["texture"], out["alpha_ref"] = identity, texture, alpha_ref
        yield out


def raster(exe, work, level, statics, trees, matrix, size):
    with open(work / "triangles.bin", "wb") as out:
        for i, record in enumerate(statics):
            for part in triangles(level, record, matrix, i):
                part.tofile(out)
        for i, (record, instances) in enumerate(trees):
            for part in triangles(level, record, matrix, len(statics) + i, instances.astype(np.float64)):
                part.tofile(out)
    with open(work / "textures.bin", "wb") as out:
        out.write(struct.pack("<I", len(level.alpha)))
        for alpha in level.alpha:
            out.write(struct.pack("<II", alpha.shape[1], alpha.shape[0]) + alpha.tobytes())
    subprocess.run([str(exe), str(size), str(work / "triangles.bin"), str(work / "textures.bin"),
                    str(work / "raster.bin")], check=True)
    planes = np.fromfile(work / "raster.bin", "<u4").reshape(3, size, size)
    return planes[0].view("<f4"), planes[1].view("<i4"), planes[2].view("<f4")


def receivers(run, r4, frame, near):
    """World position, unit normal and validity of every pixel of the R4 position plane."""
    lights = run / "l" / f"f{frame}" / "main.lights"
    view = np.fromfile(lights, "<f4", 16, offset=8).reshape(4, 4).astype(np.float64)
    projection = np.fromfile(lights, "<f4", 16, offset=72).reshape(4, 4).astype(np.float64)
    path = next((r4 / "dump").glob(f"f{frame}_main_*_gbuffer_position.raw"))
    width = 2560
    height = np.fromfile(run / "m" / f"f{frame}" / "main.id.raw", "<u4").size // width
    # The plane holds view depth in z (x, y are the packed normal).
    z = np.fromfile(path, "<f2").reshape(height, width, 4)[..., 2].astype(np.float64)
    ys, xs = np.mgrid[0:height, 0:width]
    position = np.stack([((xs + 0.5) / width * 2 - 1) * z / projection[0, 0],
                         (1 - (ys + 0.5) / height * 2) * z / projection[1, 1], z], axis=2)
    inverse = np.linalg.inv(view)
    world = position @ inverse[:3, :3] + inverse[3, :3]
    valid = z > near
    normal = np.cross(np.gradient(world, axis=1), np.gradient(world, axis=0))
    with np.errstate(invalid="ignore"):
        normal /= np.linalg.norm(normal, axis=2, keepdims=True)
    eye = inverse[3, :3]
    normal[((world - eye) * normal).sum(axis=2) > 0] *= -1
    return world, normal, valid


def predict(exe, level, run, r4, frame, size, near, bias):
    """Rows (cascade, record, visual, mode, pixels only it shadows, pixels it is nearest on)."""
    world, normal, valid = receivers(run, r4, frame, near)
    main = {int(line.split()[1]) for line in (run / "m" / f"f{frame}" / "main.issued").read_text().split("\n") if line}
    free = valid.copy()
    rows, groups = [], {}
    with tempfile.TemporaryDirectory(dir=exe.parent) as tmp:
        for cascade in range(3):
            matrix = cascade_matrix(run / "game.log", frame, cascade)
            clip = world @ matrix[:3, :3] + matrix[3, :3]
            inside = free & (np.abs(clip[..., 0]) < 1) & (np.abs(clip[..., 1]) < 1) \
                & (clip[..., 2] > 0) & (clip[..., 2] < 1)
            free &= ~inside
            sun = -matrix[:3, 2] / np.linalg.norm(matrix[:3, 2])
            with np.errstate(invalid="ignore"):
                inside &= (normal @ sun) > 0.1
            statics, trees = records(run / "l" / f"f{frame}", cascade)
            first, owner, second = raster(exe, Path(tmp), level, statics, trees, matrix, size)
            c = clip[inside]
            tx = np.clip(((c[:, 0] + 1) * 0.5 * size).astype(int), 0, size - 1)
            ty = np.clip(((1 - c[:, 1]) * 0.5 * size).astype(int), 0, size - 1)
            limit = c[:, 2] - bias * np.linalg.norm(matrix[:3, 2])
            nearest = first[ty, tx] < limit
            sole = nearest & ~(second[ty, tx] < limit)
            ids = owner[ty, tx]
            total = len(statics) + len(trees)
            only = np.bincount(ids[sole], minlength=total)
            shadows = np.bincount(ids[nearest], minlength=total)
            seen = set()
            for i, record in enumerate(statics):
                visual = int(record[1])
                if visual in seen:
                    continue
                seen.add(visual)
                alone = 0
                if int(record[12]) == CUTOUT:
                    # What it would shadow with no other caster: the upper bound of "only".
                    own = raster(exe, Path(tmp), level, statics[i:i + 1], [], matrix, size)[0]
                    alone = int((own[ty, tx] < limit).sum())
                rows.append({"frame": frame, "cascade": cascade, "record": i, "visual": visual,
                             "cutout": int(record[12]) == CUTOUT, "offview": visual not in main,
                             "only": int(only[i]), "nearest": int(shadows[i]), "alone": alone,
                             "texture": level.texture_name(int(record[2]))})
            for i, (record, _) in enumerate(trees):
                if int(record[12]) != CUTOUT:
                    continue
                rows.append({"frame": frame, "cascade": cascade, "record": i, "visual": int(record[1]),
                             "tree": True, "cutout": True, "offview": False, "only": int(only[len(statics) + i]),
                             "nearest": int(shadows[len(statics) + i]), "alone": 0,
                             "texture": level.texture_name(int(record[2]))})
            # What dropping every cutout caster of one kind would light up.
            for kind in ("static", "tree"):
                kept = ([r for r in statics if int(r[12]) != CUTOUT], trees) if kind == "static" else \
                    (statics, [t for t in trees if int(t[0][12]) != CUTOUT])
                rest = raster(exe, Path(tmp), level, kept[0], kept[1], matrix, size)[0]
                groups[kind] = groups.get(kind, 0) + int((nearest & ~(rest[ty, tx] < limit)).sum())
            print(f"# frame {frame} cascade {cascade}: {int(inside.sum())} sun-facing receivers, "
                  f"{int(nearest.sum())} predicted shadowed", flush=True)
    for kind, count in groups.items():
        print(f"all cutout {kind} casters of frame {frame}, all cascades: {count} pixels", flush=True)
    return rows


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--exe", type=Path, required=True, help="the built predict_casters.cpp")
    p.add_argument("--level", type=Path, required=True)
    p.add_argument("--textures", type=Path, required=True)
    p.add_argument("--vk", type=Path, required=True)
    p.add_argument("--r4", type=Path, required=True)
    p.add_argument("--frames", type=lambda s: [int(x) for x in s.split(",")], required=True)
    p.add_argument("--size", type=int, default=4096)
    p.add_argument("--near", type=float, default=1.5)
    p.add_argument("--bias", type=float, default=0.15, help="metres along the sun")
    p.add_argument("--min", type=int, default=1000)
    p.add_argument("--list-textures", action="store_true", help="print the cutout textures to unpack and stop")
    args = p.parse_args()
    level = Level(args.level, args.textures)
    if args.list_textures:
        names = set()
        for frame in args.frames:
            for cascade in range(3):
                statics, trees = records(args.vk / "l" / f"f{frame}", cascade)
                for record in list(statics) + [t[0] for t in trees]:
                    if int(record[12]) == CUTOUT:
                        names.add(level.texture_name(int(record[2])))
        print("\n".join(sorted(names)))
        return
    rows = [r for f in args.frames for r in predict(args.exe, level, args.vk, args.r4, f, args.size,
                                                     args.near, args.bias)]
    trees = sorted((r for r in rows if r.get("tree")), key=lambda r: -r["only"])
    print(f"tree cutout: {sum(r['only'] >= args.min for r in trees)} candidate rows with >= {args.min}")
    for r in trees[:8]:
        print(f"  frame {r['frame']} cascade {r['cascade']} visual {r['visual']} record {r['record']} "
              f"only {r['only']} nearest {r['nearest']} {r['texture']}")
    rows = [r for r in rows if not r.get("tree")]
    most = max((r["alone"] for r in rows if r["cutout"]), default=0)
    print(f"cutout casters: the most any one would shadow with no other caster present is {most}")
    for r in sorted((r for r in rows if r["cutout"]), key=lambda r: -r["alone"])[:5]:
        print(f"  alone {r['alone']}: frame {r['frame']} cascade {r['cascade']} visual {r['visual']} "
              f"only {r['only']} {r['texture']}")
    for kind in ("offview", "cutout"):
        best = sorted((r for r in rows if r[kind]), key=lambda r: -r["only"])[:8]
        print(f"{kind}: {sum(r['only'] >= args.min for r in rows if r[kind])} candidate rows with >= {args.min}")
        for r in best:
            alone = f" alone {r['alone']}" if r["cutout"] else ""
            print(f"  frame {r['frame']} cascade {r['cascade']} visual {r['visual']} record {r['record']} "
                  f"only {r['only']} nearest {r['nearest']}"
                  f"{alone} {r['texture']}")


if __name__ == "__main__":
    main()
