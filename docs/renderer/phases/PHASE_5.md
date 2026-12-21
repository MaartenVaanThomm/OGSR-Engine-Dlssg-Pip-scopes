# Phase 5 · Production evidence

**GPT-6.3 Astra (Codex) · 13 December 2026**

## Hardware matrix

The [decision rule](../decisions/0020-production.md) limits conclusions to
the tested workloads and machine. This milestone records the hardware
audit and gaps. Broad hardware qualification remains open.

| Configuration | Observation | Remaining qualification |
|---|---|---|
| Windows 11 Pro build 26300, Ryzen 9 9950X3D, RTX 3090, driver 32.0.16.1742 | Vendor 10de, device 2204, 2560×1440. [Native depot](PHASE_4B.md#runnable-scene) and separate R4 / 11On12 pilots completed. | Repeat across drivers, display modes and sustained load. |
| AMD Radeon integrated graphics on the host | Enumerated only. No timing assigned. | Cannot represent a discrete Radeon. |
| Discrete Radeon | Unverified. No such adapter available. | Recheck captured DXBC, native pixels, descriptor use, interop and frame pacing. |
| Older supported GPU | Unverified. | Establish minimum OS, driver, shader support, 11On12Device2 availability and memory limits before promising support. |
| WARP | Earlier synthetic correctness checks only. | Exclude from hardware performance comparisons. |

## Memory diagnostics

The [sample archive](../evidence/2026-12-13-memory.csv) pins log and
counter hashes for one extra launch per cell on 35ce756b9. Each had
one GPU process-memory instance. Dedicated, shared and committed are
independently sampled maxima in MiB. Never sum them. The samples begin
around one second into each launch and span process startup, scene and
exit. Windows updates the counters asynchronously, so these lower bounds
can miss a transient. They are neither exact peak VRAM nor allocations
at a matched frame.

| Workload | Path | Samples | Dedicated | Shared | Committed |
|---|---|---:|---:|---:|---:|
| Yard | R4 | 9 | 100.57 | 17.50 | 1927.57 |
| Yard | R5 direct | 7 | 111.04 | 69.66 | 1814.18 |
| Motion replay | R4 | 55 | 2949.77 | 106.95 | 3968.79 |
| Motion replay | R5 compatibility | 83 | 3031.09 | 1655.38 | 5419.44 |

The 11On12 launch used substantially more sampled shared memory. Repeat
with allocation lifetimes, steady-state budgets and controlled streaming
before attributing it to the API translation layer or calling it a leak.
Both movement pilots supplied 400 rows per segment and executed TAA.
The extra sampling work disqualifies all four launches from timing.

To reproduce, use the [yard runner](../../../tools/renderer_research/timing/run_yard.ps1)
with `-Mode bench -Order '0a,0r' -SampleMemory` and the
[game runner](../../../tools/renderer_research/timing/RUN_R5.md) with
`-MatchedTaa -Movement -Order 0a,0r -SampleMemory`. Use a new directory
for each. Local archives under E:/Build are r5-yard-mem and r5-game-mem2.
Each entry uses the largest dedicated_bytes, shared_bytes and
committed_bytes in memory.csv. An initial run lost its child handle
during cleanup after a missing output path. The coordinator stopped the
owned process and verified the backed-up executable, profile and three
shaders under the lock. Commit 7deb06310 fixed cleanup before the retry.

## Stationary gameplay

[The 23 launches](../evidence/2026-12-13-still-timing.csv) are a different
experiment from the yard. This is a real loaded GA save. R5 uses the
R4 scene code through D3D11On12, unwraps the scene texture and submits
a D3D12 composition pass. The measured executable and adapter match
[the yard](../evidence/2026-12-13-yard.json). The terms below apply to
the selected workload and API paths only.

The [predeclared design](../decisions/0020-production.md) uses three warmups
and five measured blocks with one stock R4 run (S), two precision R4
controls (A and B) and one precision R5 compatibility run (R). Every
launch used TAA, FG disabled and the same 10 ms simulation step. The
bench CSV supplies real elapsed frame times. Each series has five
independent launch blocks for the paired comparison. Each frame in a
block contributes to a launch statistic. Treating every frame as an
independent trial would overstate confidence.

| Path | Median launch mean, ms | p50 | p95 | p99 | Launch p95 range |
|---|---:|---:|---:|---:|---:|
| R4 with original reticle | 6.9831 | 6.9716 | 7.8856 | 9.2642 | 7.5781–7.9996 |
| R4 with precision reticle | 7.0188 | 7.0245 | 7.7389 | 9.1439 | 7.6634–8.0613 |
| R5 compatibility with precision reticle | 16.2676 | 15.9949 | 19.4798 | 21.1845 | 19.0551–20.0178 |

Each percentile column is the median of the per-launch percentiles.
R5 missed the matched R4 ceiling of 7.7389 ms and the 6.9650 ms stretch
goal. Do not use the Phase 4 pressure budget here. That series used
a different antialiasing path and executable.

| Difference in ms | Median of paired means | Median paired p95 | Range of paired p95 | Median paired p99 |
|---|---:|---:|---:|---:|
| B minus A | +0.0140 | +0.0466 | −0.2095 to +0.2386 | +0.5023 |
| R minus midpoint | +9.2214 | +11.6080 | +11.1369 to +12.3088 | +12.3510 |
| S minus midpoint | −0.0609 | +0.0138 | −0.1524 to +0.3129 | +0.2198 |

Every R5 p95 penalty exceeded the largest observed absolute A/A
difference. Stock versus precision is less clear. The paired mean
difference ranged from −0.0742 to +0.0080 ms, within the largest
A/A magnitude of 0.0830 ms. One stock p95 difference exceeded the
noise reference but the range crossed zero. Do not infer free precision,
a stable improvement or equivalent stock images.

The [startup and PiP audit](../evidence/2026-12-13-still-audit.csv) confirms
PiP ran on all 256 selected frames per launch. The median wall interval
from the renderer request log to replay start was 7.901 s for A/B,
8.845 s for S and 9.210 s for R. It includes setup and loading, and
excludes process initialization before the request. The warmup launches
lasted 19.34 s (S), 17.06 s (A) and 23.71 s (R) including gameplay and
shutdown. Cache state was not force-cleared. All 23 launches occupied
410.11 process seconds in total.

### Reproduce the series

From PowerShell 7 at the research root, set the game and matching
executable as in [the launch guide](PHASE_4B.md#runnable-scene).
Use a fresh output directory for each series. The measured source
revision is 35ce756b9eab94d6c4a4c0bd942e416ed3a153df. Its digest is
in the image report. Local stationary and movement archives live
under E:/Build/r5-game-still and E:/Build/r5-game-motion.

```powershell
$t = "tools/renderer_research/timing"
$argsCommon = @{Game=$game; Exe=$exe; Revision=$revision; MatchedTaa=$true; Execute=$true}
& "$t/run_r5.ps1" @argsCommon -Output $still
python -B "$t/r5_pairs.py" $still --matched-taa
python -B "$t/game_audit.py" $still "$still/audit.csv"
& "$t/run_r5.ps1" @argsCommon -Output $motion -Movement
foreach ($seg in 'off','zoom','walk') {
    python -B "$t/r5_pairs.py" $motion --matched-taa --segment $seg
}
python -B "$t/game_audit.py" $motion "$motion/audit.csv" --movement
```

The [runner guide](../../../tools/renderer_research/timing/RUN_R5.md)
covers the lock, profile and shader restoration. Keep the executable
outside the install. Use the actual build revision with its digest.
Read the analyzer result and exit code before using the reports.
Run engine_evidence.py with the archive root, segment name (still,
off, zoom or walk) and a fresh CSV path to regenerate each table.
## Movement and scope transitions

The [input manifest](../evidence/2026-12-13-game-inputs.json) identifies
both series, including the two reticle variants. The same 23 movement
launches produced all three rows of segments, taking 505.35 process
seconds including warmups. Each segment contains 400 counted frames.
The rows below use the same per-launch statistics and five blocks as
the stationary test. All times are milliseconds. S uses stock R4,
A/B use precision R4 and R uses precision R5 compatibility.

| Segment and archive | Arm | Mean | p50 | p95 | p99 | Launch p95 range |
|---|---|---:|---:|---:|---:|---:|
| [Unzoomed pan](../evidence/2026-12-13-off-timing.csv) | A/B | 5.5608 | 5.4628 | 6.2728 | 7.1974 | 6.1653–6.4196 |
| Pan | R | 12.2613 | 12.0385 | 14.4348 | 15.9583 | 14.0948–15.8035 |
| Pan | S | 5.5451 | 5.5041 | 6.2023 | 6.8582 | 6.1611–6.4283 |
| [Zoom in and out](../evidence/2026-12-13-zoom-timing.csv) | A/B | 5.8442 | 5.6014 | 7.7037 | 8.4859 | 7.5874–8.1879 |
| Zoom | R | 10.9276 | 11.3494 | 17.3190 | 19.4737 | 16.7173–18.2950 |
| Zoom | S | 5.8877 | 5.5481 | 7.7990 | 8.5045 | 7.6249–7.8973 |
| [Forward walk](../evidence/2026-12-13-walk-timing.csv) | A/B | 4.6932 | 4.6063 | 5.3791 | 6.3158 | 5.2126–5.7767 |
| Walk | R | 5.4185 | 5.2731 | 6.7669 | 8.9681 | 6.6043–7.7001 |
| Walk | S | 4.7105 | 4.6048 | 5.3531 | 6.3297 | 5.2522–5.4221 |

| Segment | R4 ceiling | Stretch | Largest absolute B−A p95 | Median R−midpoint p95 (range) | Median S−midpoint p95 (range) |
|---|---:|---:|---:|---:|---:|
| Pan | 6.2728 | 5.6455 | 0.1264 | +8.2564 (+7.8118 to +9.4471) | −0.0686 (−0.1953 to +0.1456) |
| Zoom | 7.7037 | 6.9333 | 0.5845 | +9.4129 (+8.8217 to +10.6154) | +0.0017 (−0.0561 to +0.1049) |
| Walk | 5.3791 | 4.8411 | 0.5641 | +1.4738 (+1.1097 to +2.2999) | −0.0428 (−0.2424 to +0.0387) |

All R5 p95 differences exceeded the corresponding observed A/A
magnitude. The stock comparison changed sign for each segment.
The [camera audit](../evidence/2026-12-13-motion-audit.csv) compares
all 20 measured launches with 1a. Actions and integer mouse deltas
matched every row. The unzoomed pan also matched logged yaw and
pitch. During zoom, yaw diverged by up to 0.01061 radians and pitch
by 0.00179. PiP executed on 167–170 frames. Up to 12 rows disagreed
on whether it ran. The walk had no PiP but retained up to 0.01029
radians of yaw difference and 0.00179 radians of pitch difference. Neither logged angles nor action counts
prove identical camera positions, visible geometry or output.

These descriptive results make the compatibility path unattractive
for this setup. They cannot establish why its cost changes, charge
the difference to PiP, or predict a native port. The order varied
without fully balancing every launch position. The three segments
share one save, one launch and its cache state within each arm.
We have no verified dense route, portal-heavy interior or high-draw
PiP-off capture. The unzoomed pan does not establish a high draw
count. Add those workloads before a positive production decision.

## Engine timelines

[Two extra launches](../evidence/2026-12-13-engine-timeline.json) on
784422bf8 isolated the timing queries from the clean series. Both
captured 256 frames at offsets 64–319. Run the same stationary command
with the diagnostic executable, its revision, a fresh output directory
and `-Timeline -Order 0a,0r`. Use
[engine_timeline.py](../../../tools/renderer_research/timing/engine_timeline.py)
with each game.log and bench CSV. Local archive E:/Build/r5-game-timeline
contains both launches. Hashes and per-interval percentiles are in the
linked report.

| Interval in ms | R4 mean | R4 p95 | R5 compatibility mean | R5 compatibility p95 |
|---|---:|---:|---:|---:|
| CPU render begin to swap wait | 4.0511 | 4.7529 | 10.9280 | 12.4282 |
| Swap wait | 1.6725 | 2.7649 | 0.0015 | 0.0018 |
| After wait to presentation call | 0.0006 | 0.0010 | 0.0007 | 0.0010 |
| CPU presentation call | 0.1394 | 0.1823 | 3.6471 | 4.8119 |
| CPU render begin to presentation return | 5.8637 | 6.8597 | 14.5772 | 16.3684 |
| GPU scene timestamps | 7.0288 | 7.7896 | 6.7782 | 7.1905 |
| Replay frame interval | 7.0451 | 7.8299 | 16.2320 | 18.5177 |

Most of the extra CPU elapsed time appeared before the swap wait.
The wait itself shrank. The presentation call also took longer and
includes the R5 handoff, native composition submission and fence
management. Timing this call cannot isolate DXGI Present. QPC spans
include blocking, driver work and scheduling. The D3D11 timestamps
bracket rendering through the point before the swap wait, excluding
native composition. They measure an elapsed interval, not GPU busy time.
Queries were polled without flushing after the measured window.
CPU and GPU clocks overlap. Never add them or sum percentiles.

One pair with queries enabled cannot establish a causal breakdown.
Measure command translation, allocation and queue waits independently
before trying to optimize this path. Neither a presentation return nor
a GPU timestamp establishes input-to-display latency. That gate remains
unmeasured.

## Independent review

Muse Wonder 1.0 at medium effort reviewed b44528bce, the revision
with 29 milestones complete. The reviewer reran all four workload
analyses against both raw archives, checked the input and camera audit
and reproduced the diagnostic pair. All 20 paired R5 p95 penalties
were larger than their respective maximum absolute B−A differences.
Stock minus precision crossed zero in each segment. The review
supports keeping R4 as default and deferring production for the tested
profile. The walk pitch difference is now explicitly included above.

The two diagnostic alignments began at engine frames 926 and 591.
Only the relative replay offsets match. One pair cannot explain the
cause or establish latency. No native full-game, broader hardware or
additional workload qualification was inferred. The review excluded
subsequent retrospective edits. The combined density milestone stays
open. A verified, equivalent native workload could change the decision.

## Production decision

**Defer production funding. Keep R4 as the supported default.** Retain
the [35ce756b9 executable and launcher](PHASE_4B.md#runnable-scene)
as the native scene reference. Keep 11On12 opt-in for diagnosis.
This is the engineering recommendation for the approved research
scope. No production release or change of default is authorized by it.

| Question | Decision |
|---|---|
| Did the native scene meet the target? | No. Identical readbacks at three frames and a working presentation path establish a runnable scene. Its p95 exceeded the R4 ceiling. A single batch cannot represent a loaded level. |
| Did the compatibility path justify a transition release? | No. It missed every measured ceiling. The stationary penalty alone warrants investigation before shipping. The moving arms also lack identical camera histories. |
| Did native R5 win on two CPU-limited game workloads? | Unverified. There is no equivalent native gameplay port, CPU bottleneck proof or end-to-end latency comparison. |
| Did indirect rendering establish a capacity or feature case? | No. [The density comparison](PHASE_4.md#independent-review) is still open. Neither a visible sample nor repeating identical R4 submissions establishes a larger scene budget. |
| What would a production effort cost? | [61–120 engineer-weeks](PRODUCTION_ESTIMATE.md) including the first accepted level, excluding ongoing support. Scope and measured integration throughput should be reviewed again after the first level. |

Reopen only for a named workload with an owner. First match an entire
frame, including the camera paths, fallbacks and off-screen casters,
then repeat against the fastest equivalent control. Require two
CPU-limited workloads with at least 5% lower median whole-frame time
beyond noise, with acceptable tails and latency, or a separately
budgeted and verified capacity or feature case. Include the missing
content and hardware coverage before a rollout. Keep the
[follow-up register](RETROSPECTIVE.md#follow-up-register) as a list of
conditional experiments. No additional port work is scheduled.

### Closeout verification

The coordinator reran all seven registered Python suites on the CPU.
All 237 tests passed, including 105 timing and 101 overlap tests.
The release executable digest still matched the pinned launcher.
After the final timeline run the disposable engine, user profile and
three original reticle files matched the recovery copies. The temporary
movement script was absent. The native scene and diagnostic binaries
remain separate. Raw game assets, saves and captures stay local.
