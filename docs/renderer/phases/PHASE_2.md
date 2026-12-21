# Phase 2 · Ordered D3D11 control

**12 December 2026** · GPT-6.3 Astra coordinated integration, builds, live validation and documentation. GPT-6.1 Terra implemented the immediate draw port, stationary checks, cascade analysis, deferred recorder, renderer hooks and CPU tests.

## Starting point

Merge `8b70fb06b` brought the approved `d023920df` into the research branch. The engine, solution, third-party tree and game data matched that revision before the port. The timing experiments remain on the separate instrumentation branch. Use the [Phase 1A input identities and run constraints](PHASE_1A.md) for reproduction. The first experiment measures submission coverage. The [ordered control](#ordered-issue-control) adds live packet issue and attachment diagnostics.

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

The [stationary validator](../../../tools/renderer_research/timing/README.md) checks the selected engine frame against the actual replay row. The [grouping tool](../../../tools/renderer_research/grouping/README.md) counts eligible draws D and adjacent compatible runs B and M. The material indexing flag is zero throughout this capture. B and M coincide by construction.

| Play frame | Engine frame | PiP calls | Main calls | D | B | M | Fallback |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 314 | 893 | 313 | 1,192 | 876 | 487 | 487 | 629 |
| 442 | 995 | 313 | 1,192 | 878 | 487 | 487 | 627 |
| 569 | 1,136 | 313 | 1,189 | 875 | 487 | 487 | 627 |

At `f64465a62` each launch matched 212 of 213 eligible PiP draws in main by static leaf, geometry and material. Each also included 319 instanced and 141 unsupported calls. Dynamic calls varied from 167 to 169. One launch per offset confounds frame and launch variation. A visually stationary replay can vary in actual submissions. Never replace the live ledger with a constant count.

## Identifying sun casters

A static leaf can cast a shadow outside the camera frustum. The shadow pass can select different geometry for the same leaf. Capture the selected vertex and index buffers, layout, stride, topology and ranges separately in each cascade. Only the visual ID namespace is shared with the immediate graph. Pointer identities are used as same-frame correlation tokens, with no cross-frame lifetime guarantee.

[Sun initialization](../../../ogsr_engine/Layers/xrRenderPC_R4/render_phase_sun.cpp) selects the frame before worker dispatch. The [recorder](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_casters.cpp) assigns one writer per deferred context. Existing joins precede the accumulation draws appended to each list. Count those draws as explicit fallbacks. [Submission](../../../ogsr_engine/Layers/xrRender/R_Backend.h) seals the list after FinishCommandList succeeds and records actual ExecuteCommandList order. Discarded lists contribute no draws. The six-play test rejects repeats, incomplete captures, overflow and incorrect cascade order. Sun sharing or an inactive sun requires another profile.

Run the [CPU harness](../../../tools/renderer_research/caster_test/README.md) before the live capture. Use the [caster analyzer](../../../tools/renderer_research/overlap/CASTERS.md) on the same log as the opaque check. The current IDs and counts cannot reproduce shader state, asset contents, previous transforms or target bindings. Those snapshots and independent attachment comparisons remain necessary before replay or batching.

### Three paired captures

At `86e83b111`, the same three offsets yielded 18 executed lists. Each list had its own submitted count. Each of the six lists per launch reconciled independently. The [input and output hashes](../evidence/2026-12-12-phase2.csv) cover both series.

| Play frame | List calls | Eligible caster draws | Fallback | Outside same-view opaque set |
|---:|---:|---:|---:|---:|
| 314 | 5,574 | 3,266 | 2,308 | 1,597 |
| 442 | 5,571 | 3,264 | 2,307 | 1,593 |
| 569 | 5,561 | 3,263 | 2,298 | 1,593 |

The last column sums distinct leaves **within each list**. A leaf in multiple cascades contributes multiple times. For example, at play frame 314 the PiP near, middle and far lists contained 43, 276 and 667 eligible leaves absent from PiP opaque submissions. Main had 13, 115 and 483 respectively. Reusing the camera-visible set for shadows would omit real work. Preserve each cascade's list even where PiP and main opaque identities agree.

The second series also matched 212, 213 and 212 eligible PiP draws in main. All six launches produced 487 groups. Each profile and executable was restored after the series. These are counts from one stationary GA scene with independent sun rendering. Logging takes place on the measured frame, so timings from these launches are unsuitable for performance comparisons.

## Frame-local snapshots

At `02bbe3245`, add `-r4_snapshot` to the stationary draw arguments above. Run `python -B tools/renderer_research/overlap/snapshot.py $log` after the stationary check. [Validation rules](../../../tools/renderer_research/overlap/SNAPSHOT.md) include bidirectional ID checks at `13dd495bc`. The [evidence table](../evidence/2026-12-12-phase2.csv) includes the three additional launches. Local archives follow `E:/Build/r4-p2-<nine-character revision>/<offset>/`.

| Play frame | Engine frame | Opaque snapshots | Caster snapshots | Fallback | All scoped calls |
|---:|---:|---:|---:|---:|---:|
| 314 | 888 | 876 | 3,266 | 2,943 | 7,085 |
| 442 | 1,003 | 877 | 3,263 | 2,935 | 7,075 |
| 569 | 1,133 | 876 | 3,264 | 2,924 | 7,064 |

The [snapshot bank](../../../ogsr_engine/Layers/xrRenderPC_R4/r4_snapshot.cpp) retains the selected geometry buffers, layout, vertex, pixel and geometry shaders and attachment views through export. Each writer owns one context bank. Capturing the backend cache after issue avoids querying deferred contexts. The controlling thread resolves COM identity after joins and releases references after export. Each eligible submission has one snapshot and exact matrix bits. Each unsupported submission stays on R4. In all three raw captures, deleting a previous-world matrix, a snapshot draw or a list header independently caused rejection.

### Replay constraints

- PiP and main shared RT0, RT1 and the depth view. Main also bound RT2 and RT3. Each cascade used a separate depth view reused across the two views. Read back before reuse. Compare logical bindings within a frame, since numeric IDs can change between captures.
- The current projections differed. Both views supplied the same old projection. [PiP setup and restoration](../../../ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp#L820) both set the saved previous matrices. Reproduce the observed inputs first. Equality of those inputs cannot establish motion-vector correctness.
- The recorder emits the opaque block then the caster block. Actual playback order within each block is preserved. The blocks do **not** encode global order across views. Use live invocation and cascade boundaries for ordered replay.
- This is a frame-local snapshot of the non-instanced static normal family. COM references preserve object lifetime only. They do not freeze mutable contents. The log lacks texture contents, constant-buffer versions, complete fixed-function state and shader binaries. Replay must preserve these at the original call sites or capture them separately. No saved log can independently render the scene. The next comparison needs the same per-view visibility, scissor, LOD, targets, history, fallback sequence and intermediate attachment reads.

## Ordered issue control

Release x64 `32347e706` on the same GA install and RTX 3090. The [decision](../decisions/0010-live-issue.md) limits this experiment to the original issue points. The existing per-view and per-cascade traversal selects eligible static draws. The packet supplies the indexed arguments once on the same context. Dynamic, instanced, unsupported and accumulation draws retain the original path. This tests live D3D11 submission, without a detached resource archive or new culling algorithm.

Add `-r4_snapshot -r4_readback` to the [sampling command](#sampling-the-opaque-graphs) for legacy L and repeat A. Add `-r4_ordered` as well for R. Use the same executable for every launch, restore the pinned profile before each and run one process at a time. Verify the stationary CSV as above, then run both checks with the corresponding mode.

```powershell
$mode = 'ordered'  # use 'legacy' for L and A
python -B tools/renderer_research/overlap/attachments.py $log --mode $mode
python -B tools/renderer_research/overlap/selection.py $log --mode $mode
```

[Seven launch identities and full attachment hashes](../evidence/2026-12-12-ordered.csv). Local archive under `E:/Build/r4-p2-ordered-32347e706/<run>/` contains run.json, game.log, bench CSV, check.json, verified.json and selection.json. The two diagnostic scripts at `33e6587ac` check different properties. [Attachment validation](../../../tools/renderer_research/overlap/ATTACHMENTS.md) includes issue records, arguments and all ten scope totals. [Selection reconstruction](../../../tools/renderer_research/overlap/SELECTION.md) expands a shared offline leaf table back to each original selection, preserving fallback positions and history.

| Run | Play frame | Scoped calls | Eligible | Legacy fallback | Shadow-only leaves |
|---|---:|---:|---:|---:|---:|
| L64 | 314 | 7,089 | 4,142 | 2,947 | 516 |
| A64 | 314 | 7,075 | 4,141 | 2,934 | 519 |
| R64 | 314 | 7,085 | 4,143 | 2,942 | 517 |
| R192 | 442 | 7,080 | 4,141 | 2,939 | 515 |
| L192 | 442 | 7,065 | 4,140 | 2,925 | 516 |
| L319 | 569 | 7,069 | 4,141 | 2,928 | 516 |
| R319 | 569 | 7,065 | 4,142 | 2,923 | 516 |

All 12,426 eligible packets in R took the ordered route. The remaining 8,804 submissions stayed on R4. Each launch reproduced its own slot sequence. Each contained 1,180–1,182 unique eligible leaves, including 515–519 absent from **both** opaque sets. The current projection differed between views while both used the same saved history. Removing one issue, attachment, Pold matrix, opaque fallback or caster fallback independently invalidated the R64 log. A stale but well-formed matrix in the source log still requires an independent reference.

### Image comparison is unresolved

Each launch returned 14 hashes. PiP supplied position, colour, depth/stencil and three cascade depths. Main also supplied velocity and heat. The G-buffer was 2560×1440. Cascade sides were 2048, 2048 and 1024. The probes read full resources before reuse. No debug-layer qualification or final-colour check was performed for this live build.

**Zero of 14 hashes matched even in L64 versus A64.** The same play frame had different current and previous view matrices and different submitted counts. Each L/R pair also had zero matching hashes. Neither draw-order equality between launches nor visual parity follows from within-launch reconciliation. Do not average away these differences. Next compare identical inputs within one frame, preserving pre-pass contents, stencil, motion and lens bounds. Keep this blocking probe out of performance tests.

## Same-frame intermediate comparison

The [same-frame decision](../decisions/0011-same-frame.md) replaces the failed cross-launch image control for this measurement. GPT-6.1 Terra implemented the mirror, the lens probe and their offline tests. GPT-6.3 Astra specified the experiment, built Release x64, ran it on the RTX 3090 and verified the archives. The original issue ledger still counts each production call once.

Add `-r4_ordered -r4_readback -r4_twin` to the stationary snapshot invocation above. Set `r_3dss_pip_res_scale` in the input profile to 1 or 0.65. Keep the same save, replay, driver and GA content. Change only the scale and the selected offset for the six positive runs. Use `-r4_twin_fault` separately to clear cloned depth after rendering. The process can exit successfully with mismatches. Qualify the logs explicitly.

```powershell
python -B tools/renderer_research/timing/stationary.py $log $csv --mode draw --draw-offset $offset
python -B tools/renderer_research/overlap/selection.py $log --mode ordered
python -B tools/renderer_research/overlap/lens.py $log --scale $scale
python -B tools/renderer_research/overlap/twin.py $log
```

See the [comparison contract](../../../tools/renderer_research/overlap/TWIN.md), [lens contract](../../../tools/renderer_research/overlap/LENS.md) and [input and result hashes](../evidence/2026-12-12-twin.csv). The local archive is `E:/Build/r4-p2-twin-b519d0340`. R means native PiP, S means reduced PiP and F is the deliberate fault. The suffix is the offset from the still marker.

| Scale | Play frames | Effective tight scissor | Ordered packets | Fallback calls | Different pixels |
|---|---|---|---:|---:|---:|
| 1.00 | 314, 442, 569 | 762 × 667–668 | 12,424 | 8,801 | 0 |
| 0.65 | 314, 442, 569 | 500 × 436 | 12,181 | 8,734 | 0 |

All six frames used tight bounds. The measured scale changed the projection and scissor within a 2560 × 1440 texture. Across 84 attachments the checker compared 290,193,408 logical pixels, including packed depth/stencil and main velocity. The trimmed PiP path has no velocity attachment. Eight accumulation calls per frame remained in the ledger outside shadow mirroring. Each frame retained 480–517 eligible shadow-only leaves. The F64 fault changed 26,247,168 pixels across all eight depth-bearing attachments. The checker rejected it on the first PiP depth comparison.

The captures validate a stationary tight-lens case. The formula control below covers the alternate bounds calculation. Transitions, other scenes and downstream final colour require separate controls. In particular, identical inputs to one downstream pass cannot stand in for two independently observed final images.

### Stock shader and independent override

At `354b8a964` repeat offset 64 with `-r4_marker` on a separate full copy of the GA test tree. Use the same input profiles as R64 and S64. First run the stock OGSR flat material shader. Its normalized source matches upstream `034e05a`, Git blob `b1aab4aee743395ae69838645ae12892a07e293d`. The installed file matches the checkout byte for byte. The other content, including the GA level geometry, remains fixed. This is coverage of a stock shader asset on GA, without a claim about vanilla level geometry or an unmodified vanilla install.

Replace only `gamedata/shaders/r3/deffer_base_flat.ps` in the disposable copy with the [independent shader](../../../tools/renderer_research/override/deffer_base_flat.ps). Verify the content manifest reproduces the baseline hash when substituting the original shader hash. Record the actual modified manifest separately. Restore the original asset after the series. The shader changes RGBA in the colour attachment while preserving its output layout. Expect the modified image to differ from stock. Compare the two issue paths within each launch.

Run [the marker check](../../../tools/renderer_research/override/README.md) with `--absent` for the control and without it for the override. GPT-6.1 Terra wrote the shader and marker checks. GPT-6.3 Astra verified the installed sources, controlled the two series and checked the results.

| Asset | Installed SHA-256 | PiP / main marked pixels at 1.00 | PiP / main at 0.65 |
|---|---|---:|---:|
| Stock flat | `87db635aaaa880b0f44bc60d06c5d5ea0e326871730a333f44f3810f777e7f9f` | 0 / 0 | 0 / 0 |
| Marker | `e1ad3b9a7d38afe8e749a4f87d90f4f78a164c5a544417c48dbdebf247ea4e84` | 11,987 / 33,992 | 5,045 / 34,865 |

Both routes produced these counts. All 56 attachment comparisons passed. The local archives use `E:/Build/r4-p2-<series>-354b8a964` with series names in the [evidence table](../evidence/2026-12-12-variants.csv). The profile, content and executable hashes identify each configuration. The profile files, original log and CSV are retained locally.

### Formula control and combined result

The `formula` series repeats the two control launches with only `r_3dss_pip_opt_lens_bounds 0` changed in each input profile. Both launches reported the formula path with scissoring enabled. At native scale the rectangle measured 1742 × 1368 pixels and the ledger contained 4,767 packets plus 3,432 fallbacks. At 0.65 it measured 1186 × 920 with 4,682 packets plus 3,481 fallbacks. All 28 comparisons passed. This exercises an explicitly disabled optimization. It does not show whether an unsettled moving lens automatically switches paths at the right moment.

Across all 12 positive launches, 50,455 ordered packets and 36,191 fallback calls reconciled. The 96 accumulation calls are included in fallback totals and excluded from mirrored draw counts. The 168 comparisons covered 580,386,816 logical pixels with zero differences. Each comparison tests one pair of corresponding attachments **within** a launch. Do not compare output bytes between different assets, scales or launches. No performance result can be derived from the synchronous readback runs.

## Three issue paths and final colour

The [output-boundary decision](../decisions/0012-output-boundaries.md) defines the comparison. Use the same disposable GA installation and the stationary command above with offset 64, play frame 314. Add the common switches below. Keep the 2560 × 1440 output, frame generation off and the profile configured for DLAA. Do not select frames by matching the engine frame number across launches.

```text
-r4_snapshot -r4_readback -r4_twin -r4_final -r4_lens_trace
```

| Prefix | Extra switches | Issue mode | Final verifier mode |
|---|---|---|---|
| L | None | legacy | legacy |
| R | `-r4_ordered` | ordered | ordered |
| C | `-r4_ordered -r4_compact` | ordered | compact |
| F | `-r4_ordered -r4_compact -r4_final_fault` | ordered | compact, expect rejection |

N selects the native profile. S changes only `r_3dss_pip_res_scale` to 0.65. The suffix is the offset from the still marker. Restore the input profile before each launch. Keep the original argument list and SHA-256 manifest alongside each log and its bench CSV. Run these checks from the repository root with the modes in the table.

```powershell
$tools = 'tools/renderer_research'
python -B "$tools/timing/stationary.py" $log $csv --mode draw --draw-offset 64
python -B "$tools/overlap/selection.py" $log --mode $issue
python -B "$tools/overlap/transition.py" $log
python -B "$tools/overlap/lens.py" $log --scale $scale --mode $issue --trace $log
python -B "$tools/overlap/final.py" $log --mode $mode
```

[Final verification](../../../tools/renderer_research/overlap/FINAL.md) includes the twin checks. Inspect the reason for the expected F rejection. Require successful intermediate checks and a nonzero final difference. [Transition verification](../../../tools/renderer_research/overlap/TRANSITION.md) checks the sequence from zoom-in to exit. The selected rectangle must match the independent trace record for that engine frame. Both records observe the same engine decision. Only the selected frame has a pixel comparison.

### Final comparison results

**Scope of the first series.** Ordered consumes only indexed draw arguments from the packet. Compact in this series changes host reference ownership alone. Both use the bindings already installed by R4. These controls check argument fidelity and host accounting. They do not test an improved GPU replay. The final mirror is A/A in each launch. Final-colour agreement across routes is an inference from equal intermediates and the assumption of a deterministic shared suffix. We never compare two independently computed DLAA histories.

Release x64 engine `f66ce15a6` ran in order CN64, LN64, RN64, RS64, LS64, CS64, FN64. The [evidence table](../evidence/2026-12-12-final.csv) identifies each archive under `E:/Build/r4-p2-final-f66ce15a6`. The two profile hashes distinguish the scales. Each run used the same executable, save, replay and game content. The runner verified content before and after the series and restored the original executable and profile by hash.

| Issue path | Native packets / fallback | 0.65 packets / fallback | Unequal intermediate pixels | Unequal final pixels |
|---|---:|---:|---:|---:|
| Legacy | 4,142 / 2,948 | 4,060 / 2,907 | 0 | 0 |
| Ordered | 4,142 / 2,941 | 4,063 / 2,913 | 0 | 0 |
| Compact | 4,140 / 2,937 | 4,060 / 2,925 | 0 | 0 |

These are six within-frame comparisons. Counts vary between launches. Each reconciled the selected frame with the bench CSV, expanded the submitted candidates back to their ordered slots and matched 14 intermediate pairs plus a 45-draw final mirror. Across the six launches the checks covered 24,607 eligible packets and 17,571 fallback calls, 290,193,408 intermediate pixels and 22,118,400 final pixels. The negative control matched the intermediates and failed on all 3,686,400 final pixels, starting at (0,0).

All six traces followed inactive → formula → tight → formula → tight → formula → inactive with automatic bounds enabled. Formula applied for 45–51 invocations per launch. The selected frame used tight bounds each time. This establishes that the fallback occurs during the transition. It does not show that every switch is visually optimal.

| Compact run | Packets | Binding sets | Per-packet references | Shared references | Reduction |
|---|---:|---:|---:|---:|---:|
| Native | 4,140 | 3,072 | 27,918 | 19,818 | 29.0% |
| 0.65 | 4,060 | 3,031 | 27,444 | 19,572 | 28.7% |

For an independent check, group the snapshot records by opaque scope or cascade list. Read the eleven binding IDs from VB to DSV. Sum nonzero slots once per packet, then once per consecutive run of identical tuples within each group. This reproduced both compact totals and the fault run. It is an archive cross-check specific to these captures. Context reuse across lists could yield different boundaries elsewhere. Keep the compact switch for experiments. Do not enable it as a production optimization on these numbers.

## Independent Phase 2 review

Claude Opus 5.5 reviewed `8b70fb06b..0ee85420f`, reproduced the archive hash and comparison checks on all seven launches and ran 11 focused tests. The review cleared the selection, issue arguments and fallback census as a starting point for opaque D3D12 replay. It raised three limits.

- Compact ownership by itself changes no GPU command. The first series now identifies that result as host bookkeeping. A separate binding experiment below tests a change to the replay command stream.
- Final colour was checked with an A/A mirror. The inference across paths assumes equal writes from the changed work and a deterministic common suffix. The negative control establishes readback sensitivity to a full clear.
- The six logged matrices are observations. Live R4 supplies history to both sides, so a stale but consistent history can pass. The [Phase 3 handoff](../../DX12_RESEARCH_PLAN.md#3-replay-equivalent-work-on-dx12) requires complete state capture and moving-frame validation. PiP in this profile has no velocity attachment.

The scope remains one GA scene, one steady frame per scale and arm in this series, and a Release device. Formula bounds were forced in the earlier image control. The brief automatic switch back to formula during settle deserves separate moving-frame coverage.

## Packet binding experiment

Use the R and C variants above with `-r4_rebind`. Replay now calls the seven IA and shader setters with values from the retained packet. R does this for every eligible indexed draw. C skips the extra setter group only for the same context and device, identical retained set, stride and topology. The original R4 state cache still prepares every draw. Correctness on a skip depends on that preparation, including after any intervening fallback. This is a reduction relative to unconditional packet reconstruction. It removes no calls from stock R4.

At offset 64 add `-r4_rebind_stress`. After the direct mirror draw, clear the affected state before each group that will actually be applied. Restore VB slot zero at offset zero, the R16 index buffer at offset zero, the input layout, primitive topology and VS, PS and GS without class instances. At offset 192 omit the stress switch. Pass the corresponding offset to the stationary checker and add `--rebind stress` or `--rebind normal` to the final verifier. Targets, textures, constants, sampler and fixed-function state remain live. Do not compare the two offsets to estimate stress overhead.

### Rebinding results

Release x64 `740e9f3bd` ran CN64, RN64, RS64, CS64, RN192, CN192, CS192 and RS192 serially. [Archive hashes and counters](../evidence/2026-12-12-rebind.csv) refer to `E:/Build/r4-p2-rebind-740e9f3bd`. The same content and input checks passed, including profile and executable restoration. The coordinator verified each frame, replay selection, scale, transition trace, attachment pair, final mirror and binding report.

| Mode | Packets | Applied | Skipped | Deliberate clears | Fallback calls |
|---|---:|---:|---:|---:|---:|
| Unconditional | 16,401 | 16,401 | 0 | 8,198 | 11,722 |
| Compact | 16,397 | 12,205 | 4,192 | 6,103 | 11,708 |

The compact path omitted 25.6% of the additional setter groups, or 29,344 setter calls relative to reconstructing all seven inputs on each of its own packets. The runs also matched the direct mirror on all 112 intermediate pairs. The eight final A/A mirrors matched with 45 draws at offset 64 and 41 at offset 192. To reproduce the skip counts from these logs, extend each eleven-ID binding tuple with stride and topology. Count consecutive equal tuples within each opaque scope or cascade list. This independently reproduced every applied, skipped and cleared count for this data. The live test uses the device and context identity, which a general archive would also need to preserve.

Keep this switch as a reconstruction control. It demonstrates that a subset of state can be restored. The live R4 route has no reason to introduce extra calls just to remove some of them. There is no production speedup claim.

### Recheck and decision

Claude Opus 5.5 rechecked the changes through `740e9f3bd` and the four offset-64 archives. The recheck cleared the scoped reference subject to publishing the results and attribution. GPT-6.3 Astra verified the normal runs separately. See the [contributor history](../CONTRIBUTORS.md).

| Offset and scale | R applied / skipped | C applied / skipped | R / C groups cleared |
|---|---:|---:|---:|
| 64 native | 4,143 / 0 | 3,072 / 1,069 | 4,143 / 3,072 |
| 64 reduced | 4,055 / 0 | 3,031 / 1,029 | 4,055 / 3,031 |
| 192 native | 4,142 / 0 | 3,071 / 1,067 | 0 / 0 |
| 192 reduced | 4,061 / 0 | 3,031 / 1,027 | 0 / 0 |

Only applied groups at offset 64 were disturbed. Skipped groups relied on live preparation. The 192 runs provide call counts only. Matching the reconstructed counters checks accounting consistency. It gives no additional evidence of state correctness. Faults covered depth and final colour. A deliberately omitted binding restoration is still untested.

Proceed to Phase 3 opaque capture. The reference fixes selection, ordered arguments, fallback coverage and the observed output boundaries. A complete independently driven draw and moving temporal parity remain open.
