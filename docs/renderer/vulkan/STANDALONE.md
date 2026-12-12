# First standalone Vulkan runs

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026

Probe and fixture sources at 7abfda0f9. Windows 11, x64 Release, VS 2022 MSVC 19.44.35230, Vulkan SDK 1.4.363.0. No game launch. The [fixture hash and pixel rules](CONTRACT.md) are unchanged. The three shared CPU suites also passed with RESEARCH_VULKAN off.

## Reproduction

Build outside the lock from the repository root in PowerShell 7. Use the R4 output of the [offline sweep](SHADERS.md).

~~~powershell
$b = 'D:/Build/OGSR-vulkan-research/standalone'
cmake -S tools/renderer_research -B $b -G 'Visual Studio 17 2022' -A x64 -DRESEARCH_VULKAN=ON
cmake --build $b --config Release --target vulkan_depth reference11_replay reference11_faults nativevk_fixture
~~~

Both live blocks used the shared wrapper, checked for existing graphics processes and waited synchronously through cleanup. The first covered depth and reference11, the second the indexed fixture. For a fresh reproduction, run the depth probe below and use the [paired fixture runner](../../../tools/vulkan_research/run_fixture.ps1) separately. It reacquires the lock per executable, including each WARP test.

~~~powershell
& "$HOME/.t3/projects/t3-setup/test-lock/Invoke-TestLock.ps1" -Owner 'OGSR Vulkan / standalone' -WaitSeconds 600 -Run {
    $jobs = 'xrEngine','vulkan_depth','nativevk_fixture','reference11_replay','reference11_faults','PresentMon','RenderDocCmd','replay11','replay12','native12_replay','vulkaninfo'
    if (Get-Process -Name $jobs -ErrorAction SilentlyContinue) { throw 'Existing graphics process' }
    $previous = $env:VK_LAYER_VALIDATE_SYNC
    Push-Location 'D:/Build/OGSR-vulkan-research/shaders/run-20261212-b/r4/2018'
    try {
        $env:VK_LAYER_VALIDATE_SYNC = '1'
        & "$b/Release/vulkan_depth.exe"
        if ($LASTEXITCODE) { throw 'depth failed' }
    } finally { Pop-Location; $env:VK_LAYER_VALIDATE_SYNC = $previous }
    if (Get-Process -Name $jobs -ErrorAction SilentlyContinue) { throw 'Check remaining processes' }
}
~~~

## Results

The [unchanged probe](../../../tools/vulkan_research/depth.cpp) requires Vulkan 1.3, geometry shaders and dynamic rendering. Reflected set 0 bindings for VS, GS and PS were 0, 772 and 1028. The GS and PS PiP parameters were at offsets 144 and 0. With Khronos validation and sync requested, the RTX 3090 (617.42) and integrated Radeon (2.0.353) each wrote 1024, 1024, 0, 0, 984 and 0 pixels across the six cases. All 12,288 depth/stencil pairs matched, with zero validation errors. The three queried external D3D texture/resource formats required dedicated imports on both devices. Both reported importable D3D12 timeline fences. No interoperability transfer was attempted.

Debug WARP passed 5/5, including eight reference repetitions and all four [fault assertions](../../../tools/renderer_research/reference11/assert_fault.cmake). The [indexed Vulkan fixture](../../../tools/renderer_research/nativevk/) explicitly enabled synchronization validation. On the RTX 3090 it completed eight repetitions of two frames, 48 indexed passes and 48 unsupported-material skips on one graphics queue. The shared CPU oracle accepted all readbacks and main color survived PiP. No validation diagnostics appeared. This covers the positive path only. The follow-up below supersedes this serialized control. No performance inference.

| Binary | SHA-256 |
| --- | --- |
| vulkan_depth | cdb4c09b86615e27053ab48c20d8e88d8754bebc54e84b289f8310e5d1079b26 |
| reference11_replay | f84251858b5baf61a1942b2beec0ede551c54dad3a761f2e73de488624534186 |
| reference11_faults | b1e2fcd9c623d23b59792fe6b06b44273526c369f47ddedeed81954c84c55362 |
| nativevk_fixture | dcb5ef3b8f203aaf4989dd14a83f2e2b848c78189a56d97a2695f101b3cbb055 |

## Phase 1B paired run

