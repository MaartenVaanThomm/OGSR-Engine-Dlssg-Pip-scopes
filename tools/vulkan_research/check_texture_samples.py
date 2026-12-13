#!/usr/bin/env python3
"""Validate VKMIP explicit-LOD texture-sample rows in an engine log.

Author: glm-5.3-flash (Z.AI GLM). CPU only, Python 3.11 standard library.
No GPU, game, WARP, benchmark or window-focus involvement; no test lock
required (see $HOME/.t3/projects/t3-setup/test-lock/README.md).

Usage:
    python -B check_texture_samples.py <engine.log>

The log may carry timestamps and unrelated noise. Every physical line
containing "VKMIP" is selected; the first "VKMIP" occurrence starts the
marker, at most one marker is counted per line, and any prefix before it
is ignored. If the text from that marker to the end of the line does not
match the exact row grammar -- because the marker is malformed, duplicated
or followed by a second marker on the same line -- the check fails closed.
Exactly 12 rows must appear, in nested order: fmt=rgba8 then fmt=srgb,
inside each format lod=0,1,2, inside each lod tap=0,1. Each row must match
the exact marker grammar:

    VKMIP fmt=rgba8 lod=0 tap=0 r=0.12345678 g=0.12345678 b=0.12345678 a=0.12345678

with each component a decimal or scientific-notation float. lod= and tap=
are canonical bounded ASCII decimals: ASCII [0-9] digits only, no leading
zeroes, at most three digits (0-999); every numeric field rejects non-ASCII
digits.

Expected values come from a 4x4 RGBA8 source texture with a full mip chain,
sampled with an explicit LOD, edge width W = 4 >> lod. Texel bytes (x, y
zero based):

    r = 32 + 48*lod + 16*x
    g = 64 + 32*lod + 16*y
    b = 192 - 32*lod - 8*x
    a = 224 - 24*lod - 8*y

    tap 0 samples the texel centre   uv = (0.5/W, 0.5/W)        -> texel (0, 0)
    tap 1 samples the wrapped corner uv = (-0.5/W, 1+(W-0.5)/W) -> texel (W-1, W-1)

fmt=rgba8 rows are linear: every channel is byte/255. fmt=srgb rows are
hardware-decoded: R,G,B pass through the standard sRGB decode curve, alpha
stays linear. Absolute tolerance: 0.002 for sRGB RGB components only,
0.00001 for everything else.

Fails closed on malformed, partial, duplicated, reordered, wrong-mip, wrap,
transfer, alpha, non-finite or unexpected rows. Prints one JSON result
object on stdout; exit code 0 = pass, 1 = fail.
"""

import json
import math
import re
import sys

MODEL_BYLINE = "glm-5.3-flash"

BASE_WIDTH = 4
MIP_LODS = (0, 1, 2)
TAPS = (0, 1)
FORMATS = ("rgba8", "srgb")  # nested row order: fmt, then lod, then tap
EXPECTED_KEYS = tuple((f, l, t) for f in FORMATS for l in MIP_LODS for t in TAPS)
EXPECTED_KEY_SET = frozenset(EXPECTED_KEYS)

TOL_DEFAULT = 0.00001
TOL_SRGB_RGB = 0.002

_NUM = r"(?i:[+-]?(?:nan|inf(?:inity)?))|[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?"
_ROW_RE = re.compile(
    r"VKMIP fmt=(rgba8|srgb)"
    r" lod=(0|[1-9][0-9]{0,2})"
    r" tap=(0|[1-9][0-9]{0,2})"
    r" r=(" + _NUM + r") g=(" + _NUM + r") b=(" + _NUM + r") a=(" + _NUM + r")",
    re.ASCII,
)


def srgb_decode(c):
    """Standard sRGB decode curve (what sRGB hardware applies to R,G,B)."""
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def srgb_encode(c):
    return 12.92 * c if c <= 0.0031308 else 1.055 * c ** (1.0 / 2.4) - 0.055


def mip_width(lod):
    return BASE_WIDTH >> lod


def texel_bytes(lod, x, y):
    """RGBA8 bytes of texel (x, y) in mip lod of the 4x4 source."""
    return (
        32 + 48 * lod + 16 * x,
        64 + 32 * lod + 16 * y,
        192 - 32 * lod - 8 * x,
        224 - 24 * lod - 8 * y,
    )


def tap_texel(lod, tap):
    """Texel addressed by each tap under wrap addressing at mip lod."""
    w = mip_width(lod)
    if tap == 0:
        return (0, 0)          # uv (0.5/W, 0.5/W): first texel centre
    if tap == 1:
        return (w - 1, w - 1)  # uv (-0.5/W, 1+(W-0.5)/W) wraps to the last centre
    raise ValueError(f"unknown tap {tap!r}")


