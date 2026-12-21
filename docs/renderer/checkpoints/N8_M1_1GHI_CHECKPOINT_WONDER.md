# N8 M1 batches 1G–1I checkpoint

By Muse Wonder (muse-wonder-1.0), 17 December 2026. Coordinator's own record;
Astra's checkpoints are untouched. Base `6b0fcbb13bc79e90df091aa254202d3a87d2c7cf`
(checkout HEAD `e67c85aba`, docs-only above the base). Changes are uncommitted
in the working tree for owner review; no push. These batches complete the
portable-contract half of M1 (9 of 9 batches as CPU-proven contracts); GPU
wiring into the native renderer remains open, so M1 itself is not closed
and no milestone credit is claimed. Tracker stays 32 of 36.

Worker sources, all from the owner's approved pool: Grok 4.7 measured the
R4/GA lens path (read-only audit); an OpenRouter audit of the post chain
used the named free model `nvidia/nemotron-3-ultra-550b-a55b:free`, never
the free router; Muse Spark (muse-spark-1.3) independently checked the
three new headers and its findings were fixed before integration. The
coordinator wrote the contracts and ran every test reported here.

## 1G — lens geometry, masks and composite (coordinator, Grok-measured)

- New portable header `ogsr_engine/Include/level_lens.h`: per-frame lens
  circle (centre follows aim/parallax shift, radius grows with zoom,
  `updateCircle`), a feathered coverage mask (`maskAt`, aspect-corrected
  so the circle is round in pixel space), and `composite`, which selects
  the lens inside the circle and shades the surround by the eyecup factor.
  Hands and other first-person content live in the scene input, so they
  shade with the surround and are never sampled from the lens input.
- Measured placement (Grok): the scope picture is tonemapped once in its
  own PiP combine (`combine_tonemap` into `rt_Generic_combine_scope`,
  `r4_rendertarget_phase_combine.cpp:249-291,316-328`); the lens pass
  composites it display-referred over the tonemapped main image with no
  depth bound (scene depth is render-sized, `:398-413`), PiP bullets
  drawn into the same target just before (`:382-396`); the lens shader's
  local `tonemap()` touches reticle/dirt and thermal only, never the
  scope picture again (`3dss_reticle.ps:467-476,998-1005`), and a shared
  `blend_soft` remap follows over lens and surround together
  (`combine_2_naa.ps:64-81`). A second tone curve on the lens alone —
  the double-tonemap failure — darkens only the glass.
- CPU tests `tests/test_level_lens.cpp`: 6 tests — mask inside/outside/
  feather monotonicity, exact composite values inside and outside
  (inverted-mask negative control), moving-zoom circle, aspect correction
  on a 16×8 image, invalid input.

## 1H — post passes, one pass at a time (coordinator)

- New portable header `ogsr_engine/Include/level_post.h`: separable
  passes over float RGB images in the measured combine order — bloom
  (`phase_bloom`, `r4_rendertarget_phase_combine.cpp:242`), then after
  the lens `phase_blur` (`:417`), the flag-gated SSFX bloom (`:420-421`),
  DOF and LUT (`:423-427`). `brightPass`, `boxBlur` and `bloom` are
  independent passes; `Chain` runs them in order and logs one line per
  pass (`run:`/`skip:`), so a conditional skip is accounted for, never
  invisible. Nothing clamps to 1.0, per the HDR readiness rule
  (`docs/DX12_NATIVE_PLAN.md`, HDR readiness at phase review).
- CPU tests `tests/test_level_post.cpp`: 6 tests — a 4.0 FP16-range
  highlight survives bloom and spreads, an injected bright-pass clamp
  changes the result (the negative control the readiness rule demands),
  blur averaging and constant preservation, chain order and skip
  accounting, non-finite rejection, invalid input.

## 1I — grading, display mapping, encoding, UI order (coordinator)

- New portable header `ogsr_engine/Include/level_grade.h`: trilinear 3D
  LUT grading over display-referred values (the HDR path never feeds the
  LUT; `shadePixel` is grade-free single display map + sRGB encode), one
  monotonic `displayMap`, `compositeUi` in display space after encoding,
  and `validateOrder`, which rejects a second display map
  (`grade_double_display_map`), UI before the display map or before
  encoding, and grading after the display map. `selectFormats` keeps the
  scene and presentation choices independent and rejects any UNORM scene
  format (8-bit or 10-bit) because it would clamp highlights at
  scene-write time; only FP16 carries the HDR chain.
- Measured nuance (OpenRouter): R4 draws the active-item HUD into the
  HDR scene target before tonemap and the 3DSS reticle after AA but
  before blur/DOF/LUT, and its swapchain is hardcoded `R8G8B8A8_UNORM`
  while the scene chain stays FP16. The native contract deliberately
  differs on UI: UI is composited display-referred after encoding, so
  the readiness check proves each contribution is mapped exactly once
  rather than copying R4's pre-tonemap HUD.
- CPU tests `tests/test_level_grade.cpp`: 7 tests — single monotonic
  mapping with double-map detectability, LUT identity/swap/midpoint and
  its pinned 0..1 domain, order validation including UI-before-encode,
  UI passing through exactly after encoding, independent format
  selection, and the N8 HDR readiness trace in SDR (a 4.0 linear
  highlight stays ordered above 1.0 through map + encode).
- Muse Spark's check found and the coordinator fixed: UI-before-encode
  accepted by the order validator, `R10G10B10A2Unorm` accepted as an HDR
  scene format, `boxBlur` silently propagating NaN, a NaN radius healed
  to 0.5 in `updateCircle`, bloom validating its strength after the
  blur work, and `compositeUi` dereferencing null inputs (now a checked
  bool). Its other pins (LUT midpoint/domain, aspect pixel, blur
  radius 0) are in the tests above.

## Verification

- CPU suite: **989 passed, 0 failed** (970 from 1A–1F plus 19 new).
- Engine Release x64 build in the prepared worktree: exit 0, `xrEngine.exe`
  SHA-256 `c26e02a110d5e6db59cc622762e057a31af55b4166c56b479ffbb7ad801a7a51`.
- Strict N7 bunker replay with that binary under
  `Invoke-TestLock.ps1 -WaitSeconds 600`: exit 0, 516 `LEVELIVE present`,
  `R5NATIVE debug=0 errors=0 warnings=0`, no `N7OMIT`/`FATAL ERROR`.
  Evidence archived in `V:\BzExcluded\R5-Archive\DX12\P2-20261217\evidence`
  (`m1ghi-n7`, `xrEngine-m1-1ghi.exe`); the archived binary hash matches
  the build hash above.
- Preparation gaps carried forward, unchanged: frame-112 strict fault
  injection not rerun on this candidate; only one archived R4 replay, so
  R4 repeatability is unverified; OGSR + GA fixture unfrozen.

## Next

M1's remaining work is GPU wiring: per-view history and velocity targets
in the native renderer (the RTV heap still has only 4 descriptors,
`r5_native_live.h:1313`), then the GPU consumers of these contracts.
M2 (remove D3D11On12, account for every submission) follows on owner
approval.
