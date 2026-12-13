#!/usr/bin/env python3
"""Mip probe shader build: mip_probe.comp -> embedded SPIR-V header.

Qwen4 35B-A3B UD-Q6_K_XL (Modal) via T3 Code, worker D.

Usage:
    python -B compile_mip.py PATH_TO_OUTPUT_HEADER

Compiles the mip_probe.comp next to this script with the Vulkan SDK
glslangValidator, validates the module with spirv-val, verifies the compute
execution model, local size and the descriptor contract against the
spirv-dis disassembly, then writes the header with namespace gamevk::mip_spv
and array compute. The descriptor contract (set 0): bindings 0/1 are separate
float 2D sampled images (no combined image samplers, no arrayed, multisampled
or depth images, sampled type float), binding 2 is a sampler, binding 3 is a
StorageBuffer block decorated Block with exactly one member: a runtime array
of vec4 at member offset 0 with ArrayStride 16. Duplicate descriptor
bindings, non-StorageBuffer (uniform) blocks, extra block members, non-zero
member offsets and wrong strides are rejected. Tools resolve from
$VULKAN_SDK/Bin first, then PATH. On any failure the script exits non-zero
and leaves no header behind (a stale output is removed up front).
"""

import argparse
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

# Descriptor contract shared with mip_probe.cpp (gamevk::probeMips): set 0,
# bindings 0/1 = separate float 2D sampled images, binding 2 = sampler,
# binding 3 = StorageBuffer Block with only a runtime vec4 array at offset 0,
# ArrayStride 16. Combined image samplers, arrayed/MS/depth/integer images,
# duplicate bindings, uniform blocks, extra members and wrong strides fail.
BINDINGS = {0: "sampled image", 1: "sampled image", 2: "sampler", 3: "storage buffer"}
LOCAL_SIZE = ["12", "1", "1"]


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
    raise SystemExit(f"compile_mip: {name} not found; set VULKAN_SDK or add the tool to PATH")


def run(command):
    result = subprocess.run([str(part) for part in command], capture_output=True, text=True)
    if result.returncode:
        detail = (result.stderr or result.stdout).strip()
        raise SystemExit(f"compile_mip: {' '.join(map(str, command))} failed:\n{detail}")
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


def float_type(type_id, table):
    """Resolve a sampled type id to (is_float32, is_float_vector_of_float32)."""
    entry = table.get(type_id)
    if not entry:
        return False, False
    if entry[0] == "TypeFloat":
        return len(entry[1]) >= 1 and entry[1][0] == "32", False
    if entry[0] == "TypeVector":
        return False, float_type(entry[1][0], table)[0]
    return False, False


