#!/usr/bin/env python3
"""N8 M2 2F draw coverage: map every R4 pass-inventory scope onto native work.

Author: Claude Sonnet 5.6. Standard library only; reads logs and dumps.
"""
import argparse
import collections
import fnmatch
import json
import re
import struct
import sys
from pathlib import Path

PLAYS = (5, 20, 65, 100, 125, 176, 250)
R4_BEGIN = re.compile(r"R4PASS begin play=(\d+) dev=(\d+)")
R4_EVENT = re.compile(r"R4PASS evt \d+ seq=(\d+)-(\d+) view=(\w+) ctx=(\d+) kind=(imm|def) thr=\d+ depth=\d+ draws=(\d+) incl=\d+ (\S+)")
R4_END = re.compile(r"R4PASS end ")
R4_UNSCOPED = re.compile(r"R4PASS ctxdraws view=frame .*unscoped=(\d+)")
ROW = re.compile(r"\b(LEVEL[A-Z]+) (.*)$")


def parse_r4(text):
    """play -> (dev, Counter of scope key -> own draws)."""
    plays, events, play, dev, unscoped = {}, [], None, None, 0
    for line in text.splitlines():
        if m := R4_BEGIN.search(line):
            play, dev, events, unscoped = int(m[1]), int(m[2]), [], 0
        elif play is None:
            continue
        elif m := R4_EVENT.search(line):
            events.append((int(m[1]), int(m[2]), m[3], m[5], int(m[6]), m[7]))
        elif m := R4_UNSCOPED.search(line):
            unscoped = int(m[1])
        elif R4_END.search(line) and events and "R4PASS end" in line:
            immediate = [e for e in events if e[3] == "imm" and e[5] != "CRender_Render"]
            keys = collections.Counter()
            for start, _, view, kind, draws, name in events:
                around = [e for e in immediate if e[0] < start < e[1]]
                phase = max(around)[5] if around else name
                prefix = "" if view == "main" else view + ":"
                keys[f"{prefix}{phase}/{name}@{kind}"] += draws
            keys["frame:UNSCOPED"] += unscoped
            plays[play] = (dev, keys)
            play = None
    return plays


def parse_rows(text):
    rows = collections.defaultdict(list)
    for line in text.splitlines():
        if m := ROW.search(line):
            rows[m[1]].append(m[2].split())
    return rows


def line_count(path):
    return len(path.read_bytes().splitlines())