At c83386656 with the per-test lock runner at 48c7fdbc7, repeat the build above and run the following from the repository root. The [runner](../../../tools/vulkan_research/run_fixture.ps1) checks the source fixture digest, creates fresh directories, captures binary hashes and releases the shared mutex after each active run and cleanup. Analysis runs outside the mutex.

~~~powershell
python -B tools/vulkan_research/test_compare_fixture.py
pwsh -NoProfile -File tools/vulkan_research/run_fixture.ps1
~~~

Local evidence directory D:/Build/OGSR-vulkan-research/pair-20261212-195534. Same toolchain, fixture and RTX 3090 as above. The three shared CPU suites and the comparator suite passed 4/4 with Vulkan disabled. The comparator covers four cases including nonfinite depths, tolerated drift and malformed file sets. Debug WARP passed 5/5 again and exported the second of two repeats. Native Vulkan passed 128 batches, 256 frames, 768 pass submissions and the post-PiP main checks. Each batch queued six submissions before waiting. Synchronization validation was enabled and emitted no diagnostics. See [retirement design](ARCHITECTURE.md) and [limits](DECISIONS.md).

The final pair matched in all 57,344 attachment pixels across 14 files. Maximum absolute depth error was zero on all six depth images. Concatenating the raw files in lexicographic filename order produced SHA-256 `95a336bf4ebaa50920284af560831dbcd14fcfbaab404c0c66c0f0128b5a9768` independently on both sides. Every earlier batch passed the CPU oracle. No performance measurement was taken.

| Input | SHA-256 |
| --- | --- |
| example.fixture | 43a0f359a2e229d0f1ed44c75d86ce233c3ae3c595019657c1aa1e044e445185 |
| reference11_replay.exe | c37c3f180d8ba7068e127d229d8db6fda8d649b59fd9d426cbc77f053a677dae |
| nativevk_fixture.exe | 0f598f7d511eae34e977802b16517adf9bc52630a9adcde60a7802ffa9f9450f |
| fixture.vert.spv | 6c8f17403866344e5d1ea9bf382deb0c1bd28f52ca06f022a292f0fbe067c379 |
| fixture.frag.spv | f4fcd86b5ace99695e67131c3cc8700b253a224a25ae4799cb3887b4cc6554ff |

### Negative controls

Each process returned 1 with the expected diagnostic and no validation messages. An unknown fault or an unrelated startup failure would fail the runner.

| Injection | Observed rejection |
| --- | --- |
| Issue skipped draw with nearer depth | Main fallback mismatch and frame 0 main pixel (8,16) |
| Route PiP to main color | Main color lost after PiP |
| Reverse viewport after the separate eight-row shift | Shadow and main (8,16), PiP (32,16). Correct shifted orientation passed twice. |
| Change color, ID or depth separately | Three independent frame 0 main pixel (8,16) failures |
| Bind main constants for PiP | Frame 0 PiP pixel (8,16) |
| Unknown permutation or absent mesh | Separate shader and mesh lookup failures before issue |
| Swap observed main and PiP records | Pass 1 order mismatch |
| Drop each view's previous frame separately | Frame 1 main and PiP history mismatches respectively |
| Request occupied descriptor or upload in batch two | Two distinct pre-write retirement errors while earlier submissions were unretired |

The last four rows exercise host-side checks. No invalid Vulkan commands were submitted deliberately. This does not test temporal accumulation, GPU execution order across queues, or actual game materials.

## Review correction

The original order and history controls above only exercised result comparison. Supersede them with the run at 59f1942cd in D:/Build/OGSR-vulkan-research/pair-20261212-200446. Same build and runner commands. Native executable SHA-256 `d63a997d7b3047a7d443ee575aec05fd8c2c56f7085905f12669a86e0fd7ff61`. WARP passed 5/5. Both positive Vulkan logs contained PASS and no validation diagnostics. The 128 batches and shifted probe passed. Both sets of 14 files reproduced the original combined digest and zero depth error.

All 15 faults passed their diagnostic checks. Main-before-shadow produced pass 0 and 1 order failures. Clearing main or PiP state before frame 1 failed the corresponding runtime history check. Wrong binding retained both resources through PiP ticket 3 after ticket 2 retired and failed on PiP pixel (8,16). The additional negative control delivered an injected fixture error through vkSubmitDebugUtilsMessageEXT and failed with Vulkan validation errors. It alone expects a validation message. See [review dispositions](REVIEWS.md#findings-log).
