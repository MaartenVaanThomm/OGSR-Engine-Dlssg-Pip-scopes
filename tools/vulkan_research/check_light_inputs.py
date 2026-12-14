"""Verify N7 M1 lighting inputs on the full N6 hands Cordon pair (R4 vs Vulkan).

Author: Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5, T3 Code), 14 December
2026. CPU only. Run on a mirror; it modifies nothing.

N7 M1 C3 command-check correction by GLM 5.3 Flash (Z.ai), 14 December 2026,
derived from the engine ABI ogsr_engine/Include/vk_startup_options.h (pinned
b301f9c72): exactly one -immersion_reference, -immersion_sim and
-immersion_replay, a real -start switch, the renderer-specific dependency
closures, rejection of every switch the engine forbids duplicating and of
-skin_actor_route, and strict integer run.json exit and expected values.
Everything else, including the two reused tools, is unchanged.

This is a thin wrapper. It extends, and never edits, two existing tools that it
imports unchanged:

- tools/vulkan_research/check_hands_cordon.py (N6.3 hands chain; author
  MiMo-V2.6-Pro, completed and verified by Gemini 4 Hydrogen Medium, with all
  the earlier N3 to N6.2 credits that file preserves: GPT-6.3 Astra (Codex) for
  the N3 live chain, Gemini 4 Hydrogen Medium for the N5 wall-push chain,
  Mistral Large 4 for the N4.2 to N4.4 receipts, MiMo-V2.6-Pro for the N6.1 and
  N6.2 rigid and skin chains). Its verify() runs first, unchanged, on the same
  three arguments.
- tools/renderer_research/level_lighting/inputs.py (the strict N7 M1 lighting
  input validator; author DeepSeek V4.1 Flash (T3 Code)). Its analyze() runs
  unchanged on the same two game.log files and the same 16 hands plays.

The producer being checked is ogsr_engine/Layers/xrRenderPC_R4/vk_lighting_bridge.h
(first slice by Mistral Vibe, mistral-large-4-0, with the IGame_Persistent fix by
Gemini 4 Hydrogen Medium; N7.1 boot fixes and N7.2 sector boot alignment by
Claude Sonnet 5.5; DX12 contract and original by Qwen3.8-Max, OpenAI, T3 Code) and
docs/renderer/vulkan/N7.md (GPT-6.3 Astra (Codex)).

What this adds on top of the two reused tools, all derived only from the two
game.log files and the existing verifier's own report (no GPU, no game):

1. The hands verifier must pass on the pair (run unchanged), report the full
   2551 LEVELHANDS rows and 16 capture samples, and its logged game.log SHA-256
   must equal the bytes read here, so the lighting rows are bound to the very
   logs the N6 evidence verified.
2. inputs.py must report a valid pair for the 16 hands plays and plays 0..2550,
   and its counts and per-sample receipt digests must agree with the
   independent re-parse below.
3. An independent strict re-parse of both logs: CORDONLIVE and CORDONVP
   streams, every LEVELIVE view row, the marker family order, every
   LEVELLIGHT summary and every LEVELLIGHTDATA chunk (offsets, chunk sizes,
   total length 58 + 16 * count, FNV-1a64 of the words against the summary
   digest, receipt generation word, summary group counts, receipt view times
   projection against the view row VP).
4. Binding of each play view row to the N6 evidence of the same log: device
   frame, play, sector (also the pinned N5 sector sequence), 2560x1440 extent,
   draw count equal to CORDONLIVE draws, digest equal to the CORDONLIVE issued
   digest, VP bits equal to the CORDONVP words, one generation per run.
5. Marker order per view: LEVELIVE immediately before LEVELRIGID, then
   LEVELRIGIDKEY, LEVELSKIN, LEVELHANDS, then LEVELLIGHT directly after
   LEVELHANDS, then LEVELLIGHTDATA chunks on the 16 hands plays only.
6. The boot view per engine: exactly one LEVELIVE row with play UINT32_MAX,
   sector -1, main, immediately followed by one LEVELLIGHTBOOT row of the same
   device frame, first in the log and before the first CORDONLIVE record, VP
   finite with tail [3,7,11,15] exactly 0,0,0,1 (affine, not necessarily the
   identity), same extent and generation as every play view, and bit-identical
   across the two engines in every field (dev, extent, generation, draws,
   digest, VP).
7. Every play view row agrees across the pair in dev, play, sector, extent,
   generation, draw count, digest and VP bits; LEVELLIGHT summaries agree for
   all 2551 plays; the 16 receipts agree word for word.
8. No LEVELIVE, LEVELLIGHT, LEVELLIGHTBOOT, LEVELLIGHTDATA, LEVELSKIN,
   LEVELHANDS, LEVELRIGID or LEVELRIGIDKEY "error" row, no light projection
   diagnosis row, no marker text that is not at the start of its line.
9. Both CommandLine rows carry -level_hands, -level_light_inputs,
   -immersion_reference, -immersion_sim and -immersion_replay exactly once and
   a real -start switch; the R4 row carries the R4 dependency closure
   (-r4_live_world, -r4_surface, -r4_foliage, -r4_atmosphere, -r4_rigid,
   -r4_rigid_control, -r4_skin), the Vulkan row the Vulkan closure
   (-renderer_r5_vk, -vk_world, -vk_textures, -vk_surface, -vk_live,
   -vk_foliage, -vk_atmosphere, -vk_rigid, -vk_skin); -skin_actor_route and
   every duplicate the engine forbids are rejected; both rows replay
   cordon-hands.imr and everything that is not renderer specific is identical.
   When a run.json sits in a run folder it must record an actual integer exit 0
   and expected 0 (false or 0.0 fail), a restored install and the same
   arguments.

Scope: lighting inputs only. Nothing here reads shading, shadows, G-buffer
planes beyond what the hands verifier already checks, or deferred rendering.

The JSON report is strict (allow_nan=False) and pathless (no filesystem path in
any key or value). A failed check prints the same kind of strict pathless JSON
with ok=false and exits 1; usage errors exit 2; 0 means every check passed.

Usage:

    python -B check_light_inputs.py RAW_LEVEL_DIR R4_RUN VULKAN_RUN
"""

