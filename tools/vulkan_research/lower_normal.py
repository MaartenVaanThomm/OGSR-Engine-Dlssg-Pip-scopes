"""Test explicit arithmetic orders for the pinned terrain shaders."""
import shutil
import subprocess
from lower_motion import BIN, ROOT, VS, PINS, digest, replace_once
from lower_transform import lower as transform, OUT, VS as original


def lower(source):
    for dst, color, weight, acc, old in (
        (213, 177, 178, 192, 183), (214, 195, 196, 213, 201), (215, 204, 205, 214, 210)
    ):
        args = f"%{old} %{acc}" if dst == 213 else f"%{acc} %{old}"
        source = replace_once(source, f"%{dst} = OpFAdd %v3float {args}",
            f"%n{dst} = OpVectorShuffle %v3float %{color} %{color} 0 1 2\n"
            f"%w{dst} = OpCompositeConstruct %v3float %{weight} %{weight} %{weight}\n"
            f"%{dst} = OpExtInst %v3float %1 Fma %n{dst} %w{dst} %{acc}")
    ops = []
    for i, vector in enumerate((140, 141, 142)):
        for k in range(3):
            ops.append(f"%a{i}{k} = OpCompositeExtract %float %{vector} {k}")
            ops.append(f"%b{i}{k} = OpCompositeExtract %float %216 {k}")
            op = f"OpExtInst %float %1 Fma %a{i}{k} %b{i}{k} %s{i}{k-1}" if k else f"OpFMul %float %a{i}0 %b{i}0"
            ops.append(f"%s{i}{k} = {op}")
    ops.append("%218 = OpCompositeConstruct %v3float %s02 %s12 %s22")
    source = replace_once(source, "%218 = OpVectorTimesMatrix %v3float %216 %217", "\n".join(ops))
    source = replace_once(source, "%float_0_0500000007 = OpConstant",
                          "%offset = OpConstant %float 0.025\n%float_0_0500000007 = OpConstant")
    return replace_once(source, "%497 = OpCompositeExtract %float %496 2",
                        "%497 = OpExtInst %float %1 Fma %490 %offset %224")


if __name__ == "__main__":
    ps = ROOT / "rcp-fma/ps.spv"
    if digest(ps) != "530b721ba9fe1e70ddbee9afc57bb234f3d07695b9260eb43e31ddb21d53634a" or digest(VS) != PINS["vs"]:
        raise ValueError("unexpected arithmetic inputs")
    path = ROOT.parent / "normal"
    path.mkdir(exist_ok=True)

    src = ROOT / "rcp-fma/ps.spvasm"
    subprocess.run([BIN / "spirv-as.exe", "--target-env", "vulkan1.3", src, "-o", path / "source.spv"], check=True)
    if digest(path / "source.spv") != digest(ps):
        raise ValueError("assembly differs from pinned motion PS")
    base = src.read_text()
    blend = lower(base)
    def ordered_norm(source):
        ops = []
        for i in range(3):
            ops.append(f"%c{i} = OpCompositeExtract %float %425 {i}")
            op = f"OpExtInst %float %1 Fma %c{i} %c{i} %sq{i-1}" if i else "OpFMul %float %c0 %c0"
            ops.append(f"%sq{i} = {op}")
        ops.extend(["%inv = OpExtInst %float %1 InverseSqrt %sq2",
                    "%486 = OpVectorTimesScalar %v3float %425 %inv"])
        return replace_once(source, "%486 = OpExtInst %v3float %1 Normalize %425", "\n".join(ops))

    def reciprocal(source):
        return replace_once(source, "%508 = OpFDiv %v3float %486 %507",
                            "%oct = OpFDiv %float %float_1 %506\n%508 = OpVectorTimesScalar %v3float %486 %oct")

    def ordered_mask(source):
        ops = []
        for i in range(4):
            ops.append(f"%mask{i} = OpCompositeExtract %float %153 {i}")
            if i:
                acc = "%mask0" if i == 1 else f"%sum{i-1}"
                ops.append(f"%sum{i} = OpFAdd %float {acc} %mask{i}")
        ops.append("%154 = OpCopyObject %float %sum3")
        return replace_once(source, "%154 = OpDot %float %153 %50", "\n".join(ops))

    def basis(source):
        ops = []
        for i in range(3):
            for k in range(3):
                ops.append(f"%v{i}{k} = OpCompositeExtract %float %106 {i} {k}")
                ops.append(f"%w{i}{k} = OpCompositeConstruct %v3float %v{i}{k} %v{i}{k} %v{i}{k}")
                op = f"OpExtInst %v3float %glsl Fma %{116+k} %w{i}{k} %t{i}{k-1}" if k else f"OpFMul %v3float %116 %w{i}0"
                ops.append(f"%t{i}{k} = {op}")
        ops.append("%120 = OpCompositeConstruct %mat3v3float %t02 %t12 %t22")
        return replace_once(source, "%120 = OpMatrixTimesMatrix %mat3v3float %119 %106", "\n".join(ops))

    ordered = ordered_norm(blend)
    blend_only = replace_once(base, base[base.index("%213 ="):base.index("%216 =")],
                              blend[blend.index("%n213 ="):blend.index("%216 =")])
    for name, body in (("normal", blend), ("ordered", ordered), ("oct", reciprocal(ordered)),
                       ("norm-only", ordered_norm(base)), ("blend-only", blend_only),
                       ("basis", ordered), ("mask", ordered_mask(ordered)),
                       ("basis-mask", ordered_mask(ordered))):
        dest = ROOT.parent / name
        dest.mkdir(exist_ok=True)
        asm = dest / "ps.spvasm"
        asm.write_text(body)
        subprocess.run([BIN / "spirv-as.exe", "--target-env", "vulkan1.3", asm, "-o", dest / "ps.spv"], check=True)
        subprocess.run([BIN / "spirv-val.exe", "--target-env", "vulkan1.3", dest / "ps.spv"], check=True)
        shutil.copyfile(VS, dest / "vs.spv")
        if name.startswith("basis"):
            if digest(OUT / "vs.spv") != original:
                raise ValueError("unexpected source VS")
            source = subprocess.check_output([BIN / "spirv-dis.exe", OUT / "vs.spv"], text=True)
            vertex = dest / "vs.spvasm"
            vertex.write_text(basis(transform(source)))
            subprocess.run([BIN / "spirv-as.exe", "--target-env", "vulkan1.3", vertex, "-o", dest / "vs.spv"], check=True)
            subprocess.run([BIN / "spirv-val.exe", "--target-env", "vulkan1.3", dest / "vs.spv"], check=True)
        print(name, digest(dest / "ps.spv"), digest(dest / "vs.spv"))
