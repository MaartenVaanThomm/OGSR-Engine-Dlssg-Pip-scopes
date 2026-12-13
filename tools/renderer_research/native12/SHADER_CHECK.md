# SHADER_CHECK.md — N1 shader binding reflection and cache checker

**Author — Muse Spark 1.3 (Meta MSL)**

CPU-only contract and tooling for the R5 native backend's shader bindings.
No GPU, no device creation, no engine build.

## Contract (`ogsr_engine/Layers/xrRenderDX10/r5_native_shader.h`)

Standalone header-only unit: Windows SDK + WRL + C++ standard library only,
no PCH, `namespace r5::native`. `D3DReflect` decodes DXBC SM5.0 on the CPU.

- `ShaderBinding { name; type, slot, count, dimension, bytes }` — one bound
  resource in reflection order. `type` is `D3D_SHADER_INPUT_TYPE`
  (0 cbuffer, 2 texture, 3 sampler); `dimension` is `D3D_SRV_DIMENSION`
  (0 except textures); `bytes` is the cbuffer size (0 except cbuffers).
- `ShaderInfo { stage; bindings }` — `stage` matches the `D3D11_SHVER`
  version-type encoding (0 pixel, 1 vertex, 2 geometry, 3 hull, 4 domain).
- `reflectShader(code, size, expectedStage, out)` — requires exact SM5.0
  (`major == 5`, `minor == 0` per `D3D11_SHVER_GET_MAJOR/MINOR`), accepts
  only VS/PS/GS/HS/DS, enforces 14 CBVs, 128 SRVs, 16 samplers per stage,
  SRVs limited to Texture2D/3D/Cube, cbuffers non-zero, multiple of 16,
  at most 65536 bytes, no other resource classes, no register overlap,
  no duplicate names. Clears `out` on every failure, never leaks exceptions.
- `validateBindings(reflected, provided)` — exact set match on name, type,
  register range, SRV dimension and cbuffer size; missing, excess, unknown
  and duplicate entries fail. Allocation-free (fixed stack flags), safe on
  PSO cache hits.

Failure codes: `E_INVALIDARG` for bad input, stage mismatch and validation
mismatch; `E_FAIL` for undecodable bytecode; `ERROR_NOT_SUPPORTED` for a
wrong shader model/stage or an unrepresentable binding.

## Checker (`tools/renderer_research/native12/shader_check.cpp`)

Scans an R4 `shaders_cache` directory recursively (see
`ogsr_engine/Layers/xrRenderPC_R4/r4.cpp`: each file holds a CRC32 of the
preprocessed source, a CRC32 of the bytecode, then raw DXBC). For every
file it requires the stored bytecode CRC32, filename/stage consistency
(parent `<name>.<ext>`, `<entry>-<target>-<flags>`, reflected stage) and
valid backend bindings, and emits one machine-readable record per entry
with the root-relative path (nested grouping directories kept, e.g.
`dx11/tess(tess_pn,).hs/main-hs_5_0-8`), the stage, and every binding in
reflection order. Unreadable, malformed or empty entries fail loudly;
empty directories are reported, never silently omitted.

Build (repo root, MSVC, output to TEMP so the tree stays clean):

```powershell
$msvc = 'C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\MSVC\<ver>'
$sdk = 'C:\Program Files (x86)\Windows Kits\10'
$env:INCLUDE = "$msvc\include;$sdk\Include\10.0.26100.0\um;$sdk\Include\10.0.26100.0\ucrt;$sdk\Include\10.0.26100.0\shared;$sdk\Include\10.0.26100.0\winrt"
$env:LIB = "$msvc\lib\x64;$sdk\Lib\10.0.26100.0\um\x64;$sdk\Lib\10.0.26100.0\ucrt\x64"
& "$msvc\bin\Hostx64\x64\cl.exe" /std:c++20 /W4 /WX /DNOMINMAX /EHsc /I. `
  tools\renderer_research\native12\shader_check.cpp `
  /link d3dcompiler.lib /OUT:"$env:TEMP\shader_check.exe"
```

Run:

```powershell
& $env:TEMP\shader_check.exe <shaders_cache_dir> [--format json|tsv]
& $env:TEMP\shader_check.exe --self-test
```

Exit codes: 0 all entries ok (or all self-tests passed), 1 an entry or
self-test failed, 2 usage or fatal I/O error. JSON is one object with
`entries[]` (`path, ok, error?, entry, target, flags, stage, profile,
crc32, bindings[]` with `name, type, slot, count, dimension, bytes`) plus
a `summary`. TSV has one row per binding
(`path stage index name type slot count dimension bytes ok error`);
failed entries emit one row carrying the error. From PowerShell, capture
with `| Out-File -Encoding utf8` (bare `>` writes UTF-16).

## Negative tests (`--self-test`, compiles fixtures with `D3DCompile`, CPU only)

Wrong stage both directions, out-of-range expected stage, compute shader
rejected, structured-buffer SRV dimension rejected, non-5.0 model
(`vs_4_0`) rejected, garbage and truncated input rejected, null/zero
input rejected, exact and empty validation accepted, missing/excess
rejected, mutated name/type/register/count/dimension/size each rejected,
duplicate rejected, and failed reflection clears `out`. A cbuffer over
65536 bytes is rejected by `reflectShader` but has no fixture: FXC caps
cbuffers at exactly 65536, so it is not constructible via `D3DCompile`.

## Evidence

- `shader_check.exe --self-test`: 30 passed, 0 failed.
- Full N0 cache scan: 262 entries, 0 failed; per-binding values
  (`name, type, slot, count, dimension, bytes` in reflection order) and
  stages match the independent RDEF-decode inventory key by key with
  zero mismatches (compared read-only against the private inputs file;
  no inputs ship with this tool).
