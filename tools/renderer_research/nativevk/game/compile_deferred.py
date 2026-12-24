#!/usr/bin/env python3
"""Deferred level-lighting shader build: the eight imported level_*_shader.h
HLSL headers -> one embedded SPIR-V header with the 22 M1 deferred modules
and the N7 V3b surfaceArefPSMain variant (Claude Sonnet 5.6).

GLM-5.3-flash (T3 Code), worker N71Shaders, December 2026.
Shader sources keep their original authors: the eight imported DX12 N7 M1
headers (Muse Spark 1.3 (T3 Code harness)); they are read unedited. The
concatenation order, the 22 entry names and the dxc command follow the N7
shader-reuse experiment in docs/renderer/vulkan/N7.md by GPT-6.3 Astra
(Codex). Compile and verification tooling: GLM-5.3-flash (T3 Code). Reuses
sdk_tool, run, parse_lines, canonical, check_entry, block_struct and array
from compile_surface.py.

Usage:
    python -B compile_deferred.py PATH_TO_OUTPUT_HEADER

Reads the authoritative HLSL of ogsr_engine/Include/level_gbuffer_shader.h,
level_deferred_shader.h, level_weather_shader.h, level_surface_shader.h,
level_model_shader.h, level_rigid_shader.h, level_skin_shader.h and
level_model_pn_shader.h from the repository include directory resolved
relative to this script, and parses each header's trailing raw string
literal (adjacent raw literals and CRLF included) without editing them.
Families, exactly as in the reuse experiment: gbuffer+deferred compiles
VSMain/PSAccum/PSResolve/PSDisplay, weather compiles VSSky/PSSky/VSCloud/
PSCloud/VSFull/PSFull, surface compiles VSMain/VSTree/PSMain with
LEVEL_SURFACE_DEFERRED, surface28 compiles VSMain with LEVEL_SURFACE_UV28
and LEVEL_SURFACE_DEFERRED, rigid and skin compile VSDeferred/PSDeferred
from gbuffer+model+variant deferredSource and HSModel/DSModel with
model_pn appended. The hull/domain PN conversion is the prototype-only
change from the experiment: Vulkan has no power-of-two partitioning mode,
so partitioning("pow2") becomes partitioning("integer") and the four
pnFactor tess-factor assignments are clamped to the validated 1..7 mapping
1, 2, 4, 4, 8, 8, 8; negative and zero cull factors pass through unchanged.
The conversion is guarded: exactly one pow2 partitioning, exactly four
pnFactor assignments and exactly four -1.0f cull assignments must be
present or the build aborts.

Each module is compiled with dxc at shader model 6.0 with -spirv -Ges -O3
-fspv-target-env=vulkan1.2 -fvk-use-dx-layout -fvk-t-shift 4 0
-fvk-s-shift 16 0, validated with spirv-val --target-env vulkan1.3 and
reflected from spirv-dis against the pinned per-module contract measured
with the Vulkan SDK 1.4.363.0 toolchain: exactly one entry point of the
expected execution model, the pinned execution modes (including the hull
Triangles/SpacingEqual/VertexOrderCcw/OutputVertices 3 tessellation
stages), the pinned capabilities (Shader, plus Tessellation for the hull
and domain stages) with no DemoteToHelperInvocation capability or op, the
pinned OpKill count (the PSResolve sky/depth discards and the surface and
model cutout discards stay OpKill under the Vulkan 1.2 target), the pinned
set 0 descriptors (constant buffers keep bindings 0-3, textures and the
raw light-row storage buffer start at binding 4, samplers start at 16; 2D
and Cube float/uint images, read-only runtime-array storage, no push
constants), the pinned input/output locations and types (arrayed
per-control-point and per-patch variables included), and the pinned
cbuffer member offsets with column-major MatrixStride-16 matrices and
16-byte array strides (DeferredConstants 288, WeatherConstants 256,
LevelConstants 256, LevelModelConstants 64, LevelRigidConstants 256,
LevelSkinConstants 256, LevelSkinPalettes 12288 and LevelModelPN 80
bytes). On any deviation the script exits non-zero and leaves no header
behind (a stale output is removed up front). The output header carries
namespace gamevk::deferred_spv with one std::uint32_t array per module
named <family><entry> in experiment order (deferredVSMain ... skinDSModel,
e.g. surfaceVSMain and skinHSModel). Tools resolve from $VULKAN_SDK/Bin
first, then PATH.
"""

import argparse
import os
import re
import shutil
from pathlib import Path
import struct
import tempfile

from compile_surface import (array, block_struct, canonical, check_entry,
                             collect, parse_lines, run, sdk_tool)

