# PiP scope optimization: research round (after phase 4)

Status: **plan; structure C chosen (2026-12-10), models below proposed, T0 runs still need approval at launch**. Runs after phase 4 (bench, ablation, A/B) so the inputs include where the remaining PiP cost sits. Output goes to a new board file `docs/optimization/BOARD2.md`; the coordinator's synthesis ends with a ranked backlog for the user to approve.

## Scope

1. **Review** of what exists: `SCOPE_PROFILING_REPORT.md`, `BOARD.md` (R1-R3, including the dropped items and why), `CHECKPOINT.md` (phase 3-4 results, bench and ablation numbers, Tracy plots), the item briefs and fix rounds in `briefs/`, `.github/PIP_DLSSG.md`, `docs/ARCHITECTURE.md` (PiP render path). Question: what is left in the PiP cost, which items underdeliver and why, which dropped items deserve a second look.
2. **Online research** on scope rendering and related secondary views, with sources (talk, paper, engine doc, postmortem, URL):
   - PiP scopes in shipped games and mods (render-to-texture second camera, shader-only "fake" scopes, parallax / stencil scopes); what resolution, rate, LOD, lighting and shadow shortcuts they use.
   - Mirrors, portals, planar reflections, security cameras, rear-view mirrors in racing games: stencil-masked rendering into the main target, recursion limits, reduced update rate, oblique near planes, shared culling.
   - General techniques that apply: magnification-aware LOD, temporal amortization / reprojection of the secondary view, variable rate shading and foveation, multi-view / single-pass stereo (VR), shadow-map caching (static vs dynamic casters), GPU-driven and HZB occlusion culling reused across views, clustered / tiled lighting restricted to a screen region.
   - For each: does it fit this engine (OGSR deferred renderer, D3D11, NVAPI available, D3D11 -> D3D12 bridge for DLSS-G), expected gain from our Tracy buckets, visual risk.
3. **Message board and cross-checking**: every claim about this code base needs a `path:line`; every claim about an external technique needs a source. Each finding is challenged by a model from a different provider before it reaches the backlog.
4. **Coordinator suggestions** (below), posted to the board as an input like any other member's.

## Inputs pack (coordinator prepares, no model cost)

`BOARD2.md` starts with a brief: goal, phase 4 numbers (PiP cost per bucket, CPU vs GPU, ablation share per `r_3dss_pip_opt_*`), the code-path map from `BOARD.md` "Code path", constraints (one cvar per item, default-on only with zero visible change, D3D11, Tracy-measurable), the list of shipped and dropped items with one-line reasons, and the round format. Members read the files themselves; the brief only points.

## Structure options

T3 children run asynchronously and cannot talk live: "message board" means rounds. Each round runs in parallel, every member writes its own section file, the coordinator appends them verbatim to `BOARD2.md`, the next round reads the board.

### A: two models, as phase 2

R1 both members do review + research + ideas; R2 cross-review each other and revise; R3 coordinator synthesis. Cheapest (4 runs), proven. Weakness: each model covers everything, so the online research is shallow, and with two voices there is no tie-break except the coordinator.

### B: one lead at max effort, three assistants at high

Lead sets the research directions, assistants research, lead decides. Strongest single judgment. Weaknesses: a max-effort lead that also reads all inputs is the costliest single run in the plan; three generalist assistants overlap unless the lead splits the work, which needs an extra round before any research starts; "direction decisions" in async rounds amount to the lead's agenda and final ranking.

### C (coordinator suggestion): lead plus specialists, staged

- **R1 (parallel, specialists, each a fixed remit):**
  - S1 web research: PiP scopes in games and mods + general techniques (section 2, bullets 1 and 3).
  - S2 web research: mirrors, portals, reflections, cameras + general techniques (section 2, bullets 2 and 3).
  - S3 local review: profiling, ablation, shipped / dropped items, where the remaining cost sits, which dropped items to reopen (section 1). Reads code, no web.
