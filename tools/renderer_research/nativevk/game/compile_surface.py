#!/usr/bin/env python3
"""Surface shader build: surface.vert/surface_tree.vert/surface.frag ->
embedded SPIR-V header.

GLM-5.3-flash (T3 Code), worker N4.2 GLSL.
Tree vertex stage (surface_tree.vert) by GLM-5.3-flash (T3 Code), worker
N4.3 GLSL.
Tree vertex hypothesis position arithmetic by GLM-5.3-flash (T3 Code),
worker N43Precision.

Usage:
    python -B compile_surface.py PATH_TO_OUTPUT_HEADER

Compiles surface.vert, surface_tree.vert and surface.frag next to this
script with the Vulkan SDK glslangValidator at --target-env vulkan1.2 (all
three stages), so the
cutout discard stays OpKill and no module requests the
DemoteToHelperInvocation capability, validates all three modules with
spirv-val
against vulkan1.3 and verifies the graphics interface against the spirv-dis
disassembly (a fragment module that lost OpKill or gained the demote
capability or op is rejected), then
writes the header with namespace gamevk::surface_spv and arrays vertex,
fragment and treeVertex. The contract mirrors the unlit static
VSMain/PSMain of
ogsr_engine/Include/level_surface_shader.h at 459263f0c with the world.vert
push-constant convention. Vertex stage: inputs are locations 0..4 (float3
position; float4 normal/tangent/binormal bound UNORM Color4x8 by the
pipeline; ivec2 Short2 texcoord), outputs are locations 0..2 (vec2 texcoord,
vec3 object normal, float view depth) plus the Position builtin. Tree vertex
stage (VSTree, the foliage instance transform of visual types 7/11): inputs
are locations 0..6 (float3 position, float4 normal, ivec4 Short4 texcoord,
float4 instance0..3), outputs are the same locations 0..2 plus the Position
builtin, with the same push constants and the N43Precision hypothesis C
position arithmetic: each instance-row dot() of the accepted N4.3 tree
stage is expanded to an explicit fused chain, per row the X product then
fma(Y, y, ...) then fma(Z, z, ...) then the plain W add, all precise (the
fma() calls emit GLSL.std.450 Fma ExtInsts, which glslang does not
decorate with NoContraction, so the fused shape is structural), while the
orderedDot3 normal sequence and the 2 * basis - 1 unpack keep the DX12
shape. The NoContraction requirement pins the real emitted count exactly:
12 decorations (6 position transform ops, 3 orderedDot3, 1 texcoord FMul,
2 basis unpack; measured with glslang 16.6.0), and any deviation is
rejected. Fragment stage: input location 0 vec2 texcoord, outputs
locations 0..2 uint visual
id + 1 and two vec4 rendered color outputs with alpha 1: location 1 is the
color attachment the N4.2 integration renders from and must carry
vec4(color.rgb, 1.0), identical to the location 2 display output, not the
N3 packed material word, and the precise terrain math must keep its
NoContraction decorations. Push constants are one 84-byte Block in every
stage: mat4 vp at offset 0 (column major, MatrixStride 16, the N3 byte
layout), uint visual at 64, uint material at 68, uint kind at 72, float
scale at 76 and float alphaRef at 80; RowMajor, shifted offsets, extra or
arrayed members are rejected. Fragment descriptors are exactly set 0
bindings 0..5 combined image samplers (sampler2D: float 2D, not depth, not
arrayed, not multisampled, Sampled 1) in Binding.images order base, mask,
detail R, G, B, A; duplicate bindings, other sets, arrays and other image
dimensions fail. No uniform blocks, storage buffers, separate images or
samplers are allowed in any stage. Tools resolve from $VULKAN_SDK/Bin
first, then PATH. On any failure the script exits non-zero and leaves no
header behind (a stale output is removed up front).
"""

import argparse
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

VERTEX_ENTRY = ("Vertex", "main")
FRAGMENT_ENTRY = ("Fragment", "main")
VERTEX_INPUTS = {0: "vec3", 1: "vec4", 2: "vec4", 3: "vec4", 4: "ivec2"}
VERTEX_OUTPUTS = {0: "vec2", 1: "vec3", 2: "float32"}
TREE_VERTEX_INPUTS = {0: "vec3", 1: "vec4", 2: "ivec4", 3: "vec4", 4: "vec4",
                      5: "vec4", 6: "vec4"}