def check_module(disassembly):
    """Verify execution model, local size and the descriptor contract."""
    table = {}              # result id -> (opcode, operands)
    variables = {}          # result id -> (pointer type id, storage class)
    decorations = {}        # target id -> {decoration: [args]}
    member_offsets = {}     # (struct id, member) -> offset args
    models = []
    local_sizes = []
    for result, opcode, operands in parse_lines(disassembly):
        if result is not None:
            table[result] = (opcode, operands)
        if opcode == "EntryPoint":
            models.append(operands[0])
        elif opcode == "ExecutionMode" and len(operands) > 1 and operands[1] == "LocalSize":
            local_sizes.append(operands[2:])
        elif opcode == "Decorate" and len(operands) >= 2:
            if operands[1] in ("DescriptorSet", "Binding", "Block", "ArrayStride"):
                decorations.setdefault(operands[0], {})[operands[1]] = operands[2:]
        elif opcode == "MemberDecorate" and len(operands) >= 4 and operands[2] == "Offset":
            member_offsets[(operands[0], operands[1])] = operands[3:]
        elif opcode == "Variable" and result is not None and len(operands) >= 2:
            variables[result] = (operands[0], operands[1])

    if len(models) != 1 or models[0] not in ("GLCompute", "Compute"):
        raise SystemExit(f"compile_mip: expected a single compute entry point, got {models}")
    if local_sizes != [LOCAL_SIZE]:
        raise SystemExit(f"compile_mip: expected local size {' '.join(LOCAL_SIZE)}, got {local_sizes}")

    found = {}
    for var, (type_id, storage) in variables.items():
        marks = decorations.get(var, {})
        if "DescriptorSet" not in marks and "Binding" not in marks:
            continue
        if "DescriptorSet" not in marks or "Binding" not in marks:
            raise SystemExit(f"compile_mip: variable {var} has a partial descriptor decoration")
        if marks["DescriptorSet"] != ["0"]:
            raise SystemExit(f"compile_mip: variable {var} is not in descriptor set 0")
        binding = int(marks["Binding"][0])
        if binding in found:
            raise SystemExit(f"compile_mip: duplicate descriptor binding {binding} ({var})")
        pointer = table.get(type_id)
        if not pointer or pointer[0] != "TypePointer":
            raise SystemExit(f"compile_mip: variable {var} is not a pointer")
        if storage not in ("UniformConstant", "StorageBuffer"):
            raise SystemExit(f"compile_mip: variable {var} has storage class {storage}, "
                "only UniformConstant or StorageBuffer descriptors are allowed")
        kind_id = pointer[1][1]
        kind = table.get(kind_id)
        if not kind:
            raise SystemExit(f"compile_mip: cannot resolve the type of {var}")
        if kind[0] == "TypeImage":
            # Separate (non-combined) sampled image. OpTypeImage operands:
            # sampled type, Dim, Depth, Arrayed, Multisampled, Samples, Format.
            if len(kind[1]) < 7:
                raise SystemExit(f"compile_mip: binding {binding} image type is malformed")
            sampled_type, dim, depth, arrayed, multisampled = kind[1][0], kind[1][1], kind[1][2], kind[1][3], kind[1][4]
            if dim != "2D":
                raise SystemExit(f"compile_mip: binding {binding} image dimension is {dim}, not 2D")
            if depth != "0":
                raise SystemExit(f"compile_mip: binding {binding} image is a depth image")
            if arrayed != "0":
                raise SystemExit(f"compile_mip: binding {binding} image is arrayed")
            if multisampled != "0":
                raise SystemExit(f"compile_mip: binding {binding} image is multisampled")
            if not any(float_type(sampled_type, table)):
                raise SystemExit(f"compile_mip: binding {binding} image does not sample float32")
            if storage != "UniformConstant":
                raise SystemExit(f"compile_mip: binding {binding} image is not UniformConstant")
            found[binding] = "sampled image"
        elif kind[0] == "TypeSampler":
            if storage != "UniformConstant":
                raise SystemExit(f"compile_mip: binding {binding} sampler is not UniformConstant")
            found[binding] = "sampler"
        elif kind[0] == "TypeSampledImage":
            raise SystemExit(f"compile_mip: binding {binding} is a combined image sampler; "
                "the probe requires separate sampled images and a sampler")
        elif kind[0] == "TypeStruct":
            if storage != "StorageBuffer":
                raise SystemExit(f"compile_mip: binding {binding} block is not a StorageBuffer "
                    f"(storage class {storage})")
            if "Block" not in decorations.get(kind_id, {}):
                raise SystemExit(f"compile_mip: binding {binding} block is not decorated Block")
            members = kind[1]
            if len(members) != 1:
                raise SystemExit(f"compile_mip: binding {binding} block must contain only the "
                    f"runtime array, got {len(members)} members")
            runtime = table.get(members[0])
            if not runtime or runtime[0] != "TypeRuntimeArray":
                raise SystemExit(f"compile_mip: binding {binding} block member is not a runtime array")
            if member_offsets.get((kind_id, "0")) != ["0"]:
                raise SystemExit(f"compile_mip: binding {binding} runtime array offset is not 0")
            if decorations.get(members[0], {}).get("ArrayStride") != ["16"]:
                raise SystemExit(f"compile_mip: binding {binding} runtime array stride is not 16")
            vector = table.get(runtime[1][0])
            scalar = table.get(vector[1][0]) if vector and vector[0] == "TypeVector" else None
            if (not vector or vector[0] != "TypeVector" or len(vector[1]) < 2 or vector[1][1] != "4"
                    or not scalar or scalar[0] != "TypeFloat" or len(scalar[1]) < 1 or scalar[1][0] != "32"):
                raise SystemExit(f"compile_mip: binding {binding} runtime array is not vec4")
            found[binding] = "storage buffer"
        else:
            raise SystemExit(f"compile_mip: binding {binding} has unexpected type {kind[0]}")

    if found != BINDINGS:
        raise SystemExit(f"compile_mip: descriptor bindings {found} differ from expected {BINDINGS}")


def array(name, data):
    words = struct.unpack(f"<{len(data) // 4}I", data)
    lines = ["    " + ", ".join(f"0x{word:08x}u" for word in words[i:i + 8]) + "," for i in range(0, len(words), 8)]
    return f"inline constexpr std::uint32_t {name}[] = {{\n" + "\n".join(lines) + "\n};\n"


def main():
    parser = argparse.ArgumentParser(description="Compile mip_probe.comp to an embedded SPIR-V header.")
    parser.add_argument("out", type=Path, help="output header path (the CMake target names it game_mip_spv.h)")
    args = parser.parse_args()
    source = Path(__file__).resolve().parent / "mip_probe.comp"
    if not source.is_file():
        raise SystemExit(f"compile_mip: missing shader source {source}")
    glslang = sdk_tool("glslangValidator")
    spirv_val = sdk_tool("spirv-val")
    spirv_dis = sdk_tool("spirv-dis")

    args.out.unlink(missing_ok=True)  # a failed run must not leave a stale header
    with tempfile.TemporaryDirectory(prefix="ogsr-mip-spv-") as work:
        module = Path(work) / "mip_probe.spv"
        run([glslang, "-V", "--target-env", "vulkan1.3", "-S", "comp", "-e", "main", source, "-o", module])
        run([spirv_val, "--target-env", "vulkan1.3", module])
        check_module(run([spirv_dis, module]))
        header = "\n".join((
            "// Generated from mip_probe.comp by compile_mip.py.",
            "// Qwen4 35B-A3B UD-Q6_K_XL (Modal) via T3 Code, worker D.",
            "#pragma once",
            "#include <cstdint>",
            "namespace gamevk::mip_spv {",
            array("compute", module.read_bytes()),
            "}",
        ))
        temporary = args.out.with_suffix(".tmp")
        temporary.write_text(header, encoding="utf-8")
        temporary.replace(args.out)
    print(f"compile_mip: wrote {args.out}")


if __name__ == "__main__":
    main()