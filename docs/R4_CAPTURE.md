# Provisional R4 profiling build

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026

This branch starts at `pip-scope-optimization` revision `d023920dfb2d46fdd849715adb1f136cb0996006`. The owner approved provisional instrumentation in isolation. Keep the active optimization checkout and its game installs untouched. The production decision for R5 requires separate evidence.

## Build and isolate

Use the [engine build guide](BUILDING_AND_TESTING.md) with VS 2022 Release x64. Keep the editor closed and use a build without Tracy GPU timing. The test checkout used separate local clones of the 13 dependency repositories listed in `Update_Components.cmd`, at the revisions below. Avoid a floating dependency update when reproducing this build.

| Component | Revision |
| --- | --- |
| `3rd_party/Src/DirectXTex/DirectXTex` | `92682bfa8a0d0cae18c0f4b89b7dfe68c4d085e2` |
| `3rd_party/Src/DirectXMesh/DirectXMesh` | `4bd73ff11ad668216307a1f682a9be6304d1d90f` |
| `3rd_party/Src/DirectXMath/DirectXMath` | `df93130cf34b844ade7edd47998ed57884369176` |
| `3rd_party/Src/concurrentqueue/concurrentqueue` | `f8ea55c7e889fe9ba009eee166283ea24a531001` |
| `3rd_party/Src/libsquashfs/squashfs-tools-ng` | `e3dcf1770fd77a0babcca422dcbe7b2cc7b8ab90` |
| `3rd_party/Src/lz4/lz4` | `e04b4e2a86fa54aea5f7ac7c24d221be2a2b57ea` |
| `3rd_party/Src/zstd/zstd` | `539a64c423710895e49be290d5aefc384409e137` |
| `3rd_party/Src/mimalloc/mimalloc` | `34fbd7e7cd4627424490afe19b20f8066bfc537d` |
| `3rd_party/Src/NVIDIA_DLSS/DLSS` | `a291cc7d2cc642a51566f3dfd5376f635cd1b284` |
| `3rd_party/Src/cpputils/cpputils` | `1627271be1fc3a75b9398a17c2ef36c4f21d4eb3` |
| `3rd_party/Src/DiscordRPC/DiscordRPC` | `d9fbcddc13bb51d58298c0e08b19a42a2e791975` |
| `3rd_party/Src/DiscordRPC/DiscordRPC/thirdparty/rapidjson-1.1.0` | `f54b0e47a08782a6131cc3d60f94d038fa6e0a51` |
| `3rd_party/Src/FidelityFX-SDK/FidelityFX-SDK` | `db812a9e5e858294e35ef619989492cb206ca137` |

Prepare a disposable GA install with its own profile, save and shader cache. Run `tools/prepare_scope_test.ps1` there and verify the loose files with `Test-OgsrInstallFiles -StrictInstall` from `tools/common/OgsrTestLaunch.psm1`. Use a scoped stationary test save, turn off frame generation, enable the seven optimization switches and set `keypress_on_start off`. Keep the original profile and executable hashes. Reserve the game and adapter for one operator. Do not mix builds with benchmark runs.

## Timing and copy smoke test

In the disposable profile create `pip_bench.ltx` with the single line `pip_bench r4smoke quit`. Use the engine's bin directory as the working directory. Keep the startup command last.

```powershell
.\xrEngine.exe -r4_capture -r4_capture_pip_window '-$cfg_load' pip_bench -start 'server(test/single/alife/load)' 'client(localhost)'
```

The [adapter](../ogsr_engine/Layers/xrRenderPC_R4/r4_capture.cpp) defaults to off. The window switch requires the capture switch. It waits for the first PiP invocation, records 256 logical frame attempts and polls outstanding queries after presentation. Main-only frames also count once the window opens. Reset or shutdown ends the session. Continuous mode without the window switch can include menu cancellations or unresolved queries on exit. The [log contract](../ogsr_engine/Layers/xrRenderPC_R4/r4_capture.h) describes the diagnostics.

```text
PiP begin -> open one clock window -> PiP markers 0..7 -> main markers 0..7 -> close
main only -> open one clock window -> main markers 0..7                    -> close
after present -> poll older slots -> match delayed samples to copy records by key
```

Run the [adapter harness](../tools/renderer_research/adapter_test/README.md) independently. In the separate `dx12-research` checkout, use `python -B tools/renderer_research/timing/r4_log.py --pip-window <log>` at `e5ebb6b13` or later. Require completion in the game log and benchmark CSV in addition to the parser checks. The copy hook sees the issued calls and an explicit PiP skip. Its counters share the same source. They cannot detect an omitted hook.

## First live verification

The Release executable built from engine code at `edbeebb2d` ran with harness revision `4ddc196a6` on an RTX 3090 at 2560 × 1440. Its SHA-256 was `5013D06AD9A3157CA8DE1B45CD367A762924A3FA4BD34430B7218ACD92B12B13`. The saved game hash was `7BD26E8808CD0A81D2CE005F40715968FC89279173359CA079CEED5B1E471799`. The log hash was `CA0854F14E449BDC27471B37273AD6105A664FF8D61AF2EE8B338C35EAFDF739`.

Frames 1050 through 1305 contained 256 PiP/main pairs. No pending results, drops, invalid timestamps, errors or cancellations were reported. The main view issued 768 depth copies, totaling 11,324,620,800 logical bytes in each direction. PiP skipped all 256 conditional copies. The window ended before the first counted segment. The benchmark subsequently completed all six segments and exited with code zero. This establishes that the hooks ran during warm-up. It cannot establish steady-state performance, measurement overhead or the correctness of the skip predicate.

## Implementation history

GPT-6.1 Terra (Codex) implemented paired queries (`e852910a8` in the research checkout), depth accounting (`74b6ce3c6`), R4 markers (`3c8729efa`, `678f85f30`), session ownership (`5fece2475`, `edbeebb2d`), the WARP adapter harness (`ec0a02633`, `4ddc196a6`) and log validation (`b170de4e1`, `e5ebb6b13` in research). GPT-6.3 Astra (Codex) imported the standalone sources unchanged, corrected the marker specification, coordinated integration, built the engine and checked WARP and in-game outputs. The engine CPU suite passed 131 tests and all four adapter cases passed. Interrupted and cancelled logs failed validation as intended.
