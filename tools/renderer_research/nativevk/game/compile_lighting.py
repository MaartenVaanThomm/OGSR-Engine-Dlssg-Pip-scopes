#!/usr/bin/env python3
"""Lighting shader build: surface.frag -DLIT=1, sky.vert and sky.frag ->
embedded SPIR-V header.

GLM-5.3-flash (T3 Code), worker N4.4 GLSL.
Sky cross/gradient FXC-order revision by GLM-5.3-flash (T3 Code), worker
N4.4 Sky.
Lit fog FXC-order revision by Gemini 4 Hydrogen (Medium) (T3 Code),
worker N62Fog.
sdk_tool, run, parse_lines, canonical, collect, located, block_struct,
check_push_constants and the header array emitter are reused from
compile_surface.py (GLM-5.3-flash (T3 Code), workers N4.2/N4.3 GLSL); their
failure messages keep the compile_surface prefix. compile_surface.py itself
stays untouched and keeps building the unlit header.

Usage:
    python -B compile_lighting.py PATH_TO_OUTPUT_HEADER

Compiles surface.frag with -DLIT=1 (litFragment), sky.vert (skyVertex) and
sky.frag (skyFragment) next to this script with the Vulkan SDK
glslangValidator at --target-env vulkan1.2 (so the cutout discard of the
lit variant stays OpKill and no module requests the DemoteToHelperInvocation
capability), validates all three modules with spirv-val against vulkan1.3
and verifies the graphics interface against the spirv-dis disassembly, then
writes the header with namespace gamevk::lighting_spv and arrays
litFragment, skyVertex and skyFragment.

Contract, mirroring PSMain lit != 0, VSSky and PSSky of
ogsr_engine/Include/level_surface_shader.h at 459263f0c:

- litFragment (surface.frag -DLIT=1) is the unlit N4.2 fragment plus the
  lighting block: it keeps the unlit material arithmetic, the diagnostic
  magenta (vec4(1, 0, 1, 1) for kind == 0, never lit) and the cutout
  OpKill. Inputs are locations 0..2 (vec2 uv, vec3 objectNormal,
  float viewDepth = clip W), outputs are locations 0..2 (uint visual + 1
  and two vec4 rendered color outputs with alpha 1). Set 0 bindings 0..5
  are the same six combined image samplers as the unlit build. The FMix
  extended instruction is rejected: PSMain.asm (FXC 10.1 /Ges /O3) lowers
  the fog lerp to delta = fog.xyz - litColor, scaled = fogFactor * delta,
  result = litColor + scaled, so the module must carry that unfused shape.
  The NoContraction floor of 34 keeps the unlit terrain math (14
  decorations) plus the lit irradiance/fog chains (20 more, 34 measured with
  glslang 16.6.0).
- skyVertex mirrors VSSky: no attributes, push constants or descriptors;
  the only input is the VertexIndex builtin (gl_VertexIndex 0..2), output
  location 0 is the vec2 NDC pair plus the Position builtin, and the
  (-1,-1)/(3,-1)/(-1,3) NDC constants must be present. The host renders
  with a negative-height viewport, so the NDC stays unchanged.
- skyFragment mirrors PSSky: input location 0 vec2 ndc, outputs locations
  0..2 as above with the geometry id stored as constant zero (sky never
  writes visual + 1) and alpha 1 in both rendered outputs. No samplers and
  no OpKill: PSSky never clips. The InverseSqrt, Pow and SmoothStep
  extended instructions must survive (normalized ray reconstruction,
  pow(cosine, 128) and smoothstep(0.99992, 0.99997) sun disc), with the
  disassembled 128/0.999920011/0.999970019 float constants. The Cross and
  FMix extended instructions are rejected: PSSky.asm (FXC 10.1 /Ges /O3)
  lowers cross(x, y) to two separate precise multiplies of the swizzled
  plane vectors minus their difference (x.yzx * y.zxy and x.zxy * y.yzx,
  one mul, mul, sub) and lowers the fog gradient to the separate
  mul/sub/mul/add chain fog + gradientFactor * (2 * sky - fog), so the
  module must carry exactly that unfused shape. NoContraction floor of 23
  pins the measured emission of the unfused chains (the explicit chain
  keeps the ray/column reconstruction decorated by usage, so only dropping
  the precise qualifiers themselves loses decorations: dropping every one
  collapses to 0 and fails).
- Both fragments carry the unchanged 84-byte push constant block (mat4 vp
  at 0 column major/MatrixStride 16, uint visual 64, uint material 68,
  uint kind 72, float scale 76, float alphaRef 80) and exactly one extra
  descriptor: the level_view::Atmosphere UBO as five std140 vec4 members
  at offsets 0, 16, 32, 48, 64 (sky+fogNear, fog+fogFar, sun+pad,
  direction+pad, ambient+pad) at set 1 binding 0. Row-major or shifted
  push members, other UBO offsets, other sets/bindings or unexpected
  descriptors are rejected.

Tools resolve from $VULKAN_SDK/Bin first, then PATH, as in
compile_surface.py. On any failure the script exits non-zero and leaves no
header behind (a stale output is removed up front).
"""

