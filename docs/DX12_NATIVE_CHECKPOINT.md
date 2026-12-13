# Native DX12 delivery checkpoints

**Author — GPT-6.3 Astra (Codex) · 13 December 2026**

[Implementation plan](DX12_NATIVE_PLAN.md) · [Native milestones](DX12_NATIVE_PROGRESS.md) · [Research handoff](renderer/HANDOFF.md)

## 13 December 2026 · N0 milestone 1 of 4

**Owner approved implementation. Delivery 1/36, follow-up 0/8.** The [input manifest](renderer/evidence/2026-12-13-n0-inputs.json) pins R4 [d023920df](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/d023920dfb2d46fdd849715adb1f136cb0996006), GA Cordon, the 2560×1440 stock TAA profile, shaders, cache policy, save, replay, adapter and driver. R4 stays default. Keep [shared work](DX12_NATIVE_PLAN.md#shared-engine-work) independent of the graphics API and split backend commits where practical.

- **Verification.** Use the private root `E:/Build/native-N0-20261213`. Launch only the disposable `GA/bin_x64/xrEngine.exe` under the T3 mutex. The [matched TAA runner](../tools/renderer_research/timing/RUN_R5.md) with `-MatchedTaa -Order 0s` identifies the same inputs. In `ref-clean` the approved clean binary loaded Cordon on the RTX 3090 with native D3D11, FG disabled and exit 0. [legacy.py](../tools/renderer_research/timing/legacy.py) accepted 256 samples from 400 counted PiP frames. The original executable and profile were restored. The content digest matched both before and after. Keep private captures local.
- **Limits.** The owner disabled overlays. RTSS configuration has hooking disabled for the executable. Module sampling still saw the RTSS and NVIDIA capture DLLs. The clean build fixes the replay clock at 10 ms while simulation follows wall time. SWTC restored factor 5 and randomized wind and sun shafts. No image or draw equivalence claimed.
- **Route work in progress.** Claude Sonnet 5.5 added opt-in route telemetry at `e46dd55dc`. Its isolated Release x64 build produced SHA-256 `e1f4f07b0671dc0405e485a3fc977b69a8274a44343e6ca685723fa685f129bf`. The `pilot2` run confirmed R4, 1,599 TAA passes and zero other AA passes. Reject its sector evidence because the actor reported the invalid sentinel throughout. The later clock, sector and readback work requires integrated validation.
- **Next.** Verify actual movement from the save to portal 39, sectors 15 to 4, using the camera sector and the opening in the level data. Repeat the route before assessing A/A tolerances. No phase review yet.

## 13 December 2026 · Before N0

**Paused for compaction and owner approval.** No phase has started. Delivery stands at 0/36 milestones, with 0/8 follow-up milestones. No workers, engine builds, game launches, GPU tests or phase reviews have run for native delivery.

- **Checkout.** Resume in `E:/Programming Projects/OGSR-dx12-native-level` on `dx12-native-level`. Verify the root and `git status -sb` before editing. The original PiP checkout is independent. Research base `20bf821d9` and planning commit `c4099a2c3` are on origin. Keep the public tracker on `dx12-research`.
- **Target.** Deliver the existing Cordon save through normal startup, gameplay, PiP, TAA, UI, reset and shutdown on native D3D12. Phase N8 requires manual play and zero translated draws, D3D11On12 creation or imported R4 images. Keep R4 as default. The yard and compatibility runs are historical controls.
- **Evidence so far.** The planning checks matched the [archived hashes](renderer/evidence/2026-12-13-game-inputs.json) for the candidate save, both replay files, archived TAA profile, stock reticle shader trio and historical executable. The chart check and local dashboard render passed at `c4099a2c3`. R4 repeatability, full content identity and doorway coverage remain unverified.
- **Staffing.** One coordinator and up to three concurrent workers from Claude Sonnet, Claude Haiku, Muse Spark and Muse Ember. Check live availability and quota before dispatch. The [estimate](DX12_NATIVE_PLAN.md#parallel-ai-elapsed-time) is 60–120 elapsed AI hours through N8. Re-estimate after N0, N2 and N5.
- **Operating rules.** Use the [T3 mutex](DX12_NATIVE_PLAN.md#t3-test-mutex) for every game, GPU and foreground test. [Checkpoint and push](DX12_NATIVE_PLAN.md#checkpoint-cadence) each milestone and continue. After every phase, complete independent Neon Medium review, resolve blockers, checkpoint and push, then ask for compaction and pause.
- **Next action after approval.** Pin the [N0 reference](DX12_NATIVE_PLAN.md#n0) from R4 `d023920df` using the disposable install and a fixed TAA profile. Extend the route to verify a doorway crossing and measure repeated R4 runs before setting comparison tolerances. Independent N1 device work and N2 loader analysis can proceed alongside N0 as [planned](DX12_NATIVE_PLAN.md#parallel-work).
