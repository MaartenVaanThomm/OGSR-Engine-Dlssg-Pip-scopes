#!/usr/bin/env python3
"""Offline fail-closed validator for one actor registration lifecycle (LEVELACTOR).

Python standard library only, CPU only, no D3D/DXGI/Vulkan dependencies, no NumPy.
Supplemental to level_live.py --skin: run this after level_live.py --skin has
validated the log/dump files and pair.

Validates, for one target object:

- ``LEVELACTOR <dev> <add|remove> <object> <lifetime>`` rows (marker at line
  start, optionally after a genuine engine timestamp prefix). Canonical
  unsigned decimal uint32 fields; any malformed LEVELACTOR row fails. The
  target must have exactly one ``add`` and one ``remove``, in device-frame
  order (same frame allowed, rendering phase ordering), with matching
  lifetime. Missing, extra, duplicated or stale (mismatched lifetime)
  events for the target fail.
- ``LEVELIVE view <dev> <play> <main|pip> <sector> <generation> ...`` main
  rows with play != UINT32_MAX are the active main views. The add and remove
  device frames must both be strictly bracketed by active main views (not
  before the first or after the final one), in the same generation, with no
  ``LEVELLIFE unload`` between the two events.
- Sampled ``f<play>`` dump folders are classified by device frame (the main
  view dev for that play), in numeric device-frame order (never lexicographic
  folder order): before add, boundary (dev == add or dev == remove), strictly
  inside the registration interval, after remove. At least one before, one
  strictly inside and one after sample are required; boundary samples are
  allowed but are insufficient alone as the interior witness.
  Every sample must hold a main ``.skin`` receipt with valid exact framing
  (frozen N6 M2 grammar: per draw 15 header words, world[16], previous[16],
  palette boneCount*12, previous palette boneCount*12; dense ordinals from
  0; influences 1..4; boneCount 1..128) and a main ``LEVELSKIN`` row whose
  selected count, history row sum, FNV-1a64 digest and key digest match the
  file (keyDigest per draw: row[:6] + row[8:13] + row[15:31] + current
  palette, one FNV stream across ordered rows). Before and after samples must
  contain no target draws; any target draw outside the interval fails. Every
  sampled target row must carry the actor lifetime and the active view
  generation. Strictly inside samples must contain target draws (a mere
  visibility gap fails) and at least one strict interior witness: a sample
  with add < dev < remove holding a target draw with boneCount > 1 and at
  least one observable real target pixel in main ``.id.raw`` equal to
  ``0xc0000000 | ordinal`` for that multibone draw ordinal. All file reads
  are bounded before reading.

Usage:
    python level_actor.py --log FILE --dump DIR --object N [--output REPORT.json]

Exit codes: 0 = pass, 1 = validation failed, 2 = bad caller input.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import struct
import sys

UINT32_MAX = 0xFFFFFFFF
TS_PREFIX = re.compile(r"^\[\d{2}\.\d{2}\.\d{2} \d{2}:\d{2}:\d{2}\.\d{3}\] \[\d+\] ")
CANON_U32 = re.compile(r"^(0|[1-9][0-9]*)$")
HEX16 = re.compile(r"^[0-9a-f]{16}$")

FNV_OFFSET = 0xCBF29CE484222325
FNV_PRIME = 0x100000001B3
MASK64 = 0xFFFFFFFFFFFFFFFF

# .skin bounds: max 4096 draws, 47 head words + 2*128*12 palette words each.
SKIN_MAX_WORDS = 4096 * (47 + 2 * 128 * 12)
SKIN_MAX_BYTES = SKIN_MAX_WORDS * 4
# .id.raw chunk for the bounded pixel scan.
ID_CHUNK = 4 * 1024 * 1024


def fnv1a64(words) -> int:
    h = FNV_OFFSET
    for w in words:
        for shift in (0, 8, 16, 24):
            h ^= (w >> shift) & 0xFF
            h = (h * FNV_PRIME) & MASK64
    return h


def fnv1a64_hex(words) -> str:
    return f"{fnv1a64(words):016x}"


def canon_u32(tok: str) -> int | None:
    if not CANON_U32.match(tok):
        return None
    v = int(tok)
    return v if v <= UINT32_MAX else None


def marker(msg: str) -> str:
    return TS_PREFIX.sub("", msg, count=1)


class Fail(Exception):
    pass


def parse_log(path: str, target: int) -> dict:
    """Parse the log; return actor events, main views, skin rows, unload flag."""
    events: list[tuple[int, str, int, int]] = []  # (dev, op, object, lifetime)
    mains: list[tuple[int, int, int]] = []  # (dev, play, generation)
    skins: dict[int, tuple[int, int, str, str]] = {}  # dev -> (selected, history, digest, key)
    unload_between = {"hit": False}
    seen_unload_after_add = False
    target_seen = False
    with open(path, "r", encoding="utf-8", errors="replace") as fh:
        for lineno, raw in enumerate(fh, 1):
            msg = marker(raw.rstrip("\r\n"))
            if msg.startswith("LEVELACTOR"):
                parts = msg.split()
                if len(parts) != 5 or parts[1] in (None,):
                    raise Fail(f"line {lineno}: malformed LEVELACTOR row")
                dev = canon_u32(parts[1])
                op = parts[2]
                obj = canon_u32(parts[3])
                life = canon_u32(parts[4])
                if dev is None or op not in ("add", "remove") or obj is None or life is None:
                    raise Fail(f"line {lineno}: malformed LEVELACTOR row")
                events.append((dev, op, obj, life))
                if obj == target:
                    target_seen = True
                    if op == "add":
                        seen_unload_after_add = True
                    elif op == "remove":
                        seen_unload_after_add = False
            elif msg.startswith("LEVELIVE"):
                parts = msg.split()
                if len(parts) < 7 or parts[1] != "view":
                    if parts[:2] == ["LEVELIVE", "error"]:
                        raise Fail(f"line {lineno}: LEVELIVE error row")
                    continue  # present rows and other subcommands are noise here
                dev = canon_u32(parts[2])
                play = canon_u32(parts[3])
                view = parts[4]
                gen = canon_u32(parts[6]) if len(parts) > 6 else None
                if dev is None or play is None or view not in ("main", "pip") or gen is None:
                    raise Fail(f"line {lineno}: malformed LEVELIVE view row")
                if view == "main" and play != UINT32_MAX:
                    mains.append((dev, play, gen))
            elif msg.startswith("LEVELSKIN"):
                parts = msg.split()
                if len(parts) != 7 or parts[2] != "main":
                    if parts[1:] and parts[1] == "error":
                        raise Fail(f"line {lineno}: LEVELSKIN error row")
                    continue
                dev = canon_u32(parts[1])
                sel = canon_u32(parts[3])
                hist = canon_u32(parts[4])
                dig, key = parts[5], parts[6]
                if dev is None or sel is None or hist is None or not HEX16.match(dig) or not HEX16.match(key):
                    raise Fail(f"line {lineno}: malformed LEVELSKIN row")
                if dev in skins:
                    raise Fail(f"line {lineno}: duplicate LEVELSKIN main row for dev {dev}")
                skins[dev] = (sel, hist, dig, key)
            elif msg.startswith("LEVELLIFE"):
                parts = msg.split()
                if len(parts) >= 2 and parts[1] == "unload":
                    if seen_unload_after_add:
                        unload_between["hit"] = True
    if not target_seen:
        raise Fail(f"no LEVELACTOR events for object {target}")
    return {"events": events, "mains": mains, "skins": skins, "unload_between": unload_between["hit"]}


def parse_skin(path: str) -> list[tuple[int, ...]]:
    """Parse one main .skin receipt with valid exact framing; fail closed."""
    size = os.path.getsize(path)
    if size % 4 != 0 or size > SKIN_MAX_BYTES:
        raise Fail(f"{os.path.basename(path)}: invalid size {size}")
    with open(path, "rb") as fh:
        data = fh.read(SKIN_MAX_BYTES + 4)
    if len(data) != size:
        raise Fail(f"{os.path.basename(path)}: truncated read")
    words = list(struct.unpack(f"<{size // 4}I", data))
    rows: list[tuple[int, ...]] = []
    i = 0
    n = len(words)
    while i < n:
        if i + 15 > n:
            raise Fail(f"{os.path.basename(path)}: truncated draw header")
        head = words[i:i + 15]
        (ordinal, obj, life, mlo, mhi, child, mesh_lo, mesh_hi,
         first, count, vertices, influences, bone_count, history, gen) = head
        if ordinal != len(rows):
            raise Fail(f"{os.path.basename(path)}: ordinal {ordinal} != {len(rows)}")
        if not (1 <= influences <= 4) or not (1 <= bone_count <= 128):
            raise Fail(f"{os.path.basename(path)}: bad influences/boneCount in draw {ordinal}")
        if history not in (0, 1) or len(rows) >= 4096:
            raise Fail(f"{os.path.basename(path)}: bad history/cap in draw {ordinal}")
        row_words = 47 + 2 * bone_count * 12
        if i + row_words > n:
            raise Fail(f"{os.path.basename(path)}: truncated draw {ordinal} payload")
        rows.append(tuple(words[i:i + row_words]))
        i += row_words
    return rows


def skin_key_digest(rows: list[tuple[int, ...]]) -> str:
    """Frozen N6 M2 keyDigest: one FNV-1a64 stream across ordered rows, per draw
    hashing ordinal object lifetime modelLo modelHi child (row[:6]), first count
    vertices influences boneCount (row[8:13]), world[16] (row[15:31]) and the
    current palette (boneCount*12 words). meshLo/meshHi, history, generation and
    previous[16]/previous palette are excluded."""
    h = FNV_OFFSET
    for row in rows:
        bone_count = row[12]
        key = row[:6] + row[8:13] + row[15:31] + row[47:47 + bone_count * 12]
        for w in key:
            for shift in (0, 8, 16, 24):
                h ^= (w >> shift) & 0xFF
                h = (h * FNV_PRIME) & MASK64
    return f"{h:016x}"


def scan_target_pixels(path: str, ids: set[int]) -> int:
    """Bounded chunked scan of an .id.raw for target shader ids; return count."""
    size = os.path.getsize(path)
    if size % 4 != 0:
        raise Fail(f"{os.path.basename(path)}: size not a multiple of 4")
    hits = 0
    with open(path, "rb") as fh:
        carry = b""
        while True:
            chunk = fh.read(ID_CHUNK)
            if not chunk:
                break
            buf = carry + chunk
            usable = len(buf) - (len(buf) % 4)
            words = struct.unpack(f"<{usable // 4}I", buf[:usable])
            hits += sum(1 for w in words if w in ids)
            carry = buf[usable:]
    return hits


def validate(log_path: str, dump_dir: str, target: int) -> dict:
    parsed = parse_log(log_path, target)
    events = parsed["events"]
    mains = sorted(parsed["mains"])
    skins = parsed["skins"]
    errors: list[str] = []

    tgt = [(d, op, life) for (d, op, o, life) in events if o == target]
    adds = [e for e in tgt if e[1] == "add"]
    removes = [e for e in tgt if e[1] == "remove"]
    if len(adds) != 1 or len(removes) != 1:
        raise Fail(f"object {target}: expected exactly one add and one remove, got "
                   f"{len(adds)} add / {len(removes)} remove")
    dev_a, _, life_a = adds[0]
    dev_r, _, life_r = removes[0]
    if dev_r < dev_a:
        raise Fail(f"object {target}: remove dev {dev_r} before add dev {dev_a}")
    if life_r != life_a:
        raise Fail(f"object {target}: stale lifetime {life_r} != {life_a}")
    if parsed["unload_between"]:
        raise Fail(f"object {target}: unload between add and remove")

    if not mains:
        raise Fail("no active main views")
    first_dev, last_dev = mains[0][0], mains[-1][0]
    if not (first_dev < dev_a and last_dev > dev_r):
        raise Fail(f"object {target}: add {dev_a}/remove {dev_r} not strictly bracketed "
                   f"by active main views {first_dev}..{last_dev}")
    gen_a = next((g for d, p, g in reversed(mains) if d <= dev_a), None)
    gen_r = next((g for d, p, g in mains if d >= dev_r), None)
    if gen_a is None or gen_r is None or gen_a != gen_r:
        raise Fail(f"object {target}: stale generation {gen_a} -> {gen_r}")
    for d, p, g in mains:
        if dev_a <= d <= dev_r and g != gen_a:
            raise Fail(f"object {target}: generation change to {g} inside registration interval")

    play2dev = {p: d for d, p, g in mains}
    samples = []
    if not os.path.isdir(dump_dir):
        raise Fail(f"dump dir not found: {dump_dir}")
    for name in os.listdir(dump_dir):
        m = re.fullmatch(r"f(\d+)", name)
        if not m:
            continue
        play = int(m.group(1))
        dev = play2dev.get(play)
        if dev is None:
            raise Fail(f"sample f{play}: no active main view for play {play}")
        if dev < dev_a:
            cls = "before"
        elif dev > dev_r:
            cls = "after"
        elif dev in (dev_a, dev_r):
            cls = "boundary"
        else:
            cls = "inside"
        samples.append((play, dev, cls, os.path.join(dump_dir, name)))
    # Numeric device-frame chronological order, never lexicographic folder order.
    samples.sort(key=lambda s: (s[1], s[0]))
    if not any(c == "before" for _, _, c, _ in samples):
        raise Fail("no sampled frame before add")
    if not any(c == "inside" for _, _, c, _ in samples):
        raise Fail("no sampled frame strictly inside the registration interval")
    if not any(c == "after" for _, _, c, _ in samples):
        raise Fail("no sampled frame after remove")

    report_samples = []
    first_app = last_app = None
    total_pixels = 0
    saw_strict_witness = False
    saw_inside_draw = False
    for play, dev, cls, folder in samples:
        skin_path = os.path.join(folder, "main.skin")
        id_path = os.path.join(folder, "main.id.raw")
        if not os.path.isfile(skin_path):
            raise Fail(f"f{play}: missing main.skin")
        rows = parse_skin(skin_path)
        if dev not in skins:
            raise Fail(f"f{play}: no LEVELSKIN main row for dev {dev}")
        sel, hist, dig, key = skins[dev]
        if sel != len(rows):
            raise Fail(f"f{play}: LEVELSKIN selected {sel} != .skin draws {len(rows)}")
        hist_sum = sum(r[13] for r in rows)
        if hist_sum != hist:
            raise Fail(f"f{play}: .skin history row sum {hist_sum} != LEVELSKIN history {hist}")
        all_words = [w for row in rows for w in row]
        if fnv1a64_hex(all_words) != dig:
            raise Fail(f"f{play}: .skin digest mismatch")
        if skin_key_digest(rows) != key:
            raise Fail(f"f{play}: .skin key digest mismatch")
        tgt_rows = [r for r in rows if r[1] == target]
        if cls in ("before", "after") and tgt_rows:
            raise Fail(f"f{play}: target draw outside registration interval (dev {dev} {cls})")
        for r in tgt_rows:
            if r[2] != life_a:
                raise Fail(f"f{play}: target draw {r[0]} lifetime {r[2]} != actor lifetime {life_a}")
            if r[14] != gen_a:
                raise Fail(f"f{play}: target draw {r[0]} generation {r[14]} != view generation {gen_a}")
        pixels = 0
        multi_pixels = 0
        if tgt_rows:
            if not os.path.isfile(id_path):
                raise Fail(f"f{play}: missing main.id.raw")
            ids = {0xC0000000 | r[0] for r in tgt_rows}
            pixels = scan_target_pixels(id_path, ids)
            total_pixels += pixels
            multi_rows = [r for r in tgt_rows if r[12] > 1]
            if multi_rows:
                multi_pixels = scan_target_pixels(
                    id_path, {0xC0000000 | r[0] for r in multi_rows})
            if cls == "inside":
                saw_inside_draw = True
                if multi_rows and multi_pixels > 0:
                    saw_strict_witness = True
            app = {"play": play, "dev": dev}
            if first_app is None:
                first_app = app
            last_app = app
        report_samples.append({
            "play": play, "dev": dev, "class": cls, "skin_draws": len(rows),
            "skin_selected": sel, "target_draws": len(tgt_rows),
            "target_ordinals": [r[0] for r in tgt_rows],
            "max_target_bones": max((r[12] for r in tgt_rows), default=0),
            "target_pixels": pixels,
        })
    if not saw_inside_draw:
        raise Fail(f"object {target}: no target draws strictly inside the interval (mere visibility gap)")
    if not saw_strict_witness:
        raise Fail(f"object {target}: no strict interior witness (add < dev < remove) with a "
                   f"visible pixel on a multibone (>1 bones) target row")

    return {
        "ok": True, "object": target,
        "add_frame": dev_a, "remove_frame": dev_r, "lifetime": life_a,
        "generation": gen_a, "errors": errors,
        "first_appearance": first_app, "last_appearance": last_app,
        "total_target_pixels": total_pixels,
        "samples": report_samples,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="LEVELACTOR lifecycle validator")
    parser.add_argument("--log", required=True, help="Engine log file")
    parser.add_argument("--dump", required=True, help="Dump root with f<play> folders")
    parser.add_argument("--object", required=True, type=int, help="Target actor object id")
    parser.add_argument("--output", default=None, help="Path to write JSON report")
    args = parser.parse_args(argv)
    if not (0 <= args.object <= UINT32_MAX):
        print("--object out of uint32 range", file=sys.stderr)
        return 2
    try:
        report = validate(args.log, args.dump, args.object)
    except Fail as exc:
        report = {"ok": False, "object": args.object, "error": str(exc)}
    except OSError as exc:
        print(f"input error: {exc}", file=sys.stderr)
        return 2
    text = json.dumps(report, indent=2, sort_keys=True)
    print(text)
    if args.output:
        with open(args.output, "w", encoding="utf-8") as fh:
            fh.write(text + "\n")
    return 0 if report.get("ok") else 1


if __name__ == "__main__":
    sys.exit(main())
