#!/usr/bin/env python3
"""Rigid-body diagnostic shader build: rigid.vert / rigid.frag -> embedded SPIR-V header.

Gemini 4 Hydrogen (Medium), December 2026.
Reuses sdk_tool, run, parse_lines, canonical, collect, located, block_struct,
check_entry and array from compile_surface.py (GLM-5.3-flash (T3 Code)).

Usage:
    python -B compile_rigid.py PATH_TO_OUTPUT_HEADER

Compiles rigid.vert and rigid.frag next to this script with glslangValidator
(--target-env vulkan1.2), validates both modules with spirv-val (--target-env
vulkan1.3), verifies the SPIR-V disassembly interface (vertex inputs/outputs,
fragment inputs/outputs, set 0 binding 0 std140 RigidConstants 208-byte UBO
layout with column-major mat4s, NoContraction decorations, InverseSqrt, no
kill/demote, alpha 1 on both color targets), and writes namespace
gamevk::rigid_spv with arrays vertex and fragment.
"""

import argparse
from pathlib import Path
import tempfile

from compile_surface import (array, block_struct, canonical, check_entry,
                             collect, located, parse_lines, run, sdk_tool)

VERTEX_ENTRY = ("Vertex", "main")
FRAGMENT_ENTRY = ("Fragment", "main")
VERTEX_INPUTS = {0: "vec3", 1: "vec3"}
VERTEX_OUTPUTS = {0: "vec3", 1: "float32"}
FRAGMENT_INPUTS = {0: "vec3", 1: "float32"}
FRAGMENT_OUTPUTS = {0: "uint32", 1: "vec4", 2: "vec4"}
UBO_MEMBERS = [
    ("mat4", 0), ("mat4", 64), ("mat4", 128),
    ("uint32", 192), ("uint32", 196), ("uint32", 200), ("uint32", 204),
]
MIN_CONTRACTIONS = 7


def extinst_counts(disassembly):
    counts = {}
    for _, opcode, operands in parse_lines(disassembly):
        if opcode == "ExtInst" and len(operands) >= 3:
            counts[operands[2]] = counts.get(operands[2], 0) + 1
    return counts


def check_resources(stage, table, decorations, variables):
    allowed = ("Input", "Output", "Uniform", "Function")
    for var, (type_id, storage) in variables.items():
        if storage not in allowed:
            raise SystemExit(f"compile_rigid: {stage} variable {var} has storage class {storage}")
        marks = decorations.get(var, {})
        if storage != "Uniform" and "DescriptorSet" in marks:
            raise SystemExit(f"compile_rigid: {stage} non-uniform variable {var} carries a descriptor")
        if storage in ("Input", "Output") and "BuiltIn" not in marks and "Location" not in marks:
            if block_struct(table, decorations, type_id) is None:
                raise SystemExit(f"compile_rigid: {stage} interface variable {var} has neither a builtin nor a location")
    uniforms = [var for var, (_, storage) in variables.items() if storage == "Uniform"]
    if len(uniforms) != 1:
        raise SystemExit(f"compile_rigid: expected one {stage} RigidConstants uniform block, got {len(uniforms)}")
    return uniforms[0]


def check_ubo(stage, var, table, decorations, members):
    marks = decorations.get(var, {})
    if marks.get("DescriptorSet") != ["0"] or marks.get("Binding") != ["0"]:
        raise SystemExit(f"compile_rigid: {stage} UBO must be at set 0 binding 0, got {marks}")
    pointer = table.get(table[var][1][0])
    if not pointer or pointer[0] != "TypePointer":
        raise SystemExit(f"compile_rigid: {stage} UBO variable {var} is malformed")
    struct_id = pointer[1][1]
    structure = table.get(struct_id)
    if not structure or structure[0] != "TypeStruct" or "Block" not in decorations.get(struct_id, {}):
        raise SystemExit(f"compile_rigid: {stage} UBO is not a Block-decorated struct")
    found = []
    for index, member_id in enumerate(structure[1]):
        member = members.get((struct_id, str(index)), {})
        offset = member.get("Offset")
        found.append((canonical(member_id, table), int(offset[0]) if offset else None))
    if found != UBO_MEMBERS:
        raise SystemExit(f"compile_rigid: {stage} UBO members {found} differ from the 208-byte RigidConstants contract")
    for mat_index in ("0", "1", "2"):
        matrix = members.get((struct_id, mat_index), {})
        if "RowMajor" in matrix or "ColMajor" not in matrix or matrix.get("MatrixStride") != ["16"]:
            raise SystemExit(f"compile_rigid: {stage} UBO matrix member {mat_index} must be column major with MatrixStride 16, got {matrix}")


