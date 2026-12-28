#!/usr/bin/env python3
"""Offline N7 M2-M4 shader build: every entry point of the imported
level_*_shader.h headers -> SPIR-V, validated and checked against the pinned
manifest n7_shaders.manifest.json.

Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

Usage:
    python -B compile_n7.py OUT_DIR              compile and check
    python -B compile_n7.py OUT_DIR --update     rewrite the manifest
    python -B compile_n7.py OUT_DIR --self-test  check, then prove that planted
                                                 faults are rejected

OUT_DIR receives the composed HLSL, one .spv per module and nothing else of
value. Needs cl (on PATH, or found with vswhere) and the Vulkan SDK.

Shift choice: the N7 sources use t0..t15 and s0..s2, which overlap under the
M1 shifts (t+4, s+16). N7 modules use t+16 and s+48; b registers stay at 0..3.
The M1 modules keep their own build (compile_deferred.py, m1_hlsl/).

Not covered: N8 sources (temporal, velocity and HUD_PN_VELOCITY, lens,
reticle, scope, grade, exposure's one-pass form), the N6 ID diagnostics and UI.
"""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

from compile_deferred import pn_source
from compile_surface import run, sdk_tool

HERE = Path(__file__).resolve().parent
INCLUDE_DIR = HERE.parents[3] / "ogsr_engine" / "Include"
MANIFEST = HERE / "n7_shaders.manifest.json"
FLAGS = ["-spirv", "-Ges", "-O3", "-fspv-target-env=vulkan1.2", "-fvk-use-dx-layout",
         "-fvk-t-shift", "16", "0", "-fvk-s-shift", "48", "0"]
PROFILES = {"VS": "vs_6_0", "PS": "ps_6_0", "HS": "hs_6_0", "DS": "ds_6_0"}


