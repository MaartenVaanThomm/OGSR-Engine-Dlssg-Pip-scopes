#!/usr/bin/env python3
"""Skinned diagnostic shader build: skin.vert / skin.frag -> embedded SPIR-V header.

Gemini 4 Hydrogen (Medium), December 2026.
N62Precision alternative B vertex structural gates — Gemini 4 Hydrogen (Medium), December 2026.
N63Tint fragment anti-FMix and exact NoContraction gates — Gemini 4 Hydrogen (Medium), December 2026.
Reuses sdk_tool, run, parse_lines, canonical, collect, located, block_struct,
check_entry and array from compile_surface.py (GLM-5.3-flash (T3 Code)).

Usage:
    python -B compile_skin.py PATH_TO_OUTPUT_HEADER

Compiles skin.vert and skin.frag next to this script with glslangValidator
(--target-env vulkan1.2), validates both modules with spirv-val (--target-env
vulkan1.3), verifies the SPIR-V disassembly interface (vertex inputs/outputs,
fragment inputs/outputs, set 0 binding 0 std140 SkinConstants 208-byte UBO
layout with column-major mat4s, set 0 binding 1 std140 SkinPalettes 12288-byte
UBO layout with two vec4[384] arrays at offsets 0 and 6144, NoContraction
decorations, InverseSqrt, no kill/demote, alpha 1 on both color targets), and
writes namespace gamevk::skin_spv with arrays vertex and fragment.
"""

import argparse
from pathlib import Path
import tempfile

from compile_surface import (array, block_struct, canonical, check_entry,
                             collect, located, parse_lines, run, sdk_tool)

VERTEX_ENTRY = ("Vertex", "main")
FRAGMENT_ENTRY = ("Fragment", "main")
VERTEX_INPUTS = {0: "vec3", 1: "vec3", 2: "uvec4", 3: "vec4"}
VERTEX_OUTPUTS = {0: "vec3", 1: "float32"}
FRAGMENT_INPUTS = {0: "vec3", 1: "float32"}
FRAGMENT_OUTPUTS = {0: "uint32", 1: "vec4", 2: "vec4"}
UBO_MEMBERS = [
    ("mat4", 0), ("mat4", 64), ("mat4", 128),
    ("uint32", 192), ("uint32", 196), ("uint32", 200), ("uint32", 204),
]
PALETTE_MEMBERS = [(0, 384), (6144, 384)]
VERTEX_CONTRACTIONS = 27
VERTEX_MATRIX_TIMES_VECTOR = 1
VERTEX_FMA = 0
FRAGMENT_CONTRACTIONS = 12
FRAGMENT_FMIX = 0


def opcode_count(disassembly, target_opcode):
    return sum(1 for _, opcode, _ in parse_lines(disassembly) if opcode == target_opcode)


def extinst_counts(disassembly):
    counts = {}
    for _, opcode, operands in parse_lines(disassembly):
        if opcode == "ExtInst" and len(operands) >= 3:
            counts[operands[2]] = counts.get(operands[2], 0) + 1
    return counts


def constant_uint(table, const_id):
    entry = table.get(const_id)
    if not entry or entry[0] != "Constant" or len(entry[1]) < 2:
        return None
    try:
        return int(entry[1][1])
    except ValueError:
        return None


def check_resources(stage, table, decorations, variables):
    allowed = ("Input", "Output", "Uniform", "Function")
    for var, (type_id, storage) in variables.items():
        if storage not in allowed:
            raise SystemExit(f"compile_skin: {stage} variable {var} has storage class {storage}")
        marks = decorations.get(var, {})
        if storage != "Uniform" and "DescriptorSet" in marks:
            raise SystemExit(f"compile_skin: {stage} non-uniform variable {var} carries a descriptor")
        if storage in ("Input", "Output") and "BuiltIn" not in marks and "Location" not in marks:
            if block_struct(table, decorations, type_id) is None:
                raise SystemExit(f"compile_skin: {stage} interface variable {var} has neither a builtin nor a location")
    uniforms = [var for var, (_, storage) in variables.items() if storage == "Uniform"]
    by_binding = {}
    for var in uniforms:
        marks = decorations.get(var, {})
        if marks.get("DescriptorSet") != ["0"] or "Binding" not in marks:
            raise SystemExit(f"compile_skin: {stage} UBO must be in set 0 with a binding, got {marks}")
        binding = marks["Binding"][0]
        if binding in by_binding:
            raise SystemExit(f"compile_skin: {stage} duplicate binding {binding}")
        by_binding[binding] = var
    expected = {"0", "1"} if stage == "vertex" else {"0"}
    if set(by_binding) != expected:
        raise SystemExit(f"compile_skin: {stage} expected UBO bindings {sorted(expected)}, got {sorted(by_binding)}")
    return by_binding


