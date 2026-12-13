"""Verify a private Vulkan Cordon loading run. GPT-6.3 Astra (Codex)."""
import argparse
import hashlib
import json
from pathlib import Path
import re


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def capture(path, marker):
    frame, slot, width, height, digest, count = marker
    data = path.read_bytes()
    header = f"P6\n{width} {height}\n255\n".encode()
    require(data.startswith(header) and len(data) == len(header) + 3 * int(width) * int(height), "capture shape")
    pixels = data[len(header):]
    value = 14695981039346656037
    for byte in pixels:
        value = (value ^ byte) * 1099511628211 & 0xffffffffffffffff
    require(f"{value:016x}" == digest, "capture hash")
    changed = sum(pixels[i:i+3] != pixels[:3] for i in range(0, len(pixels), 3))
    require(changed == int(count) and changed > 0, "uniform or misreported capture")
    return dict(frame=int(frame), slot=int(slot), width=int(width), height=int(height),
                rgb_fnv=digest, nonuniform=changed, sha256=hashlib.sha256(data).hexdigest())


def check(folder):
    record = json.loads((folder / "run.json").read_bytes())
    require(record["exit"] == 0 and record["restored"] is True, "exit or restoration")
    raw = (folder / "game.log").read_bytes()
    text = raw.decode(errors="replace")
    require(not re.search(r"forbidden D3D|Selected GPU \[vendor|CHW::DestroyDevice|FATAL ERROR|R5VK game validation error", text), "failure or R4")
    notices = re.findall(r"R5VK game validation warning: (.*)", text)
    for notice in notices:
        require(re.fullmatch(r"Layer name GalaxyOverlayVkLayer(?:_VERBOSE|_DEBUG)? does not conform to naming standard \(Policy #LLP_LAYER_3\)\s*", notice), "unexpected warning")
    controls = "-vk_controls" in record["args"].split()
    window_path = folder / "window.json"
    window = json.loads(window_path.read_bytes()) if window_path.exists() else None
    if window is not None:
        require(window["action"] in ("resize", "close") and window["initial"] == [2560, 1440], "window probe")
    closing = bool(window and window["action"] == "close")
    if closing:
        require("R5VK game loading canceled" in text and "R5VK level_Load" not in text
                and "syncronized CDB::query" not in text, "unexpected level load or stall")
    else:
        require("R5VK game loading canceled" not in text, "unexpected cancellation")
    if controls:
        require("R5VK game controls passed=1" in text and
                "generationReuseRejected=1 queuedOverlapControl=1" in text and
                "duplicateSlotRejected=1 staleDrawRejected=1 queuedTextureRetained=1" in text, "missing controls")
    pos = 0
    for marker in ("R5VK requested=renderer_r5_vk mode=game", "validation layer VK_LAYER_KHRONOS_validation",
                   "slots=2 validation=1", r"VKUI texture name=ui\ui_actor_loadgame_screen",
                   "use=font", "R5VK game first UI present", "27265 objects are successfully loaded",
                   "Game test is successfully loaded from file", r"\test.sav'", r"intro\intro_l01_escape_",
                   "R5VK level_Load level=l01_escape bytes=5588481 ", "deliberate stop boundary=Render->level_Load",
                   "released pre-spawn level connection", "VKUI teardown ", "R5VK game UI teardown ",
                   "R5VK game teardown ", "R5VK game exit=0"):
        if closing and marker.startswith(("R5VK level_Load ", "deliberate stop ")):
            continue
        require(marker in text[pos:], "missing or unordered " + marker)
        pos = text.index(marker, pos) + len(marker)

    def counters(prefix):
        line, = re.findall(re.escape(prefix) + r"([^\r\n]+)", text)
        return {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)\b", line)}

    engine = counters("VKUI teardown ")
    ui = counters("R5VK game UI teardown ")
    game = counters("R5VK game teardown ")
    require(game["validationErrors"] == game["validationWarnings"] == engine["drawFailures"] == 0, "validation or draw")
    require(game["swapchainsCreated"] == game["swapchainsDestroyed"] > 0, "swapchain leak")
    require(game["begun"] == game["presented"] == ui["uiFrames"] == ui["uiPresented"] > 1, "presentation")
    require(ui["texturesCreated"] == ui["texturesDestroyed"] == ui["handlesReleased"] >= 3, "texture lifetime")
    require(ui["liveTextureBytes"] == ui["handlesAtShutdown"] == 0, "live resources")
    require(engine["fontTriangles"] == 2 * engine["fontGlyphQuads"] > 0 and
            engine["texturedTriangles"] > 0 and engine["scissoredBatches"] > 0, "UI coverage")
    if controls:
        require(ui["texturesCreated"] == 7 and ui["textureUploads"] == 4, "control image lifetime")
    require(ui["staleRejected"] == 2 * int(controls) and ui["earlyReuseRejected"] == int(controls)
            and ui["controlTextureRetired"] == 1, "lifetime controls")
    # The diagnostic draw retains a released 1x1 texture for one transparent triangle.
    require(ui["vertices"] == 3 * (int(controls) + engine["texturedTriangles"] + engine["fontTriangles"]), "submitted vertices")
    require(ui["batches"] == int(controls) + engine["texturedBatches"] + engine["fontBatches"], "submitted batches")
    require(ui["slotsOutstandingHighWater"] == 2 and
            ui["fenceProtectedReuses"] == ui["uiFrames"] - 2 > 0, "frame slot rotation")
    require(ui["vertexUploadBytes"] == ui["vertices"] * 20 and
            ui["slotUploadCapacity"] >= ui["peakFrameUploadBytes"] > 0, "mapped vertex uploads")
    require(ui["descriptors"] >= ui["uiFrames"] > ui["textureUploads"] >= 3 and
            ui["textureUploadBytes"] > 0, "descriptor or persistent image reuse")
    if closing:
        require(ui["captureWritten"] == 0, "unexpected close capture")
        image = None
    else:
        require(ui["captureWritten"] == 1, "missing capture")
        marker, = re.findall(r"R5VK game UI capture frame=(\d+) slot=(\d+) extent=(\d+)x(\d+) rgbFnv1a64=([0-9a-f]{16}) nonuniformPixels=(\d+)", text)
        image = capture(folder / "ui.ppm", marker)
        require(f'R5VK game extent={image["width"]}x{image["height"]} ' in text, "unexpected extent")
        require(image["slot"] == (image["frame"] - 1) % 2, "wrong capture slot")
        if window:
            require(window["final"] == [image["width"], image["height"]] == [1280, 720] and
                    game["swapchainsCreated"] >= 2 and game["resizeRequested"] + game["resizeExtent"] > 0,
                    "resize did not reach submitted image")
        else:
            require((image["width"], image["height"]) == (2560, 1440), "unexpected unresized image")
    return dict(log_sha256=hashlib.sha256(raw).hexdigest(), engine=engine, ui=ui, game=game,
                capture=image, window=window, general_notices=len(notices))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    print(json.dumps(check(parser.parse_args().folder), indent=2))