# Frozen N7 M1 HLSL: verbatim copies of the fcef15e26 import, so the M1 modules
# stay byte-identical while ogsr_engine/Include carries the later N7 sources
# that compile_n7.py builds (Claude Sonnet 5.6).
INCLUDE_DIR = Path(__file__).resolve().parent / "m1_hlsl"

RAW_SOURCE = re.compile(r'= R"\((.*?)\)";', re.S)
ADJACENT_SEAM = re.compile(r'\)"\r?\nR"\(')

POW2_PARTITIONING = 'partitioning("pow2")'
INTEGER_PARTITIONING = 'partitioning("integer")'
FACTOR_ASSIGN = "= pnFactor;"
FACTOR_ASSIGN_CLAMPED = "= (pnFactor > 4 ? 8 : pnFactor > 2 ? 4 : pnFactor);"
CULL_ASSIGN = "= -1.0f;"
PN_FACTOR_MAPPING = {1: 1, 2: 2, 3: 4, 4: 4, 5: 8, 6: 8, 7: 8}

# The pinned reflection contract below was measured with the Vulkan SDK
# 1.4.363.0 dxc/spirv-dis on the exact sources this script parses. Any
# toolchain or source change that moves an interface, offset, binding,
# execution mode or kill count fails the build.
DEFERRED_MEMBERS = (
    (0, "mat4"), (64, "mat4"), (128, "vec4"), (144, "vec4"), (160, "vec4"),
    (176, "vec4"), (192, "vec4"), (208, "float32"), (212, "float32"),
    (216, "float32"), (220, "uint32"), (224, "uint32"), (228, "uint32"),
    (232, "uint32"), (236, "uint32"), (240, "float32"), (244, "float32"),
    (248, "float32"), (252, "float32"), (256, "vec4"), (272, "vec4"),
)
WEATHER_MEMBERS = ((0, "mat4"), (64, "uint32"), (68, "uint32"),
                   (72, "float32"), (76, "uint32"), (80, "vec4[11]"))
SURFACE_MEMBERS = (
    (0, "mat4"), (64, "uint32"), (68, "uint32"), (72, "uint32"),
    (76, "float32"), (80, "float32"), (84, "uint32"), (88, "float32"),
    (92, "uint32"), (96, "vec3"), (108, "float32"), (112, "vec3"),
    (124, "float32"), (128, "vec3"), (140, "float32"), (144, "vec3"),
    (156, "float32"), (160, "vec3"), (172, "float32"), (176, "mat4"),
    (240, "uint32"), (244, "float32"), (248, "float32"), (252, "float32"),
)
MODEL_MEMBERS = ((0, "uint32"), (4, "float32"), (8, "float32"),
                 (12, "float32"), (16, "vec4"), (32, "vec4"), (48, "vec4"))
RIGID_MEMBERS = ((0, "mat4"), (64, "mat4"), (128, "mat4"), (192, "uint32"),
                 (196, "uvec3"), (208, "vec4[3]"))
PALETTE_MEMBERS = ((0, "vec4[384]"), (6144, "vec4[384]"))
PN_MEMBERS = ((0, "mat4"), (64, "float32"), (68, "vec3"))
RAW_LIGHT_MEMBERS = ((0, "uint32[]"),)

HULL_MODES = (("Triangles", ()), ("SpacingEqual", ()), ("VertexOrderCcw", ()),
              ("OutputVertices", ("3",)))
DOMAIN_MODES = (("Triangles", ()),)
FRAGMENT_MODES = (("OriginUpperLeft", ()),)


class Module:
    def __init__(self, model, modes, caps, kills, desc, inputs, outputs,
                 in_builtins, out_builtins, blocks):
        self.model = model
        self.modes = tuple(modes)
        self.caps = frozenset(caps)
        self.kills = kills
        self.desc = desc
        self.inputs = inputs
        self.outputs = outputs
        self.in_builtins = in_builtins
        self.out_builtins = out_builtins
        self.blocks = tuple(blocks)


SURFACE_OUTPUTS = {0: "vec2", 1: "vec3", 2: "float32", 3: "float32",
                   4: "vec2", 5: "vec3", 6: "vec3", 7: "vec3"}
VSOUTPUT_OUTPUTS = {0: "vec3", 1: "float32", 2: "vec2", 3: "float32",
                    4: "vec3", 5: "vec3", 6: "vec3"}
PSOUTPUT_OUTPUTS = {0: "uint32", 1: "vec4", 2: "vec4"}
MODEL_TEXTURES = {binding: "image2D:float32" for binding in range(4, 10)}
HS_CP_INPUTS = {0: "vec3[3]", 1: "float32[3]", 2: "vec2[3]", 3: "float32[3]",
                4: "vec3[3]", 5: "vec3[3]", 6: "vec3[3]"}