import argparse
from pathlib import Path
import tempfile

from compile_surface import (PUSH_MEMBERS, array, block_struct, canonical,
                             check_entry, check_descriptors, check_push_constants,
                             collect, located, parse_lines, run, sdk_tool)

VERTEX_ENTRY = ("Vertex", "main")
FRAGMENT_ENTRY = ("Fragment", "main")
LIT_FRAGMENT_INPUTS = {0: "vec2", 1: "vec3", 2: "float32"}
FRAGMENT_OUTPUTS = {0: "uint32", 1: "vec4", 2: "vec4"}
SKY_VERTEX_INPUTS = {}
SKY_VERTEX_OUTPUTS = {0: "vec2"}
SKY_FRAGMENT_INPUTS = {0: "vec2"}
# Measured with VulkanSDK 1.4.363.0 (glslang 16.6.0): litFragment 34
# (unlit terrain 14 + lighting and explicit FXC fog chains 20), skyFragment
# 23 with the explicit FXC cross and gradient chains (the pre-B build
# measured 17, and a probe dropping the precise qualifiers of the
# ray/column locals now keeps 23 because the explicit chain propagates
# precision by usage), and every build collapses to 0 when every precise
# qualifier is dropped.
LIT_FRAGMENT_CONTRACTIONS = 34
SKY_FRAGMENT_CONTRACTIONS = 23
# level_view::Atmosphere as five std140 vec4s: sky+fogNear, fog+fogFar,
# sun+pad, direction+pad, ambient+pad (80 bytes).
ATMOSPHERE_MEMBERS = [("vec4", 0), ("vec4", 16), ("vec4", 32), ("vec4", 48),
                      ("vec4", 64)]
LIT_DESCRIPTOR_PAIRS = {("0", str(b)) for b in range(6)} | {("1", "0")}
SKY_DESCRIPTOR_PAIRS = {("1", "0")}
# The PSSky.asm (FXC 10.1 /Ges /O3) cross swizzles: x.yzx * y.zxy and
# x.zxy * y.yzx (mul r1, r2.zxyz, r3.yzxy / mul r2, r2.xyzx, r3.xyzx),
# subtracted in that order (add r1, r1, -r2).
SKY_CROSS_YZX = ("1", "2", "0")
SKY_CROSS_ZXY = ("2", "0", "1")


def extinst_counts(disassembly):
    """Count of each GLSL.std.450 extended instruction used."""
    counts = {}
    for _, opcode, operands in parse_lines(disassembly):
        if opcode == "ExtInst" and len(operands) >= 3:
            counts[operands[2]] = counts.get(operands[2], 0) + 1
    return counts


