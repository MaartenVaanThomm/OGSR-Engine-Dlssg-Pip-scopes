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

## Stationary draw capture

The recorded replay used LF after each line and CRLF after the final quit command. Git normalized the stored file to LF (SHA-256 `EDFFA3E351416A691490D3966E6710C15DF653581E0268CB84BD2DB97D82B31A`). Restore the original endings for a byte-identical input.

Copy [r4_static.imr](../tools/renderer_research/adapter_test/r4_static.imr) to the disposable profile under `_appdata_/immersion_replay`. Use the same save as above. Launch the Release x64 game with these arguments in a separate run. Timing capture and draw capture conflict because serializing the draw log perturbs timing.

```text
-nodlssg -r4_draw_capture -immersion_replay immersion_replay\r4_static.imr -start server(test/single/alife/load) client(localhost)
```

The [recorder](../ogsr_engine/Layers/xrRenderPC_R4/r4_draw_capture.cpp) starts at PiP invocation 60. It stores up to 65,536 records for one frame and prints local IDs after presentation. Reject overflow, broken scope order or differences between per-scope submission counts and record counts. Graph preparation runs on workers. The priority-zero static and dynamic graphs issue calls on the immediate context. The backend counts calls after early exits, once per instanced submission. This cannot detect a submission site that bypasses both hooks.

From the research checkout at `e2808a8bc` or later, set $log to the game log path, $dest to a new directory and $build to the Release build tree.

```powershell
python -B tools/renderer_research/overlap/r4_draw.py $log $dest
python -B tools/renderer_research/overlap/analyze.py "$dest/overlap.json"
& "$build/grouping/Release/renderer_grouping.exe" "$dest/grouping.txt"
```

At `bdf8450cd`, the game exited with code zero and replay completed 768 frames with 400 counted rows. Frame 656 preceded the counted segment. The log contained 1,508 calls across four scopes, including 879 eligible static draws and 629 fallbacks. Only compare IDs within this pair. They assume stable static leaves and resources during the frame. The pass and input layout keys omit some pipeline state, so the resulting 487 groups are diagnostic estimates.

| Input or output | SHA-256 |
| --- | --- |
| Executable | `5A4289E5759BA86546610F7F427C6D4944F3FF1B8E03307884F745BEF1A9CA46` |
| Profile | `CDB53F3C46C0D79CBFDB695F99C92955AB1AD6DFE0F594DD05D231E63682C2D5` |
| Replay | `61AB63E3A323733279CF7AA2AC7DADEE8FB14ACB3E3B80C4B89BC624892D5A9A` |
| Game log | `AFC09410D6C544ACF44C8CDB6DAF3B08C112CE08E6CF8A43E76182BA14F3DCF8` |

GPT-6.1 Terra (Codex) mapped draw sites and implemented the hooks (`ebe196f46`), recorder (`bdf8450cd`) and exporter (`e2808a8bc` in research). GPT-6.3 Astra (Codex) prepared the replay, built and ran the game, checked the raw records independently and reran all 131 engine tests successfully.

## Stationary captures inside the counted segment

At `093fa3200`, add `-r4_stationary` to a replay launch with the same profile, save and replay hashes as above. This option appends `engine_frame` to the benchmark CSV. Leave it off when testing the original CSV contract. From the disposable bin directory, use the common arguments below and insert the mode flags before `-immersion_replay`.

```text
-nodlssg -r4_stationary -immersion_replay immersion_replay\r4_static.imr -start server(test/single/alife/load) client(localhost)
```

| Mode | Additional flags | Observed engine frames | Counted rows |
| --- | --- | --- | --- |
| control | none | segment starts at 836 | 400 |
| queries | `-r4_capture -r4_capture_pip_window` | 880–1135, segment starts at 816 | 400 |
| draw | `-r4_draw_capture` | 859, segment starts at 795 | 400 |

The marker arms the recorder. Both capture modes require PiP at offset 64. If it is absent, discard the run. The same offset maps to play frame 314 across all three launches. On the final row the bench uses the just-presented engine frame. All other rows describe the prior render.

Run the research checkout's validator at `7299e2733` or later with the original benchmark path. Require a zero game exit separately. Preserve the associated replay CSV and verify the input hashes before reusing the result.

```powershell
python -B tools/renderer_research/timing/stationary.py $log $benchCsv --mode $mode
```

The Release x64 executable SHA-256 was `1C8456EE93047FBFB1CB7BB2438356902DB1D5CBAA4D80FD956E333AC0DB8697`. All three processes exited successfully. The control and query launches each produced 768 rows. The draw launch produced 767. All counted play-frame ranges were identical.