HS_CP_OUTPUTS = {10: "vec3[3]", 11: "float32[3]", 12: "vec2[3]",
                 13: "float32[3]", 14: "vec3[3]", 15: "vec3[3]", 16: "vec3[3]"}
HS_PATCH_OUTPUTS = {loc: "vec3" for loc in range(0, 10)}
DS_PATCH_INPUTS = {0: "vec3", 4: "vec3", 5: "vec3", 6: "vec3", 7: "vec3",
                   8: "vec3", 9: "vec3", 10: "vec3[3]", 12: "vec2[3]",
                   13: "float32[3]", 14: "vec3[3]", 15: "vec3[3]",
                   16: "vec3[3]"}


def _module(model, modes, caps, kills, desc, inputs, outputs,
            in_builtins, out_builtins, blocks):
    return Module(model, modes, caps, kills, desc, inputs, outputs,
                  in_builtins, out_builtins, blocks)


CONTRACTS = {
    "deferredVSMain": _module("Vertex", (), ("Shader",), 0, {},
                              {}, {}, {"VertexIndex": "uint32"},
                              {"Position": "vec4"}, ()),
    "deferredPSAccum": _module("Fragment", FRAGMENT_MODES, ("Shader",), 0,
                               {0: "cbuffer", 4: "image2D:uint32",
                                5: "image2D:float32", 6: "image2D:float32",
                                9: "storage"},
                               {}, {0: "vec4"}, {"FragCoord": "vec4"}, {},
                               ((0, 288, DEFERRED_MEMBERS),
                                (9, 0, RAW_LIGHT_MEMBERS))),
    "deferredPSResolve": _module("Fragment", FRAGMENT_MODES, ("Shader",), 2,
                                 {0: "cbuffer", 4: "image2D:uint32",
                                  5: "image2D:float32", 6: "image2D:float32",
                                  7: "image2D:float32",
                                  10: "imageCube:float32",
                                  11: "imageCube:float32", 16: "sampler"},
                                 {}, {0: "vec4"}, {"FragCoord": "vec4"}, {},
                                 ((0, 288, DEFERRED_MEMBERS),)),
    "deferredPSDisplay": _module("Fragment", FRAGMENT_MODES, ("Shader",), 0,
                                 {8: "image2D:float32"},
                                 {}, {0: "vec4"}, {"FragCoord": "vec4"}, {},
                                 ()),
    "weatherVSSky": _module("Vertex", (), ("Shader",), 0, {0: "cbuffer"},
                            {0: "vec3", 1: "vec3"}, {0: "vec3"}, {},
                            {"Position": "vec4"}, ((0, 256, WEATHER_MEMBERS),)),
    "weatherPSSky": _module("Fragment", FRAGMENT_MODES, ("Shader",), 0,
                            {0: "cbuffer", 4: "imageCube:float32",
                             5: "imageCube:float32", 16: "sampler"},
                            {0: "vec3"}, {0: "vec4"}, {}, {},
                            ((0, 256, WEATHER_MEMBERS),)),
    "weatherVSCloud": _module("Vertex", (), ("Shader",), 0, {0: "cbuffer"},
                              {0: "vec3"}, {0: "vec4", 1: "vec2", 2: "vec2"},
                              {}, {"Position": "vec4"},
                              ((0, 256, WEATHER_MEMBERS),)),
    "weatherPSCloud": _module("Fragment", FRAGMENT_MODES, ("Shader",), 0,
                              {6: "image2D:float32", 7: "image2D:float32",
                               17: "sampler"},
                              {0: "vec4", 1: "vec2", 2: "vec2"},
                              {0: "vec4"}, {}, {}, ()),
    "weatherVSFull": _module("Vertex", (), ("Shader",), 0, {},
                             {}, {}, {"VertexIndex": "uint32"},
                             {"Position": "vec4"}, ()),
    "weatherPSFull": _module("Fragment", FRAGMENT_MODES, ("Shader",), 0,
                             {8: "image2D:float32"}, {}, {0: "vec4"},
                             {"FragCoord": "vec4"}, {}, ()),
    "surfaceVSMain": _module("Vertex", (), ("Shader",), 0, {0: "cbuffer"},
                             {0: "vec3", 1: "vec4", 2: "vec4", 3: "vec4",
                              4: "ivec2", 5: "ivec2"},
                             SURFACE_OUTPUTS, {}, {"Position": "vec4"},
                             ((0, 256, SURFACE_MEMBERS),)),
    "surfaceVSTree": _module("Vertex", (), ("Shader",), 0, {0: "cbuffer"},
                             {0: "vec3", 1: "vec4", 2: "vec4", 3: "vec4",
                              4: "ivec4", 5: "vec4", 6: "vec4", 7: "vec4",
                              8: "vec4"},
                             SURFACE_OUTPUTS, {}, {"Position": "vec4"},
                             ((0, 256, SURFACE_MEMBERS),)),
    "surfacePSMain": _module("Fragment", FRAGMENT_MODES, ("Shader",), 2,
                             {**{0: "cbuffer", 16: "sampler", 17: "sampler"},
                              **{b: "image2D:float32" for b in range(4, 16)}},
                             {0: "vec2", 1: "vec3", 2: "float32",
                              3: "float32", 4: "vec2", 5: "vec3",
                              6: "vec3", 7: "vec3"},
                             PSOUTPUT_OUTPUTS, {}, {},
                             ((0, 256, SURFACE_MEMBERS),)),
    "surface28VSMain": _module("Vertex", (), ("Shader",), 0, {0: "cbuffer"},
                               {0: "vec3", 1: "vec4", 2: "vec4", 3: "vec4",
                                4: "ivec2"},
                               SURFACE_OUTPUTS, {}, {"Position": "vec4"},
                               ((0, 256, SURFACE_MEMBERS),)),
    "rigidVSDeferred": _module("Vertex", (), ("Shader",), 0,
                               {0: "cbuffer", 2: "cbuffer"},
                               {0: "vec3", 1: "vec3", 2: "vec2", 3: "vec3",
                                4: "vec3"},
                               VSOUTPUT_OUTPUTS, {}, {"Position": "vec4"},
                               ((2, 64, MODEL_MEMBERS),
                                (0, 256, RIGID_MEMBERS))),
    "rigidPSDeferred": _module("Fragment", FRAGMENT_MODES, ("Shader",), 1,
                               {**{0: "cbuffer", 2: "cbuffer", 16: "sampler"},
                                **MODEL_TEXTURES},
                               {0: "vec3", 1: "float32", 2: "vec2",
                                3: "float32", 4: "vec3", 5: "vec3",
                                6: "vec3"},
                               PSOUTPUT_OUTPUTS, {}, {},
                               ((2, 64, MODEL_MEMBERS),
                                (0, 256, RIGID_MEMBERS))),
    "skinVSDeferred": _module("Vertex", (), ("Shader",), 0,
                              {0: "cbuffer", 1: "cbuffer", 2: "cbuffer"},
                              {0: "vec3", 1: "vec3", 2: "uvec4", 3: "vec4",
                               4: "vec2", 5: "vec3", 6: "vec3"},
                              VSOUTPUT_OUTPUTS, {}, {"Position": "vec4"},
                              ((2, 64, MODEL_MEMBERS),
                               (0, 256, RIGID_MEMBERS),
                               (1, 12288, PALETTE_MEMBERS))),
    "skinPSDeferred": _module("Fragment", FRAGMENT_MODES, ("Shader",), 1,
                              {**{0: "cbuffer", 2: "cbuffer", 16: "sampler"},
                               **MODEL_TEXTURES},
                              {0: "vec3", 1: "float32", 2: "vec2",
                               3: "float32", 4: "vec3", 5: "vec3",
                               6: "vec3"},
                              PSOUTPUT_OUTPUTS, {}, {},
                              ((2, 64, MODEL_MEMBERS),
                               (0, 256, RIGID_MEMBERS))),
    "rigidHSModel": _module("TessellationControl", HULL_MODES,
                            ("Tessellation",), 0, {3: "cbuffer"},
                            HS_CP_INPUTS, {**HS_PATCH_OUTPUTS, **HS_CP_OUTPUTS},
                            {"InvocationId": "uint32", "Position": "vec4[3]"},
                            {"Position": "vec4[3]",
                             "TessLevelInner": "float32[2]",
                             "TessLevelOuter": "float32[4]"},
                            ((3, 80, PN_MEMBERS),)),
    "rigidDSModel": _module("TessellationEvaluation", DOMAIN_MODES,
                            ("Tessellation",), 0, {3: "cbuffer"},
                            DS_PATCH_INPUTS, VSOUTPUT_OUTPUTS,
                            {"TessCoord": "vec3"}, {"Position": "vec4"},
                            ((3, 80, PN_MEMBERS),)),
    "skinHSModel": _module("TessellationControl", HULL_MODES,
                           ("Tessellation",), 0, {3: "cbuffer"},
                           HS_CP_INPUTS, {**HS_PATCH_OUTPUTS, **HS_CP_OUTPUTS},
                           {"InvocationId": "uint32", "Position": "vec4[3]"},
                           {"Position": "vec4[3]",
                            "TessLevelInner": "float32[2]",
                            "TessLevelOuter": "float32[4]"},
                           ((3, 80, PN_MEMBERS),)),
    "skinDSModel": _module("TessellationEvaluation", DOMAIN_MODES,
                           ("Tessellation",), 0, {3: "cbuffer"},
                           DS_PATCH_INPUTS, VSOUTPUT_OUTPUTS,
                           {"TessCoord": "vec3"}, {"Position": "vec4"},
                           ((3, 80, PN_MEMBERS),)),
}
# Same interface and kill count as the M1 module it is derived from.
CONTRACTS["surfaceArefPSMain"] = CONTRACTS["surfacePSMain"]
CONTRACTS["surfaceR4PSMain"] = CONTRACTS["surfacePSMain"]
CONTRACTS["surfaceArefR4PSMain"] = CONTRACTS["surfacePSMain"]