TREE_VERTEX_OUTPUTS = VERTEX_OUTPUTS
# N43Precision hypothesis C: the position transform is the explicit fused
# chain (X product, fma(Y, y, ...), fma(Z, z, ...), plain W add); its fma()
# calls emit GLSL.std.450 Fma ExtInsts that glslang does not decorate with
# NoContraction, so the fused shape is structural and the real emission
# pins exactly 12 decorations: 6 position transform ops (per instance row
# 1 OpFMul product + 1 OpFAdd W add), the shared orderedDot3 multiply-add
# sequence (3), the texcoord OpFMul (1) and the 2 * basis - 1 unpack
# (multiply and subtract, 2). Measured with glslang 16.6.0 / SPIRV-Tools
# v2026.4; the emitted count must match exactly.
TREE_VERTEX_CONTRACTIONS = 12
FRAGMENT_INPUTS = {0: "vec2"}
FRAGMENT_OUTPUTS = {0: "uint32", 1: "vec4", 2: "vec4"}
PUSH_MEMBERS = [("mat4", 0), ("uint32", 64), ("uint32", 68), ("uint32", 72),
                ("float32", 76), ("float32", 80)]
BINDINGS = {0, 1, 2, 3, 4, 5}


def sdk_tool(name):
    """Resolve a Vulkan SDK tool: $VULKAN_SDK/Bin first, then PATH."""
    suffix = ".exe" if os.name == "nt" else ""
    sdk = os.environ.get("VULKAN_SDK")
    if sdk:
        candidate = Path(sdk) / "Bin" / (name + suffix)
        if candidate.is_file():
            return str(candidate)
    found = shutil.which(name)
    if found:
        return found
    raise SystemExit(f"compile_surface: {name} not found; set VULKAN_SDK or add the tool to PATH")


def run(command):
    result = subprocess.run([str(part) for part in command], capture_output=True, text=True)
    if result.returncode:
        detail = (result.stderr or result.stdout).strip()
        raise SystemExit(f"compile_surface: {' '.join(map(str, command))} failed:\n{detail}")
    return result.stdout


def parse_lines(disassembly):
    """Yield (result, opcode, operands) for each instruction line."""
    for raw in disassembly.splitlines():
        line = raw.strip()
        if not line:
            continue
        result = None
        if line.startswith("%"):
            name, separator, rest = line.partition(" = ")
            if separator and rest.startswith("Op"):
                result, line = name, rest
        words = line.split()
        if not words or not words[0].startswith("Op"):
            continue
        yield result, words[0][2:], words[1:]


def canonical(type_id, table):
    """Resolve a scalar, vector or matrix type id to its canonical name.

    Arrayed types are rejected on sight: only gl_PerVertex may contain an
    array and it is never passed through this function.
    """
    entry = table.get(type_id)
    if not entry:
        raise SystemExit(f"compile_surface: cannot resolve type {type_id}")
    opcode, operands = entry
    if opcode == "TypeInt":
        return {("32", "1"): "int32", ("32", "0"): "uint32"}.get((operands[0], operands[1]),
                                                                 f"int{operands[0]}x{operands[1]}")
    if opcode == "TypeFloat":
        return "float32" if operands[0] == "32" else f"float{operands[0]}"
    if opcode == "TypeVector":
        base = canonical(operands[0], table)
        prefix = {"float32": "vec", "int32": "ivec", "uint32": "uvec"}.get(base)
        if not prefix:
            raise SystemExit(f"compile_surface: unsupported vector element {base}")
        return f"{prefix}{operands[1]}"
    if opcode == "TypeMatrix":
        column = canonical(operands[0], table)
        if column != "vec4" or operands[1] != "4":
            raise SystemExit(f"compile_surface: expected mat4, got {column}x{operands[1]}")
        return "mat4"
    if opcode in ("TypeArray", "TypeRuntimeArray"):
        raise SystemExit("compile_surface: arrayed interface, block or descriptor type is not allowed")
    raise SystemExit(f"compile_surface: unexpected interface type {opcode}")