def check_sky_cross(table, disassembly):
    """The explicit PSSky.asm cross decomposition instead of the Cross
    extended instruction: exactly two multiplies, each pairing the .yzx
    swizzle of one ray plane vector with the .zxy swizzle of the other in
    the FXC operand order, and one subtract of those two products."""
    failure = ("compile_lighting: skyFragment cross swizzles differ from the FXC "
               "x.yzx * y.zxy - x.zxy * y.yzx plane decomposition")
    stores = {}
    for _, opcode, operands in parse_lines(disassembly):
        if opcode == "Store" and len(operands) == 2:
            stores.setdefault(operands[0], []).append(operands[1])

    def written_value(value):
        load = table.get(value)
        if not load or load[0] != "Load":
            return value
        written = stores.get(load[1][1], [])
        return written[0] if len(written) == 1 else None

    swizzles = {}
    for result, opcode, operands in parse_lines(disassembly):
        if opcode != "VectorShuffle" or len(operands) != 6 or operands[0] != "%v3float":
            continue
        load = table.get(operands[1])
        if not load or load[0] != "Load":
            continue
        swizzles[result] = (tuple(operands[3:]), load[1][1])
    products = []
    for result, opcode, operands in parse_lines(disassembly):
        if opcode != "FMul" or len(operands) != 3 or operands[0] != "%v3float":
            continue
        left, right = swizzles.get(operands[1]), swizzles.get(operands[2])
        if not left or not right:
            continue
        if left[1] == right[1] or {left[0], right[0]} != {SKY_CROSS_YZX, SKY_CROSS_ZXY}:
            continue
        products.append((result, left[1], left[0], right[1], right[0]))
    if len(products) != 2:
        raise SystemExit(f"{failure} ({len(products)} swizzled multiplies)")
    first, second = products
    if (first[1], first[3]) != (second[1], second[3]) or first[2] == second[2]:
        raise SystemExit(f"{failure} (pairings {first[2:]} and {second[2:]})")
    differences = [(written_value(operands[1]), written_value(operands[2]))
                   for _, opcode, operands in parse_lines(disassembly)
                   if opcode == "FSub" and len(operands) == 3 and operands[0] == "%v3float"]
    results = {first[0], second[0]}
    if sum(1 for left, right in differences
           if left in results and right in results and left != right) != 1:
        raise SystemExit(f"{failure} (the products are not subtracted in order)")


def is_constant(table, operand, opcode, operands):
    return table.get(operand) == (opcode, operands)


def check_resources(stage, table, decorations, variables):
    """Inputs, outputs, the one push constant block per fragment (skyVertex
    declares none) and exactly one Atmosphere uniform block per fragment;
    every interface variable needs a builtin or a location and descriptors
    must match the per-stage pair allowlist."""
    allowed = ("Input", "Output", "PushConstant", "Function")
    if stage in ("litFragment", "skyFragment"):
        allowed += ("UniformConstant", "Uniform")
    pairs = LIT_DESCRIPTOR_PAIRS if stage == "litFragment" else SKY_DESCRIPTOR_PAIRS
    for var, (type_id, storage) in variables.items():
        if storage not in allowed:
            raise SystemExit(f"compile_lighting: {stage} variable {var} has storage class {storage}")
        marks = decorations.get(var, {})
        if "DescriptorSet" in marks:
            if storage == "UniformConstant" and stage == "skyFragment":
                raise SystemExit(f"compile_lighting: skyFragment must declare no samplers, found {var}")
            pair = (marks["DescriptorSet"][0], marks["Binding"][0])
            if pair not in pairs:
                raise SystemExit(f"compile_lighting: {stage} descriptor set/binding {pair} on {var} "
                                 "is not part of the lighting contract")
        if storage in ("Input", "Output") and "BuiltIn" not in marks and "Location" not in marks:
            if block_struct(table, decorations, type_id) is None:
                raise SystemExit(f"compile_lighting: {stage} interface variable {var} has neither a builtin nor a location")
    push = [var for var, (_, storage) in variables.items() if storage == "PushConstant"]
    expected_push = 0 if stage == "skyVertex" else 1
    if len(push) != expected_push:
        raise SystemExit(f"compile_lighting: expected {expected_push} {stage} push constant block(s), got {len(push)}")
    uniforms = [var for var, (_, storage) in variables.items() if storage == "Uniform"]
    if stage == "skyVertex":
        if uniforms:
            raise SystemExit(f"compile_lighting: skyVertex must declare no uniform blocks, found {uniforms}")
        return None, None
    if len(uniforms) != 1:
        raise SystemExit(f"compile_lighting: expected one {stage} Atmosphere uniform block, got {len(uniforms)}")
    return push[0], uniforms[0]