def native_counts(rows, directory, dev, play, view, errors):
    """Counts for one view of one play. A missing source fails closed."""
    def select(tag):
        return [r for r in rows.get(tag, []) if r[:3] == [str(dev), str(play), view]]

    def keyed(tag):  # rows keyed by device frame and view only
        return [r for r in rows.get(tag, []) if r[:2] == [str(dev), view]]

    def single(tag, index, select=select):
        found = select(tag)
        if len(found) != 1:
            errors.append(f"p{play} {view}: {tag} expected one row, found {len(found)}")
            return None
        return int(found[0][index])

    counts = {}
    issued = directory / f"{view}.issued"
    emit = directory / f"{view}.emit"
    counts["issued"] = line_count(issued) if issued.is_file() else None
    counts["emit"] = None
    if emit.is_file():
        size = emit.stat().st_size
        counts["emit"] = size // 136 if size % 136 == 0 else None
    for field, tag, index in (("forward", "LEVELFORWARD", 3), ("trans", "LEVELTRANS", 3),
                              ("part", "LEVELPART", 3), ("wmark", "LEVELWMARK", 3),
                              ("lods", "LEVELMEADOW", 3), ("grass", "LEVELMEADOW", 4),
                              ("local", "LEVELLOCAL", 3), ("equip", "LEVELEQUIP", 3)):
        counts[field] = 0 if view == "pip" and field == "equip" else single(tag, index)
    # LEVELTRANS states the sorted and the distortion count separately.
    if counts["trans"] is not None:
        counts["trans"] += int(select("LEVELTRANS")[0][4])
    for field, tag in (("forward", "LEVELFORWARDDRAW"), ("trans", "LEVELTRANSDRAW"),
                       ("part", "LEVELPARTDRAW"), ("wmark", "LEVELWMARKDRAW")):
        drawn = len(select(tag))
        if counts[field] is not None and drawn != counts[field]:
            errors.append(f"p{play} {view}: {tag} has {drawn} rows for {counts[field]} draws")
            counts[field] = drawn
    volumes = len(select("LEVELLOCALVOL"))
    if counts["local"] is not None and volumes != counts["local"]:
        errors.append(f"p{play} {view}: {volumes} LEVELLOCALVOL rows for {counts['local']} lights")

    rigid, skin = single("LEVELRIGIDKEY", 2, keyed), single("LEVELSKIN", 2, keyed)
    counts["rigid_skin"] = None if rigid is None or skin is None else rigid + skin
    counts["hands"] = 0 if view == "pip" else single("LEVELHANDS", 2, keyed)
    # Sorted scope HUD: the reticle pass states what it visited, drew and skipped.
    reticle = [r for r in rows.get("LEVELRETICLE", [])
               if f"play={play}" in r and any(x.startswith("visited=") for x in r)]
    counts["reticle"] = 0
    if view == "main" and len(reticle) == 1:
        fields = dict(x.split("=", 1) for x in reticle[0] if "=" in x)
        if int(fields["visited"]) == int(fields["skipped"]) + int(fields["draws"]) and int(fields["draws"]):
            counts["reticle"] = int(fields["visited"])

    # Flare and CAS run on the main view only. The capture row states the need,
    # the draw row proves issue.
    counts["flare"] = counts["cas"] = 0
    if view == "main":
        needed = select("LEVELFLARE")
        counts["flare"] = None
        if len(needed) == 1:
            counts["flare"] = sum(r[3] == "issued=1" for r in select("LEVELFLAREDRAW"))
            if needed[0][3] != f"draws={counts['flare']}":
                errors.append(f"p{play} {view}: flare captured {needed[0][3]} but issued {counts['flare']}")
        else:
            errors.append(f"p{play} {view}: LEVELFLARE expected one row, found {len(needed)}")
        cas = select("LEVELCAS")
        counts["cas"] = None
        if len(cas) == 1:
            counts["cas"] = int(cas[0][4] == "applied=1")
        else:
            errors.append(f"p{play} {view}: LEVELCAS expected one row, found {len(cas)}")
    geometry = [directory / f"{view}.issued", directory / f"{view}.sun0.issued"]
    counts["geometry"] = int(all(p.is_file() and p.stat().st_size for p in geometry))
    return counts


def matches(key, pattern):
    return fnmatch.fnmatchcase(key, pattern)


def draw_keys(path, kind):
    """Pose-free identity of each draw in a .skin, .hands or .rigid receipt."""
    data = path.read_bytes()
    words = [w for (w,) in struct.iter_unpack("<I", data)]
    keys, i, header = [], 0, 46 if kind == "rigid" else 47
    while i + header <= len(words):
        row = words[i:i + header]
        if kind == "rigid":  # object, model, child/bone, mesh, range
            keys.append((row[1], row[3], row[4], row[5], row[6], *row[7:11]))
            i += header
        else:  # object, model, child, mesh, range; palettes follow the header
            keys.append((row[1], row[3], row[4], row[5], *row[6:10]))
            i += header + row[12] * 24
    if i != len(words):
        raise ValueError(f"truncated receipt {path}")
    return keys


def subsequence(needle, hay):
    it = iter(hay)
    return all(key in it for key in needle)