# label, hlsl tag, prefix defines, source parts, entries; the array name of
# each module is label + entry, in this experiment order.
FAMILIES = (
    ("deferred", "", "", ("gbuffer", "deferred"),
     ("VSMain", "PSAccum", "PSResolve", "PSDisplay")),
    ("weather", "", "", ("weather",),
     ("VSSky", "PSSky", "VSCloud", "PSCloud", "VSFull", "PSFull")),
    ("surface", "", "#define LEVEL_SURFACE_DEFERRED 1\n",
     ("gbuffer", "surface"), ("VSMain", "VSTree", "PSMain")),
    ("surface28", "", "#define LEVEL_SURFACE_UV28 1\n#define LEVEL_SURFACE_DEFERRED 1\n",
     ("gbuffer", "surface"), ("VSMain",)),
    ("surfaceAref", "aref", "#define LEVEL_SURFACE_DEFERRED 1\n",
     ("gbuffer", "surface"), ("PSMain",)),
    # Submit-route variants with R4's stored-depth offset (Claude Sonnet 5.6).
    ("surfaceR4", "", "#define LEVEL_SURFACE_DEFERRED 1\n#define LEVEL_SURFACE_R4_DEPTH 1\n",
     ("gbuffer", "surface"), ("PSMain",)),
    ("surfaceArefR4", "aref", "#define LEVEL_SURFACE_DEFERRED 1\n#define LEVEL_SURFACE_R4_DEPTH 1\n",
     ("gbuffer", "surface"), ("PSMain",)),
    ("rigid", "", "", ("gbuffer", "model", "rigid"),
     ("VSDeferred", "PSDeferred")),
    ("skin", "", "", ("gbuffer", "model", "skin"),
     ("VSDeferred", "PSDeferred")),
    ("rigid", "pn", "", ("gbuffer", "model", "rigid"),
     ("HSModel", "DSModel")),
    ("skin", "pn", "", ("gbuffer", "model", "skin"),
     ("HSModel", "DSModel")),
)

