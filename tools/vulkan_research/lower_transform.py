"""Diagnostic VS lowering for the pinned R4 shader. No archive data is injected."""
import hashlib
import shutil
import subprocess
from translate_opaque import BIN, OUT

DEST = OUT.parent / "translation-fma"
VS = "65e04cd740413e759f75482a0ecf7339772dd49925abb6b40eb13a22e566f6c4"


def lower(source):
    lines = []
    replaced = []
    for line in source.splitlines():
        words = line.split()
        if words[:1] == ["OpMemoryModel"]:
            lines.append('%glsl = OpExtInstImport "GLSL.std.450"')
        if words[1:3] == ["=", "OpVectorTimesMatrix"]:
            dst, _, _, kind, vertex, matrix = words
            width = {"%v3float": 3, "%v4float": 4}[kind]
            replaced.append(dst)
            sums = []
            for col in range(width):
                p = f"%dot{dst[1:]}_{col}_"
                for k in range(4):
                    lines.append(f"{p}m{k} = OpCompositeExtract %float {matrix} {col} {k}")
                    lines.append(f"{p}v{k} = OpCompositeExtract %float {vertex} {k}")
                    if k == 0:
                        lines.append(f"{p}s0 = OpFMul %float {p}m0 {p}v0")
                    else:
                        lines.append(f"{p}s{k} = OpExtInst %float %glsl Fma {p}m{k} {p}v{k} {p}s{k-1}")
                sums.append(p + "s3")
            line = f"{dst} = OpCompositeConstruct {kind} " + " ".join(sums)
        if words[:4] == ["%80", "=", "OpFAdd", "%v2float"]:
            replaced.append("jitter")
            lines.append("%ww = OpCompositeConstruct %v2float %78 %78")
            line = "%80 = OpExtInst %v2float %glsl Fma %77 %ww %74"
        lines.append(line)
    if replaced != ["%63", "%66", "%69", "jitter"]:
        raise ValueError(f"unrecognized VS disassembly {replaced}")
    return "\n".join(lines) + "\n"


if __name__ == "__main__":
    if hashlib.sha256((OUT / "vs.spv").read_bytes()).hexdigest() != VS:
        raise ValueError("unrecognized opaque VS")
    DEST.mkdir(exist_ok=True)
    source = subprocess.check_output([BIN / "spirv-dis.exe", OUT / "vs.spv"], text=True)
    asm = DEST / "vs.spvasm"
    asm.write_text(lower(source), encoding="utf-8")
    vs = DEST / "vs.spv"
    subprocess.run([BIN / "spirv-as.exe", "--target-env", "vulkan1.3", asm, "-o", vs], check=True)
    subprocess.run([BIN / "spirv-val.exe", "--target-env", "vulkan1.3", vs], check=True)
    shutil.copyfile(OUT / "ps.spv", DEST / "ps.spv")
    print(hashlib.sha256(vs.read_bytes()).hexdigest())