def check_identity(control, rows, dev, play, view, errors, notes, receipts):
    """Ordered identity of each stream against the rows an R4 control logs.

    Rigid, skin and hands digests cover the pose. R4 and the native path ask for
    bones at different moments, so where a digest differs and both receipts are
    given, every control draw must still be issued natively, in order.
    """
    def pick(source, tag):
        return [r[2:] for r in source.get(tag, []) if r[:2] == [str(dev), view]]

    live = [r[4:] for r in rows.get("LEVELIVE", []) if r[:4] == ["view", str(dev), str(play), view]]
    streams = [
        ("static", pick(control, "LEVELISSUE"), live, lambda r: r[:2], lambda n: n[4:6]),
        ("tree", pick(control, "LEVELTREEISSUE"), pick(rows, "LEVELTREE"), list, list),
        ("rigid", pick(control, "LEVELRIGIDISSUE"), pick(rows, "LEVELRIGIDKEY"), list, list),
        ("skin", pick(control, "LEVELSKINISSUE"), pick(rows, "LEVELSKIN"), list, lambda n: [n[0], n[3]]),
    ]
    if view == "main":
        streams.append(("hands", pick(control, "LEVELHANDSISSUE"), pick(rows, "LEVELHANDS"),
                        lambda r: r[:2], lambda n: [n[0], n[3]]))
    for name, expected, actual, r4_key, native_key in streams:
        if len(expected) != 1 or len(actual) != 1:
            errors.append(f"p{play} {view}: {name} identity rows missing")
        elif r4_key(expected[0]) != native_key(actual[0]):
            message = f"p{play} {view}: {name} identity R4 {r4_key(expected[0])} native {native_key(actual[0])}"
            if receipts is None or name not in ("rigid", "skin", "hands"):
                errors.append(message)
                continue
            paths = [root / f"f{play}" / f"{view}.{name}" for root in receipts]
            if not all(path.is_file() for path in paths):
                errors.append(message + " (receipt missing)")
                continue
            native_draws, control_draws = (draw_keys(path, name) for path in paths)
            if (len(native_draws) != int(native_key(actual[0])[0])
                    or len(control_draws) != int(r4_key(expected[0])[0])):
                errors.append(message + " (receipt does not match its log row)")
            elif not subsequence(control_draws, native_draws):
                missing = collections.Counter(control_draws) - collections.Counter(native_draws)
                errors.append(f"p{play} {view}: {name} control draws not issued in order natively: "
                              f"{sum(missing.values())} missing, objects {sorted({k[0] for k in missing})}")
            else:
                extra = collections.Counter(native_draws) - collections.Counter(control_draws)
                notes.append(f"p{play} {view}: {name} pose differs; all {len(control_draws)} control draws issued; "
                             f"{sum(extra.values())} native-only, objects {sorted({k[0] for k in extra})}")


def check(mapping, r4_text, run_log, dump, plays=PLAYS, control_text=None, control_dump=None, notes=None):
    """control_text holds the *ISSUE rows: default the R4 log, "" to skip identity."""
    errors, table = [], []
    notes = [] if notes is None else notes
    receipts = None if control_dump is None else (dump, control_dump)
    r4 = parse_r4(r4_text)
    control = parse_rows(r4_text if control_text is None else control_text)
    rows = parse_rows(run_log)
    # The S07 fault switch is for negatives only; no positive run may contain it,
    # whichever plays were sampled.
    faults = sum("R5HISTFAULT " in line for line in run_log.splitlines())
    if faults:
        errors.append(f"R5HISTFAULT: {faults} rows, PiP was written into main history")
    used = set()
    known = set(mapping["receipts_identity"]) | set(mapping["receipts_counted"])
    for play in plays:
        if play not in r4:
            errors.append(f"p{play}: no R4 pass inventory block")
            continue
        dev, all_keys = r4[play]
        directory = dump / f"f{play}"
        if not directory.is_dir():
            errors.append(f"p{play}: no native dump")
            continue
        used.update(all_keys)
        views = ["main"] + (["pip"] if any(k.startswith("pip:") and v for k, v in all_keys.items()) else [])
        native_pip = (directory / "pip.issued").is_file()
        if native_pip and "pip" not in views:
            errors.append(f"p{play}: native PiP view without R4 PiP draws")
        for view in views:
            keys = {(k[4:] if view == "pip" else k): v for k, v in all_keys.items()
                    if k.startswith("pip:") == (view == "pip")}
            check_view(mapping, keys, control, rows, directory, dev, play, view, errors, table,
                       control_text != "", notes, receipts)
        # Native to R4: every receipt must have a disposition.
        for path in directory.iterdir():
            if path.suffix in (".raw", ".txt"):
                continue
            view, _, rest = path.name.partition(".")
            if view not in views or f"main.{rest}" not in known:
                errors.append(f"p{play}: unknown native receipt {path.name}")
    names = {k.split("@")[0].split("/")[-1] for k in used}
    for name in mapping["zero"]:
        if used and name not in names:
            errors.append(f"zero-count scope {name} never appears in the R4 inventory")
    return errors, table


