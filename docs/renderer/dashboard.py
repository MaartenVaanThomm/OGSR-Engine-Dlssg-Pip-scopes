"""Build one self-contained Pages document. GPT-6.3 Astra (Codex)."""
import argparse
from html import escape
from pathlib import Path
import re
import subprocess
from string import Template
from urllib.parse import urljoin

from progress import HERE, read_scores, totals

REPO = "https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes"
DOCS = REPO + "/blob/dx12-research/docs/"
BRANCH_BASE = "9d07d8e4c57587dfcabf8cb5cd09fb721c439f1c"


def commit_count(revision):
    return int(subprocess.check_output(
        ["git", "rev-list", "--count", "--first-parent", f"{BRANCH_BASE}..{revision}"],
        cwd=HERE))


def inline(line):
    """Only accept relative links to project files in the checklist."""
    def link(match):
        label, path = match.groups()
        url = urljoin(DOCS, path)
        if not url.startswith(REPO + "/blob/dx12-research/"):
            raise ValueError(f"Unexpected tracker link {path}")
        return f'<a href="{escape(url)}">{label}</a>'

    return re.sub(r"\[([^\]]+)\]\(([^)]+)\)", link, escape(line))


def render(source, revision):
    scores = read_scores(source)
    done, total = totals(scores)
    summary = source.split("## How to read the chart", 1)[0].split("**Next up", 1)[1]
    next_up, status, evidence = ("**Next up" + summary).strip().split("\n\n")
    heading, task = next_up.split("** — ", 1)
    if not heading.startswith("**Next up") or not status:
        raise ValueError("Missing tracker summary")
    updated = source.split("**Updated ", 1)[1].split("**", 1)[0]
    rows = []
    for (key, label, n), section in zip(scores, source.split("\n### ")[1:], strict=True):
        description = section.partition("\n- [")[0].partition("\n")[2].strip()
        if not description:
            raise ValueError(f"Missing description in phase {key}")
        checks = re.findall(r"^- \[([ xX])\] (.+)$", section, re.M)
        if len(checks) != 4:
            raise ValueError(f"Missing milestone text in phase {key}")
        items = "".join(
            f'<li class="{"todo" if mark == " " else "done"}">'
            f'<span>{"○" if mark == " " else "✓"}</span>{inline(text)}</li>'
            for mark, text in checks
        )
        bars = "".join('<i class="filled"></i>' if mark != " " else "<i></i>"
                       for mark, _ in checks)
        state = "complete" if n == 4 else "started" if n else "waiting"
        opened = " open" if heading.endswith("Phase " + key) else ""
        rows.append(f"""<details class="{state}"{opened}>
          <summary><b>{key}</b><strong>{escape(label)}</strong>
          <span class="bars">{bars}</span><span class="count">{n}/4</span>
          <em>{n*25}%</em></summary>
          <p>{inline(description)}</p><ul>{items}</ul></details>""")
    template = Template((HERE / "dashboard.html").read_text(encoding="utf-8"))
    return template.substitute(
        repo=REPO, docs=DOCS, revision=escape(revision), short=escape(revision[:9]),
        commits=commit_count(revision), base=BRANCH_BASE[:9],
        updated=escape(updated), heading=escape(heading[2:]), task=inline(task),
        status=inline(status), evidence=inline(evidence), done=done, total=total, percent=round(100*done/total),
        rows="\n".join(rows))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("revision")
    args = parser.parse_args()
    page = render((HERE.parent / "DX12_PROGRESS.md").read_text(encoding="utf-8"), args.revision)
    args.output.parent.mkdir(exist_ok=True, parents=True)
    args.output.write_text(page, encoding="utf-8")
