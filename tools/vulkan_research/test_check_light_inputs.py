"""Synthetic positive and negative controls for check_light_inputs.py.

Author: Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5, T3 Code), 14 December
2026. CPU only. No private captures, no game, no GPU: every fixture is a
synthetic game.log pair written to a TemporaryDirectory. The hands verifier is
the only dependency replaced (by a stub that reports the real hands report
shape, with log hashes computed from the synthetic logs); inputs.py runs
unchanged on the synthetic logs.

Credits preserved from the tools under test: check_hands_cordon.py (MiMo-V2.6-Pro,
completed and verified by Gemini 4 Hydrogen Medium, earlier chains by GPT-6.3
Astra (Codex), Gemini 4 Hydrogen Medium, Mistral Large 4 and MiMo-V2.6-Pro),
inputs.py (DeepSeek V4.1 Flash, T3 Code) and the lighting producer
(Mistral Vibe, mistral-large-4-0; Gemini 4 Hydrogen Medium; Claude Sonnet 5.5;
contract by Qwen3.8-Max, OpenAI, T3 Code).

N7 M1 C3 command and JSON-type controls added by GLM 5.3 Flash (Z.ai), 14
December 2026: every missing or duplicate switch the engine rejects (the
coordinator's disagreement list), the real -start switch, the renderer
dependency closures, -skin_actor_route, engine-tolerant duplicate positives and
strict integer run.json exit and expected fields. All earlier tests and credits
stand unchanged.

Run from tools/vulkan_research:

    py -3.11 -B -m unittest test_check_light_inputs -v
"""

from pathlib import Path
import contextlib
import hashlib
import io
import json
import math
import re
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

import check_light_inputs as chk
import check_rigid_cordon as rigid
import check_walk_cordon as n5

light = chk.light

PREFIX = "[14.12.26 22:00:00.000] [1234] "
BOOT_DEV = 29
SMALL_PLAYS = 24
SMALL_SAMPLES = (2, 5, 9, 15, 20)
CMD_R4 = ("-nodlssg -r4_live_world -r4_surface -r4_ordered -immersion_sim -immersion_reference "
          "-immersion_replay immersion_replay\\cordon-hands.imr -start server(test/single/alife/load) "
          "client(localhost) -r4_foliage -r4_atmosphere -r4_rigid -r4_rigid_control -r4_skin "
          "-level_hands -level_light_inputs")
CMD_VK = ("-nodlssg -renderer_r5_vk -vk_validation -vk_controls -vk_world -vk_textures -vk_surface -vk_live "
          "-immersion_sim -immersion_reference -immersion_replay immersion_replay\\cordon-hands.imr "
          "-start server(test/single/alife/load) client(localhost) -vk_foliage -vk_atmosphere -vk_rigid "
          "-vk_skin -level_hands -level_light_inputs")


# ---------------------------------------------------------------------------
# Synthetic log builder.
# ---------------------------------------------------------------------------

def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


def bits(x):
    return struct.unpack("<I", struct.pack("<f", x))[0]


def hexw(values):
    return [f"{bits(v):08x}" for v in values]


def rot_view(angle, tx):
    c, s = math.cos(angle), math.sin(angle)
    return [f32(v) for v in (c, 0, -s, 0, 0, 1, 0, 0, s, 0, c, 0, tx, 1.5, -2.0, 1)]


PROJECTION = [f32(v) for v in (1.2, 0, 0, 0, 0, 2.1, 0, 0, 0, 0, 1.0003, 1, 0, 0, -0.3, 0)]
IDENTITY = [float(i == j) for i in range(4) for j in range(4)]


def product(view, projection):
    return [f32(sum(view[4 * i + k] * projection[4 * k + j] for k in range(4))) for i in range(4) for j in range(4)]


def view_of(play):
    return rot_view(0.3 + 0.001 * play, 0.01 * play)


def make_lights(play):
    """Sorted groups: shadowed spots, points (descending range), unshadowed spots."""
    rows = [(2, 1, 20.0), (2, 1, 10.0), (1, 0, 15.0), (1, 0, 5.0)]
    rows += [(1, 0, 4.0 - i) for i in range(play % 3)]
    rows += [(2, 0, 8.0)]
    words = []
    for ordinal, (kind, shadow, rng) in enumerate(rows):
        scaled = f32(0.95 * f32(rng))
        inv = f32(1.0 / f32(scaled * scaled))
        point = kind == 1
        words += hexw([1.0 * ordinal, 2.0, 3.0, inv])
        words += hexw([0.0, 0.0, 0.0] if point else [0.0, -1.0, 0.0])
        words += hexw([0.0 if point else 0.5, 0.6, 0.5, 0.4, 0.3])
        words += [f"{kind:08x}", f"{shadow:08x}"]
        words += hexw([rng, 1.0 if point else 0.75])
    groups = dict(shadowed=sum(1 for r in rows if r[1] == 1),
                  point=sum(1 for r in rows if r[1] == 0 and r[0] == 1),
                  spot=sum(1 for r in rows if r[1] == 0 and r[0] != 1))
    return [int(w, 16) for w in words], len(rows), groups


def receipt(play, generation, tweak=None):
    lights, count, groups = make_lights(play)
    head = [generation, count]
    head += [int(w, 16) for w in hexw(view_of(play))]
    head += [int(w, 16) for w in hexw(PROJECTION)]
    head += [int(w, 16) for w in hexw([0.1, 0.1, 0.1, 1.0, 0.2, 0.2, 0.3, 1.0, 1.0, 0.9, 0.8, 1.0,
                                       0.0, 1.0, 0.0, 0.0, 0.5, 0.5, 0.5, 1.0, 0.1, 0.0, 0.002])]
    head += [1]  # sunActive
    words = head + lights
    assert len(words) == chk.HEAD + chk.PER_LIGHT * count
    if tweak:
        words = tweak(play, words)
    return words, groups


def hash16(n):
    return f"{(0x1000000000 + n * 7919):016x}"