def check_view(mapping, keys, control, rows, directory, dev, play, view, errors, table, identity, notes, receipts):
    native = native_counts(rows, directory, dev, play, view, errors)
    if identity:
        check_identity(control, rows, dev, play, view, errors, notes, receipts)
    claimed = {}
    where = f"p{play} {view}"

    def claim(patterns, rule):
        total = 0
        for key, draws in keys.items():
            if key not in claimed and any(matches(key, p) for p in patterns):
                claimed[key] = rule
                total += draws
        return total

    for rule in mapping["counts"]:
        expected = claim(rule["r4"], rule["name"])
        values = {k: native.get(k) for k in rule["native"]}
        if any(v is None for v in values.values()):
            errors.append(f"{where}: {rule['name']}: native count unavailable (R4 {expected})")
            continue
        actual = sum(values[k] * scale for k, scale in rule["native"].items())
        # A draw the native path is known not to issue, stated by a profile overlay.
        unissued = mapping.get("unissued", {}).get(view, {}).get(rule["name"], {}).get("count", 0)
        table.append((play, view, rule["name"], expected, actual, unissued))
        if expected != actual + unissued:
            errors.append(f"{where}: {rule['name']}: R4 {expected} native {actual} known unissued {unissued}")
    for item in mapping["passes"]:
        expected = claim([item["r4"]], item["r4"])
        if expected:
            files = item.get("pip_files", item["files"]) if view == "pip" else item["files"]
            for name in files:
                path = directory / name.replace("main.", view + ".", 1)
                # An overlay may name an output that is legitimately all zero.
                blank_ok = f"{play}/{path.name}" in mapping.get("blank_ok", {})
                if not path.is_file() or not path.stat().st_size or not (blank_ok or any(path.read_bytes())):
                    errors.append(f"{where}: {item['r4']}: missing or blank {path.name}")
    for rule in mapping["nonzero"]:
        expected = claim(rule["r4"], rule["name"])
        actual = native.get(rule["native"])
        table.append((play, view, rule["name"], expected, actual, 0))
        if actual is None or bool(expected) != bool(actual):
            errors.append(f"{where}: {rule['name']}: R4 {expected} native {actual}")
    for item in mapping["exclusions"]:
        claim([item["r4"]], "excluded")
    for key, draws in keys.items():
        if key in claimed:
            continue
        name = key.split("@")[0].split("/")[-1]
        if draws:
            kind = "zero-count scope" if name in mapping["zero"] else "unmapped R4 scope"
            errors.append(f"{where}: {kind} {key} has {draws} draws")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--r4", type=Path, required=True, help="R4 game.log with R4PASS blocks")
    parser.add_argument("--run", type=Path, required=True, help="native run directory (game.log and l/)")
    parser.add_argument("--plays", default=",".join(map(str, PLAYS)))
    parser.add_argument("--map", type=Path, default=Path(__file__).with_name("map.json"))
    parser.add_argument("--table", action="store_true")
    parser.add_argument("--overlay", type=Path, help="profile overlay such as map_ga.json")
    parser.add_argument("--control", type=Path, help="R4 log with the *ISSUE identity rows; default --r4")
    parser.add_argument("--control-dump", type=Path, help="the --control run's l/ dir, for posed streams")
    parser.add_argument("--no-identity", action="store_true", help="counts only; never a full pass")
    args = parser.parse_args(argv)
    mapping = json.loads(args.map.read_text(encoding="utf-8"))
    if args.overlay:
        mapping.update(json.loads(args.overlay.read_text(encoding="utf-8")))
    control = "" if args.no_identity else args.control.read_text(errors="replace") if args.control else None
    notes = []
    errors, table = check(mapping, args.r4.read_text(errors="replace"),
                          (args.run / "game.log").read_text(errors="replace"), args.run / "l",
                          tuple(int(p) for p in args.plays.split(",")), control,
                          args.control_dump, notes)
    if args.table:
        for row in table:
            print(*row)
    for note in notes:
        print("NOTE", note)
    for error in errors:
        print("FAIL", error)
    if args.no_identity:
        print("identity: NOT CHECKED")
    print("coverage: PASS" if not errors else f"coverage: FAIL ({len(errors)})")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
