# R4 stationary timing audit

**Author — GPT-6.1-Terra (Codex, low reasoning)** · 12 December 2026

This is an offline reproduction of the accepted R4 Phase 1A overhead series, not a new Vulkan measurement. The source report is [Phase 1A](../PHASE_1A.md#observer-effects-on-the-approved-baseline); its [evidence table](../evidence/2026-12-12-overhead.csv) pins archived files. Archive: `E:/Build/r4-overhead-1797089620007`.

## Reproduction and identity

From the repository root, run:

```powershell
python -B tools/renderer_research/timing/overhead.py E:/Build/r4-overhead-1797089620007
```

On 12 December 2026 this returned exit 0 and `qualified: true`. All 32 launches, including two excluded warmups, passed the shared validators. They check order and nonoverlap, zero recorded exit, arguments, matching input identity claims, distinct consistent build identities, log and CSV digests, matching logged CSV names, frame selection and arm-specific records. Independently hashing each archived log, CSV and `run.json` against all 32 rows of the evidence table gave **96 matches, zero mismatches**. A successful validator is not a general audit of every possible log error; its specific checks are described in [OVERHEAD.md](../../../tools/renderer_research/timing/OVERHEAD.md).

| Identity | Recorded SHA-256 |
| --- | --- |
| Clean executable, revision `d023920dfb2d46fdd849715adb1f136cb0996006` | `59ec2ff5aacf84608468393159eef6801a7f55ca819f860b7aa1d64fafc059f2` |
| Instrumented executable, revision `6adaf68609e438e6179cd36c9acb3d29b3afa64f` | `81984bae9fb8f446d6ebc04e7aacdc36a9190fc53d935bf612a07d7f852997d1` |
| Profile | `cdb53f3c46c0d79cbfdb695f99c92955ab1ad6dfe0f594dd05d231e63682c2d5` |
| Save | `7bd26e8808cd0a81d2ce005f40715968fc89279173359ca079ceed5b1e471799` |
| Replay | `61ab63e3a323733279cf7aa2ac7dadee8fb14acb3e3b80c4b89bc624892d5a9a` |
| Content | `7abc9df4097de5913b9ce77086f4e9f0c4226b96d9eb7df14a3490d47dc50b72` |

Executable, profile, save, replay and content hashes are consistent **manifest claims**; this audit did not independently hash those original inputs. The prior report records content before and after the series; its hash excludes the mutable shader cache. Log, CSV and manifest digests were independently checked against the evidence table.

## Measured variation and observer effects

Five blocks contain six launches each. Every launch contributes 256 matched play frames, 314–569; launch is the independent unit. A/B repeat clean R4, C uses the instrumented binary with switches absent, D adds alignment, Q adds query capture, and S adds gap and sun detail. Values below are milliseconds: median and range of five within-block differences of launch means, plus median differences of nearest-rank launch percentiles.

| Comparison | Mean median | Mean range | p50 median | p95 median | p99 median |
| --- | ---: | ---: | ---: | ---: | ---: |
| B−A clean repeat | −0.0117 | −0.0556 to +0.0677 | +0.0180 | +0.0278 | −0.0741 |
| C−A dormant build | +0.0105 | −0.0881 to +0.0646 | +0.0499 | −0.0609 | +0.2053 |
| D−C alignment | +0.0028 | −0.0265 to +0.0562 | −0.0074 | +0.0579 | −0.1187 |
| Q−D queries | −0.0467 | −0.2885 to +0.0105 | −0.0735 | −0.0439 | +0.0771 |
| S−Q detailed sun | +0.0368 | −0.0441 to +0.3426 | +0.0265 | +0.0109 | +0.3205 |

These reproduce the published figures, subject to rounding. Q launches 1 and 5 were unusually fast; retain them and do not infer a query speedup. The clean repeat range describes this series, not a bound on future noise. Binary comparison includes build and layout effects, and S−Q combines observers. Use clean timing for performance decisions and separate diagnostic captures; no consistent dormant cost is resolved. Tail differences remain variable.

## Coverage and remaining work

This is one stationary, aimed PiP replay and one hardware/setup history, not moving-scene, PiP-off, multi-device or complete-scene coverage. Legacy clean captures do not contain engine-frame IDs; matching play frames and aimed PiP does not prove pixel equivalence. Detailed capture perturbs the observed workload and does not establish a GPU critical path or latency. The existing one-frame draw ledger is insufficient to freeze a representative opaque family: repeat the census across multiple play frames and at least three launches, including fallbacks and actual shadow casters, then select and hash the family and workloads. Moving and PiP-off controls remain open. Accordingly this audit supplies the timing evidence for 1A milestones 1 and 4 but does not itself complete the family/workload freeze or certify the entire phase.