def build_log(engine, plays=SMALL_PLAYS, samples=SMALL_SAMPLES, sector_fn=lambda p: 15, generation=1,
              tweak=None):
    """One synthetic game.log (list of lines) in the real N7 hands grammar."""
    r4 = engine == "r4"
    out = [PREFIX + "noise before the command line",
           PREFIX + 'CommandLine: ["X:\\Fixture dir\\xrEngine.exe" ' + (CMD_R4 if r4 else CMD_VK) + "]"]
    boot_vp = hexw(rot_view(0.2, 0.0))
    out.append(PREFIX + f"LEVELIVE view {BOOT_DEV} {chk.U32_MAX} main -1 {generation} 2560 1440 47 "
               f"{hash16(999)} " + " ".join(boot_vp))
    out.append(PREFIX + f"LEVELLIGHTBOOT {BOOT_DEV} main")
    for play in range(plays):
        dev = 100 + play
        draws = 50 + play % 7
        digest = hash16(play)
        sector = sector_fn(play)
        vp = hexw(product(view_of(play), PROJECTION))
        out.append(PREFIX + f"CORDONLIVE play={play} dev={dev} sector={sector} sectors=17 "
                   f"traversal={hash16(1)} candidates={draws + 3} visible={hash16(2)} skipped=3 progressive=0 "
                   f"empty=0 lod={hash16(3)} draws={draws} issued={digest} invalid=0")
        out.append(PREFIX + f"CORDONVP {dev} main " + " ".join(vp))
        out.append(PREFIX + f"LEVELIVE view {dev} {play} main {sector} {generation} 2560 1440 {draws} "
                   f"{digest} " + " ".join(vp))
        out.append(PREFIX + f"LEVELRIGID {dev} main 5 2 3 0 2 {hash16(4)}")
        out.append(PREFIX + f"LEVELRIGIDKEY {dev} main 2 {hash16(5)}")
        out.append(PREFIX + f"LEVELSKIN {dev} main 3 3 {hash16(6)} {hash16(7)}")
        out.append(PREFIX + f"LEVELHANDS {dev} main 1 1 {hash16(8)} {hash16(9)} " + " ".join(vp))
        if play in samples:
            words, groups = receipt(play, generation, tweak)
            lights_digest = f"{light.fnv1a64_words(words):016x}"
        else:
            words, groups = None, make_lights(play)[2]
            lights_digest = hash16(100 + play)
        point, spot, shadowed = groups["point"], groups["spot"], groups["shadowed"]
        out.append(PREFIX + f"LEVELLIGHT {dev} main {point} {spot} {shadowed} {lights_digest}")
        if words is not None:
            for offset in range(0, len(words), chk.CHUNK):
                chunk = words[offset:offset + chk.CHUNK]
                out.append(PREFIX + f"LEVELLIGHTDATA {dev} main {offset} " + " ".join(f"{w:08x}" for w in chunk))
        if r4:
            out.append(PREFIX + f"LEVELRIGIDISSUE {dev} main 2 {hash16(10)}")
            out.append(PREFIX + f"LEVELSKINISSUE {dev} main 3 {hash16(11)}")
            out.append(PREFIX + f"LEVELHANDSISSUE {dev} main 1 {hash16(9)} " + " ".join(vp))
        out.append(PREFIX + f"LEVELTORCH {dev} 0 0 1 0")
    return out


# ---------------------------------------------------------------------------
# Mutation helpers (return a modified copy; the originals stay intact).
# ---------------------------------------------------------------------------

def find(lines, pattern, nth=0):
    hits = [i for i, line in enumerate(lines) if re.search(pattern, line)]
    return hits[nth]


def view_idx(lines, play):
    return find(lines, rf"LEVELIVE view {100 + play} {play} main ")


def kind_idx(lines, kind, play):
    return find(lines, rf"{kind} {100 + play} main")


FIELD = dict(vp0=-16, digest=-17, draws=-18, height=-19, width=-20, generation=-21, sector=-22,
             play=-24, dev=-25)


def set_field(lines, index, name, value):
    out = list(lines)
    tokens = out[index].split(" ")
    tokens[FIELD[name]] = str(value)
    out[index] = " ".join(tokens)
    return out


def replace_line(lines, index, new):
    out = list(lines)
    out[index] = new
    return out


def delete(lines, *indices):
    return [line for i, line in enumerate(lines) if i not in indices]


def swap(lines, a, b):
    out = list(lines)
    out[a], out[b] = out[b], out[a]
    return out


def insert_after(lines, index, new):
    return lines[:index + 1] + [new] + lines[index + 1:]


def edit_command(lines, old, new):
    return [line.replace(old, new) if "CommandLine" in line else line for line in lines]


class Fixture:
    """Two synthetic run folders plus the hands verifier stub."""

    def __init__(self, root, r4_lines, vk_lines, run_json=None):
        self.root = Path(root)
        self.raw = self.root / "raw"
        self.r4 = self.root / "r4"
        self.vk = self.root / "vk"
        for folder, lines in ((self.r4, r4_lines), (self.vk, vk_lines)):
            folder.mkdir()
            (folder / "game.log").write_bytes(("\n".join(lines) + "\n").encode("utf-8"))
        self.calls = []
        self.override = {}
        if run_json is not None:
            for folder, tokens in ((self.r4, CMD_R4), (self.vk, CMD_VK)):
                record = dict(exit=0, expected=0, restored=True, args=tokens)
                record.update(run_json.get(folder.name, {}))
                (folder / "run.json").write_text(json.dumps(record), encoding="utf-8")

    def stub(self, plays, samples):
        def hands_stub(raw, r4, vk):
            self.calls.append((raw, r4, vk))
            report = dict(ok=True, levelhands_rows=plays, capture_samples=len(samples),
                          runs={name: dict(log_sha256=hashlib.sha256((folder / "game.log").read_bytes()).hexdigest())
                                for name, folder in (("r4", r4), ("vk", vk))})
            report.update(self.override)
            return report
        return hands_stub

    def verify(self, plays=SMALL_PLAYS, samples=SMALL_SAMPLES, sector_fn=lambda p: 15):
        return chk.verify(self.raw, self.r4, self.vk, hands_verify=self.stub(plays, samples),
                          plays=plays, samples=samples, sector_fn=sector_fn)


