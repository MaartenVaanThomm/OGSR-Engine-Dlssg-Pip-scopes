"""Strip only unbound outputs from the pinned four-target terrain fragment shader."""
from lower_terrain import DEST, BIN, digest
import subprocess

source = DEST / "ps.spv"
if digest(source) != "ff04964259e5ddb2220980a4dd3a2807703b973fb27c83acfeda274861e334ec":
    raise ValueError("unexpected terrain PS")
asm = subprocess.check_output([BIN / "spirv-dis.exe", source], text=True)
for slot in (2, 3):
    symbol = f"%out_var_SV_Target{slot}"
    lines = asm.splitlines()
    uses = [line.strip() for line in lines if symbol in line.split()]
    if len(uses) != 5 or not all(sum(line.startswith(prefix) for line in uses)==1
            for prefix in ("OpEntryPoint ", "OpName ", "OpDecorate ", symbol + " = OpVariable ", "OpStore ")):
        raise ValueError(uses)
    asm = "\n".join(line.replace(" " + symbol, "") if "OpEntryPoint " in line else line
                    for line in lines if "OpEntryPoint " in line or symbol not in line.split()) + "\n"
out = DEST.parent / "terrain-pip"
out.mkdir(exist_ok=True)
(out / "ps.spvasm").write_text(asm)
(out / "vs.spv").write_bytes((DEST / "vs.spv").read_bytes())
subprocess.run([BIN / "spirv-as.exe", "--target-env", "vulkan1.3", out / "ps.spvasm", "-o", out / "ps.spv"], check=True)
subprocess.run([BIN / "spirv-val.exe", "--target-env", "vulkan1.3", out / "ps.spv"], check=True)
print(digest(out / "ps.spv"))