MEMBER_BYTES = {"mat4": 64, "vec4": 16, "vec3": 12, "vec2": 8, "uvec3": 12,
                "ivec2": 8, "float32": 4, "uint32": 4, "int32": 4}


def member_bytes(kind):
    match = re.fullmatch(r"(\w+)\[(\d+)\]", kind)
    if match:
        return MEMBER_BYTES[match.group(1)] * int(match.group(2))
    if kind.endswith("[]"):
        return 0  # runtime array: the buffer size is the bound range size
    return MEMBER_BYTES[kind]


def constant_uint(table, const_id):
    entry = table.get(const_id)
    if not entry or entry[0] != "Constant" or len(entry[1]) < 2:
        return None
    try:
        return int(entry[1][1])
    except ValueError:
        return None


def header_source(name):
    path = INCLUDE_DIR / f"level_{name}_shader.h"
    if not path.is_file():
        raise SystemExit(f"compile_deferred: missing shader source header {path}")
    text = path.read_text(encoding="utf-8-sig")
    found = RAW_SOURCE.findall(text)
    if not found:
        raise SystemExit(f"compile_deferred: {path.name} carries no raw HLSL literal")
    body = ADJACENT_SEAM.sub("", found[-1]) + "\n"
    if ADJACENT_SEAM.search(body):
        raise SystemExit(f"compile_deferred: {path.name} left an unjoined adjacent raw literal seam")
    return body


