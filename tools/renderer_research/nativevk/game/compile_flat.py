#!/usr/bin/env python3
"""Flat HUD composition shader build: flat.vert / flat.frag -> embedded SPIR-V header.

Gemini 4 Hydrogen (Medium), December 2026.
Reuses sdk_tool, run, canonical, collect, located, block_struct, check_entry
and array from compile_surface.py (GLM-5.3-flash (T3 Code)).

Usage:
    python -B compile_flat.py PATH_TO_OUTPUT_HEADER

Compiles flat.vert and flat.frag next to this script with glslangValidator
(--target-env vulkan1.2), validates both modules with spirv-val (--target-env
vulkan1.3), verifies the SPIR-V disassembly interface (vertex inputs/outputs,
fragment inputs/outputs, 16-byte std430 push-constant block in both stages,
set 0 binding 0 combined sampler2D in fragment, no kill/demote), and writes
namespace gamevk::flat_spv with arrays vertex and fragment.
"""

import argparse
from pathlib import Path
import tempfile

from compile_surface import (array, block_struct, canonical, check_entry,
                             collect, located, run, sdk_tool)

VERTEX_ENTRY = ("Vertex", "main")
FRAGMENT_ENTRY = ("Fragment", "main")
VERTEX_INPUTS = {0: "vec2", 1: "vec4", 2: "vec2"}
VERTEX_OUTPUTS = {0: "vec4", 1: "vec2"}
FRAGMENT_INPUTS = {0: "vec4", 1: "vec2"}
FRAGMENT_OUTPUTS = {0: "vec4"}
PUSH_MEMBERS = [("vec2", 0), ("uint32", 8), ("uint32", 12)]


def check_resources(stage, table, decorations, variables):
    allowed = ("Input", "Output", "PushConstant", "Function")
    if stage == "fragment":
        allowed += ("UniformConstant",)
    for var, (type_id, storage) in variables.items():
        if storage not in allowed:
            raise SystemExit(f"compile_flat: {stage} variable {var} has storage class {storage}")
        marks = decorations.get(var, {})
        if storage != "UniformConstant" and "DescriptorSet" in marks:
            raise SystemExit(f"compile_flat: {stage} non-sampler variable {var} carries a descriptor")
        if storage in ("Input", "Output") and "BuiltIn" not in marks and "Location" not in marks:
            if block_struct(table, decorations, type_id) is None:
                raise SystemExit(f"compile_flat: {stage} interface variable {var} has neither a builtin nor a location")
    push = [var for var, (_, storage) in variables.items() if storage == "PushConstant"]
    if len(push) != 1:
        raise SystemExit(f"compile_flat: expected one {stage} push constant block, got {len(push)}")
    return push[0]


def check_push_constants(stage, var, table, decorations, members):
    pointer = table.get(table[var][1][0])
    if not pointer or pointer[0] != "TypePointer" or table[var][1][1] != "PushConstant":
        raise SystemExit(f"compile_flat: {stage} push constant variable {var} is malformed")
    struct_id = pointer[1][1]
    structure = table.get(struct_id)
    if not structure or structure[0] != "TypeStruct" or "Block" not in decorations.get(struct_id, {}):
        raise SystemExit(f"compile_flat: {stage} push constant is not a Block-decorated struct")
    found = []
    for index, member_id in enumerate(structure[1]):
        offset = members.get((struct_id, str(index)), {}).get("Offset")
        found.append((canonical(member_id, table), int(offset[0]) if offset else None))
    if found != PUSH_MEMBERS:
        raise SystemExit(f"compile_flat: {stage} push constant members {found} differ from the 16-byte UiConstants contract")


