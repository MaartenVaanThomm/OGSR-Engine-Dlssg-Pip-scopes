# Testing pull requests that change in-game behaviour

This applies to any pull request that changes what the player sees or feels: camera, HUD weapon motion, PiP scopes, rendering, input, frame generation. Pure refactors with no behaviour change, tooling and docs are exempt, but still need the unit tests and a green CI.

## Why this exists

PR #8 (ImmersionMotion) went through two review rounds and a fix round before anyone ran it in-game:

1. **The review fixes changed the feature away from the author's specification.** The review was source-only. Its fixes removed all weapon sway inside PiP scopes at full zoom, cut mouse-look weapon sway to 35% with a new setting, and kept 25% of the camera motion in ADS, PiP included. The author's spec (the parameter document for the feature) said otherwise. Nothing in the pull request recorded the spec or measured the motion, so the change was only noticed when the tester said it felt wrong.
2. **The first automated comparison ran on an install that belonged to another branch.** Its loose shaders and settings came from the optimization branch. Both builds showed flat-colour frames inside the scope, which looked like a regression in the code. Re-running on a clean install for the branch removed them.

Both problems are cheap to catch with an in-game replay test, an A/B comparison against a fixed reference, and a clean install.

## Recommendation

Yes: pull requests that change in-game behaviour should come with in-game automated tests of the feature. With these limits:

- They complement the unit tests (`tests\run_tests.cmd`), they don't replace them. Pure maths still goes into `ogsr_engine/Include/pip_dlssg_math.h` with a unit test.
- They can't run in GitHub CI: they need the game data, which isn't in the repo, and a GPU. They are a local pre-merge gate whose results are posted in the pull request. A self-hosted runner with a game install could automate this later.
- They prove the behaviour matches a reference. Whether it *feels* right is still a human decision, so the human in-game check stays, but it starts only after the automated tests pass, so the tester's time isn't spent on regressions.

## Rules

### 1. Write the specification down

- If the feature has an author's spec (tuning values, limits, which effects are on in which mode), put it in the repo: a doc section or named constants that a test checks.
- Review fixes must not change spec values or spec behaviour without the author's agreement in the pull request. A reviewer who thinks the spec is wrong says so in a comment; the fix keeps the spec until the author agrees.

### 2. Ship a replay scenario with the feature

- Add or extend a `.imr` scenario in `tools/immersion_test/scenarios/` (or an equivalent harness for other features) that exercises each mode the feature changes: hip-fire, ADS, PiP ADS, zoom transitions, movement, firing, low and high frame rates.
- The engine logs what the test needs: per-frame values of the feature in the replay CSV, and the log lines in `tools/immersion_test/CONTRACT.md`.
- Keep scenarios deterministic: `fixed_dt`, a locked frame rate, the same save and the same settings for every run.

### 3. A/B against a fixed reference before each behavioural change

- The reference is the pull request's original head (the author's version) or the base branch, whichever defines the intended behaviour.
- Run every scenario on the reference and on the new head, with `tools/immersion_test/analyze.py`.
- Each difference in the report is either expected and explained, or a bug. "Within noise" means a stated RMS or peak threshold, not a visual guess.
- Re-run after each fix round that touches behaviour, not only at the end.

### 4. Use a clean install for the branch under test

- One install per branch. Copy that branch's `Game/Resources_SoC_1.0006/gamedata/shaders` and `config/pip_scopes.ltx` into it. Archives can be shared as read-only hard links or junctions.
- Before trusting a run, check `game.log` for `Unknown command` lines naming the fork's own commands (`r_3dss_pip_*`, `g_immersion_*`, `pip_bench_*`). Any hit means the install's settings or shaders belong to a different build.
- Before attributing a visual artefact to the code, reproduce it on a clean install.

### 5. Check the images, not only the numbers

- Watch the side-by-side video and the marker strips from the report.
- Run an automatic check for broken frames where the feature draws (for example, a lens area with no detail, or a frame that is entirely one colour). Planned as a reusable tool in issue #10.

### 6. Report in the pull request

Post one comment per test round with:

- the reference and the tested commit, the install type (GA, SWR), the GPU and the frame-rate lock;
- a table per scenario with peak and RMS differences for each channel, and the explanation for each difference;
- links to or stills from the report (videos stay local; they are too large for the repo);
- what was not covered.

### 7. Then the human check

Give the tester a build only after rules 1–6 pass, with a short checklist of what to look for and what changed since their last build.

## Checklist for the pull request description

- [ ] Spec written down, or "no spec: behaviour defined by this PR".
- [ ] Scenarios added or updated: list them.
- [ ] A/B report: reference commit, tested commit, every difference explained.
- [ ] Clean install for this branch; no `Unknown command` lines for the fork's commands.
- [ ] Frame check on the videos: no broken frames.
- [ ] Unit tests pass; CI green.
- [ ] Human in-game check done, by whom, on which install and GPU.