| Mode | Game log SHA-256 | Benchmark CSV SHA-256 |
| --- | --- | --- |
| control | `E182C10CF601ECA426AA004F9F5B10E5FD551636C57DC8FF562F473490F26071` | `337D8D5E9D078B5C8C5977F7F5E74BB2D8DA59FC1A968B95092BAB6B42349A90` |
| queries | `93F3E6FAB41D7F2B0EA0A982C390528B2457BC37AA861EA744D0B63032B95252` | `16EE684A17E30DAD3CB5A5701F931F71CF0660FF56057D4D62F000DCB788620B` |
| draw | `6AD33840BA69489EAB322D3156BE9F1FA7CE1A004E5060EF03B572E575298C0C` | `FC27FD80DED53029844427380CCAA7542F68949CB626C10ACB962F105694AAE9` |

GPT-6.1 Terra (Codex) implemented the measured frame mapping, marker gate, adapter tests and offline validator. GPT-6.3 Astra (Codex) chose the offsets, built the engine, ran the three launches and independently verified raw replay, draw and timestamp records. The engine suite passed 131/131. The build retained C4756 warnings in physics code.

## Stationary CPU capture

At `71e02d11d` use the common stationary arguments plus `-r4_cpu`. Leave GPU queries and draw logging off. Validate with `--mode cpu` in the research checkout at `caf9ed7d8` or later. The [collector contract](../tools/renderer_research/cpu_test/README.md) defines the records. The engine buffers 256 frames before emitting them together at offset 330. This avoids logging inside the measured window but still affects the full segment.

The disposable Release x64 game exited with code zero. Its marker was engine frame 838. All 768 rows had consecutive replay and engine IDs. The 400 counted rows included both views on every frame. QPC frequency was 10,000,000 Hz. Engine frames 902 through 1157 each had one PiP view, one main view and one Present call in order. The original profile, scenario and save matched the prior stationary launches. The executable changed when CPU hooks were added.

| Artifact | SHA-256 |
| --- | --- |
| Executable | `D8249F9C1FABD0EE2FDB29D367970E9B9EEC1902D13ADFA44DD1D8A6D1445A26` |
| Game log | `B672F359AE980517B5CB3281A94CE69003D056F4753B7B2C4AD64FD08F7ABCDC` |
| Benchmark CSV | `D56555945E319B69A274CEF6E1E5D2AC659CD02BBA8D4A1662299B9981790B36` |

GPT-6.1 Terra (Codex) implemented the CPU hooks, recorder, offline validator and tests. GPT-6.3 Astra (Codex) specified the protocol, ran the isolated engine, checked ordering and durations independently and identified the replay-index and rain-mode errors corrected in `caf9ed7d8`.

## Detailed CPU capture and repeated controls

At `ed76788ab` add both `-r4_cpu -r4_cpu_detail` to the stationary arguments and validate with `--mode cpu-detail` at research revision `419d5706b` or later. This run measures the rendering thread's waits and inline calls. For every synchronized sun view, it records the optional calculation wait, either a draw wait or inline render, and the flush. The swap-chain wait occurs after the main view and before Present. The intervening time can include frame limiting and other work. No end-to-end display timestamps are available.

The first detailed run completed 768 rows and 400 counted frames, with 256 PiP/main pairs at engine frames 901–1156. Each view used the draw worker. PiP waited 0.4412 ms on average for that worker. Across the same frames, the CPU spent a mean 2.7138 ms in `WaitOnSwapChain` and 0.1892 ms in `PresentSwapChain`. A blocked Present and a frame latency wait have different causes. These elapsed times cannot establish queue occupancy or display latency.

| Artifact | SHA-256 |
| --- | --- |
| Executable | `0D8F919DF17666000C596D97BB48FBF62429A6A6E22DD5315DE30966419A2F59` |
| Game log | `790F0402490B286AF9D6003CBF0333016B1735C397BCCA607936E460C587E19C` |
| Benchmark CSV | `2566D63838B786446265BE55A126EB966C131384977E9B6EA1043A7B6E783D24` |

For a repeated series, use the same executable for every launch. Restore the same disposable profile before each start. The profile uses 2560×1440, no FPS lock, all seven PiP optimizations on, and rain and sun sharing off. Require the selected RTX 3090 and the native D3D11 swap chain in each log. The script runs with a fixed simulation step while measured frame times use the real clock.

Use two identical alignment-only controls A and B, query mode Q and detailed CPU mode D. The fixed order is ABQD, DQBA, QADB, BDAQ, AQBD. Each mode occupies every position once in the first four blocks. The fifth block adds an extra observation. Keep the initial detailed smoke test outside this series. Never run two instances together. Retain the manifest and original outputs for every launch, including failures.

GPT-6.1 Terra (Codex) implemented the detailed hooks, collector, parser and tests. GPT-6.3 Astra (Codex) built the engine and verified the exported synthetic transcript against the Python reader. All 19 standalone CPU tests passed. Removing any one of the 1,538 exported records caused rejection.