def pn_source(body):
    """Prototype-only PN conversion; guarded so an edited header can never
    convert silently."""
    if body.count(POW2_PARTITIONING) != 1:
        raise SystemExit("compile_deferred: PN source must carry exactly one pow2 partitioning")
    if body.count(FACTOR_ASSIGN) != 4:
        raise SystemExit("compile_deferred: PN source must assign pnFactor to the four tess factors exactly four times")
    if body.count(CULL_ASSIGN) != 4:
        raise SystemExit("compile_deferred: PN source must keep the four negative cull factors intact")
    for factor, expected in PN_FACTOR_MAPPING.items():
        if (8 if factor > 4 else 4 if factor > 2 else factor) != expected:
            raise SystemExit("compile_deferred: PN factor mapping of 1..7 differs from 1, 2, 4, 4, 8, 8, 8")
    for factor in (-1.0, 0.0):
        if (8 if factor > 4 else 4 if factor > 2 else factor) != factor:
            raise SystemExit("compile_deferred: PN factor mapping must preserve the negative and zero cull factors")
    converted = (body.replace(POW2_PARTITIONING, INTEGER_PARTITIONING)
                      .replace(FACTOR_ASSIGN, FACTOR_ASSIGN_CLAMPED))
    if converted.count(INTEGER_PARTITIONING) != 1 or converted.count(FACTOR_ASSIGN_CLAMPED) != 4:
        raise SystemExit("compile_deferred: PN conversion replaced an unexpected count")
    return converted


M1_CUTOUT_CLIP = "clip(baseTexture.Sample(smp_base, input.texcoord).a - alphaRef);"
AREF_CUTOUT_CLIP = "clip(baseTexture.Sample(smp_base, finalUv).a - alphaRef);"


def aref_source(body):
    """N7 V3b variant for static def_aref draws with parallax: coverage follows
    the parallax-shifted UV, as DX12 does (Claude Sonnet 5.6)."""
    if body.count(M1_CUTOUT_CLIP) != 1:
        raise SystemExit("compile_deferred: surface source must carry exactly one kind 3 clip")
    return body.replace(M1_CUTOUT_CLIP, AREF_CUTOUT_CLIP)


def execution_modes(disassembly, entry_id):
    found = []
    for _, opcode, operands in parse_lines(disassembly):
        if opcode == "ExecutionMode" and operands and operands[0] == entry_id:
            found.append((operands[1], tuple(operands[2:])))
    return tuple(sorted(found))


def interface_type(table, type_id):
    pointer = table.get(type_id)
    if pointer and pointer[0] == "TypePointer":
        type_id = pointer[1][1]
    entry = table.get(type_id)
    if not entry:
        raise SystemExit("compile_deferred: cannot resolve an interface type")
    if entry[0] == "TypeArray":
        element = canonical(entry[1][0], table)
        length = constant_uint(table, entry[1][1])
        if length is None:
            raise SystemExit("compile_deferred: interface array length is not a constant")
        return f"{element}[{length}]"
    return canonical(type_id, table)


def descriptor_kind(name, var, table, storage):
    pointer = table.get(table[var][1][0])
    if not pointer or pointer[0] != "TypePointer":
        raise SystemExit(f"compile_deferred: {name} descriptor {var} is not a pointer")
    pointee = table.get(pointer[1][1])
    if storage == "Uniform":
        return "cbuffer"
    if storage == "StorageBuffer":
        return "storage"
    if pointee and pointee[0] == "TypeSampler":
        return "sampler"
    if pointee and pointee[0] == "TypeImage":
        kind = pointee[1]
        sampled = canonical(kind[0], table)
        if sampled not in ("float32", "uint32"):
            raise SystemExit(f"compile_deferred: {name} binding samples {sampled}")
        if kind[3] != "0" or kind[4] != "0":
            raise SystemExit(f"compile_deferred: {name} image is arrayed or multisampled")
        if kind[5] != "1" or kind[6] != "Unknown":
            raise SystemExit(f"compile_deferred: {name} image is not a sampled unknown-format image")
        if kind[2] not in ("0", "2"):
            raise SystemExit(f"compile_deferred: {name} image is a depth image")
        return f"image{kind[1]}:{sampled}"
    raise SystemExit(f"compile_deferred: {name} descriptor {var} is not a cbuffer, storage buffer, image or sampler")