def ubo_struct(stage, var, table, decorations):
    pointer = table.get(table[var][1][0])
    if not pointer or pointer[0] != "TypePointer":
        raise SystemExit(f"compile_skin: {stage} UBO variable {var} is malformed")
    struct_id = pointer[1][1]
    structure = table.get(struct_id)
    if not structure or structure[0] != "TypeStruct" or "Block" not in decorations.get(struct_id, {}):
        raise SystemExit(f"compile_skin: {stage} UBO is not a Block-decorated struct")
    return struct_id, structure


def check_constants_ubo(stage, var, table, decorations, members):
    struct_id, structure = ubo_struct(stage, var, table, decorations)
    found = []
    for index, member_id in enumerate(structure[1]):
        member = members.get((struct_id, str(index)), {})
        offset = member.get("Offset")
        found.append((canonical(member_id, table), int(offset[0]) if offset else None))
    if found != UBO_MEMBERS:
        raise SystemExit(f"compile_skin: {stage} UBO members {found} differ from the 208-byte SkinConstants contract")
    for mat_index in ("0", "1", "2"):
        matrix = members.get((struct_id, mat_index), {})
        if "RowMajor" in matrix or "ColMajor" not in matrix or matrix.get("MatrixStride") != ["16"]:
            raise SystemExit(f"compile_skin: {stage} UBO matrix member {mat_index} must be column major with MatrixStride 16, got {matrix}")


def check_palettes_ubo(stage, var, table, decorations, members):
    struct_id, structure = ubo_struct(stage, var, table, decorations)
    found = []
    for index, member_id in enumerate(structure[1]):
        member = members.get((struct_id, str(index)), {})
        offset = member.get("Offset")
        arr = table.get(member_id)
        if not arr or arr[0] != "TypeArray" or len(arr[1]) != 2:
            raise SystemExit(f"compile_skin: {stage} SkinPalettes member {index} must be TypeArray, got {arr}")
        if canonical(arr[1][0], table) != "vec4":
            raise SystemExit(f"compile_skin: {stage} SkinPalettes member {index} element must be vec4")
        if decorations.get(member_id, {}).get("ArrayStride") != ["16"]:
            raise SystemExit(f"compile_skin: {stage} SkinPalettes member {index} must have ArrayStride 16")
        length = constant_uint(table, arr[1][1])
        found.append((int(offset[0]) if offset else None, length))
    if found != PALETTE_MEMBERS:
        raise SystemExit(f"compile_skin: {stage} SkinPalettes members {found} differ from the 12288-byte contract")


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
                raise SystemExit(f"compile_skin: fragment output location {loc} expected 1 store, got {len(stored)}")
            entry = table.get(stored[0])
            if not entry or entry[0] != "CompositeConstruct":
                raise SystemExit(f"compile_skin: fragment output location {loc} must be CompositeConstruct with alpha 1, got {entry}")
            if not any(table.get(op) == ("Constant", ["%float", "1"]) for op in entry[1]):
                raise SystemExit(f"compile_skin: fragment output location {loc} alpha is not float 1")
        elif loc == "0":
            stored = stores.get(var, [])
            if len(stored) != 1:
                raise SystemExit(f"compile_skin: fragment output location 0 expected 1 store, got {len(stored)}")
            if table.get(stored[0], (None,))[0] == "Constant":
                raise SystemExit("compile_skin: fragment output location 0 (id) must not be constant")


