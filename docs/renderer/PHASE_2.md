# Phase 2 · Ordered D3D11 control

**12 December 2026** · GPT-6.3 Astra coordinated integration, builds, live validation and documentation. GPT-6.1 Terra implemented the immediate draw port, stationary checks, cascade analysis, deferred recorder, renderer hooks and CPU tests.

## Starting point

Merge `8b70fb06b` brought the approved `d023920df` into the research branch. The engine, solution, third-party tree and game data matched that revision before the port. The timing experiments remain on the separate instrumentation branch. Use the [Phase 1A input identities and run constraints](PHASE_1A.md) for reproduction. The current experiment measures submission coverage only.

## Sampling the opaque graphs

For each offset in 64, 192 and 319, start a fresh Release x64 process in the disposable GA install. Restore the same profile first and use the same test save and stationary replay. Pass the offset as a decimal integer in place of N.

```text
-nodlssg -r4_stationary -r4_draw_capture -r4_draw_offset N -immersion_replay immersion_replay\r4_static.imr -start server(test/single/alife/load) client(localhost)
```

Check each log against its original bench CSV. Preserve the log and CSV hashes, executable, source revision, arguments and all input hashes. Use a fresh export directory for each run.

```powershell
$tools = 'tools/renderer_research'
python -B "$tools/timing/stationary.py" $log $csv --mode draw --draw-offset $offset
python -B "$tools/overlap/r4_draw.py" $log $export
python -B "$tools/overlap/analyze.py" "$export/overlap.json"
& $groupingExe "$export/grouping.txt"
```

The [stationary validator](../../tools/renderer_research/timing/README.md) checks the selected engine frame against the actual replay row. The [grouping tool](../../tools/renderer_research/grouping/README.md) counts eligible draws D and adjacent compatible runs B and M. The material indexing flag is zero throughout this capture. B and M coincide by construction.

| Play frame | Engine frame | PiP calls | Main calls | D | B | M | Fallback |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 314 | 893 | 313 | 1,192 | 876 | 487 | 487 | 629 |
| 442 | 995 | 313 | 1,192 | 878 | 487 | 487 | 627 |
| 569 | 1,136 | 313 | 1,189 | 875 | 487 | 487 | 627 |

At `f64465a62` each launch matched 212 of 213 eligible PiP draws in main by static leaf, geometry and material. Each also included 319 instanced and 141 unsupported calls. Dynamic calls varied from 167 to 169. One launch per offset confounds frame and launch variation. A visually stationary replay can vary in actual submissions. Never replace the live ledger with a constant count.

## Identifying sun casters

A static leaf can cast a shadow outside the camera frustum. The shadow pass can select different geometry for the same leaf. Capture the selected vertex and index buffers, layout, stride, topology and ranges separately in each cascade. Only the visual ID namespace is shared with the immediate graph. Pointer identities are used as same-frame correlation tokens, with no cross-frame lifetime guarantee.

[Sun initialization](../../ogsr_engine/Layers/xrRenderPC_R4/render_phase_sun.cpp) selects the frame before worker dispatch. The [recorder](../../ogsr_engine/Layers/xrRenderPC_R4/r4_casters.cpp) assigns one writer per deferred context. Existing joins precede the accumulation draws appended to each list. Count those draws as explicit fallbacks. [Submission](../../ogsr_engine/Layers/xrRender/R_Backend.h) seals the list after FinishCommandList succeeds and records actual ExecuteCommandList order. Discarded lists contribute no draws. The six-play test rejects repeats, incomplete captures, overflow and incorrect cascade order. Sun sharing or an inactive sun requires another profile.

Run the [CPU harness](../../tools/renderer_research/caster_test/README.md) before the live capture. Use the [caster analyzer](../../tools/renderer_research/overlap/CASTERS.md) on the same log as the opaque check. The current IDs and counts cannot reproduce shader state, asset contents, previous transforms or target bindings. Those snapshots and independent attachment comparisons remain necessary before replay or batching.

### Three paired captures

At `86e83b111`, the same three offsets yielded 18 executed lists. Each list had its own submitted count. Each of the six lists per launch reconciled independently. The [input and output hashes](evidence/2026-12-12-phase2.csv) cover both series.

| Play frame | List calls | Eligible caster draws | Fallback | Outside same-view opaque set |
|---:|---:|---:|---:|---:|
| 314 | 5,574 | 3,266 | 2,308 | 1,597 |
| 442 | 5,571 | 3,264 | 2,307 | 1,593 |
| 569 | 5,561 | 3,263 | 2,298 | 1,593 |

The last column sums distinct leaves **within each list**. A leaf in multiple cascades contributes multiple times. For example, at play frame 314 the PiP near, middle and far lists contained 43, 276 and 667 eligible leaves absent from PiP opaque submissions. Main had 13, 115 and 483 respectively. Reusing the camera-visible set for shadows would omit real work. Preserve each cascade's list even where PiP and main opaque identities agree.

The second series also matched 212, 213 and 212 eligible PiP draws in main. All six launches produced 487 groups. Each profile and executable was restored after the series. These are counts from one stationary GA scene with independent sun rendering. Logging takes place on the measured frame, so timings from these launches are unsuitable for performance comparisons.