class Case(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self.counter = 0

    def fixture(self, r4=None, vk=None, run_json=None, plays=SMALL_PLAYS, samples=SMALL_SAMPLES):
        self.counter += 1
        root = Path(self._tmp.name) / f"case{self.counter}"
        root.mkdir()
        r4 = r4 if r4 is not None else build_log("r4", plays, samples)
        vk = vk if vk is not None else build_log("vk", plays, samples)
        return Fixture(root, r4, vk, run_json)


# ---------------------------------------------------------------------------
# Positive controls.
# ---------------------------------------------------------------------------

class PositiveTests(Case):
    def test_small_pair_passes_and_report_is_strict_and_pathless(self):
        fx = self.fixture()
        report = fx.verify()
        self.assertTrue(report["ok"])
        self.assertEqual(fx.calls, [(fx.raw, fx.r4, fx.vk)])
        text = json.dumps(report, allow_nan=False)
        json.loads(text, parse_constant=lambda name: self.fail(name))
        rigid.require_pathless(report)
        self.assertEqual(report["inputs"]["status"], "valid")
        self.assertEqual(report["inputs"]["summaries_matched"], SMALL_PLAYS)
        self.assertEqual(report["inputs"]["word_sets_matched"], len(SMALL_SAMPLES))
        self.assertEqual(report["hands"]["capture_samples"], len(SMALL_SAMPLES))
        self.assertEqual(report["boot"]["dev"], BOOT_DEV)
        self.assertEqual(report["boot"]["sector"], -1)
        self.assertEqual(report["boot"]["vp_tail"], [0, 0, 0, 1])
        self.assertEqual(report["views"]["data_rows"]["r4"], report["views"]["data_rows"]["vk"])
        self.assertFalse(report["parity_claimed"])
        self.assertEqual(report["author"], chk.AUTHOR)
        self.assertIn("Claude Sonnet 5.5", report["author"])

    def test_boot_vp_is_affine_not_identity(self):
        vp = hexw(rot_view(0.2, 0.0))
        self.assertNotEqual(vp, hexw(IDENTITY))
        self.assertEqual((vp[3], vp[7], vp[11], vp[15]), ("00000000", "00000000", "00000000", "3f800000"))
        self.fixture().verify()

    def test_unchanged_dependencies_are_used_with_the_expected_arguments(self):
        fx = self.fixture()
        with mock.patch.object(light, "analyze", wraps=light.analyze) as analyze:
            fx.verify()
        (native, control, frames, last), _ = analyze.call_args
        self.assertEqual((native, control), (fx.vk / "game.log", fx.r4 / "game.log"))
        self.assertEqual((frames, last), (list(SMALL_SAMPLES), SMALL_PLAYS - 1))
        self.assertTrue(str(light.__file__).replace("\\", "/").endswith("level_lighting/inputs.py"))
        self.assertIs(chk.hands.verify.__module__, "check_hands_cordon")

    def test_full_default_profile_2551_plays_16_samples(self):
        r4 = build_log("r4", chk.PLAYS, chk.SAMPLES, sector_fn=n5.n5_sector)
        vk = build_log("vk", chk.PLAYS, chk.SAMPLES, sector_fn=n5.n5_sector)
        fx = self.fixture(r4, vk)
        report = chk.verify(fx.raw, fx.r4, fx.vk, hands_verify=fx.stub(chk.PLAYS, chk.SAMPLES))
        self.assertEqual(report["views"]["plays"], 2551)
        self.assertEqual(len(report["inputs"]["samples"]), 16)
        self.assertEqual(report["inputs"]["summaries_matched"], 2551)

    def test_run_json_checked_when_present(self):
        fx = self.fixture(run_json={})
        self.assertEqual(fx.verify()["pairing"]["run_json_checked"], {"r4": True, "vk": True})
        self.assertEqual(self.fixture().verify()["pairing"]["run_json_checked"], {"r4": False, "vk": False})

    def test_crlf_logs_are_accepted(self):
        fx = self.fixture()
        for folder in (fx.r4, fx.vk):
            data = (folder / "game.log").read_bytes().replace(b"\n", b"\r\n")
            (folder / "game.log").write_bytes(data)
        self.assertTrue(fx.verify()["ok"])


# ---------------------------------------------------------------------------
# Negative controls: corruptions applied to BOTH logs, so the cross-run
# comparison stays equal and only the independent binding can catch them.
# ---------------------------------------------------------------------------

def m_vp(lines):
    return set_field(lines, view_idx(lines, 4), "vp0", "3f800001")


def m_sector(lines):
    return set_field(lines, view_idx(lines, 4), "sector", 4)


def m_sector_unknown(lines):
    return set_field(lines, view_idx(lines, 4), "sector", -1)


def m_draws(lines):
    return set_field(lines, view_idx(lines, 4), "draws", 999)


def m_digest(lines):
    return set_field(lines, view_idx(lines, 4), "digest", "ffffffffffffffff")


def m_dev(lines):
    return set_field(lines, view_idx(lines, 4), "dev", 5000)


def m_play(lines):
    return set_field(lines, view_idx(lines, 4), "play", 7)


def m_extent_all(lines):
    for i, line in enumerate(lines):
        if "LEVELIVE view" in line:
            lines = set_field(lines, i, "width", 1920)
            lines = set_field(lines, i, "height", 1080)
    return lines


def m_generation_one_play(lines):
    return set_field(lines, view_idx(lines, 6), "generation", 2)


def m_generation_everywhere(lines):
    for i, line in enumerate(lines):
        if "LEVELIVE view" in line:
            lines = set_field(lines, i, "generation", 2)
    return lines


def m_generation_zero(lines):
    for i, line in enumerate(lines):
        if "LEVELIVE view" in line:
            lines = set_field(lines, i, "generation", 0)
    return lines


def boot_idx(lines):
    return find(lines, rf"LEVELIVE view {BOOT_DEV} {chk.U32_MAX} main")


def m_boot_removed(lines):
    i = boot_idx(lines)
    return delete(lines, i, i + 1)


def m_boot_marker_removed(lines):
    return delete(lines, boot_idx(lines) + 1)


def m_boot_view_removed(lines):
    return delete(lines, boot_idx(lines))


def m_boot_sector(lines):
    return set_field(lines, boot_idx(lines), "sector", 15)


def m_boot_play(lines):
    return set_field(lines, boot_idx(lines), "play", 0)


def m_boot_marker_dev(lines):
    i = boot_idx(lines) + 1
    return replace_line(lines, i, PREFIX + f"LEVELLIGHTBOOT {BOOT_DEV + 1} main")


def m_boot_vp_tail(lines):
    i = boot_idx(lines)
    tokens = lines[i].split(" ")
    tokens[-1] = "3f000000"
    return replace_line(lines, i, " ".join(tokens))


def m_boot_vp_nan(lines):
    return set_field(lines, boot_idx(lines), "vp0", "7fc00000")


def m_boot_dev_late(lines):
    i = boot_idx(lines)
    lines = set_field(lines, i, "dev", 9999)
    return replace_line(lines, i + 1, PREFIX + "LEVELLIGHTBOOT 9999 main")


def m_boot_generation(lines):
    return set_field(lines, boot_idx(lines), "generation", 2)


def m_boot_duplicate(lines):
    i = boot_idx(lines)
    at = view_idx(lines, 3) - 1
    return lines[:at] + lines[i:i + 2] + lines[at:]


def m_boot_after_cordon(lines):
    i = boot_idx(lines)
    pair = lines[i:i + 2]
    rest = delete(lines, i, i + 1)
    at = find(rest, "CORDONLIVE play=0 ")
    return rest[:at + 1] + pair + rest[at + 1:]


def m_boot_extent(lines):
    return set_field(lines, boot_idx(lines), "width", 1920)


def m_view_after_rigid(lines):
    i = view_idx(lines, 5)
    return swap(lines, i, i + 1)


def m_light_before_hands(lines):
    i = kind_idx(lines, "LEVELLIGHT", 5)
    return swap(lines, i, i - 1)


def m_light_missing(lines):
    return delete(lines, kind_idx(lines, "LEVELLIGHT", 5))


def m_rigid_missing(lines):
    return delete(lines, kind_idx(lines, "LEVELRIGID", 5))


def m_hands_missing(lines):
    return delete(lines, kind_idx(lines, "LEVELHANDS", 5))


def m_hands_dev(lines):
    i = kind_idx(lines, "LEVELHANDS", 5)
    return replace_line(lines, i, lines[i].replace(" 105 main", " 106 main", 1))


def m_data_unsampled(lines):
    i = kind_idx(lines, "LEVELLIGHT", 6)
    return insert_after(lines, i, PREFIX + "LEVELLIGHTDATA 106 main 0 00000001")


def m_data_missing(lines):
    idx = [i for i, line in enumerate(lines) if f"LEVELLIGHTDATA {100 + 9} main" in line]
    return delete(lines, *idx)


def m_data_word(lines):
    i = find(lines, f"LEVELLIGHTDATA {100 + 9} main 32 ")
    tokens = lines[i].split(" ")
    tokens[-1] = "3f8ccccd" if tokens[-1] != "3f8ccccd" else "3f8ccccc"
    return replace_line(lines, i, " ".join(tokens))


def m_data_offset(lines):
    i = find(lines, f"LEVELLIGHTDATA {100 + 9} main 32 ")
    return replace_line(lines, i, lines[i].replace(" main 32 ", " main 48 ", 1))


def m_data_short_middle(lines):
    i = find(lines, f"LEVELLIGHTDATA {100 + 9} main 16 ")
    return replace_line(lines, i, lines[i].rsplit(" ", 1)[0])


def m_data_truncated(lines):
    idx = [i for i, line in enumerate(lines) if f"LEVELLIGHTDATA {100 + 9} main" in line]
    return delete(lines, idx[-1])


def m_summary_digest(lines):
    i = kind_idx(lines, "LEVELLIGHT", 9)
    tokens = lines[i].split(" ")
    tokens[-1] = "0123456789abcdef"
    return replace_line(lines, i, " ".join(tokens))


def m_summary_groups(lines):
    i = kind_idx(lines, "LEVELLIGHT", 9)
    tokens = lines[i].split(" ")
    tokens[-4], tokens[-3] = tokens[-3], tokens[-4]
    return replace_line(lines, i, " ".join(tokens))


def m_error_light(lines):
    return insert_after(lines, view_idx(lines, 3), PREFIX + "LEVELLIGHT error light_prepare_failed")


def m_error_view(lines):
    return insert_after(lines, view_idx(lines, 3), PREFIX + "LEVELIVE error producer_failed")


def m_error_boot(lines):
    return insert_after(lines, view_idx(lines, 3), PREFIX + "LEVELLIGHTBOOT error light_boot_missing")


def m_error_data(lines):
    return insert_after(lines, view_idx(lines, 3), PREFIX + "LEVELLIGHTDATA error x")


def m_diagnosis(lines):
    return insert_after(lines, boot_idx(lines), PREFIX + "! R5VK light projection diagnosis dev=29 token=x")


def m_embedded_marker(lines):
    i = kind_idx(lines, "LEVELLIGHT", 5)
    return replace_line(lines, i, lines[i].replace("LEVELLIGHT", "x LEVELLIGHT", 1))


def m_pip_view(lines):
    i = view_idx(lines, 5)
    return replace_line(lines, i, lines[i].replace(" main ", " pip ", 1))


def m_leading_zero(lines):
    i = view_idx(lines, 5)
    return replace_line(lines, i, lines[i].replace("LEVELIVE view 105", "LEVELIVE view 0105", 1))


def m_uppercase_digest(lines):
    i = view_idx(lines, 5)
    tokens = lines[i].split(" ")
    tokens[-17] = tokens[-17].upper().replace("0", "A")
    return replace_line(lines, i, " ".join(tokens))


def m_drop_last_play(lines):
    last = SMALL_PLAYS - 1
    idx = [i for i, line in enumerate(lines)
           if re.search(rf"(?:dev=|[A-Z]+ ){100 + last}(?: |$)", line) or f"play={last} " in line]
    return delete(lines, *idx)


def m_duplicate_play(lines):
    i = view_idx(lines, 8)
    j = view_idx(lines, 9) - 3  # up to the CORDONLIVE/CORDONVP lines of play 9
    return lines[:j] + lines[i:j] + lines[j:]


def m_two_commands(lines):
    return insert_after(lines, 1, lines[1])


def m_light_flag_missing(lines):
    return [line.replace(" -level_light_inputs", "") if "CommandLine" in line else line for line in lines]


def m_hands_flag_missing(lines):
    return [line.replace(" -level_hands", "") if "CommandLine" in line else line for line in lines]


def m_flag_twice(lines):
    return [line[:-1] + " -level_light_inputs]" if "CommandLine" in line else line for line in lines]


def m_fixture(lines):
    return [line.replace("cordon-hands.imr", "other.imr") if "CommandLine" in line else line for line in lines]


def m_no_replay(lines):
    return [re.sub(r" -immersion_replay \S+", "", line) if "CommandLine" in line else line for line in lines]


def m_command_gone(lines):
    return [line for line in lines if "CommandLine" not in line]


BOTH_SIDES = [
    ("view vp differs from CORDONVP", m_vp, r"play 4: LEVELIVE VP bits differ from CORDONVP"),
    ("view sector differs from CORDONLIVE", m_sector, r"play 4: LEVELIVE sector 4"),
    ("view sector unknown on a play", m_sector_unknown, r"play 4: LEVELIVE sector -1"),
    ("view draws differ from CORDONLIVE", m_draws, r"play 4: LEVELIVE draws or digest"),
    ("view digest differs from CORDONLIVE", m_digest, r"play 4: LEVELIVE draws or digest"),
    ("view device differs from CORDONLIVE", m_dev, r"play 4: LEVELIVE device 5000"),
    ("view play differs from CORDONLIVE", m_play, r"play 4: LEVELIVE device 104 play 7"),
    ("extent is not 2560x1440 everywhere", m_extent_all, r"extent"),
    ("generation changes inside the run", m_generation_one_play, r"play 6: generation changed"),
    ("generation 2 everywhere breaks the receipt word", m_generation_everywhere, r"receipt generation word"),
    ("generation zero everywhere", m_generation_zero, r"generation is zero"),
    ("boot pair removed", m_boot_removed, r"LEVELIVE views"),
    ("boot marker removed", m_boot_marker_removed, r"first view is not exactly"),
    ("boot view row removed", m_boot_view_removed, r"first view is not exactly|LEVELIVE views|precedes the first LEVELIVE"),
    ("boot sector is not -1", m_boot_sector, r"boot view is not play UINT32_MAX"),
    ("boot play is not UINT32_MAX", m_boot_play, r"boot view is not play UINT32_MAX"),
    ("boot marker device differs", m_boot_marker_dev, r"LEVELLIGHTBOOT device"),
    ("boot VP tail is not 0,0,0,1", m_boot_vp_tail, r"VP not affine"),
    ("boot VP is not finite", m_boot_vp_nan, r"boot VP is not finite"),
    ("boot device after the first play", m_boot_dev_late, r"not before the first play device"),
    ("boot generation differs from the plays", m_boot_generation, r"generation changed"),
    ("second boot pair", m_boot_duplicate, r"LEVELIVE views"),
    ("boot rows after the first CORDONLIVE", m_boot_after_cordon, r"precede the first CORDONLIVE"),
    ("boot extent is not 2560x1440", m_boot_extent, r"boot extent"),
    ("LEVELIVE after LEVELRIGID", m_view_after_rigid, r"marker order|precedes the first LEVELIVE"),
    ("LEVELLIGHT before LEVELHANDS", m_light_before_hands, r"play 5: marker order"),
    ("LEVELLIGHT missing", m_light_missing, r"play 5: marker order"),
    ("LEVELRIGID missing", m_rigid_missing, r"play 5: marker order"),
    ("LEVELHANDS missing", m_hands_missing, r"play 5: marker order"),
    ("LEVELHANDS device differs from the view", m_hands_dev, r"play 5: LEVELHANDS device"),
    ("LEVELLIGHTDATA outside the 16 hands plays", m_data_unsampled, r"outside the 16 hands plays"),
    ("LEVELLIGHTDATA missing on a sample", m_data_missing, r"play 9: sampled play has no LEVELLIGHTDATA"),
    ("receipt word changed (FNV)", m_data_word, r"FNV-1a64"),
    ("receipt chunk offset gap", m_data_offset, r"offset"),
    ("short chunk in the middle", m_data_short_middle, r"short|offset"),
    ("receipt truncated", m_data_truncated, r"receipt words for count|FNV|offset"),
    ("summary digest wrong on a sample", m_summary_digest, r"FNV-1a64"),
    ("summary group counts wrong on a sample", m_summary_groups, r"group counts"),
    ("LEVELLIGHT error row", m_error_light, r"LEVELLIGHT error row"),
    ("LEVELIVE error row", m_error_view, r"LEVELIVE error row"),
    ("LEVELLIGHTBOOT error row", m_error_boot, r"LEVELLIGHTBOOT error row"),
    ("LEVELLIGHTDATA error row", m_error_data, r"LEVELLIGHTDATA error row"),
    ("projection diagnosis row", m_diagnosis, r"projection diagnosis"),
    ("marker not at line start", m_embedded_marker, r"not at the start of line"),
    ("pip view row", m_pip_view, r"malformed LEVELIVE"),
    ("leading zero device", m_leading_zero, r"malformed LEVELIVE"),
    ("uppercase digest", m_uppercase_digest, r"malformed LEVELIVE"),
    ("last play missing", m_drop_last_play, r"CORDONLIVE stream is not plays"),
    ("duplicated play block", m_duplicate_play, r"CORDONLIVE stream|LEVELIVE views|increasing"),
    ("two CommandLine rows", m_two_commands, r"2 CommandLine rows"),
    ("-level_light_inputs missing", m_light_flag_missing, r"-level_light_inputs is not present exactly once"),
    ("-level_hands missing", m_hands_flag_missing, r"-level_hands is not present exactly once"),
    ("-level_light_inputs twice", m_flag_twice, r"-level_light_inputs is not present exactly once"),
    ("replay fixture differs", m_fixture, r"replay fixture is not cordon-hands.imr"),
    ("no replay argument", m_no_replay, r"replay fixture is not"),
    ("CommandLine missing", m_command_gone, r"0 CommandLine rows"),
]


class BothSidesTests(Case):
    def test_each_corruption_on_both_logs_is_rejected(self):
        base_r4, base_vk = build_log("r4"), build_log("vk")
        for name, mutate, pattern in BOTH_SIDES:
            with self.subTest(name):
                fx = self.fixture(mutate(base_r4), mutate(base_vk))
                with self.assertRaisesRegex(ValueError, pattern):
                    fx.verify()

    def test_each_corruption_on_one_log_only_is_rejected(self):
        base_r4, base_vk = build_log("r4"), build_log("vk")
        for name, mutate, _pattern in BOTH_SIDES:
            for side in ("r4", "vk"):
                with self.subTest(f"{name} ({side} only)"):
                    fx = self.fixture(mutate(base_r4) if side == "r4" else base_r4,
                                      mutate(base_vk) if side == "vk" else base_vk)
                    with self.assertRaises(ValueError):
                        fx.verify()

    def test_the_unmutated_baseline_still_passes(self):
        self.assertTrue(self.fixture().verify()["ok"])


class PairTests(Case):
    """One engine differs while each log alone stays self consistent."""

    def test_unsampled_summary_differs_across_the_pair(self):
        vk = build_log("vk")
        i = kind_idx(vk, "LEVELLIGHT", 4)
        tokens = vk[i].split(" ")
        tokens[-1] = "0123456789abcdef"
        with self.assertRaisesRegex(ValueError, r"play 4: LEVELLIGHT summaries differ across the pair"):
            self.fixture(vk=replace_line(vk, i, " ".join(tokens))).verify()

    def test_boot_draws_differ_across_the_pair(self):
        vk = set_field(build_log("vk"), boot_idx(build_log("vk")), "draws", 48)
        with self.assertRaisesRegex(ValueError, r"boot views differ across the pair"):
            self.fixture(vk=vk).verify()

    def test_boot_device_differs_across_the_pair(self):
        vk = build_log("vk")
        i = boot_idx(vk)
        vk = set_field(vk, i, "dev", 30)
        vk = replace_line(vk, i + 1, PREFIX + "LEVELLIGHTBOOT 30 main")
        with self.assertRaisesRegex(ValueError, r"boot views differ across the pair"):
            self.fixture(vk=vk).verify()

    def test_boot_vp_differs_across_the_pair_but_stays_affine(self):
        vk = set_field(build_log("vk"), boot_idx(build_log("vk")), "vp0", "3f7a0000")
        with self.assertRaisesRegex(ValueError, r"boot views differ across the pair"):
            self.fixture(vk=vk).verify()

    def test_boot_only_in_one_engine(self):
        vk = m_boot_removed(build_log("vk"))
        with self.assertRaises(ValueError):
            self.fixture(vk=vk).verify()

    def test_sampled_receipt_differs_across_the_pair_with_consistent_digest(self):
        def tweak(play, words):
            return words[:-1] + [words[-1] ^ 1] if play == 9 else words

        vk = build_log("vk", tweak=tweak)
        with self.assertRaises(ValueError):
            self.fixture(vk=vk).verify()

    def test_view_row_differs_across_the_pair_via_matching_cordon_rows(self):
        # The CORDONLIVE and CORDONVP rows are changed together with the view
        # row, so only the pair comparison can see it.
        def mutate(lines):
            lines = set_field(lines, view_idx(lines, 4), "draws", 77)
            i = find(lines, "CORDONLIVE play=4 ")
            lines = replace_line(lines, i, re.sub(r"draws=\d+", "draws=77", lines[i]))
            return lines

        with self.assertRaisesRegex(ValueError, r"play 4: LEVELIVE rows differ across the pair"):
            self.fixture(vk=mutate(build_log("vk"))).verify()

    def test_receipt_with_valid_digest_but_invalid_stream_is_rejected_by_inputs(self):
        def tweak(play, words):
            if play == 9:
                words = list(words)
                words[57] = 2  # illegal sunActive, FNV recomputed by the builder
            return words

        r4, vk = build_log("r4", tweak=tweak), build_log("vk", tweak=tweak)
        with self.assertRaisesRegex(ValueError, r"inputs.py rejected the pair.*illegal_sun_active"):
            self.fixture(r4, vk).verify()

    def test_receipt_projection_not_matching_the_view_vp_is_rejected(self):
        def tweak(play, words):
            if play == 9:
                words = list(words)
                words[18] = bits(1.25)  # projection[0] changed, FNV consistent
            return words

        r4, vk = build_log("r4", tweak=tweak), build_log("vk", tweak=tweak)
        with self.assertRaisesRegex(ValueError, r"view times projection differs from the LEVELIVE VP"):
            self.fixture(r4, vk).verify()

    def test_command_line_pairing_rules(self):
        base = build_log("r4"), build_log("vk")

        def edit(lines, old, new):
            return [line.replace(old, new) if "CommandLine" in line else line for line in lines]

        cases = [
            ("r4 control argument missing", edit(base[0], " -r4_rigid_control", ""), base[1],
             r"hands control argument -r4_rigid_control missing"),
            ("vk hands argument missing", base[0], edit(base[1], " -vk_skin", ""),
             r"hands argument -vk_skin missing"),
            ("vulkan argument in the reference", edit(base[0], "-nodlssg", "-nodlssg -vk_world"), base[1],
             r"Vulkan arguments in the reference"),
            ("r4 argument in the vulkan run", base[0], edit(base[1], "-nodlssg", "-nodlssg -r4_skin"),
             r"R4 arguments in the Vulkan run"),
            ("renderer independent argument differs", base[0],
             edit(base[1], "-immersion_sim", "-immersion_sim -extra"),
             r"renderer independent arguments differ"),
        ]
        for name, r4, vk, pattern in cases:
            with self.subTest(name):
                with self.assertRaisesRegex(ValueError, pattern):
                    self.fixture(r4, vk).verify()


class EngineCommandTests(Case):
    """The corrected command rules must mirror vk_startup::Select. Every
    mutation the coordinator's engine cross-check rejected
    (n7/check-command/disagreement.json) must be rejected here, applied to the
    sides that own the flag exactly like compare.py applies it."""

    ENGINE_MUTATIONS = (
        ("missing", "-immersion_reference"), ("duplicate", "-immersion_reference"),
        ("duplicate", "-immersion_replay"), ("missing", "-immersion_sim"),
        ("duplicate", "-immersion_sim"), ("missing", "-r4_atmosphere"),
        ("duplicate", "-r4_atmosphere"), ("missing", "-r4_foliage"),
        ("duplicate", "-r4_foliage"), ("missing", "-r4_live_world"),
        ("duplicate", "-r4_rigid"), ("duplicate", "-r4_rigid_control"),
        ("duplicate", "-r4_skin"), ("missing", "-r4_surface"), ("missing", "-start"),
        ("missing", "-vk_atmosphere"), ("duplicate", "-vk_atmosphere"),
        ("missing", "-vk_foliage"), ("duplicate", "-vk_foliage"), ("missing", "-vk_live"),
        ("duplicate", "-vk_rigid"), ("duplicate", "-vk_skin"), ("missing", "-vk_surface"),
        ("missing", "-vk_textures"), ("missing", "-vk_world"),
    )

    @staticmethod
    def mutate_command(text, change, flag):
        tokens = [t for t in text.split() if not (change == "missing" and t == flag)]
        if change == "duplicate":
            tokens.append(flag)
        return " ".join(tokens)

    def both_sides(self, change, flag):
        # A flag neither command owns is shared, so duplicating it duplicates
        # it on both sides; a renderer-owned flag never leaks into the sibling.
        shared = flag not in CMD_R4.split() and flag not in CMD_VK.split()

        def one(text):
            if flag in text.split():
                return self.mutate_command(text, change, flag)
            return text + f" {flag} {flag}" if change == "duplicate" and shared else text
        return (edit_command(build_log("r4"), CMD_R4, one(CMD_R4)),
                edit_command(build_log("vk"), CMD_VK, one(CMD_VK)))

    def test_every_engine_rejected_mutation_is_rejected(self):
        for change, flag in self.ENGINE_MUTATIONS:
            with self.subTest(f"{change} {flag}"):
                r4, vk = self.both_sides(change, flag)
                with self.assertRaises(ValueError):
                    self.fixture(r4, vk).verify()

    def test_engine_tolerant_duplicates_still_pass(self):
        # The engine treats a repeated -start, -nodlssg, -r4_live_world,
        # -vk_live or -vk_surface as harmless; the checker must stay that lenient.
        for flag in ("-start", "-nodlssg", "-r4_live_world", "-vk_live", "-vk_surface"):
            with self.subTest(flag):
                r4, vk = self.both_sides("duplicate", flag)
                self.assertTrue(self.fixture(r4, vk).verify()["ok"])

    def test_real_start_switch_is_required(self):
        # Only the literal -start of the pinned run commands counts.
        with self.assertRaisesRegex(ValueError, r"the real -start switch is missing"):
            self.fixture(*self.both_sides("missing", "-start")).verify()
        r4 = edit_command(build_log("r4"), "-start", "-load")
        vk = edit_command(build_log("vk"), "-start", "-load")
        with self.assertRaisesRegex(ValueError, r"the real -start switch is missing"):
            self.fixture(r4, vk).verify()

    def test_immersion_requests_are_required_exactly_once(self):
        for flag in ("-immersion_reference", "-immersion_sim"):
            with self.subTest(flag):
                with self.assertRaisesRegex(ValueError, rf"{flag} is not present exactly once"):
                    self.fixture(*self.both_sides("missing", flag)).verify()
        with self.assertRaisesRegex(ValueError, r"-immersion_replay is not present exactly once"):
            self.fixture(*self.both_sides("duplicate", "-immersion_replay")).verify()

    def test_renderer_dependency_closures_are_required(self):
        for flag, side in (("-r4_live_world", "r4"), ("-r4_surface", "r4"), ("-r4_foliage", "r4"),
                           ("-r4_atmosphere", "r4"), ("-vk_world", "vk"), ("-vk_textures", "vk"),
                           ("-vk_surface", "vk"), ("-vk_live", "vk"), ("-vk_foliage", "vk"),
                           ("-vk_atmosphere", "vk")):
            with self.subTest(flag):
                r4, vk = self.both_sides("missing", flag)
                renderer = "R4" if side == "r4" else "Vulkan"
                with self.assertRaisesRegex(ValueError, rf"{side}: {renderer} dependency {flag} missing"):
                    self.fixture(r4, vk).verify()

    def test_duplicate_switches_the_engine_forbids_are_rejected(self):
        for flag in ("-r4_foliage", "-r4_atmosphere", "-r4_rigid", "-r4_rigid_control", "-r4_skin",
                     "-vk_foliage", "-vk_atmosphere", "-vk_rigid", "-vk_skin", "-level_hands",
                     "-level_light_inputs", "-immersion_reference", "-immersion_sim",
                     "-immersion_replay", "-level_ui", "-level_ui_exit_menu",
                     "-level_ui_inventory", "-vk_replay_next"):
            with self.subTest(flag):
                r4, vk = self.both_sides("duplicate", flag)
                with self.assertRaisesRegex(ValueError, rf"{flag} is not present exactly once"):
                    self.fixture(r4, vk).verify()

    def test_skin_actor_route_is_rejected(self):
        r4 = edit_command(build_log("r4"), " -r4_skin", " -r4_skin -skin_actor_route")
        vk = edit_command(build_log("vk"), " -vk_skin", " -vk_skin -skin_actor_route")
        with self.assertRaisesRegex(ValueError, r"-skin_actor_route is rejected"):
            self.fixture(r4, vk).verify()

    def test_two_diagnostic_cameras_are_rejected(self):
        r4 = edit_command(build_log("r4"), " -start ", " -world_doorway -world_indoor -start ")
        vk = edit_command(build_log("vk"), " -start ", " -world_doorway -world_indoor -start ")
        with self.assertRaisesRegex(ValueError, r"choose only one diagnostic camera"):
            self.fixture(r4, vk).verify()


class RunRecordJsonTypesTests(Case):
    """run.json stays optional, but exit and expected must be actual JSON
    integers once a record exists: false and 0.0 are different types."""

    TYPE_CORRUPTIONS = (
        ("exit false", dict(exit=False)), ("exit 0.0", dict(exit=0.0)),
        ("expected false", dict(expected=False)), ("expected 0.0", dict(expected=0.0)),
        ("exit string", dict(exit="0")), ("exit null", dict(exit=None)),
        ("expected null", dict(expected=None)), ("restored one", dict(restored=1)),
        ("restored float", dict(restored=1.0)), ("args not a string", dict(args=None)),
    )

    def test_false_and_float_exit_or_expected_are_rejected(self):
        for name, change in self.TYPE_CORRUPTIONS:
            for sides in ({"vk": change}, {"r4": change}, {"r4": dict(change), "vk": dict(change)}):
                with self.subTest(f"{name} ({sorted(sides)})"):
                    with self.assertRaises(ValueError):
                        self.fixture(run_json=sides).verify()

    def test_matching_corruption_on_both_sides_is_rejected(self):
        fx = self.fixture(run_json={"r4": dict(exit=False), "vk": dict(exit=0.0)})
        with self.assertRaisesRegex(ValueError, r"run.json does not record a clean restored exit 0"):
            fx.verify()

    def test_clean_integer_record_still_passes(self):
        fx = self.fixture(run_json={})
        self.assertEqual(fx.verify()["pairing"]["run_json_checked"], {"r4": True, "vk": True})


class HandsBindingTests(Case):
    def test_hands_verifier_failure_propagates(self):
        fx = self.fixture()

        def failing(raw, r4, vk):
            raise ValueError("hands chain broken")

        with self.assertRaisesRegex(ValueError, "hands chain broken"):
            chk.verify(fx.raw, fx.r4, fx.vk, hands_verify=failing, plays=SMALL_PLAYS, samples=SMALL_SAMPLES,
                       sector_fn=lambda p: 15)

    def test_hands_report_must_pass_and_cover_everything(self):
        cases = [("not ok", dict(ok=False), r"did not pass"),
                 ("short rows", dict(levelhands_rows=SMALL_PLAYS - 1), r"does not cover"),
                 ("short samples", dict(capture_samples=len(SMALL_SAMPLES) - 1), r"does not cover"),
                 ("wrong r4 hash", dict(runs=dict(r4=dict(log_sha256="0" * 64),
                                                  vk=dict(log_sha256="0" * 64))), r"not the log the hands verifier"),
                 ("no runs", dict(runs={}), r"not the log the hands verifier")]
        for name, override, pattern in cases:
            with self.subTest(name):
                fx = self.fixture()
                fx.override = override
                with self.assertRaisesRegex(ValueError, pattern):
                    fx.verify()

    def test_log_changed_after_the_hands_verifier_ran_is_rejected(self):
        fx = self.fixture()
        frozen = fx.stub(SMALL_PLAYS, SMALL_SAMPLES)(fx.raw, fx.r4, fx.vk)
        with (fx.vk / "game.log").open("ab") as handle:
            handle.write(b"appended after verification\n")
        with self.assertRaisesRegex(ValueError, r"vk: game.log is not the log the hands verifier checked"):
            chk.verify(fx.raw, fx.r4, fx.vk, hands_verify=lambda *a: frozen, plays=SMALL_PLAYS,
                       samples=SMALL_SAMPLES, sector_fn=lambda p: 15)

    def test_sampled_set_must_be_the_hands_set(self):
        fx = self.fixture()
        with self.assertRaisesRegex(ValueError, r"outside the 16 hands plays"):
            fx.verify(samples=SMALL_SAMPLES[:-1])

    def test_pinned_sector_sequence_is_enforced(self):
        # Log, CORDONLIVE and LEVELIVE all say sector 4 from play 10, the N5
        # sequence (pretend) says 15.
        def sector_fn(p):
            return 15 if p < 10 else 4

        r4 = build_log("r4", sector_fn=sector_fn)
        vk = build_log("vk", sector_fn=sector_fn)
        fx = self.fixture(r4, vk)
        self.assertTrue(fx.verify(sector_fn=sector_fn)["ok"])
        with self.assertRaisesRegex(ValueError, r"sector 4"):
            fx.verify()

    def test_run_json_corruptions(self):
        cases = [("nonzero exit", dict(exit=1)), ("not restored", dict(restored=False)),
                 ("unexpected code", dict(expected=3)), ("args differ", dict(args=CMD_VK + " -extra"))]
        for name, change in cases:
            with self.subTest(name):
                fx = self.fixture(run_json={"vk": change})
                with self.assertRaises(ValueError):
                    fx.verify()


class CliTests(Case):
    def run_main(self, fx, **kwargs):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = chk.main([str(fx.raw), str(fx.r4), str(fx.vk)], **kwargs)
        return code, out.getvalue(), err.getvalue()

    def strict(self, text):
        return json.loads(text, parse_constant=lambda name: self.fail(f"non-finite {name}"))

    def test_success_prints_strict_pathless_json_and_returns_zero(self):
        fx = self.fixture()
        stub = fx.stub(chk.PLAYS, chk.SAMPLES)
        r4 = build_log("r4", chk.PLAYS, chk.SAMPLES, sector_fn=n5.n5_sector)
        vk = build_log("vk", chk.PLAYS, chk.SAMPLES, sector_fn=n5.n5_sector)
        fx = self.fixture(r4, vk)
        code, out, _err = self.run_main(fx, hands_verify=fx.stub(chk.PLAYS, chk.SAMPLES))
        self.assertEqual(code, 0)
        report = self.strict(out)
        self.assertTrue(report["ok"])
        rigid.require_pathless(report)
        for secret in (str(fx.root), fx.root.name, "Fixture dir", "xrEngine"):
            self.assertNotIn(secret, out)
        self.assertIsNotNone(stub)

    def test_failure_prints_strict_pathless_json_and_returns_one(self):
        fx = self.fixture()

        def failing(raw, r4, vk):
            raise ValueError(f"cannot read {r4 / 'game.log'} and {vk} next to {fx.raw}")

        code, out, err = self.run_main(fx, hands_verify=failing)
        self.assertEqual(code, 1)
        report = self.strict(out)
        self.assertFalse(report["ok"])
        for text in (out, err):
            self.assertNotIn(str(fx.root), text)
            self.assertNotIn(fx.root.name, text)
        rigid.require_pathless(report)

    def test_unexpected_exception_still_fails_closed_with_json(self):
        fx = self.fixture()

        def broken(raw, r4, vk):
            raise KeyError("runs")

        code, out, _err = self.run_main(fx, hands_verify=broken)
        self.assertEqual(code, 1)
        self.assertEqual(self.strict(out), {"ok": False, "error": "unexpected KeyError"})

    def test_nan_in_a_report_cannot_be_printed(self):
        fx = self.fixture()
        with mock.patch.object(chk, "verify", return_value={"ok": True, "x": float("nan")}):
            code, out, _err = self.run_main(fx)
        self.assertEqual(code, 1)
        self.assertFalse(self.strict(out)["ok"])

    def test_report_with_a_path_is_refused(self):
        fx = self.fixture()
        with mock.patch.object(chk, "verify", return_value={"ok": True, "where": "X:\\private\\run"}):
            code, out, _err = self.run_main(fx)
        self.assertEqual(code, 1)
        self.assertNotIn("private", out)

    def test_usage_error_exits_two(self):
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as raised:
            chk.main([])
        self.assertEqual(raised.exception.code, 2)

    def test_subprocess_cli_failure_is_strict_pathless_json_exit_one(self):
        root = Path(self._tmp.name) / "cli"
        for name in ("raw", "r4", "vk"):
            (root / name).mkdir(parents=True)
        script = Path(chk.__file__).resolve()
        done = subprocess.run([sys.executable, "-B", str(script), str(root / "raw"), str(root / "r4"),
                               str(root / "vk")], capture_output=True, text=True, cwd=str(script.parent))
        self.assertEqual(done.returncode, 1)
        report = self.strict(done.stdout)
        self.assertFalse(report["ok"])
        for text in (done.stdout, done.stderr):
            self.assertNotIn(str(root), text)
            self.assertNotIn(root.name, text)

    def test_subprocess_cli_usage_error_exits_two(self):
        script = Path(chk.__file__).resolve()
        done = subprocess.run([sys.executable, "-B", str(script), "only-one"], capture_output=True, text=True,
                              cwd=str(script.parent))
        self.assertEqual(done.returncode, 2)


if __name__ == "__main__":
    unittest.main()
