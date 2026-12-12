"""Publish only the standalone Vulkan dashboard. GPT-6.3 Astra (Codex)."""
import argparse
import base64
import json
from pathlib import Path
import subprocess
import sys
from urllib.request import urlopen

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from dashboard import render
from progress import chart, read_scores

SITE = "Murzinio/ogsr-vulkan-research"
SOURCE = "MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes"


def command(*args, data=None):
    return subprocess.check_output(args, cwd=HERE, input=data).decode("utf-8").strip()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--publish", action="store_true")
    mode.add_argument("--verify", action="store_true", help="compare live sites with published revisions")
    args = parser.parse_args()
    revision = command("git", "rev-parse", "HEAD")
    source = (HERE.parents[1] / "VULKAN_PROGRESS.md").read_text(encoding="utf-8")
    if chart(read_scores(source), "Vulkan") != (HERE / "progress.svg").read_text(encoding="utf-8"):
        raise SystemExit("Stale Vulkan chart")
    page = render(source, revision, True)
    if "dx12-research" in page or "R5 (Vulkan)" not in page or page.count("<details ") != 8:
        raise SystemExit("Wrong dashboard")
    if args.verify:
        with urlopen(f"https://murzinio.github.io/ogsr-vulkan-research/?v={revision}", timeout=30) as response:
            if response.read().decode().replace("\r\n", "\n") != page:
                raise SystemExit("Vulkan Pages has not served the expected HTML yet")
        dx = command("gh", "api", f"repos/{SOURCE}/commits/dx12-research", "--jq", ".sha")
        with urlopen(f"https://maartenvaanthomm.github.io/OGSR-Engine-Dlssg-Pip-scopes/?v={dx}",
                     timeout=30) as response:
            control = response.read().decode()
            if "R5 (DX12)" not in control or f"/commit/{dx}" not in control:
                raise SystemExit("Check DX12 Pages against its current branch head")
        print("Verified Vulkan", revision, "and DX12", dx)
        return
    if not args.publish:
        print("Validated Vulkan tracker", revision)
        return
    if command("git", "status", "--porcelain", "--", "../.."):
        raise SystemExit("Commit documentation first")
    endpoint = f"repos/{SITE}/contents/index.html"
    current = json.loads(command("gh", "api", endpoint))
    head = command("gh", "api", f"repos/{SOURCE}/commits/vulkan-research", "--jq", ".sha")
    if head != revision:
        raise SystemExit("Publish only the pushed vulkan-research head")
    if base64.b64decode(current["content"]) == page.encode():
        print("Already published", revision)
        return
    payload = dict(message=f"Update R5 Vulkan tracker at {revision[:9]}",
                   content=base64.b64encode(page.encode()).decode(), sha=current["sha"], branch="main")
    print(command("gh", "api", endpoint, "-X", "PUT", "--input", "-", "--jq", ".commit.html_url",
                  data=json.dumps(payload).encode()))


if __name__ == "__main__":
    main()