def check_module(stage, disassembly):
    table, decorations, members, variables, entries, modes, contractions, kills, demotes, capabilities = collect(disassembly)
    if stage == "vertex":
        check_entry(VERTEX_ENTRY, entries)
        if located(variables, decorations, table, "Input") != VERTEX_INPUTS:
            raise SystemExit("compile_skin: vertex inputs differ from the skin contract")
        if located(variables, decorations, table, "Output") != VERTEX_OUTPUTS:
            raise SystemExit("compile_skin: vertex outputs differ from the skin contract")
        matrix_times_vector = opcode_count(disassembly, "MatrixTimesVector")
        if matrix_times_vector != VERTEX_MATRIX_TIMES_VECTOR:
            raise SystemExit(f"compile_skin: vertex MatrixTimesVector count {matrix_times_vector} != {VERTEX_MATRIX_TIMES_VECTOR}")
        fma_count = extinst_counts(disassembly).get("Fma", 0)
        if fma_count != VERTEX_FMA:
            raise SystemExit(f"compile_skin: vertex Fma count {fma_count} != {VERTEX_FMA}")
        if contractions != VERTEX_CONTRACTIONS:
            raise SystemExit(f"compile_skin: vertex NoContraction (precise) count {contractions} != {VERTEX_CONTRACTIONS}")
    else:
        check_entry(FRAGMENT_ENTRY, entries, modes)
        if located(variables, decorations, table, "Input") != FRAGMENT_INPUTS:
            raise SystemExit("compile_skin: fragment inputs differ from the skin contract")
        if located(variables, decorations, table, "Output") != FRAGMENT_OUTPUTS:
            raise SystemExit("compile_skin: fragment outputs differ from the skin contract")
        fmix_count = extinst_counts(disassembly).get("FMix", 0)
        if fmix_count != FRAGMENT_FMIX:
            raise SystemExit(f"compile_skin: fragment FMix count {fmix_count} != {FRAGMENT_FMIX}")
        if extinst_counts(disassembly).get("InverseSqrt", 0) < 1:
            raise SystemExit("compile_skin: fragment lost the inversesqrt of normalizedNormal()")
        if contractions != FRAGMENT_CONTRACTIONS:
            raise SystemExit(f"compile_skin: fragment NoContraction (precise) count {contractions} != {FRAGMENT_CONTRACTIONS}")
        if "DemoteToHelperInvocation" in capabilities or demotes or kills:
            raise SystemExit("compile_skin: fragment must not kill or demote")
        check_fragment_outputs(table, variables, decorations, disassembly)
    by_binding = check_resources(stage, table, decorations, variables)
    check_constants_ubo(stage, by_binding["0"], table, decorations, members)
    if stage == "vertex":
        check_palettes_ubo(stage, by_binding["1"], table, decorations, members)


def main():
    parser = argparse.ArgumentParser(description="Compile skin.vert/skin.frag to an embedded SPIR-V header.")
    parser.add_argument("out", type=Path, help="output header path (game_skin_spv.h)")
    args = parser.parse_args()
    args.out.unlink(missing_ok=True)
    root = Path(__file__).resolve().parent
    sources = [("vertex", root / "skin.vert"), ("fragment", root / "skin.frag")]
    for _, source in sources:
        if not source.is_file():
            raise SystemExit(f"compile_skin: missing shader source {source}")
    glslang = sdk_tool("glslangValidator")
    spirv_val = sdk_tool("spirv-val")
    spirv_dis = sdk_tool("spirv-dis")

    arrays = []
    with tempfile.TemporaryDirectory(prefix="ogsr-skin-spv-") as work:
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
        "// Generated by compile_skin.py (Gemini 4 Hydrogen (Medium)). Do not edit.\n"
        "#pragma once\n"
        "#include <cstdint>\n\n"
        "namespace gamevk::skin_spv\n{\n"
        + "\n".join(arrays)
        + "} // namespace gamevk::skin_spv\n"
    )
    args.out.write_text(header, encoding="utf-8")


if __name__ == "__main__":
    main()
