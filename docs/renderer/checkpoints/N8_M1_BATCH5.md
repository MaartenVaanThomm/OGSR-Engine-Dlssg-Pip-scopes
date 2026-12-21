# N8 M1 · Batch 5 integration review

**GPT-6.3 Astra (Codex) · 20–21 December 2026**

**M1 remains open at 32/36.** The private build combines E4 motion with
depth42 optics and post-processing. The weapon motion fix survives integration.
The image after holstering still contains the previous weapon, and every
nondegenerate final-frame comparison fails the original gates. M2 and the
independent N8 phase review have not started. No change to public N7.

## What ran

GPT-6.2 Sol (Codex Medium) assembled an isolated export, built optimized
Release x64 with LTCG and ran the stock CPU suite, **1,089/1,089**.
The lead independently checked the overlay contents and sequencing, ran
the hardware comparisons and controls, and evaluated the results.
The [contributors](../CONTRIBUTORS.md) and source bylines retain the
individual credits. The shared checkout and the E4 worktree stay separate.

Use the private DX12 cold archive under `V:/BzExcluded/R5-Archive/DX12`.
All short evidence names below are relative to `N8-M1-B5-20261220`
unless another archive is named. See `build/HANDOFF.md` and
`build/artifacts.sha256`. The binaries are private regression harnesses.

| Input or artifact | Identity |
| --- | --- |
| Git archive | `e67c85abaade8d7e5d7ae1ab0f91e2620c80f9ba` |
| First overlay | `P2-20261217/evidence/m1-v15-src`, 44 files |
| Second overlay | `P2-20261217/n8-b34-build/depth42-src`, 52 files, 87 distinct paths across both |
| Cumulative E4 | `build/n8-e4-adjusted.patch` SHA-256 `2808E1F096D02BB103FA7CE3AF3D6AF1128F5C263DF31924F7D7E6AED7DB7369` |
| Display harness | `build/private-label.patch` SHA-256 `BF9AC9702632D4D7BD48FB7FC947C02EC191E1C73DBDF19F8C51A330A57829DD` |
| Source list | `build/source.sha256`, 13,333 entries, SHA-256 `4D738BAB6C39FA1D270E609569E249F7B2374A1BC685A3BF9AB924B413123FE3` |
| `build/b5.exe` | `E0CA1FCA5324F11E1FD0A21B759596E3C180A36D4F1C601BBA9EC7F1F4D0B983` |
| `build/b5fault.exe` | `35E672FABB5F2E429AA748DB098386714064E0E8CF10E2785C488C56FCEF776D` |

E4 changes eight files. The only overlap requiring a context adjustment
was in `level_live_bridge.h`. Preserve the PiP cutoff and wind setup, then
prepare equipment once after the sequencer and before jitter. The lead
checked that order in `lead/audit.py`. The label is drawn after the
comparison readbacks. Measure those clean planes, never the label.

## Frozen image gates

These are whole-frame results from `lead/verify_ga_images.py`. Minimum
rank correlation is 0.95 and minimum strong horizontal edge agreement is
0.90. The UI requires 99% within two codes. Coverage, contrast, frame
identity and nondegeneracy checks remain in force. A black pair earns no
credit. Scope figures refer to the measured PiP rectangle before final
composition. Compare the linear scope in the recorded display domain.

| Profile and play | Final rank | Final edges | Scope rank | Scope edges |
| --- | ---: | ---: | ---: | ---: |
| OGSR 5 | .8850 | .6894 | — | — |
| OGSR 20 | .8677 | .8096 | — | — |
| OGSR 176 and 250 | Both paths faded to black | Inconclusive | — | — |
| GA 127 moving | .8755 | .6461 | .9948 | .9986 |
| GA 128 moving | .8702 | .6478 | .9947 | .9986 |
| GA 250 held | .8567 | .6183 | .9969 | .9995 |
| GA 251 held | .8430 | .6156 | .9970 | .9995 |
| GA 486 zoomed out | .8814 | .6443 | Off | Off |
| GA 487 re-entry | .8806 | .6458 | .9947 | .9986 |

OGSR uses fresh R4 `p6` and native `g0`, `g1`. GA uses fresh R4
`gar` and native `gam`, `ga` on route `D621CBF1…`, 2,297 frames.
Re-entry uses the separate R4 `GA-20261217/b34-re4a` with `gae` on
`A5C9E089…`, 1,077 frames. All five scoped UI checks score 1.0000.
R4 explicitly reports unbound PiP velocity. Native PiP velocity is zero,
scope and colour bytes agree and no occupied depth lies outside the
recorded scissor. The native attachment disappears at 486 and returns
at 487. See `lead/images1.txt`, `images2.txt`, `reentry.txt` and the
individual hold, move and re-entry gate reports.

## Where the final image diverges

