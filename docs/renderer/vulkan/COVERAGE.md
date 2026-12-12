# R4 coverage and proposed Vulkan workload

**Author — GPT-6.1 Terra (Codex)** · 12 December 2026

This is an offline reconciliation and proposal for Vulkan 1A milestones 2–4, not acceptance of those milestones. Published source: DX12 research commit `cd3c4f40f109c152f75931a3cb7f4b18228cd03a`, [Phase 1A](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/cd3c4f40f109c152f75931a3cb7f4b18228cd03a/docs/renderer/PHASE_1A.md), [Phase 2](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/cd3c4f40f109c152f75931a3cb7f4b18228cd03a/docs/renderer/PHASE_2.md), and [Phase 3](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/cd3c4f40f109c152f75931a3cb7f4b18228cd03a/docs/renderer/PHASE_3.md). Raw game assets remain local.

## Census and identity

| Capture | Scope | Calls | Eligible D | Groups B/M | Fallback |
| --- | --- | ---: | ---: | ---: | ---: |
| Provisional, pre-counted frame 656 | PiP static / dynamic | 278 / 37 | 215 / 0 | 152 / 152; 0 / 0 | 63 / 37 |
| Same capture | Main static / dynamic | 1,061 / 132 | 664 / 0 | 335 / 335; 0 / 0 | 397 / 132 |
| Same capture | Total | 1,508 | 879 | 487 / 487 | 629 |
| Aligned provisional, play 314 | Total | 1,505 | 876 | 487 / 487 | 629 |
| Phase 2, play 314 / 442 / 569 | PiP + main | 1,505 / 1,505 / 1,502 | 876 / 878 / 875 | 487 / 487 each | 629 / 627 / 627 |

The first capture has 319 instanced, 169 dynamic and 141 other unsupported fallbacks; each instanced call counts once. The aligned frame has the same breakdown. Phase 2's three launches have 319 instanced and 141 unsupported each, and 167–169 dynamic. D is non-instanced static normal leaves in priority-zero G-buffer scopes; dynamic, instanced and unsupported work remains explicit fallback. M equals B because material indexing is disabled, not because materials were certified compatible. Grouping keys are incomplete state, not a prediction of eliminable calls. The pre-counted and aligned captures are different launches; do not join their engine frame numbers.

In the first capture 214 eligible PiP draws match main by leaf, selected geometry and material, with multiplicity; one PiP and 450 main eligible draws do not. In the three Phase 2 launches 212 of 213 PiP eligible draws match main. These are frame-local identities, not stable cross-frame asset IDs. The exporter assigns **PiP 0, main 1** for its diagnostic schema; these are not universal engine view IDs. Pair by launch, frame, invocation and family, not a naked numeric ID. Timing invocations need an explicit mapping to a unique namespace. Shadow is not a third camera view: preserve parent PiP/main and cascade 0–2, unique list generation and actual deferred execution order. The caster analyzer expects PiP 0–2 followed by main 0–2 for this independent-sun capture. Other modes need their own validated mapping.

At play frames 314/442/569 the later caster series reports 5,574/5,571/5,561 list calls, including 3,266/3,264/3,263 eligible and 2,308/2,307/2,298 fallback. The per-list sums of distinct casters outside the same-view opaque set are 1,597/1,593/1,593; repeated leaves across lists count more than once. Do not derive shadow visibility from camera visibility or combine these counts with a different launch's opaque census.

## Coverage and controls

Three offsets are three launches in one visually stationary GA scene, not repeated launches at each offset. The observed submission variation makes a fixed count invalid. Later stationary twin controls exercise native and 0.65 scale, tight bounds and forced formula bounds. The forced formula case does not test automatic switching during lens motion. Cross-launch attachment hashes differed even in A/A; same-frame twin checks control inputs but share parts of the downstream path. Logged previous matrices are observations, not proof of correct independent history; PiP in that profile has no velocity attachment. Moving camera/lens, transition, consecutive independent history, actual moving shadow selection and another scene remain open. No moving workload or Vulkan image parity is established here.

The accepted clean R4 revision is `d023920dfb2d46fdd849715adb1f136cb0996006`, executable SHA-256 `59ec2ff5aacf84608468393159eef6801a7f55ca819f860b7aa1d64fafc059f2`; the separate hooked executable at `6adaf6860` hashes to `81984bae9fb8f446d6ebc04e7aacdc36a9190fc53d935bf612a07d7f852997d1`. Five paired clean blocks gave B−A median mean-frame difference −0.0117 ms, range −0.0556 to +0.0677 ms; this is descriptive launch variation, not a future noise bound. Capture alters conditions: use clean alternating warmed runs for timing, separate diagnostic runs for census. The full observer's small median does not prove zero overhead; p99 is unsuitable for that decision. Preserve fixed inputs and manifest hashes, FG off, and compare the same windows. See the [overhead evidence](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/cd3c4f40f109c152f75931a3cb7f4b18228cd03a/docs/renderer/evidence/2026-12-12-overhead.csv).

## Proposed frozen family and workloads

Select the priority-zero non-instanced static normal indexed opaque family, retaining all other submissions as ordered fallbacks. First reproducibility anchor: stationary offset 64, engine frame 680, main static submission ordinal 0 **including fallbacks**, object 1/material 1 in that launch, pass 0, base vertex 51659, start index 496878, count 339. The published 283,574,390-byte `draw.bin` has SHA-256 `c35bc355f3c548613e815c4dfb9514f890f860d23665aa0061f7b5b7b2d31932`. The published detached D3D11 reference matched five attachments and a suppressed-draw negative control failed on changed pixels. This is one draw, not representative proof of a whole pass. Its shader permutation manifest and independently validated Vulkan replay remain required. Do not assume offset 64 selects the same draw in another launch.

For broader stationary coverage use the three published offsets 64/192/319 with each launch's own opaque and six shadow lists, preserving fallbacks, targets, pre-pass contents, state and actual order. Treat these as candidate coverage, not a frozen cross-launch draw list. Before claiming a representative workload or completing 1A, repeat multiple frames in at least three launches, including actual casters; pin per-launch identities and hashes, measure clean noise and recapture moving frames, lens transitions and independent history. Add PiP off/on, sun inactive/shared, and GPU-heavy controls before generalizing performance. The lead owns any live runs under the shared lock and dedicated install.

## Offline reproduction and provenance

From the Vulkan checkout, inspect published reports without changing branches:

```powershell
git show cd3c4f40f:docs/renderer/PHASE_1A.md
git show cd3c4f40f:docs/renderer/PHASE_2.md
git show cd3c4f40f:docs/renderer/PHASE_3.md
git show cd3c4f40f:docs/renderer/evidence/2026-12-12-frozen.csv
Get-FileHash 'E:/Build/r4-p3-freeze-8a0cc05c7-0/draw.bin' -Algorithm SHA256
python -B -m unittest discover -s tools/renderer_research/overlap -p test_r4_draw.py
```

The hash matched locally and the three exporter CPU tests passed. The local frozen archive includes `freeze.json`, the original log and CSV; its JSON confirms frame 680, view 1 and ordinal 0. `freeze.py` from the newer DX12 handoff is absent in this checkout, so its identity audit was not rerun here. The published Phase 2 procedure uses `stationary.py`, `r4_draw.py`, `analyze.py`, grouping and `casters.py` against each original log; use versions from the pinned DX12 revision and fresh output directories. Do not substitute newer tools without recording their revision. Archive hash agreement alone does not reproduce detached rendering or prove shader provenance.