def check_sampler(variables, decorations, table):
    found = {}
    for var, (type_id, storage) in variables.items():
        marks = decorations.get(var, {})
        if storage == "UniformConstant" and ("DescriptorSet" not in marks or "Binding" not in marks):
            raise SystemExit(f"compile_flat: sampler variable {var} lacks DescriptorSet or Binding")
        if "DescriptorSet" not in marks and "Binding" not in marks:
            continue
        if marks.get("DescriptorSet") != ["0"]:
            raise SystemExit(f"compile_flat: sampler variable {var} is not in descriptor set 0")
        binding = int(marks["Binding"][0])
        if binding in found:
            raise SystemExit(f"compile_flat: duplicate descriptor binding {binding}")
        if storage != "UniformConstant":
            raise SystemExit(f"compile_flat: binding {binding} has storage class {storage}, not UniformConstant")
        pointer = table.get(type_id)
        if not pointer or pointer[0] != "TypePointer":
            raise SystemExit(f"compile_flat: binding {binding} variable {var} is not a pointer")
        sampled = table.get(pointer[1][1])
        if not sampled or sampled[0] != "TypeSampledImage":
            raise SystemExit(f"compile_flat: binding {binding} is not a combined image sampler")
        image = table.get(sampled[1][0])
        if not image or image[0] != "TypeImage" or len(image[1]) < 7:
            raise SystemExit(f"compile_flat: binding {binding} has no image type")
        kind = image[1]
        if canonical(kind[0], table) != "float32" or kind[1] != "2D" or kind[2] != "0" or kind[3] != "0" or kind[4] != "0" or kind[5] != "1" or kind[6] != "Unknown":
            raise SystemExit(f"compile_flat: binding {binding} image type {kind} is not a sampled float 2D image")
        found[binding] = True
    if set(found) != {0}:
        raise SystemExit(f"compile_flat: fragment descriptor bindings {sorted(found)} differ from expected [0]")


def check_module(stage, disassembly):
    table, decorations, members, variables, entries, modes, _, kills, demotes, capabilities = collect(disassembly)
    if stage == "vertex":
        check_entry(VERTEX_ENTRY, entries)
        if located(variables, decorations, table, "Input") != VERTEX_INPUTS:
            raise SystemExit("compile_flat: vertex inputs differ from the flat HUD contract")
        if located(variables, decorations, table, "Output") != VERTEX_OUTPUTS:
            raise SystemExit("compile_flat: vertex outputs differ from the flat HUD contract")
    else:
        check_entry(FRAGMENT_ENTRY, entries, modes)
        if located(variables, decorations, table, "Input") != FRAGMENT_INPUTS:
            raise SystemExit("compile_flat: fragment inputs differ from the flat HUD contract")
        if located(variables, decorations, table, "Output") != FRAGMENT_OUTPUTS:
            raise SystemExit("compile_flat: fragment outputs differ from the flat HUD contract")
        if "DemoteToHelperInvocation" in capabilities or demotes or kills:
            raise SystemExit("compile_flat: fragment must not kill or demote")
        check_sampler(variables, decorations, table)
    push = check_resources(stage, table, decorations, variables)
    check_push_constants(stage, push, table, decorations, members)


def main():
    parser = argparse.ArgumentParser(description="Compile flat.vert/flat.frag to an embedded SPIR-V header.")
    parser.add_argument("out", type=Path, help="output header path (game_flat_spv.h)")
    args = parser.parse_args()
    args.out.unlink(missing_ok=True)
    root = Path(__file__).resolve().parent
    sources = [("vertex", root / "flat.vert"), ("fragment", root / "flat.frag")]
    for _, source in sources:
        if not source.is_file():
            raise SystemExit(f"compile_flat: missing shader source {source}")
    glslang = sdk_tool("glslangValidator")
    spirv_val = sdk_tool("spirv-val")
    spirv_dis = sdk_tool("spirv-dis")

    arrays = []
    with tempfile.TemporaryDirectory(prefix="ogsr-flat-spv-") as work:
        work_dir = Path(work)
        for name, source in sources:
            spv = work_dir / f"{name}.spv"
            run([glslang, "-V", "--target-env", "vulkan1.2", "-o", spv, source])
            run([spirv_val, "--target-env", "vulkan1.3", spv])
            dis = run([spirv_dis, "--no-color", spv])
            check_module(name, dis)
            arrays.append(array(name, spv.read_bytes()))

    args.out.parent.mkdir(parents=True, exist_ok=True)
    header = (
        "// Generated by compile_flat.py (Gemini 4 Hydrogen (Medium)). Do not edit.\n"
        "#pragma once\n"
        "#include <cstdint>\n\n"
        "namespace gamevk::flat_spv\n{\n"
        + "\n".join(arrays)
        + "} // namespace gamevk::flat_spv\n"
    )
    args.out.write_text(header, encoding="utf-8")


if __name__ == "__main__":
    main()