def collect(disassembly):
    """Index a spirv-dis listing into types, variables and decorations."""
    table = {}            # result id -> (opcode, operands)
    decorations = {}      # target id -> {decoration: [args]}
    members = {}          # (struct id, member index) -> {decoration: [args]}
    variables = {}        # result id -> (pointer type id, storage class)
    entries = []          # (model, entry id, name literal)
    modes = []            # (target id, execution mode)
    contractions = 0
    kills = 0             # OpKill count: the cutout discard must terminate with OpKill
    demotes = 0           # OpDemoteToHelperInvocation count: rejected in the fragment stage
    capabilities = set()  # declared capabilities: DemoteToHelperInvocation is rejected
    for result, opcode, operands in parse_lines(disassembly):
        if result is not None:
            table[result] = (opcode, operands)
        if opcode == "EntryPoint":
            entries.append((operands[0], operands[1], operands[2].strip('"')))
        elif opcode == "ExecutionMode":
            modes.append((operands[0], operands[1]))
        elif opcode == "Capability":
            capabilities.add(operands[0])
        elif opcode == "Decorate":
            decorations.setdefault(operands[0], {})[operands[1]] = operands[2:]
            if operands[1] == "NoContraction":
                contractions += 1
        elif opcode == "MemberDecorate" and len(operands) >= 3:
            members.setdefault((operands[0], operands[1]), {})[operands[2]] = operands[3:]
        elif opcode == "Variable" and result is not None and len(operands) >= 2:
            variables[result] = (operands[0], operands[1])
        elif opcode == "Kill":
            kills += 1
        elif opcode == "DemoteToHelperInvocation":
            demotes += 1
    return table, decorations, members, variables, entries, modes, contractions, kills, demotes, capabilities


def check_entry(expected, entries, modes=None):
    models = [(model, name) for model, _, name in entries]
    if models != [expected]:
        raise SystemExit(f"compile_surface: expected a single {expected[0]} 'main' entry point, got {models}")
    if modes is not None:
        entry_id = entries[0][1]
        if (entry_id, "OriginUpperLeft") not in modes:
            raise SystemExit("compile_surface: fragment entry point lacks OriginUpperLeft")


def located(variables, decorations, table, storage):
    """Location -> canonical type for one storage class, rejecting duplicates."""
    found = {}
    for var, (type_id, var_storage) in variables.items():
        if var_storage != storage:
            continue
        marks = decorations.get(var, {})
        if "Location" not in marks:
            continue
        location = int(marks["Location"][0])
        if location in found:
            raise SystemExit(f"compile_surface: duplicate location {location} ({var}, {found[location]})")
        pointer = table.get(type_id)
        if not pointer or pointer[0] != "TypePointer":
            raise SystemExit(f"compile_surface: interface variable {var} is not a pointer")
        found[location] = canonical(pointer[1][1], table)
    return found


def block_struct(table, decorations, type_id):
    """Struct result id when the pointer's pointee is a Block-decorated struct."""
    pointer = table.get(type_id)
    if not pointer or pointer[0] != "TypePointer":
        return None
    struct_id = pointer[1][1]
    pointee = table.get(struct_id)
    if pointee and pointee[0] == "TypeStruct" and "Block" in decorations.get(struct_id, {}):
        return struct_id
    return None


def check_stage_resources(stage, table, decorations, variables):
    """Only inputs, outputs and one push constant block may exist."""
    allowed = ("Input", "Output", "PushConstant", "Function")
    if stage == "fragment":
        allowed += ("UniformConstant",)  # the six combined image samplers, checked below
    for var, (type_id, storage) in variables.items():
        if storage not in allowed:
            raise SystemExit(f"compile_surface: {stage} variable {var} has storage class {storage}")
        marks = decorations.get(var, {})
        if "DescriptorSet" in marks and stage != "fragment":  # fragment descriptors are checked exactly below
            raise SystemExit(f"compile_surface: {stage} variable {var} carries a descriptor")
        if storage in ("Input", "Output") and "BuiltIn" not in marks and "Location" not in marks:
            if block_struct(table, decorations, type_id) is None:
                raise SystemExit(f"compile_surface: {stage} interface variable {var} has neither a builtin nor a location")
    push = [var for var, (_, storage) in variables.items() if storage == "PushConstant"]
    if len(push) != 1:
        raise SystemExit(f"compile_surface: expected one {stage} push constant block, got {len(push)}")
    return push[0]