def check_descriptors(name, contract, table, decorations, members, variables):
    allowed = ("Input", "Output", "Function", "Uniform", "StorageBuffer",
               "UniformConstant")
    found = {}
    for var, (_, storage) in variables.items():
        if storage not in allowed:
            raise SystemExit(f"compile_deferred: {name} variable {var} has storage class {storage}")
        if storage not in ("Uniform", "StorageBuffer", "UniformConstant"):
            continue
        marks = decorations.get(var, {})
        if marks.get("DescriptorSet") != ["0"]:
            raise SystemExit(f"compile_deferred: {name} descriptor {var} must be in set 0")
        binding = int(marks["Binding"][0])
        if binding in found:
            raise SystemExit(f"compile_deferred: {name} has duplicate descriptor binding {binding}")
        found[binding] = descriptor_kind(name, var, table, storage)
    if found != contract.desc:
        raise SystemExit(f"compile_deferred: {name} descriptor bindings {found} "
                         f"differ from the pinned {contract.desc}")
    for binding, size, expected_members in contract.blocks:
        var_id = variables_by_binding(table, decorations, variables)[binding]
        struct_id = block_struct(table, decorations, variables[var_id][0])
        if struct_id is None:
            raise SystemExit(f"compile_deferred: {name} block at binding {binding} is not a Block-decorated struct")
        found_members = []
        for index, member_id in enumerate(table[struct_id][1]):
            marks = decorations_member(members, struct_id, index)
            offset = int(marks["Offset"][0])
            kind = member_kind(table, member_id)
            found_members.append((offset, kind))
            if kind == "mat4" and ("RowMajor" in marks or "ColMajor" not in marks
                                   or marks.get("MatrixStride") != ["16"]):
                raise SystemExit(f"compile_deferred: {name} cbuffer at binding {binding} "
                                 f"member {index} must be column major with MatrixStride 16")
            if kind.startswith("vec4[") and decorations.get(member_id, {}).get("ArrayStride") != ["16"]:
                raise SystemExit(f"compile_deferred: {name} cbuffer at binding {binding} "
                                 f"member {index} must keep ArrayStride 16")
            if kind == "uint32[]" and (decorations.get(member_id, {}).get("ArrayStride") != ["4"]
                                       or "NonWritable" not in marks):
                raise SystemExit(f"compile_deferred: {name} raw light rows at binding {binding} "
                                 "must be a read-only uint runtime array with ArrayStride 4")
        if found_members != list(expected_members):
            raise SystemExit(f"compile_deferred: {name} cbuffer at binding {binding} "
                             f"members {found_members} differ from the pinned offsets")
        total = found_members[-1][0] + member_bytes(found_members[-1][1])
        if total != size:
            raise SystemExit(f"compile_deferred: {name} cbuffer at binding {binding} "
                             f"size {total} differs from the pinned {size}")


def decorations_member(members, struct_id, index):
    return members.get((struct_id, str(index)), {})


def member_kind(table, member_id):
    entry = table.get(member_id)
    if not entry:
        raise SystemExit("compile_deferred: cannot resolve a block member type")
    if entry[0] in ("TypeArray", "TypeRuntimeArray"):
        element = canonical(entry[1][0], table)
        if entry[0] == "TypeRuntimeArray":
            return f"{element}[]"
        length = constant_uint(table, entry[1][1])
        if length is None:
            raise SystemExit("compile_deferred: block array length is not a constant")
        return f"{element}[{length}]"
    return canonical(member_id, table)


def variables_by_binding(table, decorations, variables):
    found = {}
    for var, (_, storage) in variables.items():
        if storage not in ("Uniform", "StorageBuffer"):
            continue
        binding = int(decorations[var]["Binding"][0])
        found[binding] = var
    return found


def check_interface(name, variables, decorations, table, storage, expected, label):
    found = {}
    for var, (type_id, var_storage) in variables.items():
        if var_storage != storage:
            continue
        marks = decorations.get(var, {})
        kind = interface_type(table, type_id)
        if "Location" in marks:
            location = int(marks["Location"][0])
            if location in found:
                raise SystemExit(f"compile_deferred: {name} duplicate {label} location {location}")
            found[location] = kind
        elif "BuiltIn" not in marks:
            raise SystemExit(f"compile_deferred: {name} {label} variable {var} has neither a builtin nor a location")
    if found != expected:
        raise SystemExit(f"compile_deferred: {name} {label} {found} differ from the pinned {expected}")


def check_builtins(name, variables, decorations, table, storage, expected, label):
    found = {}
    for var, (type_id, var_storage) in variables.items():
        if var_storage != storage:
            continue
        marks = decorations.get(var, {})
        if "BuiltIn" in marks:
            found[marks["BuiltIn"][0]] = interface_type(table, type_id)
    if found != expected:
        raise SystemExit(f"compile_deferred: {name} {label} builtins {found} "
                         f"differ from the pinned {expected}")


