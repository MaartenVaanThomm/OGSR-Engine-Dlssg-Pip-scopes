"""Publish the dedicated DX12 dashboard. GPT-6.3 Astra, Claude Opus 5.6."""
import argparse
import base64
import json
import subprocess
import sys
from urllib.request import urlopen

from dashboard import HERE, render

SITE = "Murzinio/ogsr-dx12-research"
URL = "https://murzinio.github.io/ogsr-dx12-research/"
ORIGIN = "MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes"


def command(*args, data=None):
    return subprocess.check_output(args, cwd=HERE, input=data).decode().strip()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group()
    action.add_argument("--publish", action="store_true")
    action.add_argument("--verify", action="store_true")
    parser.add_argument("--model", help='model that publishes, e.g. "Claude Opus 5.6 (Claude Code)"')
    args = parser.parse_args()
    model = " ".join((args.model or "").split())
    if args.publish and not model:
        parser.error("--publish needs --model, the exact name of the model that publishes")
    revision = command("git", "rev-parse", "HEAD")
    command(sys.executable, "-B", "progress.py", "--check")
    page = render((HERE.parent / "DX12_PROGRESS.md").read_text(encoding="utf-8"), revision).encode()
    if not args.publish and not args.verify:
        print("Validated dashboard", revision)
        return
    if command("git", "status", "--porcelain", "--", ".."):
        raise SystemExit("Commit documentation first")
    if command("gh", "api", f"repos/{ORIGIN}/commits/dx12-research", "--jq", ".sha") != revision:
        raise SystemExit("Publish only the pushed research revision")
    if args.verify:
        with urlopen(URL + "?v=" + revision, timeout=30) as response:
            if response.read().replace(b"\r\n", b"\n") != page:
                raise SystemExit("Pages has not served the expected DX12 revision yet")
        print("Verified DX12 dashboard", revision)
        return
    endpoint = f"repos/{SITE}/contents/index.html"
    current = json.loads(command("gh", "api", endpoint))
    if base64.b64decode(current["content"]) == page:
        print("Already published", revision)
        return
    payload = dict(message=f"Update R5 DX12 dashboard at {revision[:9]}\n\nAI-Model: {model}",
                   content=base64.b64encode(page).decode(), sha=current["sha"], branch="main")
    print(command("gh", "api", endpoint, "-X", "PUT", "--input", "-", "--jq", ".commit.html_url",
                  data=json.dumps(payload).encode()))


if __name__ == "__main__":
    main()
