#!/usr/bin/env python3
"""Compile, validate and embed the N2 UI shaders. GPT-6.2 Sol (Codex)."""

import argparse
import json
from pathlib import Path
import struct
import subprocess
import tempfile


def output(*args):
    return subprocess.check_output(args, text=True)


def variables(reflection, category):
    entries = reflection[category]
    if len({x["location"] for x in entries}) != len(entries) or any("array" in x for x in entries):
        raise ValueError("UI stage expects distinct, non-array locations")
    return {(entry["location"], entry["type"]) for entry in entries}


def check_interface(vertex, fragment):
    if variables(vertex, "inputs") != {(0, "vec2"), (1, "vec2"), (2, "vec4")}:
        raise ValueError("UI vertex inputs differ from vk_game::Vertex")
    varyings = {(0, "vec2"), (1, "vec4")}
    if variables(vertex, "outputs") != varyings or variables(fragment, "inputs") != varyings:
        raise ValueError("UI stage interface differs from the pipeline")
    if variables(fragment, "outputs") != {(0, "vec4")}:
        raise ValueError("UI fragment output differs from the color attachment")
    push, = vertex["push_constants"]
    members = vertex["types"][push["type"]]["members"]
    if any("array" in x for x in members + fragment.get("textures", [])):
        raise ValueError("UI expects a single scale and sampler, no arrays")
    if [(member["type"], member["offset"]) for member in members] != [("vec2", 0)]:
        raise ValueError("UI push constants differ from the vertex scale")
    if [(entry["set"], entry["binding"], entry["type"]) for entry in fragment.get("textures", [])] != [(0, 0, "sampler2D")]:
        raise ValueError("UI fragment binding differs from set 0 binding 0 combined image sampler")
    for reflection, allowed in ((vertex, {"push_constants"}), (fragment, {"textures"})):
        unexpected = set(reflection) - {"entryPoints", "types", "inputs", "outputs"} - allowed
        if unexpected:
            raise ValueError(f"unexpected UI shader resources: {sorted(unexpected)}")


def array(name, path):
    data = path.read_bytes()
    words = struct.unpack(f"<{len(data) // 4}I", data)
    lines = ["    " + ", ".join(f"0x{word:08x}u" for word in words[i:i + 8]) + "," for i in range(0, len(words), 8)]
    return f"inline constexpr std::uint32_t {name}[] = {{\n" + "\n".join(lines) + "\n};\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("glslc", "validate", "reflect", "vertex", "fragment", "out"):
        parser.add_argument("--" + name, required=True, type=Path)
    args = parser.parse_args()
    args.out.unlink(missing_ok=True)
    with tempfile.TemporaryDirectory(prefix="ogsr-ui-spv-") as directory:
        modules = {}
        reflection = {}
        for stage, source in (("vertex", args.vertex), ("fragment", args.fragment)):
            module = Path(directory) / (stage + ".spv")
            output(args.glslc, "--target-env=vulkan1.3", "-O", source, "-o", module)
            output(args.validate, "--target-env", "vulkan1.3", module)
            reflection[stage] = json.loads(output(args.reflect, module, "--reflect"))
            modules[stage] = module
        check_interface(reflection["vertex"], reflection["fragment"])
        header = "\n".join(("// Generated from ui.vert and ui.frag.", "#pragma once", "#include <cstdint>",
                            "namespace gamevk::spv {", *(array(stage, module) for stage, module in modules.items()), "}\n"))
    temporary = args.out.with_suffix(".tmp")
    temporary.write_text(header, encoding="utf-8")
    temporary.replace(args.out)


if __name__ == "__main__":
    main()