def check_module(name, entry_name, disassembly, contract):
    table, decorations, members, variables, entries, modes, contractions, \
        kills, demotes, capabilities = collect(disassembly)
    check_entry((contract.model, entry_name), entries)
    entry_id = entries[0][1]
    found_modes = execution_modes(disassembly, entry_id)
    if found_modes != tuple(sorted(contract.modes)):
        raise SystemExit(f"compile_deferred: {name} execution modes {found_modes} "
                         f"differ from the pinned {tuple(sorted(contract.modes))}")
    if demotes or "DemoteToHelperInvocation" in capabilities:
        raise SystemExit(f"compile_deferred: {name} must not demote (DemoteToHelperInvocation); "
                         "cutouts stay OpKill under the Vulkan 1.2 target")
    if capabilities != contract.caps:
        raise SystemExit(f"compile_deferred: {name} capabilities {sorted(capabilities)} "
                         f"differ from the pinned {sorted(contract.caps)}")
    if kills != contract.kills:
        raise SystemExit(f"compile_deferred: {name} OpKill count {kills} differs "
                         f"from the pinned {contract.kills}")
    check_descriptors(name, contract, table, decorations, members, variables)
    check_interface(name, variables, decorations, table, "Input",
                    contract.inputs, "inputs")
    check_interface(name, variables, decorations, table, "Output",
                    contract.outputs, "outputs")
    check_builtins(name, variables, decorations, table, "Input",
                   contract.in_builtins, "input")
    check_builtins(name, variables, decorations, table, "Output",
                   contract.out_builtins, "output")


def build(dxc, spirv_val, spirv_dis, work_dir):
    expected_names = {label + entry for label, _, _, _, entries in FAMILIES
                      for entry in entries}
    if expected_names != set(CONTRACTS):
        raise SystemExit("compile_deferred: the module contracts do not cover the families")
    arrays = []
    for label, tag, defines, parts, entries in FAMILIES:
        text = defines + "".join(header_source(part) for part in parts)
        if tag == "pn":
            text += pn_source(header_source("model_pn"))
        elif tag == "aref":
            text = aref_source(text)
        for entry_name in entries:
            if f"{entry_name}(" not in text:
                raise SystemExit(f"compile_deferred: family {label}{tag} lost the {entry_name} entry point")
        hlsl = work_dir / f"{label}{tag}.hlsl"
        hlsl.write_text(text, encoding="utf-8", newline="")
        for entry_name in entries:
            name = label + entry_name
            module = work_dir / f"{name}.spv"
            stage = entry_name[:2].lower() + "_6_0"
            run([dxc, "-spirv", "-T", stage, "-E", entry_name, "-Fo", module,
                 "-Ges", "-O3", "-fspv-target-env=vulkan1.2",
                 "-fvk-use-dx-layout", "-fvk-t-shift", "4", "0",
                 "-fvk-s-shift", "16", "0", hlsl])
            run([spirv_val, "--target-env", "vulkan1.3", module])
            disassembly = run([spirv_dis, "--no-color", module])
            check_module(name, entry_name, disassembly, CONTRACTS[name])
            arrays.append(array(name, module.read_bytes()))
    return arrays


def main():
    parser = argparse.ArgumentParser(
        description="Compile the deferred level shaders to an embedded SPIR-V header.")
    parser.add_argument("out", type=Path,
                        help="output header path (game_deferred_spv.h)")
    args = parser.parse_args()
    args.out.unlink(missing_ok=True)  # a failed run must not leave a stale header
    dxc = sdk_tool("dxc")
    spirv_val = sdk_tool("spirv-val")
    spirv_dis = sdk_tool("spirv-dis")
    with tempfile.TemporaryDirectory(prefix="ogsr-deferred-spv-") as work:
        arrays = build(dxc, spirv_val, spirv_dis, Path(work))
    banner = (
        "// Generated from the eight imported level_*_shader.h HLSL headers by",
        "// compile_deferred.py (GLM-5.3-flash (T3 Code), worker N71Shaders). Do not edit.",
        "// Rebuild with: python -B compile_deferred.py PATH_TO_OUTPUT_HEADER",
        "// Shader sources keep their original header authors (Muse Spark 1.3 (T3 Code",
        "// harness)); the reuse order, prototype PN conversion and DXC command follow",
        "// the N7 shader-reuse experiment in docs/renderer/vulkan/N7.md",
        "// (GPT-6.3 Astra (Codex)).",
    )
    header = "\n".join(banner + (
        "#pragma once",
        "#include <cstdint>",
        "",
        "namespace gamevk::deferred_spv {",
        "\n".join(arrays),
        "} // namespace gamevk::deferred_spv",
        "",
    ))
    temporary = args.out.with_suffix(".tmp")
    temporary.write_text(header, encoding="utf-8")
    temporary.replace(args.out)
    print(f"compile_deferred: wrote {args.out} ({len(CONTRACTS)} modules)")


if __name__ == "__main__":
    main()