from pathlib import Path
import argparse
import hashlib
import importlib.util
import json
import math
import re
import sys

import check_atmosphere_cordon as atmo
import check_hands_cordon as hands
import check_live_cordon as live
import check_rigid_cordon as rigid
import check_walk_cordon as n5
from check_static_world import ROOT, require


def _load_inputs():
    """Load the unchanged tools/renderer_research/level_lighting/inputs.py under
    a private module name (the bare name 'inputs' is too generic to put on
    sys.path)."""
    path = ROOT / "tools/renderer_research/level_lighting/inputs.py"
    spec = importlib.util.spec_from_file_location("level_lighting_inputs_unchanged", path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


light = _load_inputs()

TOOL = "check_light_inputs"
AUTHOR = "Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5, T3 Code); command checks corrected by GLM 5.3 Flash (Z.ai)"
CONTRACT = "N7 M1 lighting inputs on the full N6 hands route"

U32_MAX = 0xFFFFFFFF
PLAYS = hands.FRAME_COUNT  # 2551 plays after ten flash frames
SAMPLES = tuple(hands.HANDS_SAMPLES)  # the 16 pinned hands plays
WIDTH, HEIGHT = hands.WIDTH, hands.HEIGHT
FIXTURE = "cordon-hands.imr"

CHUNK = light.CHUNK_WORDS
HEAD = light.HEAD_WORDS
PER_LIGHT = light.LIGHT_WORDS

UINT = r"(?:0|[1-9][0-9]*)"
HEX8 = r"[0-9a-f]{8}"
VIEW_RE = re.compile(
    rf"LEVELIVE view ({UINT}) ({UINT}) main (-1|{UINT}) ({UINT}) ({UINT}) ({UINT}) "
    rf"({UINT}) ([0-9a-f]{{16}}) ((?:{HEX8} ){{15}}{HEX8})")
LIGHT_RE = re.compile(rf"LEVELLIGHT ({UINT}) main ({UINT}) ({UINT}) ({UINT}) ([0-9a-f]{{16}})")
BOOT_RE = re.compile(rf"LEVELLIGHTBOOT ({UINT}) main")
DATA_RE = re.compile(rf"LEVELLIGHTDATA ({UINT}) main ({UINT})((?: {HEX8}){{1,{CHUNK}}})")
PLAIN_RE = re.compile(rf"(LEVELRIGIDKEY|LEVELRIGID|LEVELSKIN|LEVELHANDS) ({UINT}) main(?: .*)?")
COMMAND_RE = re.compile(r'CommandLine: \["[^"]*" (.*)\]')

# Rows owned by this checker or by the lighting producer: the first token of a
# line decides the family, and an "error" second token is a producer failure.
FAMILY = ("LEVELIVE", "LEVELRIGID", "LEVELRIGIDKEY", "LEVELSKIN", "LEVELHANDS",
          "LEVELLIGHT", "LEVELLIGHTDATA", "LEVELLIGHTBOOT")
ERROR_FAMILY = FAMILY
STREAM_HEADS = ("CORDONLIVE", "CORDONVP")
# Text that must start its line (the producers always log from column zero of
# the message); anywhere else it is a mangled or foreign line.
STRICT_START = ("LEVELIVE", "LEVELLIGHT", "CORDONLIVE", "CORDONVP")
BASE_KINDS = ("LEVELIVE", "LEVELRIGID", "LEVELRIGIDKEY", "LEVELSKIN", "LEVELHANDS", "LEVELLIGHT")
BOOT_KINDS = ("LEVELIVE", "LEVELLIGHTBOOT")

EVIDENCE_LIMITS = (
    "The identity projection of the boot view is not logged; only the affine view projection tail 0,0,0,1 and the "
    "bit identity of the boot row across both engines are observable.",
    "The boot view has no CORDONLIVE record, so its draw count and digest are compared across the two engines "
    "and for run consistency, not against an independent per view record.",
    "Generation is observable only in the view rows and in the sampled receipts, never in an unrelated marker.",
    "Identical input words prove the two runs logged the same lighting candidates; they do not prove shading, "
    "shadowing, submitted counts or image parity.",
    "Process exit code and install restoration are read from run.json only when that file is present.",
    "No validation counts, present counts or GPU state are read here; the hands verifier owns what it reads.",
)


def _u32(text, what):
    value = int(text)
    require(value <= U32_MAX, f"{what} exceeds uint32")
    return value


def _words(text):
    return tuple(text.split())


def _lines(text):
    return re.split(r"\r\n|\r|\n", text)


# ---------------------------------------------------------------------------
# Strict log scan.
# ---------------------------------------------------------------------------

def scan_log(text, label):
    """One strict pass over a game.log. Returns the CORDONLIVE and CORDONVP
    streams, the ordered family events, the CommandLine rows and the first
    CORDONLIVE line number. Anything malformed, any producer error row and any
    watched marker not at the start of its line rejects."""
    cordon, vps, events, commands = [], [], [], []
    first_cordon_line = None
    for number, raw in enumerate(_lines(text)):
        match = light.PREFIX_RE.match(raw)
        body = raw[match.end():] if match else raw
        tokens = body.split()
        head = tokens[0] if tokens else ""
        if "light projection diagnosis" in body:
            raise ValueError(f"{label}: producer projection diagnosis row at line {number}")
        if head in ERROR_FAMILY and len(tokens) > 1 and tokens[1] == "error":
            raise ValueError(f"{label}: {head} error row at line {number}")
        if head not in FAMILY + STREAM_HEADS:
            if any(name in body for name in STRICT_START):
                raise ValueError(f"{label}: marker not at the start of line {number}")
            if body.startswith("CommandLine: ["):
                commands.append(body)
            continue
        if head == "CORDONLIVE":
            row = live.RECORD.fullmatch(body)
            require(row, f"{label}: malformed CORDONLIVE row at line {number}")
            record = dict(zip(live.FIELDS, row.groups()))
            for key in ("play", "dev", "sector", "draws"):
                record[key] = _u32(record[key], f"{label}: CORDONLIVE {key}")
            cordon.append(record)
            if first_cordon_line is None:
                first_cordon_line = number
        elif head == "CORDONVP":
            row = atmo.VP_RE.fullmatch(body)
            require(row, f"{label}: malformed CORDONVP row at line {number}")
            vps.append(dict(dev=_u32(row.group(1), f"{label}: CORDONVP dev"),
                            words=_words(row.group(2))))
        elif head == "LEVELIVE":
            row = VIEW_RE.fullmatch(body)
            require(row, f"{label}: malformed LEVELIVE row at line {number}")
            dev, play, sector, generation, width, height, draws, digest, vp = row.groups()
            events.append(("LEVELIVE", number, dict(
                dev=_u32(dev, label), play=_u32(play, label), sector=int(sector),
                generation=_u32(generation, label), width=_u32(width, label),
                height=_u32(height, label), draws=_u32(draws, label), digest=digest,
                vp=_words(vp))))
        elif head == "LEVELLIGHT":
            row = LIGHT_RE.fullmatch(body)
            require(row, f"{label}: malformed LEVELLIGHT row at line {number}")
            dev, point, spot, shadowed, digest = row.groups()
            events.append(("LEVELLIGHT", number, dict(
                dev=_u32(dev, label), point=_u32(point, label), spot=_u32(spot, label),
                shadowed=_u32(shadowed, label), digest=digest)))
        elif head == "LEVELLIGHTBOOT":
            row = BOOT_RE.fullmatch(body)
            require(row, f"{label}: malformed LEVELLIGHTBOOT row at line {number}")
            events.append(("LEVELLIGHTBOOT", number, dict(dev=_u32(row.group(1), label))))
        elif head == "LEVELLIGHTDATA":
            row = DATA_RE.fullmatch(body)
            require(row, f"{label}: malformed LEVELLIGHTDATA row at line {number}")
            events.append(("LEVELLIGHTDATA", number, dict(
                dev=_u32(row.group(1), label), offset=_u32(row.group(2), label),
                words=tuple(int(word, 16) for word in row.group(3).split()))))
        else:
            row = PLAIN_RE.fullmatch(body)
            require(row and row.group(1) == head, f"{label}: malformed {head} row at line {number}")
            events.append((head, number, dict(dev=_u32(row.group(2), label))))
    return dict(cordon=cordon, vps=vps, events=events, commands=commands,
                first_cordon_line=first_cordon_line)


def _blocks(events, label):
    """Split the ordered family events into blocks, each opened by a LEVELIVE."""
    require(events and events[0][0] == "LEVELIVE",
            f"{label}: a lighting or hands row precedes the first LEVELIVE view row")
    blocks = []
    for event in events:
        if event[0] == "LEVELIVE":
            blocks.append([])
        blocks[-1].append(event)
    return blocks


def _view_tuple(row):
    return (row["dev"], row["play"], row["sector"], row["generation"], row["width"],
            row["height"], row["draws"], row["digest"], row["vp"])


def _vp_floats(words):
    return [light.u32_to_f32(int(word, 16)) for word in words]


# ---------------------------------------------------------------------------
# One run.
# ---------------------------------------------------------------------------

def check_run(scan, label, plays, samples, sector_fn):
    """Independent checks of one log. Returns the facts the pair comparison
    needs."""
    cordon, vps = scan["cordon"], scan["vps"]
    require(len(cordon) == plays and [c["play"] for c in cordon] == list(range(plays)),
            f"{label}: CORDONLIVE stream is not plays 0..{plays - 1}")
    require(len(vps) == plays and [v["dev"] for v in vps] == [c["dev"] for c in cordon],
            f"{label}: CORDONVP stream does not follow the CORDONLIVE devices")
    require(all(a["dev"] < b["dev"] for a, b in zip(cordon, cordon[1:])),
            f"{label}: CORDONLIVE devices are not strictly increasing")
    blocks = _blocks(scan["events"], label)
    require(len(blocks) == plays + 1,
            f"{label}: {len(blocks)} LEVELIVE views, expected one boot view and {plays} plays")

    # Boot view: LEVELIVE immediately followed by LEVELLIGHTBOOT, nothing else.
    boot_block = blocks[0]
    require(tuple(e[0] for e in boot_block) == BOOT_KINDS,
            f"{label}: the first view is not exactly LEVELIVE then LEVELLIGHTBOOT")
    boot = boot_block[0][2]
    require(boot_block[1][2]["dev"] == boot["dev"],
            f"{label}: LEVELLIGHTBOOT device {boot_block[1][2]['dev']} is not the boot view device")
    require(boot["play"] == U32_MAX and boot["sector"] == -1,
            f"{label}: boot view is not play UINT32_MAX with sector -1")
    require(boot["dev"] < cordon[0]["dev"] and boot["dev"] not in {c["dev"] for c in cordon},
            f"{label}: boot device {boot['dev']} is not before the first play device")
    require(scan["first_cordon_line"] is not None and boot_block[1][1] < scan["first_cordon_line"],
            f"{label}: boot rows do not precede the first CORDONLIVE record")
    boot_vp = boot["vp"]
    require(all(math.isfinite(value) for value in _vp_floats(boot_vp)),
            f"{label}: boot VP is not finite")
    require((boot_vp[3], boot_vp[7], boot_vp[11], boot_vp[15]) ==
            ("00000000", "00000000", "00000000", "3f800000"),
            f"{label}: boot VP tail [3,7,11,15] is not exactly 0,0,0,1 (VP not affine)")
    require(boot["draws"] > 0, f"{label}: boot view has no draws")

    generation = boot["generation"]
    require(generation >= 1, f"{label}: generation is zero")
    require((boot["width"], boot["height"]) == (WIDTH, HEIGHT), f"{label}: boot extent")

    views, summaries, receipts, data_rows = [], [], {}, 0
    for play, block in enumerate(blocks[1:]):
        sampled = play in samples
        view = block[0][2]
        where = f"{label}: play {play}"
        kinds = tuple(e[0] for e in block)
        head_kinds = kinds[:len(BASE_KINDS)]
        require(head_kinds == BASE_KINDS and all(k == "LEVELLIGHTDATA" for k in kinds[len(BASE_KINDS):]),
                f"{where}: marker order {list(kinds[:9])} is not LEVELIVE, LEVELRIGID, LEVELRIGIDKEY, "
                f"LEVELSKIN, LEVELHANDS, LEVELLIGHT then LEVELLIGHTDATA")
        record, vp_row = cordon[play], vps[play]
        require(view["dev"] == record["dev"] and view["play"] == play,
                f"{where}: LEVELIVE device {view['dev']} play {view['play']} do not match CORDONLIVE")
        require(0 <= view["sector"] < U32_MAX and view["sector"] == record["sector"]
                and view["sector"] == sector_fn(play),
                f"{where}: LEVELIVE sector {view['sector']} is not CORDONLIVE sector {record['sector']}")
        require((view["width"], view["height"]) == (WIDTH, HEIGHT), f"{where}: LEVELIVE extent")
        require(view["generation"] == generation, f"{where}: generation changed within the run")
        require(view["draws"] == record["draws"] and view["digest"] == record["issued"],
                f"{where}: LEVELIVE draws or digest differ from CORDONLIVE draws or issued")
        require(view["vp"] == vp_row["words"], f"{where}: LEVELIVE VP bits differ from CORDONVP")
        for kind, _line, payload in block:
            require(payload["dev"] == view["dev"], f"{where}: {kind} device differs from the view")
        summary = block[5][2]
        words = None
        chunks = [e for e in block if e[0] == "LEVELLIGHTDATA"]
        if sampled:
            require(chunks, f"{where}: sampled play has no LEVELLIGHTDATA")
            words = _assemble(chunks, summary, view, where)
            receipts[play] = words
            data_rows += len(chunks)
        else:
            require(not chunks, f"{where}: LEVELLIGHTDATA on a play outside the 16 hands plays")
        views.append(_view_tuple(view))
        summaries.append((summary["point"], summary["spot"], summary["shadowed"], summary["digest"]))
    return dict(boot=_view_tuple(boot), views=views, summaries=summaries, receipts=receipts,
                generation=generation, data_rows=data_rows, plays=plays)


def _assemble(chunks, summary, view, where):
    """Rebuild one receipt from its chunks and bind it to the summary row."""
    words = []
    for index, (_kind, _line, chunk) in enumerate(chunks):
        require(chunk["offset"] == len(words), f"{where}: LEVELLIGHTDATA offset {chunk['offset']} breaks the run")
        require(len(chunk["words"]) == CHUNK or index == len(chunks) - 1,
                f"{where}: a short LEVELLIGHTDATA chunk is not the last")
        words.extend(chunk["words"])
    require(len(words) >= HEAD, f"{where}: receipt shorter than the {HEAD} word header")
    count = words[1]
    require(count <= light.MAX_LIGHTS, f"{where}: receipt light count {count} exceeds the limit")
    require(len(words) == HEAD + PER_LIGHT * count,
            f"{where}: {len(words)} receipt words for count {count}")
    require(f"{light.fnv1a64_words(words):016x}" == summary["digest"],
            f"{where}: FNV-1a64 of the receipt words differs from the LEVELLIGHT digest")
    decoded = dict(point=0, spot=0, shadowed=0)
    for ordinal in range(count):
        kind, shadow = (words[HEAD + PER_LIGHT * ordinal + 12], words[HEAD + PER_LIGHT * ordinal + 13])
        decoded["shadowed" if shadow == 1 else "point" if kind == 1 else "spot"] += 1
    require(all(summary[name] == decoded[name] for name in decoded),
            f"{where}: LEVELLIGHT group counts differ from the groups decoded from the receipt")
    require(words[0] == view["generation"], f"{where}: receipt generation word differs from the view")
    _error, _ratio, bad = light.check_view_projection(
        words[2:18], words[18:34], [int(word, 16) for word in view["vp"]])
    require(not bad, f"{where}: receipt view times projection differs from the LEVELIVE VP")
    return tuple(words)


# ---------------------------------------------------------------------------
# Pair, command lines, run records.
# ---------------------------------------------------------------------------

def check_pair(run_r4, run_vk):
    """The two engines agree on every observable field."""
    require(run_r4["boot"] == run_vk["boot"],
            "boot views differ across the pair in dev, extent, generation, draws, digest or VP")
    require(run_r4["generation"] == run_vk["generation"], "generation differs across the pair")
    for play, (a, b) in enumerate(zip(run_r4["views"], run_vk["views"])):
        require(a == b, f"play {play}: LEVELIVE rows differ across the pair")
    for play, (a, b) in enumerate(zip(run_r4["summaries"], run_vk["summaries"])):
        require(a == b, f"play {play}: LEVELLIGHT summaries differ across the pair")
    require(sorted(run_r4["receipts"]) == sorted(run_vk["receipts"]),
            "sampled receipt plays differ across the pair")
    for play, words in run_r4["receipts"].items():
        require(words == run_vk["receipts"][play], f"play {play}: sampled receipts differ across the pair")


def _is_renderer_token(token):
    return token.startswith(("-r4_", "-vk_")) or token == "-renderer_r5_vk"


# The command grammar of vk_startup::Select (ogsr_engine/Include/
# vk_startup_options.h), which rejects anything else for -level_light_inputs
# runs: one -immersion_reference, -immersion_sim and -immersion_replay each,
# autoStart via -start behind -r4_live_world / -vk_world, the renderer
# dependency closures (R4: live world, surface, foliage, atmosphere, rigid,
# rigid control, skin; Vulkan: renderer, world, textures, surface, live,
# foliage, atmosphere, rigid, skin), no second copy of the switches the engine
# tracks as duplicates, and never -skin_actor_route. Argument order stays free
# and engine-tolerant repeats (-start, -nodlssg, -r4_live_world, -vk_live,
# -vk_world, -vk_textures, -vk_surface, -r4_surface, -vk_validation,
# -vk_controls, -r4_ordered) stay accepted.
EXACTLY_ONCE = ("-level_hands", "-level_light_inputs", "-immersion_reference", "-immersion_sim")
R4_DEPENDENCIES = ("-r4_live_world", "-r4_surface", "-r4_foliage", "-r4_atmosphere")
VK_DEPENDENCIES = ("-vk_world", "-vk_textures", "-vk_surface", "-vk_live", "-vk_foliage",
                   "-vk_atmosphere")
NO_DUPLICATE = ("-vk_foliage", "-r4_foliage", "-vk_atmosphere", "-r4_atmosphere",
                "-vk_rigid", "-r4_rigid", "-r4_rigid_control", "-vk_skin", "-r4_skin",
                "-level_ui", "-level_ui_exit_menu", "-level_ui_inventory", "-vk_replay_next")
POSE_CAMERAS = ("-world_doorway", "-world_indoor")


def command_tokens(scan, label):
    require(len(scan["commands"]) == 1, f"{label}: {len(scan['commands'])} CommandLine rows, expected one")
    match = COMMAND_RE.fullmatch(scan["commands"][0])
    require(match, f"{label}: unparsable CommandLine row")
    return match.group(1).split()


def check_commands(tokens_r4, tokens_vk):
    for label, tokens in (("r4", tokens_r4), ("vk", tokens_vk)):
        for flag in EXACTLY_ONCE:
            require(tokens.count(flag) == 1, f"{label}: {flag} is not present exactly once")
        at = tokens.index("-immersion_replay") + 1 if "-immersion_replay" in tokens else len(tokens)
        require(at < len(tokens) and re.split(r"[\\/]", tokens[at])[-1] == FIXTURE,
                f"{label}: replay fixture is not {FIXTURE}")
        require(tokens.count("-immersion_replay") == 1,
                f"{label}: -immersion_replay is not present exactly once")
        require("-start" in tokens, f"{label}: the real -start switch is missing")
        require(tokens.count("-skin_actor_route") == 0, f"{label}: -skin_actor_route is rejected")
        for flag in NO_DUPLICATE:
            require(tokens.count(flag) <= 1, f"{label}: {flag} is not present exactly once")
        require(sum(tokens.count(flag) for flag in POSE_CAMERAS) <= 1,
                f"{label}: choose only one diagnostic camera")
        renderer = "R4" if label == "r4" else "Vulkan"
        for flag in (R4_DEPENDENCIES if label == "r4" else VK_DEPENDENCIES):
            require(flag in tokens, f"{label}: {renderer} dependency {flag} missing")
    for flag in ("-r4_skin", "-r4_rigid", "-r4_rigid_control"):
        require(flag in tokens_r4, f"r4: hands control argument {flag} missing")
    require(not any(t.startswith("-vk_") or t == "-renderer_r5_vk" for t in tokens_r4),
            "r4: Vulkan arguments in the reference run")
    for flag in ("-renderer_r5_vk", "-vk_skin", "-vk_rigid"):
        require(flag in tokens_vk, f"vk: hands argument {flag} missing")
    require(not any(t.startswith("-r4_") for t in tokens_vk), "vk: R4 arguments in the Vulkan run")
    shared_r4 = [t for t in tokens_r4 if not _is_renderer_token(t)]
    shared_vk = [t for t in tokens_vk if not _is_renderer_token(t)]
    require(shared_r4 == shared_vk, "renderer independent arguments differ across the pair")


def _is_integer(value):
    """An actual JSON integer: the bool and float types are rejected."""
    return isinstance(value, int) and not isinstance(value, bool)


def check_run_record(folder, label, tokens):
    """Optional run.json written by the launcher. Returns True when checked."""
    path = Path(folder) / "run.json"
    if not path.is_file():
        return False
    record = json.loads(path.read_text(encoding="utf-8"))
    require(isinstance(record, dict) and _is_integer(record.get("exit")) and record["exit"] == 0
            and _is_integer(record.get("expected")) and record["expected"] == 0
            and record.get("restored") is True, f"{label}: run.json does not record a clean restored exit 0")
    require(isinstance(record.get("args"), str) and record["args"].split() == tokens,
            f"{label}: run.json arguments differ from the CommandLine row")
    return True


# ---------------------------------------------------------------------------
# Whole check.
# ---------------------------------------------------------------------------

def _read(folder, label):
    data = (Path(folder) / "game.log").read_bytes()
    return data, data.decode("utf-8", errors="replace")


def verify(raw, r4, vk, hands_verify=None, plays=PLAYS, samples=SAMPLES, sector_fn=None):
    """Run the unchanged hands verifier, the unchanged inputs validator and the
    independent binding checks; return the strict report."""
    sector_fn = sector_fn or n5.n5_sector
    samples = tuple(samples)
    try:
        hands_report = (hands_verify or hands.verify)(raw, r4, vk)
    except ValueError as error:
        raise ValueError(f"hands verifier: {error}") from error
    require(isinstance(hands_report, dict) and hands_report.get("ok") is True,
            "the hands verifier did not pass")
    require(hands_report.get("levelhands_rows") == plays and hands_report.get("capture_samples") == len(samples),
            "the hands evidence does not cover every play and every sample")

    raw_r4, text_r4 = _read(r4, "r4")
    raw_vk, text_vk = _read(vk, "vk")
    for label, data in (("r4", raw_r4), ("vk", raw_vk)):
        logged = hands_report.get("runs", {}).get(label, {}).get("log_sha256")
        require(logged == hashlib.sha256(data).hexdigest(),
                f"{label}: game.log is not the log the hands verifier checked")

    scan_r4, scan_vk = scan_log(text_r4, "r4"), scan_log(text_vk, "vk")
    tokens_r4, tokens_vk = command_tokens(scan_r4, "r4"), command_tokens(scan_vk, "vk")
    check_commands(tokens_r4, tokens_vk)
    records = (check_run_record(r4, "r4", tokens_r4), check_run_record(vk, "vk", tokens_vk))
    run_r4 = check_run(scan_r4, "r4", plays, samples, sector_fn)
    run_vk = check_run(scan_vk, "vk", plays, samples, sector_fn)
    check_pair(run_r4, run_vk)

    # inputs.py, unchanged: native = Vulkan, control = R4.
    inputs = light.analyze(Path(vk) / "game.log", Path(r4) / "game.log", list(samples), plays - 1)
    if inputs["failures"] or inputs["status"] != "valid":
        shown = "; ".join(f"{f['code']}: {f['detail']}" for f in inputs["failures"][:4])
        raise ValueError(f"inputs.py rejected the pair ({len(inputs['failures'])} failures): {shown}")
    pair = inputs["pair"]
    require(pair["active_views"] == plays and pair["summaries_matched"] == plays
            and pair["word_sets_compared"] == len(samples) and pair["word_sets_matched"] == len(samples)
            and not pair["mismatches"], "inputs.py pair counts do not cover every play and sample")
    require(inputs["boot"]["agreement"] is True, "inputs.py boot agreement is false")
    got = {s["play"]: s["digest"] for s in inputs["samples"]}
    want = {p: f"{light.fnv1a64_words(w):016x}" for p, w in run_r4["receipts"].items()}
    require(got == want, "inputs.py sample digests differ from the independent FNV-1a64")
    require(all(s["pair_summary"] is True and s["pair_words"] is True and s["ok"] for s in inputs["samples"]),
            "inputs.py reports an unpaired or failed sample")

    boot = run_r4["boot"]
    return dict(
        ok=True, tool=TOOL, author=AUTHOR, contract=CONTRACT,
        hands=dict(ok=True, plays=plays, levelhands_rows=hands_report["levelhands_rows"],
                   capture_samples=hands_report["capture_samples"],
                   log_sha256_bound={"r4": True, "vk": True}),
        inputs=dict(status=inputs["status"], active_views=pair["active_views"],
                    summaries_matched=pair["summaries_matched"],
                    word_sets_compared=pair["word_sets_compared"],
                    word_sets_matched=pair["word_sets_matched"],
                    requirements=inputs["requirements"],
                    samples=[dict(play=s["play"], device_frame=s["device_frame"], lights=s["lights"],
                                  groups=s["groups"], sun_active=s["sun_active"], digest=s["digest"],
                                  words=s["words"], chunks=s["chunks"]) for s in inputs["samples"]]),
        views=dict(plays=plays, sampled_plays=list(samples), generation=run_r4["generation"],
                   extent=[WIDTH, HEIGHT], draws_min=min(v[6] for v in run_r4["views"]),
                   draws_max=max(v[6] for v in run_r4["views"]),
                   data_rows={"r4": run_r4["data_rows"], "vk": run_vk["data_rows"]},
                   receipt_words=sum(len(w) for w in run_r4["receipts"].values()),
                   distinct_summaries=len(set(run_r4["summaries"]))),
        boot=dict(dev=boot[0], play=boot[1], sector=boot[2], generation=boot[3], extent=[boot[4], boot[5]],
                  draws=boot[6], digest=boot[7], vp_tail=[0, 0, 0, 1], identical_across_pair=True,
                  per_engine={"r4": 1, "vk": 1}),
        pairing=dict(level_hands=True, level_light_inputs=True, fixture=FIXTURE,
                     renderer_independent_arguments=len([t for t in tokens_r4 if not _is_renderer_token(t)]),
                     run_json_checked={"r4": records[0], "vk": records[1]}),
        evidence_limits=list(EVIDENCE_LIMITS),
        parity_claimed=False,
    )


def main(argv=None, hands_verify=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("raw", type=Path,
                        help="raw level dir (level, level.geom, level.geomx, pinned shaders.ltx)")
    parser.add_argument("r4", type=Path, help="R4 run folder (game.log, *.route.csv, world)")
    parser.add_argument("vk", type=Path, help="Vulkan run folder (game.log, *.route.csv, world)")
    args = parser.parse_args(argv)
    try:
        report = verify(args.raw, args.r4, args.vk, hands_verify=hands_verify)
        rigid.require_pathless(report)
        payload = json.dumps(report, indent=2, allow_nan=False)
    except Exception as exc:  # fail closed on any verifier or parser problem
        reason = str(exc) if isinstance(exc, (ValueError, OSError)) else f"unexpected {type(exc).__name__}"
        reason = rigid.scrub_paths(reason, args.raw, args.r4, args.vk)
        payload = json.dumps(dict(ok=False, error=reason), indent=2, allow_nan=False)
        try:
            rigid.require_pathless(json.loads(payload), "failure")
        except ValueError:
            payload = json.dumps(dict(ok=False, error="verification failed"), indent=2, allow_nan=False)
        print(payload)
        print(f"FAIL: {json.loads(payload)['error']}", file=sys.stderr)
        return 1
    print(payload)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