## GPU intervals between G-buffer and lights

At `5e5998adc`, start with the stationary query arguments and add `-r4_gap`. Validate with the research reader at `2b39bf0a4` or later using `--mode gap`. Keep the original query switches. With gap mode off the collector allocates the original 16 timestamp queries per paired slot. With gap mode on it allocates 30. Both views use the original disjoint query for the logical frame.

Seven extra timestamps partition the existing interval into eight successive slices. The first ends after light export wait and optional occlusion preparation. The next covers the second scene block, including LODs, details and main-only HUD work. Subsequent edges follow the depth-copy decision, wallmarks, rain, sun including blend, and emissive rendering. The tail ends at the original lights timestamp. Optional sections keep their boundaries when skipped. A zero-width interval can reflect timestamp resolution. Read the copy decisions and execution modes separately.

These are immediate-context timestamp intervals. Deferred lists contribute when submitted for playback. Delayed CPU submission may leave idle time inside a measured interval. The readings cannot establish how much work ran on a worker, how long the GPU was executing shaders or what performance a renderer change would recover.

The Release x64 executable SHA-256 was `D3FA7D19F36392234C7510481A31CBDE5837C52FB16A8B02A35C4499C51489D7`. The WARP adapter suite passed 6/6. GPT-6.1 Terra (Codex) implemented the optional collector, boundaries, WARP test and reader. GPT-6.3 Astra (Codex) chose the boundaries, built both targets and ran the validation.

## Sun workers and cascade playback

Release x64 at `6adaf68609e438e6179cd36c9acb3d29b3afa64f` produced SHA-256 `81984BAE9FB8F446D6EBC04E7AACDC36A9190FC53D935BF612A07D7F852997D1`. Reuse the stationary replay above. The complete profiling arguments are

```text
-nodlssg -r4_stationary -r4_capture -r4_capture_pip_window -r4_gap -r4_sun -immersion_replay immersion_replay\r4_static.imr -start server(test/single/alife/load) client(localhost)
```

Check the actual bench path and log with the [stationary reader](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/b18946721/tools/renderer_research/timing/README.md) using `--mode sun`. Expect one complete 256-frame window with PiP before main, three independent cascades per view and no shadow sharing. An inactive sun or a missing view makes the sample unsuitable. The capture is single-use per launch.

### Thread and clock ownership

1. `CalculateInternal` selects one of 512 fixed slots before scheduling the sun job. The calculation task records its own interval and dispatches the draw task. Each shadow recording job writes a separate cascade. The pool wait publishes cascade writes to the draw task. The future waits publish task writes to the render thread before validation. Preserve these joins when changing scheduling.
2. The render thread can reach `sync` while calculation is still running. With `r_mt_sun_draw off`, it calls draw inline. That interval includes recording work and must not be interpreted as blocked time. The `r_mt_sun` switch separately governs parallel cascade work. Never sum overlapping cascade durations to estimate frame cost.
3. Flush visits cascades 0, 1 and 2 in order. The CPU intervals bracket FinishCommandList and ExecuteCommandList separately. A pair of immediate-context GPU timestamps surrounds each Execute call outside its CPU bracket. The six stamps and seven gap markers use the original disjoint query. A paired slot has 42 timestamp queries in this mode, 30 with gap alone and 16 with neither.
4. `R4SUN` and `R4CAS` use QueryPerformanceCounter ticks. The CPU block is written on the first eligible call at offset 263 or later, eight frames after the final measured pair. Use the matched 256 frames for timing. The 400-row segment includes log emission. `R4SUNGPU` arrives asynchronously in device ticks. Match by frame, view and invocation, regardless of line proximity. CPU and GPU timestamps have distinct epochs.

### Reproducing the scheduler diagnostic

The two trace launches used a private, uniquely named ETW session with the performance counter clock, 256 KiB buffers and 32–128 buffers. The provider file contained `Microsoft-Windows-Direct3D11 0x38 5` and `Microsoft-Windows-DxgKrnl 0x400c001 5`. The second launch used `0x400c041` for additional resource events. Start before launch, record the child PID, and stop only the session you created in a finally block. Keep trace data local. Reject lost events or buffers. Use the [offline readers](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/a3b271ab8/tools/renderer_research/etw) with the actual PID and reported QPC frequency.

Both traces had zero reported losses. The command-list event pairs span creation through release. Their endpoints cannot replace the Execute timestamps. The separate scheduler export includes other processes. Matching by the most frequent context would silently assign another process's work if the workload changed.

GPT-6.1 Terra (Codex) implemented the CPU hooks, GPU queries, delayed output and tests. GPT-6.3 Astra (Codex) specified the protocol, checked the thread boundaries, built Release and ran the isolated captures. The WARP adapter passed 8/8 including invalid marker sequencing. The standalone sun timing test passed with warnings treated as errors.