def expected_rgba(fmt, lod, tap):
    """Expected sampled RGBA in [0,1] for a row, hardware semantics applied."""
    x, y = tap_texel(lod, tap)
    r8, g8, b8, a8 = texel_bytes(lod, x, y)
    lin = (r8 / 255.0, g8 / 255.0, b8 / 255.0, a8 / 255.0)
    if fmt == "rgba8":
        return lin
    return (srgb_decode(lin[0]), srgb_decode(lin[1]), srgb_decode(lin[2]), lin[3])


def _alt_transfer_rgba(fmt, lod, tap):
    """Expected values had the row carried the opposite transfer handling."""
    x, y = tap_texel(lod, tap)
    r8, g8, b8, a8 = texel_bytes(lod, x, y)
    lin = (r8 / 255.0, g8 / 255.0, b8 / 255.0, a8 / 255.0)
    if fmt == "rgba8":
        return (srgb_decode(lin[0]), srgb_decode(lin[1]), srgb_decode(lin[2]), lin[3])
    return lin


def _close(a, b, tol):
    return abs(a - b) <= tol


def _rgb_matches(obs_rgb, exp_rgb, tol):
    return all(_close(o, e, tol) for o, e in zip(obs_rgb, exp_rgb))


def classify_rgb(fmt, lod, tap, obs):
    """Return (kind, detail) when RGB is out of tolerance, else None."""
    tol = TOL_SRGB_RGB if fmt == "srgb" else TOL_DEFAULT
    exp = expected_rgba(fmt, lod, tap)
    if _rgb_matches(obs[:3], exp[:3], tol):
        return None
    for l in MIP_LODS:
        for t in TAPS:
            if (l, t) == (lod, tap):
                continue
            if _rgb_matches(obs[:3], expected_rgba(fmt, l, t)[:3], tol):
                if tap == 1 and t == 0 and l == lod:
                    return "wrap", f"RGB matches lod={l} tap={t} texel: wrap addressing wrong"
                return "wrong_mip", f"RGB matches lod={l} tap={t} texel: wrong mip level sampled"
    if _rgb_matches(obs[:3], _alt_transfer_rgba(fmt, lod, tap)[:3], tol):
        return "transfer", "RGB matches the raw bytes (missing/extra sRGB transfer) on the expected texel"
    if fmt == "rgba8":
        inv = tuple(srgb_encode(o) for o in obs[:3])
        if _rgb_matches(inv, exp[:3], TOL_DEFAULT):
            return "transfer", "RGB looks sRGB-decoded inside a linear rgba8 row"
    return "value", "RGB out of tolerance and matches no expected texel/transfer hypothesis"


def classify_alpha(fmt, lod, tap, obs):
    """Alpha must be linear byte/255 for both formats."""
    exp = expected_rgba(fmt, lod, tap)[3]
    if _close(obs[3], exp, TOL_DEFAULT):
        return None
    x, y = tap_texel(lod, tap)
    a8 = texel_bytes(lod, x, y)[3]
    if _close(obs[3], srgb_decode(a8 / 255.0), TOL_DEFAULT):
        return "alpha", "alpha matches the sRGB-decoded value: alpha must stay linear"
    return "alpha", "alpha out of tolerance (expected linear byte/255)"


def _err(kind, detail, line=0, row=None, key=None):
    entry = {"kind": kind, "line": line, "detail": detail}
    if row is not None:
        entry["row"] = row
    if key is not None:
        entry["key"] = f"fmt={key[0]} lod={key[1]} tap={key[2]}"
    return entry


def _order_alignment(observed, expected):
    """LCS alignment of observed row keys onto the required nested order."""
    m, n = len(observed), len(expected)
    table = [[0] * (n + 1) for _ in range(m + 1)]
    for i in range(m - 1, -1, -1):
        for j in range(n - 1, -1, -1):
            if observed[i] == expected[j]:
                table[i][j] = table[i + 1][j + 1] + 1
            else:
                table[i][j] = max(table[i + 1][j], table[i][j + 1])
    pairs = []
    i = j = 0
    while i < m and j < n:
        if observed[i] == expected[j]:
            pairs.append((i, j))
            i += 1
            j += 1
        elif table[i + 1][j] >= table[i][j + 1]:
            i += 1
        else:
            j += 1
    return pairs


