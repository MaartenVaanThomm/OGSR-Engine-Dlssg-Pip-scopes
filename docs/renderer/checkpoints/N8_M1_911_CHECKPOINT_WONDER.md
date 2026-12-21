# N8 M1 parts 9–11 checkpoint (fixture freeze, paired profiles)

By Muse Wonder (muse-wonder-1.0), 17 December 2026. Coordinator's own
record; Astra's checkpoints are untouched. Base
`6b0fcbb13bc79e90df091aa254202d3a87d2c7cf` (checkout HEAD `e67c85aba`,
docs-only above the base). Changes are uncommitted in the working tree for
owner review; no push, no milestone credit, tracker stays 32 of 36.
Parts 1–8 are recorded in
[N8_M1_1EFG_GPU_CHECKPOINT_WONDER.md](N8_M1_1EFG_GPU_CHECKPOINT_WONDER.md).

Worker pool, per owner instruction: OpenRouter (one explicitly named
model, never the free router), Cloudflare Workers, Muse Spark and Ember,
Z.ai GLM 5.3 Flash. The OpenRouter key hit its per-key limit before its
brief started, so that brief moved to Muse Ember; nothing was blocked.
Briefs: part 9 fixture audit (Muse Ember 1.1), part 10 paired-profile
design (Cloudflare GLM-4.7-Flash), part 11 GA audit (Muse Spark 1.3),
closure checker (Z.ai GLM 5.3 Flash). No native Muse sub-agents were used.

Candidate: `xrEngine-m1-v2.exe`, SHA-256
`7ba6d67ff01071be20695ecfa3ea2caf7f0a0c09a1a2183bf627c56f9e9a640c`.
CPU suite on the delivered tree: 990 passed, 0 failed.

## Part 9 — fixture freeze

- **R4 repeatability: verified.** A second R4 replay (`C:\P2\r4b`, archived
  as `evidence\m1-r4-repeat`) ran with the archived R4 binary
  `xrEngine-p2.exe` (SHA-256 `2B86AC4E…`) on the frozen `E:\N7Parity`
  fixture. Route SHA-256 `674fe2eb…` matches exactly; all 35 sampled
  `l/` control files are byte-identical to the first R4; the 97 `r/`
  dump files differ in only 6 temporal files, each within 1–3 codes
  except one byte at 253 in the f65 combine output
  (`prep\compare_r4_repeat.py`).
- **Frame-112 strict fault injection: not rerun — gap stays open.**
  The injection exists only in a private build and is "excluded from
  the playable build" ([N7_OGSR_BUNKER.md:130](../native/N7_OGSR_BUNKER.md:130));
  `test_model_unbound` occurs nowhere else in the tree. Rebuilding a
  private fault binary would change the candidate SHA-256 and void the
  freeze. Strict-vs-interactive rejection on this binary is therefore
  covered only at policy level: the strict runner never passes
  `-n7_interactive`, `check_bunker.py` rejects `N7OMIT` /
  `LEVELFORWARDREJECT`, and both ledgers pass while the negative
  ledger (missing R07) is correctly rejected
  (`prep\validate_ledgers.py`, exit 1). Interactive recovery is never
  counted as strict proof.
- **OGSR fixture** stays frozen per `prep\P3_FREEZE.md`; **the GA
  fixture could not be frozen** — see part 11.

## Part 10 — OGSR paired profile (done, gated)

Fresh paired runs on the candidate under
`Invoke-TestLock.ps1 -WaitSeconds 600`, short paths, `pwsh`:
R4 repeat (above) and N7 full (`C:\P2\n7b`, archived as
`evidence\m1-paired-n7`). The N7 run logged 516 `LEVELIVE present`,
`R5NATIVE debug=0 errors=0 warnings=0`, `presents=544 retired=544`.

The frozen three-way checker passes on the fresh pair
(`prep\check_bunker.py --r4 C:\P2\r4b --static <archived p2-n4>
--native C:\P2\n7b`, exit 0; archived output
`evidence\m1-paired-check.txt`): byte-exact route, static ID/D32 and
issued lists at plays 5, 20, 65, 100, 125, 176, 250, forward receipts,
sun D24 structure, FP16 highlights, and terrain within five codes at
81.97% (play 250; 80.2% at 176) against the ≥60% gate, contrast within
five points. The archived prep trio also still passes (exit 0).

Two honest limits. First, `check_bunker.py` contains no temporal
check: every input is a single-play snapshot, so it must not be cited
as moving-history proof. The moving-history evidence is the route
itself (turns, inventory at plays 180/200, teleport at 225, all after
the 1600-frame settle, so histories are warm), the CPU
`LevelTemporal`/`LevelFrame` sequence tests, and part 4's record-time
deliberate failures (wrong jitter phase, stale generation) carried
forward on this same binary. Second, using the candidate itself as
the checker's `--static` partner fails at `N4 5 main.color.raw` —
expected, because temporal resolve and post now write the sampled
colour; the static partner remains the archived pre-temporal control,
exactly as in preparation. No tolerance was loosened.

## Part 11 — OGSR + GA paired profile (blocked on fixture)

Not executed. The Muse Spark audit established that **no GA install
exists on this machine**: `E:\N7GA6` is absent, and both
`E:\N7PiP-Test61` and `E:\N7PiP6` are OGSR-only installs that fail the
GA launcher gate — no `nvngx_dlss.dll` / `nvngx_dlssg.dll`, no
`test.sav`, no `user_ogsr.ltx`, empty `mods/`. Building the fixture
needs a working GA copy (summer addon) plus a human-prepared equipped
Cordon save with a scope attached, per
[N7_INSTALLATIONS.md:26-30](../native/N7_INSTALLATIONS.md:26).

What is frozen and ready when that copy exists:

- Fingerprint recipe and tool (`prep\freeze_ga.ps1`, ordinal sort per
  the audit's warning); the closer conversion base, Test61, is
  fingerprinted at `evidence\ga-candidate-test61.json` (bin
  `28d944ee…`, shaders `ded3e407…`), labelled a candidate, not GA.
- Scripted scope route design, verified in code by the audit: zoom
  in/out and re-entry via `.imr` `wpn_zoom` actions
  (`tools/immersion_test/scenarios/scope_cycles.imr` already scripts
  10 cycles); GA stepped zoom via a `bunker.lua`-style fragment using
  `level.send_event_mouse_wheel`, because `CWeapon::ZoomChange`
  early-returns for 3DSS scopes and `.imr` has no wheel op. Wheel
  determinism and route-digest stability remain unverified until run
  on the real fixture.

## M1 verdict

Parts 9 and 10 are delivered and gated. **M1 does not close yet.**
Three blockers, all named, none hidden:

1. Part 11 has no GA fixture on this machine (owner-supplied working
   GA copy + equipped scope save needed).
2. Frame-112 strict fault injection not rerun on the candidate;
   closing it needs a private fault build of the candidate or an
   owner waiver of that clause.
3. Closure-checker items carried from parts 1–8: per-object velocity
   from previous draw transforms, the lens aim/zoom producer across
   the bridge, the PiP sampling-bounds rect producer, and a sampled
   FP16 trace of the post scratch. The upstream provisional gamma
   (grade token double-maps by design) must also be recorded as open
   before any phase review.

Please compact when ready.