def check_atmosphere(stage, var, table, decorations, members):
    """The exact 80-byte level_view::Atmosphere layout at set 1 binding 0."""
    marks = decorations.get(var, {})
    if marks.get("DescriptorSet") != ["1"] or marks.get("Binding") != ["0"]:
        raise SystemExit(f"compile_lighting: {stage} atmosphere UBO must be at set 1 binding 0, got {marks}")
    pointer = table.get(table[var][1][0])
    if not pointer or pointer[0] != "TypePointer":
        raise SystemExit(f"compile_lighting: {stage} atmosphere UBO variable {var} is malformed")
    struct_id = pointer[1][1]
    structure = table.get(struct_id)
    if not structure or structure[0] != "TypeStruct" or "Block" not in decorations.get(struct_id, {}):
        raise SystemExit(f"compile_lighting: {stage} atmosphere UBO is not a Block-decorated struct")
    found = []
    for index, member_id in enumerate(structure[1]):
        member = members.get((struct_id, str(index)), {})
        offset = member.get("Offset")
        found.append((canonical(member_id, table), int(offset[0]) if offset else None))
    if found != ATMOSPHERE_MEMBERS:
        raise SystemExit(f"compile_lighting: {stage} atmosphere UBO members {found} differ from the "
                         "level_view::Atmosphere layout (five vec4s at 0/16/32/48/64)")


def stored_value(disassembly, target):
    """The value id of the (single) OpStore into an output variable."""
    stored = [operands[1] for _, opcode, operands in parse_lines(disassembly)
              if opcode == "Store" and operands and operands[0] == target]
    if len(stored) != 1:
        raise SystemExit(f"compile_lighting: expected one store to output {target}, got {len(stored)}")
    return stored[0]


def check_output_constant(table, value, opcode, operands, what):
    if not is_constant(table, value, opcode, operands):
        raise SystemExit(f"compile_lighting: {what} must store the literal constant, got {table.get(value)}")


def check_composite_alpha(table, value, what):
    entry = table.get(value)
    if not entry or entry[0] != "CompositeConstruct":
        raise SystemExit(f"compile_lighting: {what} must be a composite with alpha 1, got {entry}")
    if not any(is_constant(table, operand, "Constant", ["%float", "1"]) for operand in entry[1]):
        raise SystemExit(f"compile_lighting: {what} alpha is not the float 1 constant")


def output_at(stage, table, variables, decorations, location, expected_type):
    for var, (type_id, storage) in variables.items():
        marks = decorations.get(var, {})
        if storage == "Output" and marks.get("Location") == [str(location)]:
            pointer = table.get(type_id)
            found = canonical(pointer[1][1], table) if pointer and pointer[0] == "TypePointer" else None
            if found != expected_type:
                raise SystemExit(f"compile_lighting: {stage} output location {location} is {found}, not {expected_type}")
            return var
    raise SystemExit(f"compile_lighting: {stage} has no output at location {location}")