- **R2 (lead):** reads the board, cross-checks the specialists' claims (sources, `path:line`, fit to D3D11/OGSR), maps each technique to a Tracy bucket with an expected ms range, writes a ranked candidate list and up to 3 concrete questions or challenges per specialist. Direction decisions sit here: what to drop, what to dig into.
- **R3 (parallel, specialists):** answer the lead's questions, challenge the lead's ranking where they disagree (with evidence), add anything R2 surfaced.
- **R4 (lead):** final ranked list with a decision per item (implement default-on / opt-in / drop) and the reason.
- **R5 (coordinator):** synthesis in `BOARD2.md`, the user approves the backlog, then the normal brief / worker / review loop.

Why: gives the lead the weight and decisions of option B, but the lead does judgment, not legwork, so it does not need max effort; the specialists do not overlap; cross-checking happens across providers twice (lead on specialists, specialists on lead). About 8 runs, of which 2 by the lead.

## Model assignment (all T0 runs need explicit user approval)

| Role | Option C proposal | Why |
|---|---|---|
| Lead (R2, R4) | `codex` / `gpt-6.2-astra` `xhigh` | Best phase 2 board member; judgment and cross-checking, little web use. |
| S1 web: scopes | `claudeAgent` / `claude-opus-5-5` `high` | Web search confirmed in this setup. Shares the Claude 5 h window with the coordinator. |
| S2 web: mirrors/portals | `antigravity` / `gemini-4-neon` `high` (T1) | Different provider; Google-grounded search expected (unverified in T3, check before launch). Neon high did well in phase 2; research is breadth and the lead cross-checks it, so step up to `gemini-4-carbon` only if R1 comes back shallow. |
| S3 local review | `muse` / `muse-spark-1.3` `max` (T2) | Code and data reading does not need T0; a different provider from the lead keeps the cross-check independent and spreads usage (user upgraded Muse, 2026-12-10). Step up to `muse-wonder-1.0` only with approval. |

Before launch: `orchestrator_capabilities`, AI Meter usage check (Muse weekly resets 2026-12-14), confirm that Codex and Antigravity children can reach the web; if not, both web remits go to Claude runs.

## Coordinator suggestions (input to R1)

Unverified ideas from the coordinator, to be checked like any other member's:

1. **Render the PiP target at lens size.** The PiP target is screen-sized and the tight scissor only clips it; an auto `r_3dss_pip_res_scale` from the lens's on-screen diameter (with the magnification kept) would cut clears, copies and resolve bandwidth too, and works on formula frames where the scissor does not help.
2. **Point-light shadow map caching.** `pip_rl_shadowmap_gen` is 0.84 ms. Point-light shadow maps do not depend on the view: cache static-caster maps across frames and re-render only when a dynamic caster in range moves or the light changes (a common shadow-caching technique). Different from the dropped `share_light_smap` (which shared main-view maps and failed on caster-set differences): this caches PiP's own maps.
3. **Temporal amortization of the PiP view.** When settled, render the static parts or the lights / shadows of the PiP view at half rate and reproject; check against magnification (small aim jitter is large motion through a 4x scope).
4. **Stencil-masked rendering into the main target** (portal style) instead of a separate render target plus combine, if the deferred path allows it; likely large effort, research its fit only.
5. **Variable rate shading on the lens periphery** (NVAPI VRS on D3D11, Turing and newer): the lens edge is dimmed by the exit-pupil shadow and vignette; coarser shading there.
6. **Magnification-aware LOD and SSA**: the opt-in `lod_bias` (#9) uses a bias; research whether engines compute LOD from the scope's effective FOV instead.
7. **Why are PiP lights 2-2.5x the main view's cost** (baseline 1.15 CPU / 1.24 GPU ms)? Root-cause this before adding more light items; the phase 4 Tracy plots (`pip_light_faces_*`, light counts 60 shadowed / 11 unshadowed in both views) are the starting point.
8. **Measurement**: add a GPU-time-per-bucket comparison to `compare_scope_bench.ps1` so each new item's effect is read from the GPU buckets, not only from total frame time.

## Open decisions for the user

- Structure: **C** (user, 2026-12-10).
- Models per role: table above; every T0 run (lead, S1) approved explicitly at launch.