def modules():
    """(name, unit, entry, defines), one row per SPIR-V module."""
    rows = []

    def add(name, unit, entry, *defines):
        rows.append((name, unit, entry, defines))

    def plain(unit, *entries):
        for entry in entries:
            add(f"{unit}_{entry}", unit, entry)

    plain("shadow_opaque", "VSMain")
    plain("shadow_cutout_vs", "VSMain")
    plain("shadow_cutout_ps", "PSMain")
    add("shadow_tree_trunk_VSMain", "shadow_tree", "VSMain")
    add("shadow_tree_still_VSMain", "shadow_tree", "VSMain", "DISABLE_WIND=1")
    add("shadow_tree_branch_VSMain", "shadow_tree", "VSMain", "USE_AREF=1")
    add("shadow_tree_branch_PSMain", "shadow_tree", "PSMain", "USE_AREF=1")
    for count in range(5):
        add(f"shadow_model{count}_VSMain", "shadow_model", "VSMain", f"INFLUENCES={count}")
        add(f"shadow_model{count}_aref_VSMain", "shadow_model", "VSMain", "USE_AREF=1", f"INFLUENCES={count}")
    add("shadow_model_aref_PSMain", "shadow_model", "PSMain", "USE_AREF=1")
    plain("deferred", "VSMain", "PSDisplay", "PSDisplayLinear")
    # N7_HELD_WEAPON_LIGHT: held-weapon pixels take R4's light-volume choice (Vulkan only).
    add("deferred_PSAccum", "deferred", "PSAccum", "N7_HELD_WEAPON_LIGHT=1")
    # N7_SELF_LIT: R4 combine_1's self-lit term (accumulator alpha times albedo).
    for unit in ("deferred", "deferred_skyblend"):
        add(f"{unit}_PSResolve", unit, "PSResolve", "N7_SELF_LIT=1")
    plain("weather", "VSSky", "PSSky", "VSCloud", "PSCloud", "VSFull", "PSFull")
    deferred = "LEVEL_SURFACE_DEFERRED=1"
    for entry in ("VSMain", "VSTree", "VSSky", "PSMain", "PSSky"):
        add(f"surface_{entry}", "surface", entry, deferred)
    add("surface_uv28_VSMain", "surface", "VSMain", deferred, "LEVEL_SURFACE_UV28=1")
    for wind in ("TRUNK", "BRANCH"):
        add(f"surface_wind_{wind.lower()}_VSTree", "surface_wind", "VSTree", deferred, f"LEVEL_SURFACE_PIP_WIND_{wind}=1")
    add("surface_clamp_VSTree", "surface_clamp", "VSTree", deferred)
    for wind in ("TRUNK", "BRANCH"):
        add(f"surface_wind_clamp_{wind.lower()}_VSTree", "surface_wind_clamp", "VSTree", deferred,
            f"LEVEL_SURFACE_PIP_WIND_{wind}=1")
    for model in ("rigid", "skin"):
        plain(model, "VSDeferred", "PSDeferred")
        plain(f"{model}_pn", "HSModel", "DSModel")
    plain("wallmark", "VSMain", "PSMain")
    plain("meadow", "VSGrass", "PSGrass", "VSLod", "PSLod")
    plain("water", "VSMain", "PSMain")
    for count in range(2):
        add(f"emissive{count}_VSMain", "emissive", "VSMain", f"EMISSIVE_ONE_BONE={count}")
    add("emissive2_VSMain", "emissive", "VSMain", "EMISSIVE_ONE_BONE=1", "EMISSIVE_TWO_BONE=1")
    plain("emissive", "PSMain")
    plain("particle", "VSMain", "PSMain", "PSDistort")
    plain("forward", "VSMain", "PSMain", "VSPlane", "PSPlane", "VSPreserve", "PSPreserve")
    # r5_native_transparent_pipeline.h allowed(family, influences).
    for family, influences in ((1, (0, 1)), (2, (0, 1)), (3, (0,)), (4, (0, 1)), (5, (0,)), (6, (0, 1))):
        defines = (f"TRANSPARENT_FAMILY={family}",)
        for count in influences:
            add(f"transparent{family}_bone{count}_VSMain", "transparent", "VSMain", *defines,
                f"TRANSPARENT_ONE_BONE={count}")
        add(f"transparent{family}_PSMain", "transparent", "PSMain", *defines, "TRANSPARENT_ONE_BONE=0")
    plain("distortion", "VSMain", "PSCombine")
    plain("flare", "VSMain", "PSMain", "PSDisc")
    for unit in ("post", "post_blur", "post_dof", "post_pp"):
        plain(unit, "VSMain", "PSMain")
    plain("post_shafts", "VSMain", "PSMain", "PSBlur", "PSFinal")
    plain("bloom_build", "VSMain", "PSMain")
    for unit in ("bloom_map", "bloom_downsample", "bloom_upsample", "bloom_combine"):
        plain(unit, "PSMain")
    for unit in ("lum_build", "lum_first", "lum_filter", "lum_adapt", "tonemap", "combine"):
        plain(unit, "VSMain", "PSMain")
    return rows


def build_dumper(work):
    exe = work / "n7_dump.exe"
    args = (f'cl /nologo /std:c++20 /EHsc /W3 /I"{INCLUDE_DIR}" /Fo"{work}\\\\" /Fe"{exe}" '
            f'"{HERE / "n7_dump.cpp"}"')
    script = "@echo off\r\n"
    if not shutil.which("cl"):
        vswhere = Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio/Installer/vswhere.exe"
        root = run([vswhere, "-latest", "-products", "*", "-property", "installationPath"]).strip()
        script += f'set "PATH=%PATH%;{vswhere.parent}"\r\ncall "{root}\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul\r\n'
    batch = work / "n7_dump.cmd"
    batch.write_text(script + args + "\r\n", newline="")
    result = subprocess.run(["cmd", "/c", str(batch)], capture_output=True, text=True, cwd=work)
    if result.returncode:
        raise SystemExit(f"compile_n7: dumper build failed:\n{result.stdout}{result.stderr}")
    return exe