def check_push_constants(stage, var, table, decorations, members):
    """One 84-byte Block: mat4 at 0, three uints, scale and alphaRef."""
    pointer = table.get(table[var][1][0])
    if not pointer or pointer[0] != "TypePointer" or table[var][1][1] != "PushConstant":
        raise SystemExit(f"compile_surface: {stage} push constant variable {var} is malformed")
    struct_id = pointer[1][1]
    structure = table.get(struct_id)
    if not structure or structure[0] != "TypeStruct":
        raise SystemExit(f"compile_surface: {stage} push constant block is not a struct")
    if "Block" not in decorations.get(struct_id, {}):
        raise SystemExit(f"compile_surface: {stage} push constant block is not decorated Block")
    found = []
    for index, member_id in enumerate(structure[1]):
        marks = members.get((struct_id, str(index)), {})
        offset = marks.get("Offset")
        found.append((canonical(member_id, table), int(offset[0]) if offset else None))
    if found != PUSH_MEMBERS:
        raise SystemExit(f"compile_surface: {stage} push constant members {found} "
                         "differ from the surface contract")
    matrix = members.get((struct_id, "0"), {})
    if "RowMajor" in matrix or "ColMajor" not in matrix or matrix.get("MatrixStride") != ["16"]:
        raise SystemExit(f"compile_surface: {stage} push constant matrix member must be "
                         f"column major with MatrixStride 16, got {matrix}")


def check_descriptors(variables, decorations, table):
    """Set 0 bindings 0..5, each a float 2D combined image sampler."""
    found = {}
    for var, (type_id, storage) in variables.items():
        marks = decorations.get(var, {})
        if storage == "UniformConstant" and "DescriptorSet" not in marks and "Binding" not in marks:
            raise SystemExit(f"compile_surface: variable {var} is an undeclared sampler")
        if "DescriptorSet" not in marks and "Binding" not in marks:
            continue
        if "DescriptorSet" not in marks or "Binding" not in marks:
            raise SystemExit(f"compile_surface: variable {var} has a partial descriptor decoration")
        if marks["DescriptorSet"] != ["0"]:
            raise SystemExit(f"compile_surface: variable {var} is not in descriptor set 0")
        binding = int(marks["Binding"][0])
        if binding in found:
            raise SystemExit(f"compile_surface: duplicate descriptor binding {binding} ({var}, {found[binding]})")
        if storage != "UniformConstant":
            raise SystemExit(f"compile_surface: binding {binding} has storage class {storage}, "
                             "not UniformConstant")
        pointer = table.get(type_id)
        if not pointer or pointer[0] != "TypePointer":
            raise SystemExit(f"compile_surface: binding {binding} variable {var} is not a pointer")
        sampled = table.get(pointer[1][1])
        if sampled and sampled[0] in ("TypeArray", "TypeRuntimeArray"):
            raise SystemExit(f"compile_surface: binding {binding} descriptor type is arrayed")
        if not sampled or sampled[0] != "TypeSampledImage":
            raise SystemExit(f"compile_surface: binding {binding} is not a combined image sampler")
        image = table.get(sampled[1][0])
        if not image or image[0] != "TypeImage" or len(image[1]) < 7:
            raise SystemExit(f"compile_surface: binding {binding} has no image type")
        kind = image[1]
        # OpTypeImage operands: sampled type, Dim, Depth, Arrayed, Multisampled,
        # Sampled, Format.
        if canonical(kind[0], table) != "float32":
            raise SystemExit(f"compile_surface: binding {binding} does not sample float32")
        if kind[1] != "2D":
            raise SystemExit(f"compile_surface: binding {binding} image dimension is {kind[1]}, not 2D")
        if kind[2] != "0":
            raise SystemExit(f"compile_surface: binding {binding} image is a depth image")
        if kind[3] != "0":
            raise SystemExit(f"compile_surface: binding {binding} image is arrayed")
        if kind[4] != "0":
            raise SystemExit(f"compile_surface: binding {binding} image is multisampled")
        if kind[5] != "1" or kind[6] != "Unknown":
            raise SystemExit(f"compile_surface: binding {binding} image is not a sampled unknown-format image")
        found[binding] = "sampled image"
    if set(found) != BINDINGS:
        raise SystemExit(f"compile_surface: fragment descriptor bindings {sorted(found)} differ "
                         f"from expected {sorted(BINDINGS)}")