- **GA main view.** The independent R4 marker in
  `GA-20261217/b34-mask26` isolates 166,223 pure glass pixels. On plays
  250 and 251 those final pixels reach rank .9688/.9690 and edge
  agreement .9998/.9998. Full frames still fail. At 250, outside that
  mask, 343,426 of 382,916 strong albedo edge disagreements have a
  tree pixel on the left. At 251 the count is 342,251 of 378,599.
  At 250 the same classification accounts for 339,910 of 528,931
  final edge disagreements. These diagnostic counts use raw code means,
  so boundary rounding differs slightly from the normalized image gate.
  They localize affected draws without establishing cause.
- **Next main-view control.** Join `main.trees` to `main.issued` by
  ordinal and to `main.id.raw` by visual plus one, as in `lead/split.py`.
  Check visual 11604 first. The moving tree shader and actual cutoff are
  selected through `view.pipWind` in `r5_native_surface.h`. Compare
  unchanged, wind only, cutoff only and both on main, keeping PiP and
  the camera fixed. Check G-buffer depth and albedo before final colour.
- **OGSR bunker.** There are zero tree draws at 5 and 20. The diagnostic
  rank at 5 goes from .9825 in albedo to .9827 before temporal resolve,
  .9476 immediately after it, .9189 after combine and .8850 at display.
  At 20 it goes from .9830 to .9833, .9448, .9155 and .8677. Use
  `lead/domain.py` and `domain5.txt`, `domain20.txt` for intermediate
  comparisons. R4 `combine_1.ps` applies `LinearTosRGB` before fog.
  The diagnostic raises native linear RGB to 1/2.2 before comparing
  stored R4 values. This approximation cannot prove lighting parity.
  The earlier `stage.py` gamma proxy applied a power to both paths and
  should not be used for intermediate brightness.
- **Temporal control.** On 458,802 sampled positions with the same R4
  current and previous inputs, one step of the B5 equations matches R4
  within .001 on 96.43% at OGSR 5 and 77.16% at GA 250. The R4 model
  gives 100% and 99.83%. Single-step strong edge agreement remains
  above 99% for both models. Check input lighting and accumulated
  history separately before attributing the entire loss to temporal
  resolve. See `lead/temporal.py` and its reports.

## Velocity and temporal history

The OGSR motion runs use one moving object per class and the existing
fixture timeline. In these runs replay N corresponds to device frame
257 + N. This offset belongs to the fixture. The GA route has a different
settle period. Use the logged frame identity for each route.

- `vs` passed skin 25–26 and 40–41, `vr` passed rigid 20–21 and
  60–61, and `vo` passed occlusion 21–22. The rigid apex 40–41
  correctly failed with zero qualifying motion. The lead reran the
  verifier self-test (131 checks). Compare to the matched R4 references in
  `N8-M1-1C-20261218-a1c`, runs 10, 09 and 08 for skin, rigid and pan.
- `vh` passed the still-weapon pan at 50–51. The 2,560 × 1,440
  desktop recording shows the private R5 / n8-b5 label. It remains
  legible in a 720p downsample. Live resizing needs a separate test.
- `vm` passed against R4 runs 32 and 58. Fire 51–52, reload 100–101,
  holster 347–348 and uncover 351–352 reached 99.9186–100% agreement
  within .002 NDC on shared equipment interiors. These are combined HUD
  assets, with particles disabled on the motion fixture. The separate
  GA hand draws below exercise a different geometry path.
- `vc` cut 52 changed generation 4 to 5. History and previous-state
  validity both went to zero. All 504,254 HUD pixels and the entire
  world velocity plane were zero. At 53 both flags returned and motion
  resumed. See `lead/cut.txt`.
- `vm/holster.txt` isolates the remaining **1E** failure. At 352, all
  8,528 newly exposed static pixels in the test region agree with the
  camera motion within .002 NDC. All still reproject into prior weapon
  coverage. In that region 4,239 world pixels meet the dark-trail
  criterion. The shader in
  `level_temporal_shader.h` rounds to the nearest pixel, clamps previous
  RGB to the current 3 × 3 range and blends history without testing
  previous surface identity. The CPU test
  `LevelTemporal.DisocclusionFallsBackToCurrent` sends coordinates
  outside the image. It misses in-bounds samples from an occluder.
  Add an in-bounds regression with nonuniform current neighbours so
  clamping cannot hide the error. Preserve valid world history and
  repeat the moving equipment, cut and stationary controls.
- `vt` repeats that transition with grading and FP16 tracing. This is
  a separate replay. At 352, 8,839 newly exposed world pixels in the
  region reproject to HUD. The 90% clamped-history prediction matches
  the captured temporal output with a maximum per-channel error of
  .00003052. At (1693, 991) the current red is .038971, the output is
  .012398 and the previous object ID is `0xf0000001`. See
  `lead/fp16-history.txt`. This places the trail before display mapping.

