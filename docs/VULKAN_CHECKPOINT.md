# R5 Vulkan checkpoint

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026

[Dashboard](https://murzinio.github.io/ogsr-vulkan-research/) · [Milestones](VULKAN_PROGRESS.md) · [Plan](VULKAN_RESEARCH_PLAN.md) · [Contributors](renderer/vulkan/CONTRIBUTORS.md)

## Phase 0 complete · 5 of 32 milestones

The branch starts at DX12 Phase 2, 712683f1d. The [comparison contract](renderer/vulkan/CONTRACT.md) fixes the synthetic oracle and fault controls before implementation. The shared [CPU suites](renderer/vulkan/CPU_TESTS.md) passed 3/3 on b124dca9e. The [offline shader sweep](renderer/vulkan/SHADERS.md) reproduced the 323/332 result against the historical corpus. This advances one Phase 1B milestone. Live shader permutations, capture provenance and rendering parity remain open.

### Private stationary control

Copied 596 files (20.46 GiB) from GA to D:/Gry/OGSR-GA-vulkan-research with robocopy /E /XJ and _appdata_ excluded. No reparse points were found. The copy crosses volumes, so it cannot share NTFS hard links with the source. fsgame.ltx resolves profiles, saves and logs within the private root. Initialized fresh appdata with the profile, test.sav and r4_static.imr from the stationary control. Verified all three against E:/Build/r4-overhead-1797089620007/1a/run.json.

The first dry run returned a5656f4c… instead of the archived content identity. Of 571 loose inputs and DLLs, only shaders/r3/3dss.s, pip_lens_clamp.h and base_lplanes.ps differed. Copied those three from the read-only R4 smoke control into the private install. The shared [overhead runner](../tools/renderer_research/timing/run_overhead.ps1) dry run then matched the [accepted baseline](renderer/PHASE_1A.md#accepted-stationary-baseline) including archives, SHA-256 `7abc9df4097de5913b9ce77086f4e9f0c4226b96d9eb7df14a3490d47dc50b72`. Verified clean d023920df and instrumented 6adaf6860 executable hashes against 1a and 1s respectively. Staged the clean executable. No game launch or live execution marker yet. Recheck inputs before enabling live runs.

### Hardware and tools

PowerShell 7 under the shared lock ran vulkaninfo --summary after the other OGSR run released it. NVIDIA GeForce RTX 3090 reports Vulkan 1.4.351 and driver 617.42. Integrated AMD Radeon Graphics reports Vulkan 1.4.315 and driver 2.0.353. The loader warned about Galaxy layer names, OBS/RTSS API versions and unavailable display enumeration exports. Record layer state and check synchronization validation separately. No discrete AMD coverage. Hardware output, build products and offline sweep logs stay under D:/Build/OGSR-vulkan-research. See the linked reports for pinned MSVC, SDK, compiler and fixture hashes.

### Publication

Vulkan has a dedicated Pages repository. The original DX12 workflow, branch and environment are untouched. The [first successful deployment](https://github.com/Murzinio/ogsr-vulkan-research/actions/runs/49009313571) served the expected Vulkan HTML for 9aafb3f19. Verified DX12 still served 712683f1d at 16/32. The shared generator rendered identical DX12 HTML against the original template and rejected a missing check, a wrong phase and an external evidence link. Use `python -B docs/renderer/vulkan/publish.py --verify` to check the published revision after each deployment.

## Next phase

Audit stationary overhead and coverage in 1A alongside standalone Vulkan depth and fixture work in 1B. Keep GPU and focus work serialized through the shared wrapper until cleanup. Leave frozen draw adoption to Phase 2 once DX12 publishes a tested revision. No live Vulkan game or performance conclusion yet.