def check_fragment_outputs(table, variables, decorations, disassembly):
    stores = {}
    for _, opcode, operands in parse_lines(disassembly):
        if opcode == "Store" and len(operands) >= 2:
            stores.setdefault(operands[0], []).append(operands[1])
    for var, (type_id, storage) in variables.items():
        if storage != "Output":
            continue
        loc = decorations.get(var, {}).get("Location", [None])[0]
        if loc in ("1", "2"):
            stored = stores.get(var, [])
            if len(stored) != 1:
                raise SystemExit(f"compile_rigid: fragment output location {loc} expected 1 store, got {len(stored)}")
            entry = table.get(stored[0])
            if not entry or entry[0] != "CompositeConstruct":
                raise SystemExit(f"compile_rigid: fragment output location {loc} must be CompositeConstruct with alpha 1, got {entry}")
            if not any(table.get(op) == ("Constant", ["%float", "1"]) for op in entry[1]):
                raise SystemExit(f"compile_rigid: fragment output location {loc} alpha is not float 1")
        elif loc == "0":
            stored = stores.get(var, [])
            if len(stored) != 1:
                raise SystemExit(f"compile_rigid: fragment output location 0 expected 1 store, got {len(stored)}")
            if table.get(stored[0], (None,))[0] == "Constant":
                raise SystemExit("compile_rigid: fragment output location 0 (id) must not be constant")


def check_module(stage, disassembly):
    table, decorations, members, variables, entries, modes, contractions, kills, demotes, capabilities = collect(disassembly)
    if stage == "vertex":
        check_entry(VERTEX_ENTRY, entries)
        if located(variables, decorations, table, "Input") != VERTEX_INPUTS:
            raise SystemExit("compile_rigid: vertex inputs differ from the rigid contract")
        if located(variables, decorations, table, "Output") != VERTEX_OUTPUTS:
            raise SystemExit("compile_rigid: vertex outputs differ from the rigid contract")
        if contractions < MIN_CONTRACTIONS:
            raise SystemExit(f"compile_rigid: vertex math lost its NoContraction (precise) decorations ({contractions} < {MIN_CONTRACTIONS})")
    else:
        check_entry(FRAGMENT_ENTRY, entries, modes)
        if located(variables, decorations, table, "Input") != FRAGMENT_INPUTS:
            raise SystemExit("compile_rigid: fragment inputs differ from the rigid contract")
        if located(variables, decorations, table, "Output") != FRAGMENT_OUTPUTS:
            raise SystemExit("compile_rigid: fragment outputs differ from the rigid contract")
        if contractions < MIN_CONTRACTIONS:
            raise SystemExit(f"compile_rigid: fragment math lost its NoContraction (precise) decorations ({contractions} < {MIN_CONTRACTIONS})")
        if extinst_counts(disassembly).get("InverseSqrt", 0) < 1:
            raise SystemExit("compile_rigid: fragment lost the inversesqrt of normalizedNormal()")
        if "DemoteToHelperInvocation" in capabilities or demotes or kills:
            raise SystemExit("compile_rigid: fragment must not kill or demote")
        check_fragment_outputs(table, variables, decorations, disassembly)
    ubo = check_resources(stage, table, decorations, variables)
    check_ubo(stage, ubo, table, decorations, members)


def main():
    parser = argparse.ArgumentParser(description="Compile rigid.vert/rigid.frag to an embedded SPIR-V header.")
    parser.add_argument("out", type=Path, help="output header path (game_rigid_spv.h)")
    args = parser.parse_args()
    args.out.unlink(missing_ok=True)
    root = Path(__file__).resolve().parent
    sources = [("vertex", root / "rigid.vert"), ("fragment", root / "rigid.frag")]
    for _, source in sources:
        if not source.is_file():
            raise SystemExit(f"compile_rigid: missing shader source {source}")
    glslang = sdk_tool("glslangValidator")
    spirv_val = sdk_tool("spirv-val")
    spirv_dis = sdk_tool("spirv-dis")

    arrays = []
    with tempfile.TemporaryDirectory(prefix="ogsr-rigid-spv-") as work:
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
        "// Generated by compile_rigid.py (Gemini 4 Hydrogen (Medium)). Do not edit.\n"
        "#pragma once\n"
        "#include <cstdint>\n\n"
        "namespace gamevk::rigid_spv\n{\n"
        + "\n".join(arrays)
        + "} // namespace gamevk::rigid_spv\n"
    )
    args.out.write_text(header, encoding="utf-8")


if __name__ == "__main__":
    main()
