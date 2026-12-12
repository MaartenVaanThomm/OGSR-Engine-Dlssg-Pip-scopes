# Offline shader sweep

**Author — gpt-6.1-terra (Codex, medium reasoning)** · 12 December 2026

Reproduced the unmodified corpus from the [Vulkan assessment](../../VULKAN_RENDERER_ASSESSMENT.md#1-how-much-hlsl-survives). This is an offline, fixed-define source census, not a census of live permutations or proof of rendering parity. No shader sources were edited and no GPU or adapter was used. The prior assessment's edited control was not repeated.

## Pinned inputs

- Shader source and includes: Git commit `16a7b54850a2cb3265b9782685fec108a8e1a537`, `Game/Resources_SoC_1.0006/gamedata/shaders/{r3,common}`, extracted with `git archive`. Sweep script: checkout `b124dca9e6d9c763d4cb582e7548d466b5fb7d90`, `tools/vulkan_research/sweep.py`, SHA-256 shown below.
- Windows SDK FXC: `10.0.26100.9457`, x64, SHA-256 `3c1d8f3aa0d1c970732f14d61d3a4b5dfa8ca4b7c81d567643f39f6cef412010`.
- Vulkan SDK `1.4.363.0` tools: DXC `1.9.0.5512 (01b62ad47)`, SPIRV-Tools `v2026.4.rc2-0-gef96ed76`; Python `3.15.3`. Executable SHA-256: `dxc.exe` `3e5d38ef9da6ce20a62ee77b60d7ec750899788ec80ea03d9b861cbc097c8692`; `dxcompiler.dll` `8c143a53951b9109d40ae8ef530de4340a24a539e272c34cf38b7ba2f9621ffe`; `spirv-val.exe` `ea84bd4b277f344d57fd05971603189df00b33184010d968bfd648bb46b61a82`; `spirv-cross.exe` `6702f1d74b2aaff02cff452f7c96bddb947b8d93fee24af6af0df2692c2e0ea9`.
- Sweep script SHA-256: `f1eeeaef100a62cb0b3d23319ceaffeb573f756ff1d10a47a1b3f1457f7d96ee`.

## Reproduction

PowerShell 7 from the research checkout; choose a fresh output directory. Verify tool hashes above before comparing results. This uses the SDK's tools explicitly through `PATH`; the script invokes FXC SM5, DXC SM6 with HLSL 2021 and 2018, SPIR-V targeting Vulkan 1.2, and SPIRV-Cross reflection. It enables row-major layout and the fixed defines described in the assessment; `--r4` adds common R4 feature defines. Per-command compiler options and stage binding shifts are in the pinned script.

```powershell
Set-Location 'E:/Programming Projects/OGSR-vulkan-research'
$env:PATH = 'C:/VulkanSDK/1.4.363.0/Bin;' + $env:PATH
$root = 'D:/Build/OGSR-vulkan-research/shaders/run-20261212-b'
if (Test-Path $root) { throw 'Choose a fresh output directory' }
New-Item -ItemType Directory -Path $root | Out-Null
$base = 'Game/Resources_SoC_1.0006/gamedata/shaders'
git archive 16a7b54850a2cb3265b9782685fec108a8e1a537 "$base/r3" "$base/common" | tar -xf - -C $root
if ($LASTEXITCODE) { throw 'Archive extraction failed' }
$src = Join-Path $root "$base/r3"
$fxc = 'C:/Program Files (x86)/Windows Kits/10/bin/10.0.26100.0/x64/fxc.exe'
python tools/vulkan_research/sweep.py $src (Join-Path $root 'minimal') --fxc $fxc *> (Join-Path $root 'minimal.txt')
if ($LASTEXITCODE) { throw 'Minimal sweep failed' }
python tools/vulkan_research/sweep.py $src (Join-Path $root 'r4') --fxc $fxc --r4 *> (Join-Path $root 'r4.txt')
if ($LASTEXITCODE) { throw 'R4 sweep failed' }
```

A zero exit means the sweep completed, not that every shader passed. Inspect `results.json` and the per-file logs in each mode. The local run, logs, SPIR-V and reflection JSON are under `D:/Build/OGSR-vulkan-research/shaders/run-20261212-b/`.

## Results

| Fixed input | Files | FXC SM5 | DXC 2021 | DXC 2018 | FXC and DXC 2018 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Minimal | 337 | 323 | 25 | 314 | 314 |
| R4 | 337 | 332 | 25 | 323 | 323 |

R4 by stage: VS 119/120, HS 0/1, DS 1/1, GS 6/6, PS 197/209 for DXC 2018. FXC succeeds on 119, 1, 1, 6 and 205 respectively. All 323 R4 DXC 2018 modules passed `spirv-val --target-env vulkan1.2` without scalar block layout; none had `validation` or `scalar-only` status. The script first validates with scalar layout enabled, then validates 2018 again without it; 2021 does not receive that second check. Warnings were allowed. The reflection audit reported peak UBO/image/sampler counts 4/12/4 and relative slots 5/42/6, with no reported selected-chain interface mismatch. This limited audit is not full linkage or layout verification.

## Exceptions and investigation

These are observed exceptions for this exact input, not a blanket waiver for live shaders:

| R4 category | Observed result and next investigation |
| --- | --- |
| Five fail both FXC and DXC 2018 | `fluid_draw_texture.ps` (undeclared `textureNumber`), `fluid_obststaticbox.ps` (redefined `boxLBDcorner`), `models_lfo_light_dot_weapons.vs` (undeclared `convert_to_screen_space`), `ssdo.ps` (no `main`), `ssss_ogse_final.ps` (undeclared `smp_rtlinear`). Determine actual entry points, includes, defines and runtime use before treating these as engine defects or exclusions. |
| Nine pass FXC but fail DXC 2018 | Six `water*.ps` files and `ogsr_ssr.ps` fail parsing indexed unroll attributes; investigate equivalent loop behavior and performance. `models_lfo_light_dot_weapons.ps` has duplicate `TEXCOORD0`; resolve and test its linked material. `dx11/tess.hs` uses `pow2` partitioning, unsupported for Vulkan SPIR-V; compare actual tessellation factors, discarded patches and visuals before selecting a substitute. |
| DXC 2021 | 312 fail; 297 logs contain the short-circuiting ternary diagnostic. Use 2018 for this compatibility baseline and investigate language migration separately. |
| Passing modules | Investigate warnings, per-stage reflected layouts, descriptor limits, full stage linkage, captured macros and runtime parity. Compilation and validation alone cannot establish correctness. |

The nine FXC-only exceptions also occur in the minimal run. The prior assessment describes a temporary four-file compilation experiment; its changes and any claimed behavioral equivalence are not part of this reproduction.
