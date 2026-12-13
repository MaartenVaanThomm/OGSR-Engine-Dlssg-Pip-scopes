# native12 texture_test

**Author — Qwen4 35B-A3B UD-Q6_K_XL (modal-private-qwen4/qwen4-35b-ud-q6_k_xl-256k)**

**Original probes — GPT-6.3 Astra (Codex)** (the private synthetic `n4-preflight`
catalog probe and `n4-sample` sampler probe this test merges; no game assets)

Standalone D3D12 diagnostic for the native level-texture upload backend
(`ogsr_engine/Layers/xrRenderDX10/r5_native_textures.h` on top of
`ogsr_engine/Include/level_texture.h`). No engine build, no game data: every
byte is synthetic. Both families run on ONE debug-enabled device with one
direct queue, one fence and one event. No info filter is ever set: every
stored debug message is drained, printed and counted at the end.

## Family A — format catalog (two epochs)

For each epoch the test begins a registry of all 24 `level_texture::Format`
values, uploads one image per format, seals it, then checks the tables and
every id lookup:

- **Exact enum → DXGI mapping.** Each SRV descriptor format and resource
  format must equal the reference code below. The reference lives in
  `texture_test.cpp` as `kExpectedFormats` plus `static_assert`s pinning every
  entry to its numeric code (verified against the Windows SDK `dxgiformat.h`),
  so a renamed or reordered enum member cannot shift it silently.
- **Two epochs of five mips.** Mip *j* is `w>>j, h>>j`. BC formats use
  28×20 (block-rounded), the uncompressed tail 27×19 (non-power-of-two); both
  chains end at 1×1 after five halvings. Rows carry +13 bytes of zero padding
  that must stay outside the hash.
- **Hash verification.** Every upload is verified by the header's GPU
  readback and again against an independent CPU FNV-1a 64 hash of the same
  active bytes (offset basis 14695981039346656037, prime 1099511628211).
- **Lookup and tables.** After `end()`: SRV heap with at least 24
  descriptors, sampler heap with exactly 1; every id resolves to a resource
  with 5 mip levels, non-null CPU/GPU handles and the reference format.
- **Stale after unload.** After `unloadIdle()`, lookup of retired id 0 must
  fail.

| Format | DXGI | code | Format | DXGI | code |
|---|---|---|---|---|---|
| BC1 | DXGI_FORMAT_BC1_UNORM | 71 | RGBA8 | DXGI_FORMAT_R8G8B8A8_UNORM | 28 |
| BC1_SRGB | DXGI_FORMAT_BC1_UNORM_SRGB | 72 | RGBA8_SRGB | DXGI_FORMAT_R8G8B8A8_UNORM_SRGB | 29 |
| BC2 | DXGI_FORMAT_BC2_UNORM | 74 | BGRA8 | DXGI_FORMAT_B8G8R8A8_UNORM | 87 |
| BC2_SRGB | DXGI_FORMAT_BC2_UNORM_SRGB | 75 | BGRA8_SRGB | DXGI_FORMAT_B8G8R8A8_UNORM_SRGB | 91 |
| BC3 | DXGI_FORMAT_BC3_UNORM | 77 | BGRX8 | DXGI_FORMAT_B8G8R8X8_UNORM | 88 |
| BC3_SRGB | DXGI_FORMAT_BC3_UNORM_SRGB | 78 | BGRX8_SRGB | DXGI_FORMAT_B8G8R8X8_UNORM_SRGB | 93 |
| BC4 | DXGI_FORMAT_BC4_UNORM | 80 | R8 | DXGI_FORMAT_R8_UNORM | 61 |
| BC4_SNORM | DXGI_FORMAT_BC4_SNORM | 81 | RG8 | DXGI_FORMAT_R8G8_UNORM | 49 |
| BC5 | DXGI_FORMAT_BC5_UNORM | 83 | A8 | DXGI_FORMAT_A8_UNORM | 65 |
| BC5_SNORM | DXGI_FORMAT_BC5_SNORM | 84 | RGBA16F | DXGI_FORMAT_R16G16B16A16_FLOAT | 10 |
| BC6H_UF16 | DXGI_FORMAT_BC6H_UF16 | 95 | | | |
| BC6H_SF16 | DXGI_FORMAT_BC6H_SF16 | 96 | | | |
| BC7 | DXGI_FORMAT_BC7_UNORM | 98 | | | |
| BC7_SRGB | DXGI_FORMAT_BC7_UNORM_SRGB | 99 | | | |

## Family B — compute sampler checks

A 4×4 texture twin with three mips is uploaded as `RGBA8` (id 0, linear) and
`RGBA8_SRGB` (id 1): mip0 texel (0,0) is RGB 128 and the rest RGB 1, mip1 all
RGB 64, mip2 the single RGB 192 texel. A compute shader samples both through
the shared sampler (`D3D12_FILTER_ANISOTROPIC`, WRAP, anisotropy 16,
**mip bias −0.5**) with `SampleLevel` at explicit LOD inputs
**0 / 1 / 2 / 0 / 1.5 / 2.5**; uv is (0.125, 0.125) — the center of texel
(0,0) — except sample 3, which uses (1.125, −0.875) to prove WRAP addressing
(it maps back to (0.125, 0.125)).

The effective LOD is `lod + bias`. Fractional effective LODs blend two mip
levels, so each expected value is the mean of the two mip bytes the sample
sees (byte order within the pair is irrelevant to a mean; a negative
effective LOD clamps to mip 0):