def check_module(stage, disassembly):
    table, decorations, members, variables, entries, modes, contractions, kills, demotes, capabilities = collect(disassembly)
    if stage == "vertex":
        check_entry(VERTEX_ENTRY, entries)
        if located(variables, decorations, table, "Input") != VERTEX_INPUTS:
            raise SystemExit("compile_surface: vertex inputs differ from the surface contract")
        outputs = located(variables, decorations, table, "Output")
        if outputs != VERTEX_OUTPUTS:
            raise SystemExit(f"compile_surface: vertex outputs {outputs} differ from the surface contract")
        if contractions < 1:
            raise SystemExit("compile_surface: vertex math lost its NoContraction (precise) decorations")
    elif stage == "treeVertex":
        check_entry(VERTEX_ENTRY, entries)
        if located(variables, decorations, table, "Input") != TREE_VERTEX_INPUTS:
            raise SystemExit("compile_surface: tree vertex inputs differ from the tree input contract")
        outputs = located(variables, decorations, table, "Output")
        if outputs != TREE_VERTEX_OUTPUTS:
            raise SystemExit(f"compile_surface: tree vertex outputs {outputs} differ from the tree output contract")
        if contractions != TREE_VERTEX_CONTRACTIONS:
            raise SystemExit(f"compile_surface: tree vertex math carries {contractions} "
                             "NoContraction (precise) decorations, differing from the "
                             f"pinned {TREE_VERTEX_CONTRACTIONS} of the emitted transform")
    else:
        check_entry(FRAGMENT_ENTRY, entries, modes)
        if located(variables, decorations, table, "Input") != FRAGMENT_INPUTS:
            raise SystemExit("compile_surface: fragment inputs differ from the surface contract")
        outputs = located(variables, decorations, table, "Output")
        if outputs != FRAGMENT_OUTPUTS:
            raise SystemExit(f"compile_surface: fragment outputs {outputs} differ from the surface contract")
        if contractions < 8:
            raise SystemExit("compile_surface: fragment terrain math lost its NoContraction "
                             "(precise) decorations")
        if "DemoteToHelperInvocation" in capabilities or demotes:
            raise SystemExit("compile_surface: fragment module requests DemoteToHelperInvocation; "
                             "the cutout discard must compile to OpKill (--target-env vulkan1.2)")
        if kills < 1:
            raise SystemExit("compile_surface: fragment module lost OpKill for the cutout discard")
        check_descriptors(variables, decorations, table)
    push = check_stage_resources(stage, table, decorations, variables)
    check_push_constants(stage, push, table, decorations, members)


def array(name, data):
    words = struct.unpack(f"<{len(data) // 4}I", data)
    lines = ["    " + ", ".join(f"0x{word:08x}u" for word in words[i:i + 8]) + "," for i in range(0, len(words), 8)]
    return f"inline constexpr std::uint32_t {name}[] = {{\n" + "\n".join(lines) + "\n};\n"


def main():
    parser = argparse.ArgumentParser(description="Compile surface.vert/surface_tree.vert/surface.frag to an embedded SPIR-V header.")
    parser.add_argument("out", type=Path, help="output header path (the CMake target names it game_surface_spv.h)")
    args = parser.parse_args()
    root = Path(__file__).resolve().parent
    sources = [("vertex", root / "surface.vert"), ("fragment", root / "surface.frag"),
               ("treeVertex", root / "surface_tree.vert")]
    for _, source in sources:
        if not source.is_file():
            raise SystemExit(f"compile_surface: missing shader source {source}")
    glslang = sdk_tool("glslangValidator")
    spirv_val = sdk_tool("spirv-val")
    spirv_dis = sdk_tool("spirv-dis")

    args.out.unlink(missing_ok=True)  # a failed run must not leave a stale header
    with tempfile.TemporaryDirectory(prefix="ogsr-surface-spv-") as work:
        modules = {}
        for stage, source in sources:
            module = Path(work) / f"surface.{stage}.spv"
            run([glslang, "-V", "--target-env", "vulkan1.2", "-S", "frag" if stage == "fragment" else "vert",
                 source, "-o", module])
            run([spirv_val, "--target-env", "vulkan1.3", module])
            check_module(stage, run([spirv_dis, module]))
            modules[stage] = module
        header = "\n".join((
            "// Generated from surface.vert, surface_tree.vert and surface.frag by compile_surface.py.",
            "// GLM-5.3-flash (T3 Code), worker N4.2 GLSL.",
            "// Tree vertex stage by GLM-5.3-flash (T3 Code), worker N4.3 GLSL.",
            "// Tree vertex hypothesis C position arithmetic by GLM-5.3-flash (T3",
            "// Code), worker N43Precision.",
            "#pragma once",
            "#include <cstdint>",
            "namespace gamevk::surface_spv {",
            array("vertex", modules["vertex"].read_bytes()),
            array("fragment", modules["fragment"].read_bytes()),
            array("treeVertex", modules["treeVertex"].read_bytes()),
            "}",
        ))
        temporary = args.out.with_suffix(".tmp")
        temporary.write_text(header, encoding="utf-8")
        temporary.replace(args.out)
    print(f"compile_surface: wrote {args.out}")


if __name__ == "__main__":
    main()