## Separate hand draws fail during GA zoom

The OGSR rifle has no separate hands pixels. A second check on the
authorized GA scope route splits the native IDs into hands (`0xE`) and
equipment (`0xF`). For this diagnostic, require a three-pixel interior
of one native draw, both depths in the HUD range, absolute depth
difference below .00001 and albedo within 12 codes per channel at the
centre. Compare velocity to R4 at the same pixel without fitting a shift.
The tolerance remains .002 NDC. See `lead/hands.py`, `hands.txt`,
`pn.py` and `pn.txt`.

| GA play | Matched hands pixels | B5 exact zeros | R4 motion above .01 | Hands agreement | Equipment agreement |
| --- | ---: | ---: | ---: | ---: | ---: |
| 127 | 134,495 | 134,184 | 131,344 | 0.2312% | 100% |
| 128 | 138,324 | 138,008 | 135,262 | 0.2284% | 100% |
| 486 | 132,182 | 131,873 | 129,360 | 0.2338% | 100% |
| 487 | 135,465 | 135,156 | 132,034 | 0.2281% | 100% |

At 127 the R4 median hand vector was (−.00713, .025375) versus (0, 0)
on B5. On the same mask depth42 already had only .2387% hand agreement.
E4 restores moving equipment from .6414% to 100% here. During the hold
at 250 and 251 both classes agree within tolerance, with zero qualifying
motion above .01 on R4. Keep the failed generic animated-motion result
at 250 in `lead/camera-ga-250.txt`. A stationary hold cannot establish
moving-hand correctness.

**First mechanism to test.** All four submitted hand draws have history
and mode 9 (`HudPN`) in these frames. Their G-buffer path uses PN
tessellation. In `r5_native_skin.h`, `ensureVelocity` instead builds a
triangle PSO with an EQUAL depth test. The fallback in
`level_velocity_shader.h` writes zero on HUD IDs. This is consistent
with missing overlay coverage. The plane comparisons prove the motion
error, not the cause of each depth rejection. Check pixel history and
the bound stages in PIX or use a controlled identical-geometry replay.
Keep the sky, alpha-cutout and occlusion controls. Do not relax EQUAL
globally. Sonnet received this finding for the next authorized round.

## Milestone disposition

