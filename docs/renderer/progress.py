"""Build the GitHub tracker from the Markdown checklist. GPT-6.3 Astra (Codex)."""
import argparse
import re
from html import escape
from pathlib import Path

HERE = Path(__file__).resolve().parent
PHASES = ("0", "1A", "1B", "2", "3", "4", "4B", "5")
LEVEL_PHASES = tuple(f"N{i}" for i in range(9))
NATIVE_PHASES = LEVEL_PHASES + ("N9", "N10")


def read_checklists(markdown, phases=PHASES):
    rows = []
    for section in markdown.split("\n### ")[1:]:
        heading, body = section.split("\n", 1)
        key, label = heading.split(" · ", 1)
        checks = re.findall(r"^- \[([ xX])\] ", body, re.M)
        if len(checks) != 4:
            raise ValueError(f"{key} must have four milestones")
        rows.append((key, label, tuple(c != " " for c in checks)))
    if tuple(row[0] for row in rows) != phases:
        raise ValueError("Unexpected phase list or order")
    return rows


def read_scores(markdown, phases=PHASES):
    return [(key, label, sum(checks)) for key, label, checks in read_checklists(markdown, phases)]


def totals(rows):
    return sum(n for _, _, n in rows), 4 * len(rows)


def chart(checklists, renderer="DX12", *, native=False):
    rows = [(key, label, sum(checks)) for key, label, checks in checklists]
    if native:
        follow_done, follow_total = totals(rows[len(LEVEL_PHASES):])
        rows = rows[:len(LEVEL_PHASES)]
    done, total = totals(rows)
    height = 738 if native else 570
    title = f"Native {renderer} Cordon level" if native else f"R5 ({renderer}) research"
    pct = done * 100 / total
    white, muted, green, blue = "#f0f6fc", "#a9bbce", "#54e1b4", "#79c0ff"
    svg = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="800" height="{height}" viewBox="0 0 800 {height}">',
        f'<title>{title} · {done} of {total} required milestones</title>',
        f'<rect width="800" height="{height}" rx="20" fill="#0d1726"/>',
        '<g font-family="Segoe UI,Arial,sans-serif">',
    ]

    def text(x, y, label, size=18, color=white, anchor="start", weight=500):
        svg.append(f'<text x="{x}" y="{y}" text-anchor="{anchor}" font-size="{size}" '
                   f'font-weight="{weight}" fill="{color}">{escape(label)}</text>')

    for color, length in (("#28394e", 100), (green, pct)):
        svg.append(f'<circle cx="97" cy="88" r="58" fill="none" stroke="{color}" '
                   f'stroke-width="11" pathLength="100" stroke-dasharray="{length:.4f} 100" '
                   'transform="rotate(-90 97 88)"/>')
    text(97, 99, f"{pct:.0f}%", 33, white, "middle", 700)
    if native:
        text(193, 62, f"R5 ({renderer})   /   NATIVE CORDON", 16, green, weight=700)
        text(193, 103, f"{done} of {total} level checks", 34, weight=700)
        text(193, 134, "N8 delivers the playable level   ·   N9–N10 are separate", 18, muted)
    else:
        text(193, 62, f"R5 ({renderer})   /   RESEARCH PROGRESS", 16, green, weight=700)
        text(193, 103, f"{done} of {total} milestones", 34, weight=700)
        subtitle = "research phases   ·   4B covers the native yard demo" if renderer == "Vulkan" else "required phases   ·   First runnable build in 4B"
        text(193, 134, f"{len(rows)} {subtitle}", 18, muted)
    svg.append('<path d="M32 173H768" stroke="#304156"/>')
    for i, (key, label, checks) in enumerate(checklists):
        n = sum(checks)
        y = 206 + 46 * i
        if native and i >= len(LEVEL_PHASES):
            if i == len(LEVEL_PHASES):
                text(36, y, f"FOLLOW-UP   /   {follow_done} of {follow_total} checks", 16, blue, weight=700)
            y += 46
        color = green if n == 4 else blue if n else muted
        text(36, y, key, 18, color, weight=700)
        text(89, y, label, 19)
        for j in range(4):
            fill = color if checks[j] else "#293b52"
            svg.append(f'<rect x="{344 + j*71}" y="{y-13}" width="66" height="12" rx="4" fill="{fill}"/>')
        text(684, y, f"{n}/4", 17, muted, "end")
        text(762, y, f"{n*25}%", 19, color, "end", 700)
    return "\n".join(svg + ["</g></svg>", ""])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="fail if the chart is stale")
    parser.add_argument("--vulkan", action="store_true")
    args = parser.parse_args()
    renderer = "Vulkan" if args.vulkan else "DX12"
    folder = HERE / "vulkan" if args.vulkan else HERE
    charts = [("DX12_PROGRESS.md", "progress.svg", PHASES)]
    if args.vulkan:
        charts = [("VULKAN_PROGRESS.md", "progress.svg", PHASES),
                  ("VULKAN_NATIVE_PROGRESS.md", "native-progress.svg", NATIVE_PHASES)]
    for name, output, phases in charts:
        source = (HERE.parent / name).read_text(encoding="utf-8")
        expected = chart(read_checklists(source, phases), renderer, native=phases == NATIVE_PHASES)
        path = folder / output
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != expected:
                raise SystemExit(f"Refresh {output} with python docs/renderer/progress.py" + (" --vulkan" if args.vulkan else ""))
        else:
            path.write_text(expected, encoding="utf-8")