| sample | LOD in | effective LOD | mip levels | bytes (a, b) | expected a (linear) | expected b (sRGB) |
|---|---|---|---|---|---|---|
| 0 | 0 | −0.5 → mip 0 | 0 | 128, 128 | 128/255 ≈ 0.501961 | ≈ 0.215861 |
| 1 | 1 | 0.5 | 0+1 | 64, 128 | 96/255 ≈ 0.376471 | ≈ 0.133566 |
| 2 | 2 | 1.5 | 1+2 | 192, 64 | 128/255 ≈ 0.501961 | ≈ 0.289197 |
| 3 | 0 (wrapped uv) | −0.5 → mip 0 | 0 | 128, 128 | ≈ 0.501961 | ≈ 0.215861 |
| 4 | 1.5 | 1.0 | 1 | 64, 64 | 64/255 ≈ 0.250980 | ≈ 0.051270 |
| 5 | 2.5 | 2.0 | 2 | 192, 192 | 192/255 ≈ 0.752941 | ≈ 0.527124 |

The sRGB column is the mean of the standard sRGB EOTF
(`pow((v+0.055)/1.055, 2.4)` above the 0.04045 knee, `v/12.92` below) applied
to each byte over 255. The test computes both columns in double precision and
prints expected/actual per sample to 8 decimals.

Tolerances (unchanged from the source probes): linear samples must match
within **1e-5** absolute (near-exact float32 point sampling at texel
centers); sRGB samples within **2e-3** absolute (8-bit encode/decode and
hardware filtering rounding). A clean run reports `RESULT ... fails=0`,
`COUNTS uploads=50 epochs=2 samples=6`.

## --wrong-bias negative control

`--wrong-bias` changes **only** the sampler mip bias, to 0 instead of −0.5.
All expectations stay keyed to −0.5. With bias 0 the effective LODs equal the
raw inputs, so samples 0, 3 and 5 still hit mip 0 / mip 0 / (clamped) mip 2,
but samples 1, 2 and 4 read a single mip instead of the two-mip mean and must
fail. The control **must exit 1**; if it ever passes, the checks are not
actually sensitive to the sampler and the run proves nothing.

## Failure policy and exit codes

The run fails (exit 1) on any failed expectation, debug-layer error or
warning, discarded info-queue message, incomplete info drain, device removal
(`GetDeviceRemovedReason` after all tests) or fatal HRESULT. Mismatches are
logged and the run continues where safe, so one log shows every failure.
Fence waits are the bounded `r5::WaitForValue` (30 s): a `UINT64_MAX`
completion fails closed as `DXGI_ERROR_DEVICE_REMOVED`, a timeout as
`DXGI_ERROR_DEVICE_HUNG`; both are logged as failures.

| exit | meaning |
|---|---|
| 0 | all checks pass |
| 1 | test failure — also the intended `--wrong-bias` outcome |
| 2 | environment problem (software adapter, bad arguments) |

Note: this Windows SDK (10.0.26100.0) declares `ID3D12Debug::EnableDebugLayer`
and `ID3D12CommandQueue::ExecuteCommandLists` as returning `void`, as every
other native12 test here assumes; submit correctness is gated by the
Signal + `WaitForValue` pair above, and a missing debug layer fails the
`D3D12GetDebugInterface` QI.

## Reproduction

Use PowerShell 7 with the x64 Visual Studio developer environment. Build from
the repository root outside the test lock.

```powershell
cl /nologo /W4 /WX /DNOMINMAX /std:c++20 /EHsc `
  /Fo"$env:TEMP\texture_test.obj" /Fe"$env:TEMP\texture_test.exe" `
  tools\renderer_research\native12\texture_test.cpp /link d3d12.lib dxgi.lib dxguid.lib d3dcompiler.lib
if ($LASTEXITCODE) { throw 'Build failed' }
```

Acquire the T3 mutex for the run. The test is synchronous and creates no
child processes.

```powershell
& "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" `
    -Owner "OGSR native / texture_test" -WaitSeconds 600 -Run {
    if (Get-Process xrEngine,PresentMon*,texture_test,resource_test,pipeline_test,lifetime_test,renderdoccmd,qrenderdoc,obs64,pixwin,WinPixGpuCapturer,benchmark*,vulkaninfo -ErrorAction SilentlyContinue) {
        throw 'Renderer busy'
    }
    & "$env:TEMP\texture_test.exe"
    if ($LASTEXITCODE) { throw 'Texture test failed' }
}
```

Then run the control in a second lock acquisition and require exit 1:

```powershell
& "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" `
    -Owner "OGSR native / texture_test wrong-bias" -WaitSeconds 600 -Run {
    & "$env:TEMP\texture_test.exe" --wrong-bias
    if ($LASTEXITCODE -ne 1) { throw 'Wrong-bias control must fail with exit 1' }
}
```

## Verified results

Compile/link verified clean (`/W4 /WX`, no warnings) with MSVC 19.44.35230
from VS 2022 Community on 2026-12-13; the exe links against
`d3d12.lib dxgi.lib dxguid.lib d3dcompiler.lib`. Hardware execution was not
performed for this merge (no-GPU constraint); the two source probes were
verified working by the coordinator before merging. Run both commands above
under the T3 mutex and expect `fails=0` / exit 0, then the control's exit 1.