def reflect(cross, spv):
    """The interface a host has to match, from spirv-cross --reflect."""
    data = json.loads(run([cross, spv, "--reflect"]))
    bindings = []
    for kind in ("ubos", "ssbos", "separate_images", "separate_samplers", "textures", "images"):
        for item in data.get(kind, []):
            row = [item.get("set", 0), item["binding"], kind, item.get("block_size", 0)]
            bindings.append(row)
    slots = [(row[0], row[1]) for row in bindings]
    if len(slots) != len(set(slots)):
        raise SystemExit(f"compile_n7: {spv.name} binds two resources to one (set, binding)")
    interface = lambda key: sorted([item["location"], item["type"]] for item in data.get(key, []))
    return {"bindings": sorted(bindings), "inputs": interface("inputs"), "outputs": interface("outputs")}


# R4's combine_1 returns alpha = saturate(pow(fog, 3)) and combine.s blends it
# (invsrcalpha, srcalpha) onto the sky and clouds already in rt_Generic_0, in
# encoded values; fog is SSFX_HEIGHT_FOG's distance fog, without the height
# part. DX12 has no such blend, so this Vulkan variant is made here and the
# shared shader text stays as it is. gScene (t4) holds the linear sky.
SKY_ANCHOR = "    if (heightFog == 1u)\n        scene = N8HeightFog(scene, P, fogF);\n"
SKY_BLEND = """    if (heightFog == 1u)
    {
        // R4 clamps the lit sum at its encode, before the fog; a negative
        // self-lit term would otherwise reach the fog's pow.
        scene = max(scene, 0.0f);
        scene = N8HeightFog(scene, P, fogF);
        float skyBlend = saturate(pow(fogF, 3.0f));
        if (skyBlend > 0.0f)
        {
            float3 sky = pow(max(gScene.Load(int3(px, 0)).rgb, 0.0f), 1.0f / 2.2f);
            scene = pow(lerp(pow(max(scene, 0.0f), 1.0f / 2.2f), sky, skyBlend), 2.2f);
        }
    }
"""


def write_sky_blend(work):
    source = (work / "deferred.hlsl").read_bytes().decode("utf-8").replace("\r\n", "\n")
    if source.count(SKY_ANCHOR) != 1:
        raise SystemExit("compile_n7: sky blend anchor is not unique in deferred")
    (work / "deferred_skyblend.hlsl").write_bytes(source.replace(SKY_ANCHOR, SKY_BLEND).encode("utf-8"))


# R4 clamps the tree hemisphere per vertex in deffer_tree_bump.vs:43 and
# deffer_tree_branch_bump-hq.vs:110, not in the flat or deffer_tree_s_ shaders.
# DX12's shared VSTree has no clamp, so these Vulkan variants add it before
# interpolation; the host picks them by draw.
HEMI_ANCHOR = "output.hemiVert = input.normal.w * input.instance3.z + input.instance3.w;"
HEMI_CLAMP = "output.hemiVert = clamp(input.normal.w * input.instance3.z + input.instance3.w, 0.3f, 1.0f);"


def write_tree_clamp(work):
    for unit in ("surface", "surface_wind"):
        source = (work / f"{unit}.hlsl").read_bytes().decode("utf-8")
        if source.count(HEMI_ANCHOR) != 1:
            raise SystemExit(f"compile_n7: hemi clamp anchor is not unique in {unit}")
        (work / f"{unit}_clamp.hlsl").write_bytes(source.replace(HEMI_ANCHOR, HEMI_CLAMP).encode("utf-8"))


def compile_units(work, dumper_out, mutate=None):
    run([dumper_out, work])
    for path in work.glob("*_pn.hlsl"):
        path.write_text(pn_source(path.read_text(encoding="utf-8")), encoding="utf-8", newline="\n")
    write_sky_blend(work)
    write_tree_clamp(work)
    if mutate:
        unit, old, new = mutate
        path = work / f"{unit}.hlsl"
        text = path.read_bytes().decode("utf-8")
        if old not in text:
            raise SystemExit(f"compile_n7: mutation anchor missing in {unit}")
        path.write_bytes(text.replace(old, new, 1).encode("utf-8"))