def check_lit_fragment(disassembly):
    table, decorations, members, variables, entries, modes, contractions, kills, demotes, capabilities = collect(disassembly)
    check_entry(FRAGMENT_ENTRY, entries, modes)
    if located(variables, decorations, table, "Input") != LIT_FRAGMENT_INPUTS:
        raise SystemExit("compile_lighting: litFragment inputs differ from the lighting contract")
    if located(variables, decorations, table, "Output") != FRAGMENT_OUTPUTS:
        raise SystemExit("compile_lighting: litFragment outputs differ from the surface contract")
    if "DemoteToHelperInvocation" in capabilities or demotes:
        raise SystemExit("compile_lighting: litFragment requests DemoteToHelperInvocation; "
                         "the cutout discard must compile to OpKill (--target-env vulkan1.2)")
    if kills < 1:
        raise SystemExit("compile_lighting: litFragment lost OpKill for the cutout discard")
    if contractions < LIT_FRAGMENT_CONTRACTIONS:
        raise SystemExit(f"compile_lighting: litFragment math lost its NoContraction (precise) "
                         f"decorations ({contractions} < {LIT_FRAGMENT_CONTRACTIONS})")
    counts = extinst_counts(disassembly)
    if counts.get("InverseSqrt", 0) < 1:
        raise SystemExit("compile_lighting: litFragment lost the inversesqrt of normalized()")
    if counts.get("FMix", 0):
        raise SystemExit("compile_lighting: litFragment must not use the FMix extended "
                         "instruction; the fog blend is the explicit FXC "
                         "litColor + fogFactor * (fog - litColor) chain")
    composite = [operands for _, opcode, operands in parse_lines(disassembly) if opcode == "ConstantComposite"]
    magenta = [ops for ops in composite if len(ops) == 5 and ops[0] == "%v4float"
               and is_constant(table, ops[1], "Constant", ["%float", "1"])
               and is_constant(table, ops[2], "Constant", ["%float", "0"])
               and is_constant(table, ops[3], "Constant", ["%float", "1"])
               and is_constant(table, ops[4], "Constant", ["%float", "1"])]
    if not magenta:
        raise SystemExit("compile_lighting: litFragment lost the diagnostic magenta vec4(1, 0, 1, 1)")
    push, atmosphere = check_resources("litFragment", table, decorations, variables)
    check_push_constants("litFragment", push, table, decorations, members)
    samplers = {var: types for var, types in variables.items() if types[1] == "UniformConstant"}
    check_descriptors(samplers, decorations, table)
    check_atmosphere("litFragment", atmosphere, table, decorations, members)


def check_sky_vertex(disassembly):
    table, decorations, members, variables, entries, modes, contractions, kills, demotes, capabilities = collect(disassembly)
    check_entry(VERTEX_ENTRY, entries)
    if located(variables, decorations, table, "Input") != SKY_VERTEX_INPUTS:
        raise SystemExit("compile_lighting: skyVertex inputs differ from the sky contract")
    if located(variables, decorations, table, "Output") != SKY_VERTEX_OUTPUTS:
        raise SystemExit("compile_lighting: skyVertex outputs differ from the sky contract")
    if not any(storage == "Input" and decorations.get(var, {}).get("BuiltIn") == ["VertexIndex"]
               for var, (_, storage) in variables.items()):
        raise SystemExit("compile_lighting: skyVertex lost the VertexIndex builtin (gl_VertexIndex)")
    if ("Constant", ["%float", "-1"]) not in table.values() or ("Constant", ["%float", "3"]) not in table.values():
        raise SystemExit("compile_lighting: skyVertex lost the (-1,-1)/(3,-1)/(-1,3) NDC constants")
    check_resources("skyVertex", table, decorations, variables)


