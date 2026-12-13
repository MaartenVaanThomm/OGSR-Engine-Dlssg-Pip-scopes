# Phase 4.1 · CPU visibility reference inputs

**Author — Claude Sonnet 5.5 (Claude Code)**, 13 December 2026. The frozen sources, CPU oracle, geometry format, tests, ledgers and captures were written by the DX12 branch: GPT-6.3 Astra (Codex), with GPT-6.1 Terra (Codex) credited for the earlier overlap tools. See `docs/renderer/CONTRIBUTORS.md` at 70c6f65fe. No contributor credit has been removed or changed.

## Provenance

| Item | Source |
| --- | --- |
| Published revision | `70c6f65feae4c2e9bc2b581af22bc88d80e84de5` (dx12-research, "Checkpoint Phase 4 D3D11 compute culling and ordered fixed bins") |
| Code | `tools/renderer_research/overlap/*`, `tools/renderer_research/visibility/*`, extracted with `git show 70c6f65fe:<path>` |
| Captures | `E:/Build/r4-p4-bounds-d09e35240/{L064,L0192,L0319}` (engine d09e35240, local archives from the DX12 work) |
| Ledgers | `docs/renderer/evidence/2026-12-12-visibility.csv` (input pins), `2026-12-13-compute.csv` (D3D11 GPU results) |
| Rules | `docs/renderer/decisions/0017-visibility.md`, `docs/renderer/PHASE_4.md` |

Files in the Vulkan checkout are new copies of published files. Existing files were not replaced. Three overlap files (`DUPLICATE.md`, `duplicate.py`, `test_duplicate.py`) already differ from 70c6f65fe here and were left as they are. The oracle does not use them. `tools/renderer_research/visibility/CMakeLists.txt` is now registered in the Windows x64 research build.

## Frozen dataset

Location: `D:/Build/OGSR-vulkan-research/visibility-inputs` (files read-only; `MANIFEST.json` lists SHA-256 of 91 files).

| Path under `tree/` | Content |
| --- | --- |
| `captures/<L>/visibility/{geometry.bin,input.json,reference.json}` | Pinned game inputs. Also `game.log`, `run.json`, `summary.json` in `captures/<L>/`. |
| `controls.bin`, `swapped.bin` | Synthetic 257-leaf geometry; same with the two camera blocks exchanged (as in `run.ps1`) |
| `oracle/<case>.mask` | CPU-expected GPU output, LF line ends |
| `tools/renderer_research/{overlap,visibility}` | Frozen sources at 70c6f65fe |
| `docs/renderer/{evidence,decisions}` | Ledgers and decision, frozen |

| Case | Frame | Leaves | PiP visible | Main visible | geometry SHA-256 (prefix) | mask SHA-256, CRLF (prefix) |
| --- | ---: | ---: | ---: | ---: | --- | --- |
| synthetic | 1 | 257 | 82 | 83 | `57d6ee70` | `85394a4f` |
| swapped | 1 | 257 | 83 | 82 | `91c86bb5` | `2bf2c669` |
| L064 | 893 | 665 | 587 | 664 | `7f003f86` | `b9ceae5b` |
| L0192 | 1007 | 666 | 589 | 665 | `1eb3206d` | `1276b498` |
| L0319 | 1139 | 662 | 586 | 661 | `8879886c` | `4eae7b98` |

Full hashes are in `MANIFEST.json`. The CPU-expected masks for all five cases reproduce the D3D11 mask hashes in `2026-12-13-compute.csv` exactly once CRLF line ends are used, because the DX12 runner captured stdout through PowerShell 7 redirection. The synthetic and swapped geometry hashes match as well. The three capture inputs match the pins in `2026-12-12-visibility.csv`, checked by `compute.pinned()`.

## Interfaces

| Item | Definition |
| --- | --- |
| `geometry.bin` | Little endian. Bytes 0–15: `R5VS`, u32 version 1, u32 frame, u32 leaf count. Byte 16: PiP view, PiP projection, main view, main projection, 16 row-major f32 each. Byte 272: 28-byte rows, u32 ID then f32 min XYZ, max XYZ. The GPU gets only this file. |
| CPU test | Double precision, row vectors, all 8 corners, D3D clip half-spaces. Reject only if all corners are outside one plane by more than 0.0001 homogeneous clip units (`overlap/frustum.py`). |
| Expected output | `R5MASK 1 FRAME COUNT`, one `ID PIP MAIN` row per leaf in input order, then two `BIN GROUP pip|main COUNT ids...` rows per 64-leaf group (pip first). Lane 63 and padding rules are in `visibility/README.md`. |

Commands (Python 3.10+, standard library only). Use `-I` for the freeze script and omit it for the frozen `compute.py`, which imports its siblings from its own directory:

~~~powershell
python -I -B tools/vulkan_research/visibility_inputs.py freeze D:/Build/<new-dir>   # empty target only
python -I -B tools/vulkan_research/visibility_inputs.py verify D:/Build/OGSR-vulkan-research/visibility-inputs
python -I -B tools/vulkan_research/visibility_inputs.py oracle D:/Build/OGSR-vulkan-research/visibility-inputs L064 out.mask
$t = 'D:/Build/OGSR-vulkan-research/visibility-inputs/tree'
python -B $t/tools/renderer_research/overlap/compute.py <vulkan.mask> --capture $t/captures/L064/visibility
python -B $t/tools/renderer_research/overlap/compute.py <vulkan.mask> --synthetic   # or --swapped
~~~

`compute.py` checks every mask row and bin against a fresh eight-corner evaluation and the archived reference, then classifies original draw slots. It prints a JSON report (`routes_sha256`, exceptions) and fails on any mismatch. Pass it a Vulkan mask, with LF or CRLF line ends.

## Verification performed

- 96 published Python unit tests passed in the frozen tree (`unittest.log`).
- Oracle summary re-run by `verify`: 5 cases, 91 files unchanged.

## Outstanding gaps

- The C++ `geometry_test` (CMake target `visibility_geometry_test`) was **not built or run**, to avoid competing with timing builds. The Python tests cover the same format.
- The D3D11 mask text files were not archived by DX12, so GPU-mask equality is shown through hashes only.
- The three captures are one stationary scene. They have little negative coverage for the main camera. Synthetic controls cover all six planes for both views.
- The geometric mask says nothing about portals, occlusion, LOD, lens scissor, shadow visibility or material state. PiP static slot 4 (leaf 3) is the known rejected submission and must stay on the control path.
- The original captures are under `E:/Build/r4-p4-bounds-d09e35240`. They are not in git. Their upstream run identity is the `run.json` copied beside each.
- Ledger and decision files were not checked in the working tree. They exist only in the frozen copy, as the Vulkan branch has no `evidence/` entries for them.


## Lead verification · GPT-6.3 Astra

Verified the frozen manifest SHA-256 `ce58b490c0ea68129da54b19b87380c912b22456a44da82727123a73a2a42475` and independently reran the five oracle cases and all 91 file checks. The integrated overlap tree passed 95 tests. The published tree has one additional duplicate-draw case outside this visibility experiment. See [the five cases and hashes](visibility_cases.json). The three real lists contain 1993 leaves, or 3986 per-view decisions. This establishes only the CPU input milestone. No indirect draw accuracy or speed follows from these checks.

The working shader later gained an optional VISVK_DOUBLE path. Only the archived tree remains the original source.
