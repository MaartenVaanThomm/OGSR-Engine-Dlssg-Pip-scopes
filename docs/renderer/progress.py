"""Build the GitHub tracker from the Markdown checklist. GPT-6.3 Astra (Codex)."""
import argparse
import re
from html import escape
from pathlib import Path

HERE = Path(__file__).resolve().parent
PHASES = ("0", "1A", "1B", "2", "3", "4", "4B", "5")


def read_checklists(markdown):
    rows = []
    for section in markdown.split("\n### ")[1:]:
        heading, body = section.split("\n", 1)
        key, label = heading.split(" · ", 1)
        checks = re.findall(r"^- \[([ xX])\] ", body, re.M)
        if len(checks) != 4:
            raise ValueError(f"{key} must have four milestones")
        rows.append((key, label, tuple(c != " " for c in checks)))
    if tuple(row[0] for row in rows) != PHASES:
        raise ValueError("Unexpected phase list or order")
    return rows


def read_scores(markdown):
    return [(key, label, sum(checks)) for key, label, checks in read_checklists(markdown)]


def totals(rows):
    return sum(n for _, _, n in rows), 4 * len(rows)


def chart(checklists):
    rows = [(key, label, sum(checks)) for key, label, checks in checklists]
    done, total = totals(rows)
    pct = done * 100 / total
    white, muted, green, blue = "#f0f6fc", "#a9bbce", "#54e1b4", "#79c0ff"
    svg = [
        '<svg xmlns="http://www.w3.org/2000/svg" width="800" height="570" viewBox="0 0 800 570">',
        f'<title>R5 (DX12) research · {done} of {total} required milestones</title>',
        '<rect width="800" height="570" rx="20" fill="#0d1726"/>',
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
    text(193, 62, "R5 (DX12)   /   RESEARCH PROGRESS", 16, green, weight=700)
    text(193, 103, f"{done} of {total} milestones", 34, weight=700)
    text(193, 134, f"{len(rows)} research phases   ·   4B covers the native yard demo", 18, muted)
    svg.append('<path d="M32 173H768" stroke="#304156"/>')
    for i, (key, label, checks) in enumerate(checklists):
        n = sum(checks)
        y = 206 + 46 * i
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
    args = parser.parse_args()
    output = HERE / "progress.svg"
    expected = chart(read_checklists((HERE.parent / "DX12_PROGRESS.md").read_text(encoding="utf-8")))
    if args.check:
        if not output.exists() or output.read_text(encoding="utf-8") != expected:
            raise SystemExit("Refresh the tracker with python docs/renderer/progress.py")
    else:
        output.write_text(expected, encoding="utf-8")
