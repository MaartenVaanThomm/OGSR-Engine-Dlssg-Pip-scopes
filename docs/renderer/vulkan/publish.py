"""Publish only the standalone Vulkan dashboard. GPT-6.3 Astra (Codex), Claude Opus 5.6."""
import argparse
import base64
import json
from pathlib import Path
import re
import subprocess
import sys
from urllib.request import urlopen

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from dashboard import NATIVE_BRANCH, REPO, RESEARCH_SNAPSHOT, SNAPSHOT_URL, render
from progress import read_checklists

SITE = "Murzinio/ogsr-vulkan-research"
SOURCE = REPO.removeprefix("https://github.com/")


def command(*args, data=None):
    return subprocess.check_output(args, cwd=HERE, input=data).decode("utf-8").strip()


def validate_research(source):
    archive = command("git", "show", f"{RESEARCH_SNAPSHOT}:docs/VULKAN_PROGRESS.md")
    original = read_checklists(archive)
    if sum(sum(checks) for _, _, checks in original) != 27:
        raise ValueError("Unexpected original research score")
    docs = HERE.parents[1]
    sections = source.split("\n### ")[1:]
    for (phase, _, baseline), (_, _, current), section in zip(
            original, read_checklists(source), sections, strict=True):
        items = re.findall(r"^- \[[ xX]\] (.+)$", section, re.M)
        for index, (was_done, done, item) in enumerate(zip(baseline, current, items, strict=True), 1):
            if was_done == done:
                continue
            # New results and withdrawn claims both need a local evidence record.
            paths = re.findall(r"\[[^\]]+\]\(([^)#]+)(?:#[^)]*)?\)", item)
            files = [(docs / path).resolve() for path in paths]
            if not files or any(not p.is_relative_to(docs) or not p.is_file() for p in files):
                raise ValueError(f"Research {phase}.{index} needs a link to evidence under docs/")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--publish", action="store_true")
    mode.add_argument("--verify", action="store_true", help="compare live sites with published revisions")
    parser.add_argument("--model", help='model that publishes, e.g. "Claude Opus 5.6 (Claude Code)"')
    args = parser.parse_args()
    model = " ".join((args.model or "").split())
    if args.publish and not model:
        parser.error("--publish needs --model, the exact name of the model that publishes")
    revision = command("git", "rev-parse", "HEAD")
    source = (HERE.parents[1] / "VULKAN_PROGRESS.md").read_text(encoding="utf-8")
    command(sys.executable, "-B", "../progress.py", "--vulkan", "--check")
    validate_research(source)
    page = render(source, revision, True)
    if ("dx12-research" in page or "R5 (Vulkan)" not in page or "Native Vulkan · Cordon" not in page
            or SNAPSHOT_URL not in page or page.count(f'href="{REPO}/commit/{revision}"') != 2
            or page.count("<details ") != 21 or 'href="#native"' not in page or 'href="#research"' not in page):
        raise SystemExit("Wrong dashboard")
    if not (args.verify or args.publish):
        print("Validated Vulkan tracker", revision)
        return
    if command("git", "status", "--porcelain", "--", "../.."):
        raise SystemExit("Commit documentation first")
    head = command("gh", "api", f"repos/{SOURCE}/commits/{NATIVE_BRANCH}", "--jq", ".sha")
    if head != revision:
        raise SystemExit(f"Publish only the pushed {NATIVE_BRANCH} head")
    if args.verify:
        with urlopen(f"https://murzinio.github.io/ogsr-vulkan-research/?v={revision}", timeout=30) as response:
            if response.read().decode().replace("\r\n", "\n") != page:
                raise SystemExit("Vulkan Pages has not served the expected HTML yet")
        dx = command("gh", "api", f"repos/{SOURCE}/commits/dx12-research", "--jq", ".sha")
        with urlopen(f"https://murzinio.github.io/ogsr-dx12-research/?v={dx}",
                     timeout=30) as response:
            control = response.read().decode()
            if "R5 (DX12)" not in control or f"/commit/{dx}" not in control:
                raise SystemExit("Check DX12 Pages against its current branch head")
        print("Verified Vulkan", revision, "and DX12", dx)
        return
    endpoint = f"repos/{SITE}/contents/index.html"
    current = json.loads(command("gh", "api", endpoint))
    if base64.b64decode(current["content"]) == page.encode():
        print("Already published", revision)
        return
    payload = dict(message=f"Update R5 Vulkan tracker at {revision[:9]}\n\nAI-Model: {model}",
                   content=base64.b64encode(page.encode()).decode(), sha=current["sha"], branch="main")
    print(command("gh", "api", endpoint, "-X", "PUT", "--input", "-", "--jq", ".commit.html_url",
                  data=json.dumps(payload).encode()))


if __name__ == "__main__":
    main()
