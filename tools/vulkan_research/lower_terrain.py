"""RTX 3090 terrain experiment. Preserve the captured sampler and compensate in SPIR-V."""
import shutil
import subprocess
from lower_motion import BIN, ROOT, digest, replace_once

BASE = ROOT.parent / "basis"
DEST = ROOT.parent / "terrain"
VS = "266fc2954f671c75469cb6dae847573a2f0f32205b9a2581b274908d5e8bcb3c"
PS = "c7ac53fc069e54a6858cd7d105c741784ce0e4ecb8b3daa68a7ccb89f790f318"


def lower(source):
    source = replace_once(source, "%float_0_5 = OpConstant %float 0.5",
                          "%terrain_bias = OpConstant %float -0.25\n%float_0_5 = OpConstant %float 0.5")
    samplers, images, changed, untouched = set(), set(), set(), set()
    lines = []
    for line in source.splitlines():
        w = line.split()
        if w[1:] == ["=", "OpLoad", "%type_sampler", "%smp_base"]:
            samplers.add(w[0])
        if w[2:3] == ["OpSampledImage"] and w[-1] in samplers:
            images.add(w[0])
        if w[2:3] == ["OpImageSampleImplicitLod"]:
            if w[4] in images:
                if w[-1] != "None":
                    raise ValueError("unexpected image operands")
                line = line.removesuffix("None") + "Bias %terrain_bias"
                changed.add(w[0])
            else:
                untouched.add(w[0])
        lines.append(line)
    if len(changed) != 14 or len(untouched) != 3:
        raise ValueError("unexpected sample sites")
    return "\n".join(lines) + "\n"


if __name__ == "__main__":
    if digest(BASE / "vs.spv") != VS or digest(BASE / "ps.spv") != PS:
        raise ValueError("unrecognized basis shader pair")
    DEST.mkdir(exist_ok=True)
    source = subprocess.check_output([BIN / "spirv-dis.exe", BASE / "ps.spv"], text=True)
    asm = DEST / "ps.spvasm"
    asm.write_text(lower(source))
    subprocess.run([BIN / "spirv-as.exe", "--target-env", "vulkan1.3", asm, "-o", DEST / "ps.spv"], check=True)
    subprocess.run([BIN / "spirv-val.exe", "--target-env", "vulkan1.3", DEST / "ps.spv"], check=True)
    shutil.copyfile(BASE / "vs.spv", DEST / "vs.spv")
    print(digest(DEST / "ps.spv"))