The [batch requirements](../N8_BATCHES.md) share one milestone. Keep the
[HDR readiness requirements](../../DX12_NATIVE_PLAN.md#n8-temporal-state-and-presentation)
and both frozen profiles intact.

| Item | Evidence and remaining work |
| --- | --- |
| 1A frame records | CPU sequence, stale generation and swapped view negatives pass. Jitter matches all seven sampled phases. Cut 52 resets. Keep live resizing on the remaining evidence list. |
| 1B histories | CPU retirement, slot isolation and poison tests pass. Scope exit and re-entry work. This run does not repeat a live cross-view history injection. |
| 1C velocity | **Open.** OGSR motion and camera controls pass. Separate GA hands fail during zoom. Vegetation velocity remains camera-only. Preserve the PN and independent palette-motion limits. |
| 1D exposure | CPU reset, stale and unity checks pass. The grade reconstruction joins the actual present to the source three frames earlier. The earlier R4 scale differences and first-frame timing remain limits. |
| 1E temporal resolve | **Open.** In-bounds HUD-to-world history causes a holster trail. Repeat warm motion and cut controls after repair. |
| 1F scope resolve | Measured GA moving, held and re-entry scope gates pass. PiP velocity stays zero. No claim for unmeasured zoom profiles. |
| 1G lens | Glass, mask sensitivity and single mapping pass. Active eyecup and scoped bullet positives remain unqualified. |
| 1H post effects | Live blur, clamp sensitivity and armed depth of field pass the checks below. Intermediate and final R4 differences remain open. |
| 1I presentation | Single map, channel format and GPU overlay-order controls pass. **Whole-frame parity fails.** No HDR display verdict. |

### Checks that distinguish the failures

1. **Regression and fault.** Strict and legacy OGSR retired 544/544
   each with 516 world presents. The unmodified legacy bunker check
   passed, with 81.97% of terrain within five codes at 250. All 63
   compared legacy planes matched depth42. Of 70 strict comparisons,
   velocity, colour and post differed at 5 and 20. The velocity changes
   are confined to skinned IDs. The legacy `vl` equipment receipts and
   digests at 50–51 match v15. The fault twin with `-level_fault`
   produced one `test_model_unbound` after 111 world presents and no
   omission. The device continued presenting. Without the token the
   same binary completed 516 world presents and 544 retirements.
2. **Velocity negatives.** Static camera agreement within .002 NDC at
   OGSR 250 was 100%, versus 19.03% with the wrong previous matrix.
   The still-weapon pan at 51 produced 100% versus 0%. See
   `lead/camera-s-250.txt` and `camera-vh-51.txt`.
3. **Optics.** With the wrong mask in `gaw`, glass rank and edge
   agreement at 250 fell to .2078 and .3031. In `gat`, the native
   glass mask XOR versus the independent R4 marker was zero. In
   `lead/oracle-ga.txt` the recorded scale is 2.44378, present 647,
   source 644. Reconstructing the single grade fits all 166,223 glass
   pixels within one code. Decoding the predicted output and applying
   the exposure and display map a second time fits only .0144%.
   `lead/depth.txt` shows no HUD-depth pixels in the glass. Main and
   PiP IDs match depth42. Depth differs by at most .000033, and up to
   seven scope pixels per sampled frame differ by more than .001.
4. **Linear processing.** OGSR 5 at (1458, 39) carries red 1.4785
   in lit, 1.6729 in transparent and bloom input, and about 1.499 in
   temporal output. The bright, dim and injected clamp cases
   (`g0`, `g2`, `g3`) pass the blur verifier. At 5, 20, 176 and
   250 the CPU reconstruction from FP16 and bloom fits every pre-PP
   pixel within one code. Early 8-bit quantization fits at most
   6.88%, and a second map fits at most 2.37%. See `lead/light.txt`,
   `blur.txt`, `oracle.py` and its per-play outputs.
5. **Depth of field.** The private armed OGSR `g7` fixture retired
   407/407 on the matched `E1849303…` route. The temporary script
   was restored by hash. At 50 and 51 the HUD mask XOR against R4
   was 685 and 601 pixels. Depth matches depth42 exactly. The source,
   blur and result differ from depth42, so the lead recomputed the
   filter from this build's inputs. At 216,848 samples per frame the
   maximum absolute errors were .000119 and .000112. Post equals the
   DOF result byte for byte. See `lead/dof.txt` and `dofref.txt`.
6. **Presentation.** `g4` RGBA8 and `g5` BGRA8 agree byte for byte
   at 20 and 176 on depth, velocity, FP16 post, colour and canonical
   presentation. In `g6` the same UI draws executed early. The
   immediate UI readback passed, then the scene copy overwrote the
   overlay. Present equals scene. Agreement within two codes dropped
   from 100% to 41.66% and 95.48% of components. See `lead/sdr.txt`.
7. **Debug.** Zero errors, with 1,759, 1,751 and 1,739 warnings in
   `g4–g6` and 8,012 in GA `gad` (2,297/2,297). GA includes 2,270
   messages with ID 695. Preserve the warning counts. This review used
   engine attachments, log and GPU controls and a desktop recording.
   It did not capture PIX, RenderDoc or Nsight traces.

## Handoff

- **Velocity owner** received the independent GA hand results. Require
  moving 127/128 and 486/487 together with held 250/251 and the
  combined OGSR rifle, skin, rigid, cut and occlusion controls.
- **Temporal owner** should use `vm` and `vt` for the newly visible
  world test. Keep the assignment separate from changing velocity.
- **Optics and post owner** received the main-tree and bunker findings.
  Keep the independent mask and original thresholds. The isolated SWR
  diagnostic in `P2-20261217/n8-b34-evidence/swr40` remains
  supplementary. The geometry pass cannot qualify eyecup shading and
  the deferred path rejects the FP16 weather cube. Scoped bullets
  still lack a positive R4 draw and native HUD particles are unsupported.
  See `P2-20261217/n8-b34-build/depth42-handoff.md`.
- Use D: or E: for active copies and scratch, and V: for cold evidence.
  `checks/<tag>.json` records relative file names and SHA-256 digests.
  `lead/runs.csv` lists the 28 runs, route hashes and binary selection.
  Use the archived folders in place of retired scratch paths. Restore
  the scripts under `lead` to a fresh hot directory before replaying.
  Inspect their private install guards and choose fresh output names.
  Recreate disposable copies from `E:/N8B34` for `E:/B5p` and
  `D:/f1c/play` for `D:/B5v`, excluding links, logs and previous
  recordings. Supply fresh log and immersion replay directories.
  Compare the saved routes and fixture input hashes before testing.
  The lead reconstructed all eight installed velocity scripts from the
  unchanged source and archived Lua fragments (`lead/velocity-inputs.txt`).
  The GA R4 dump was copied separately from its scratch `r` folder
  because the runner returned an empty tree list. The archive covers it.
  Keep the shared GA installation and reference saves intact.
- PowerShell 7 runs use `$HOME/agent-mutex/Invoke-AgentMutex.ps1`
  with `-WaitSeconds 600` per game, GPU, focus or capture run through
  process exit and cleanup. Build and analyze outside. The `vl` and
  `g5` acquisition timeouts in the earlier logs were retried successfully.
  A busy lock defers work. Retain the queue owner and retry until run.