def parse_rows(text):
    """Select VKMIP rows and enforce grammar, count, order.

    One marker maximum per physical line: the first "VKMIP" occurrence
    starts the row and the text from there to end of line must match the
    full row grammar. A malformed, duplicated or second marker on the
    line fails closed instead of falling through to a later marker.
    """
    rows = []
    errors = []
    seen = set()
    for lineno, line in enumerate(text.splitlines(), 1):
        start = line.find("VKMIP")
        if start < 0:
            continue
        m = _ROW_RE.fullmatch(line[start:].strip())
        if m is None:
            errors.append(_err(
                "malformed",
                f"VKMIP line does not match the row grammar: {line.strip()[:100]!r}",
                line=lineno,
            ))
            continue
        key = (m.group(1), int(m.group(2)), int(m.group(3)))
        values = tuple(float(m.group(i)) for i in (4, 5, 6, 7))
        if not all(math.isfinite(v) for v in values):
            errors.append(_err("nonfinite", "row contains a NaN/Inf component", line=lineno, key=key))
            continue
        if key not in EXPECTED_KEY_SET:
            errors.append(_err("unexpected", "row key is outside the required fmt/lod/tap set", line=lineno, key=key))
            continue
        index = len(rows)
        if index >= len(EXPECTED_KEYS):
            errors.append(_err("unexpected", "more than 12 VKMIP rows", line=lineno, key=key))
            continue
        if key in seen:
            errors.append(_err("duplicated", "row key appears more than once", line=lineno, key=key, row=index))
            continue
        seen.add(key)
        rows.append({"line": lineno, "row": index, "key": key, "values": values})
    # Only rows that genuinely break the nested sequence report as reordered;
    # a dropped row shifts the suffix but must surface as partial alone.
    aligned = _order_alignment([r["key"] for r in rows], EXPECTED_KEYS)
    if len(aligned) < len(rows):
        in_order = {i for i, _ in aligned}
        for i, r in enumerate(rows):
            if i not in in_order:
                errors.append(_err(
                    "reordered",
                    "row breaks the required nested order fmt=rgba8/srgb, lod=0,1,2, tap=0,1",
                    line=r["line"],
                    key=r["key"],
                    row=r["row"],
                ))
    if len(rows) < len(EXPECTED_KEYS):
        missing = [k for k in EXPECTED_KEYS if k not in seen]
        pretty = ", ".join(f"fmt={k[0]} lod={k[1]} tap={k[2]}" for k in missing)
        errors.append(_err(
            "partial",
            f"only {len(rows)} of {len(EXPECTED_KEYS)} rows present; missing: {pretty}",
        ))
    return rows, errors


def check_values(rows):
    errors = []
    for r in rows:
        fmt, lod, tap = r["key"]
        obs = r["values"]
        alpha = classify_alpha(fmt, lod, tap, obs)
        if alpha is not None:
            errors.append(_err(alpha[0], alpha[1], line=r["line"], row=r["row"], key=r["key"]))
        rgb = classify_rgb(fmt, lod, tap, obs)
        if rgb is not None:
            errors.append(_err(rgb[0], rgb[1], line=r["line"], row=r["row"], key=r["key"]))
    return errors


def check(path):
    """Validate the VKMIP rows of the log at *path*.

    Importable entry point: returns the JSON result dict with "status"
    ("pass"/"fail"), "exit_code" (0/1), "rows_found", "errors" and more.
    """
    result = {
        "byline": MODEL_BYLINE,
        "status": "fail",
        "exit_code": 1,
        "rows_expected": len(EXPECTED_KEYS),
        "rows_found": 0,
        "tolerances": {"srgb_rgb": TOL_SRGB_RGB, "default": TOL_DEFAULT},
        "errors": [],
    }
    try:
        with open(path, "r", encoding="utf-8") as fh:
            text = fh.read()
    except OSError as exc:
        result["errors"].append(_err("io_error", f"cannot read log: {exc}"))
        return result
    except UnicodeDecodeError as exc:
        result["errors"].append(_err("malformed", f"log is not decodable UTF-8 text: {exc}"))
        return result
    # Fail closed: the CLI contract is strict JSON with rc 1 for any
    # malformed log, so no parse path may escape as a traceback.
    try:
        rows, errors = parse_rows(text)
    except Exception as exc:
        result["errors"].append(_err("malformed", f"row parsing failed unexpectedly: {exc!r}"))
        return result
    result["rows_found"] = len(rows)
    errors.extend(check_values(rows))
    result["errors"] = errors
    if not errors and len(rows) == len(EXPECTED_KEYS):
        result["status"] = "pass"
        result["exit_code"] = 0
    return result


def main(argv):
    if len(argv) != 2:
        print("usage: python -B check_texture_samples.py <engine.log>", file=sys.stderr)
        return 2
    result = check(argv[1])
    print(json.dumps(result, indent=2))
    return result["exit_code"]


if __name__ == "__main__":
    sys.exit(main(sys.argv))