def check_sky_fragment(disassembly):
    table, decorations, members, variables, entries, modes, contractions, kills, demotes, capabilities = collect(disassembly)
    check_entry(FRAGMENT_ENTRY, entries, modes)
    if located(variables, decorations, table, "Input") != SKY_FRAGMENT_INPUTS:
        raise SystemExit("compile_lighting: skyFragment inputs differ from the sky contract")
    if located(variables, decorations, table, "Output") != FRAGMENT_OUTPUTS:
        raise SystemExit("compile_lighting: skyFragment outputs differ from the surface contract")
    if "DemoteToHelperInvocation" in capabilities or demotes or kills:
        raise SystemExit("compile_lighting: skyFragment must not kill or demote: PSSky never clips")
    counts = extinst_counts(disassembly)
    for instruction in ("InverseSqrt", "Pow", "SmoothStep"):
        if counts.get(instruction, 0) < 1:
            raise SystemExit(f"compile_lighting: skyFragment lost the {instruction} extended instruction")
    if counts.get("Cross", 0):
        raise SystemExit("compile_lighting: skyFragment must not use the Cross extended "
                         "instruction; the ray is the explicit FXC swizzle decomposition")
    if counts.get("FMix", 0):
        raise SystemExit("compile_lighting: skyFragment must not use the FMix extended "
                         "instruction; the gradient is the explicit FXC "
                         "fog + gradientFactor * (2 * sky - fog) chain")
    check_sky_cross(table, disassembly)
    if contractions < SKY_FRAGMENT_CONTRACTIONS:
        raise SystemExit(f"compile_lighting: skyFragment math lost its NoContraction (precise) "
                         f"decorations ({contractions} < {SKY_FRAGMENT_CONTRACTIONS})")
    for constant in ("128", "0.999920011", "0.999970019"):
        if ("Constant", ["%float", constant]) not in table.values():
            raise SystemExit(f"compile_lighting: skyFragment lost the sun disc float constant {constant}")
    id_output = output_at("skyFragment", table, variables, decorations, 0, "uint32")
    check_output_constant(table, stored_value(disassembly, id_output),
                          "Constant", ["%uint", "0"], "the sky geometry id")
    for location in (1, 2):
        color_output = output_at("skyFragment", table, variables, decorations, location, "vec4")
        check_composite_alpha(table, stored_value(disassembly, color_output),
                              f"skyFragment output location {location}")
    push, atmosphere = check_resources("skyFragment", table, decorations, variables)
    check_push_constants("skyFragment", push, table, decorations, members)
    check_atmosphere("skyFragment", atmosphere, table, decorations, members)


def main():
    parser = argparse.ArgumentParser(description="Compile surface.frag (-DLIT=1), sky.vert and sky.frag to an embedded SPIR-V header.")
    parser.add_argument("out", type=Path, help="output header path (the CMake target names it game_lighting_spv.h)")
    args = parser.parse_args()
    root = Path(__file__).resolve().parent
    sources = [("litFragment", root / "surface.frag"), ("skyVertex", root / "sky.vert"),
               ("skyFragment", root / "sky.frag")]
    for _, source in sources:
        if not source.is_file():
            raise SystemExit(f"compile_lighting: missing shader source {source}")
    glslang = sdk_tool("glslangValidator")
    spirv_val = sdk_tool("spirv-val")
    spirv_dis = sdk_tool("spirv-dis")

    args.out.unlink(missing_ok=True)  # a failed run must not leave a stale header
    with tempfile.TemporaryDirectory(prefix="ogsr-lighting-spv-") as work:
        modules = {}
        for stage, source in sources:
            module = Path(work) / f"lighting.{stage}.spv"
            defines = ["-DLIT=1"] if stage == "litFragment" else []
            run([glslang, "-V", "--target-env", "vulkan1.2",
                 "-S", "frag" if stage.endswith("Fragment") else "vert"]
                + defines + [source, "-o", module])
            run([spirv_val, "--target-env", "vulkan1.3", module])
            disassembly = run([spirv_dis, module])
            if stage == "litFragment":
                check_lit_fragment(disassembly)
            elif stage == "skyVertex":
                check_sky_vertex(disassembly)
            else:
                check_sky_fragment(disassembly)
            modules[stage] = module
        header = "\n".join((
            "// Generated from surface.frag (-DLIT=1), sky.vert and sky.frag by compile_lighting.py.",
            "// GLM-5.3-flash (T3 Code), worker N4.4 GLSL.",
            "// Sky cross/gradient FXC-order revision by GLM-5.3-flash (T3 Code), worker N4.4 Sky.",
            "// Lit fog FXC-order revision by Gemini 4 Hydrogen (Medium) (T3 Code), worker N62Fog.",
            "#pragma once",
            "#include <cstdint>",
            "namespace gamevk::lighting_spv {",
            array("litFragment", modules["litFragment"].read_bytes()),
            array("skyVertex", modules["skyVertex"].read_bytes()),
            array("skyFragment", modules["skyFragment"].read_bytes()),
            "}",
        ))
        temporary = args.out.with_suffix(".tmp")
        temporary.write_text(header, encoding="utf-8")
        temporary.replace(args.out)
    print(f"compile_lighting: wrote {args.out}")


if __name__ == "__main__":
    main()