def compile_all(work, only=None):
    dxc, val, cross = sdk_tool("dxc"), sdk_tool("spirv-val"), sdk_tool("spirv-cross")
    result = {}
    for name, unit, entry, defines in modules():
        if only and unit != only:
            continue
        source = work / f"{unit}.hlsl"
        spv = work / f"{name}.spv"
        command = [dxc, "-T", PROFILES[entry[:2]], "-E", entry, *FLAGS]
        for define in defines:
            command += ["-D", define]
        run(command + ["-Fo", spv, source])
        run([val, "--target-env", "vulkan1.3", spv])
        result[name] = {
            "unit": unit, "entry": entry, "defines": list(defines),
            "source_sha256": hashlib.sha256(source.read_bytes()).hexdigest(),
            "spirv_sha256": hashlib.sha256(spv.read_bytes()).hexdigest(),
            **reflect(cross, spv),
        }
    return result


def manifest_of(built):
    version = run([sdk_tool("dxc"), "--version"]).strip()
    return {"dxc": version, "flags": FLAGS, "modules": built}


def differences(built, pinned):
    found = []
    for name in sorted(set(built) | set(pinned)):
        if name not in built or name not in pinned:
            found.append(f"{name}: {'missing' if name not in built else 'unpinned'}")
            continue
        fields = [key for key in pinned[name] if built[name].get(key) != pinned[name][key]]
        if fields:
            found.append(f"{name}: {', '.join(fields)}")
    return found


def must_fail(label, action):
    try:
        action()
    except SystemExit as error:
        print(f"compile_n7: rejected as expected: {label}: {str(error).splitlines()[0][:120]}")
        return
    raise SystemExit(f"compile_n7: planted fault was accepted: {label}")


def self_test(work, dumper, pinned):
    def mutated(unit, old, new):
        compile_units(work, dumper, (unit, old, new))
        found = differences(compile_all(work, unit), {k: v for k, v in pinned.items() if v["unit"] == unit})
        if found:
            raise SystemExit("; ".join(found))

    must_fail("wallmark texture moved from t0 to t2", lambda: mutated("wallmark", "register(t0)", "register(t2)"))
    must_fail("shadow cutout threshold inverted",
              lambda: mutated("shadow_cutout_ps", "alpha - alphaRef", "alphaRef - alpha"))
    must_fail("undeclared identifier", lambda: mutated("flare", "return o;", "return missing;"))
    compile_units(work, dumper)
    compile_all(work, "flare")
    broken = work / "broken.spv"
    words = bytearray((work / "flare_PSMain.spv").read_bytes())
    words[12:16] = (1).to_bytes(4, "little")  # id bound too small
    broken.write_bytes(words)
    must_fail("SPIR-V id bound corrupted",
              lambda: run([sdk_tool("spirv-val"), "--target-env", "vulkan1.3", broken]))


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("out", type=Path)
    parser.add_argument("--update", action="store_true")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    work = args.out.resolve()
    work.mkdir(parents=True, exist_ok=True)
    dumper = build_dumper(work)
    compile_units(work, dumper)
    built = compile_all(work)
    if args.update:
        MANIFEST.write_text(json.dumps(manifest_of(built), indent=1, sort_keys=True) + "\n",
                            encoding="utf-8", newline="\n")
    pinned = json.loads(MANIFEST.read_text(encoding="utf-8"))
    current = manifest_of(built)
    if current["dxc"] != pinned["dxc"] or current["flags"] != pinned["flags"]:
        raise SystemExit("compile_n7: dxc version or flags differ from the manifest")
    found = differences(built, pinned["modules"])
    if found:
        raise SystemExit("compile_n7: differs from the manifest:\n" + "\n".join(found))
    print(f"compile_n7: {len(built)} modules compiled, validated and matching {MANIFEST.name}")
    if args.self_test:
        self_test(work, dumper, pinned["modules"])


if __name__ == "__main__":
    main()
