# R5 submission audit (N8 M2 2A)

Author - Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code in T3 Code) - 22 December 2026.

`-r5_audit` attributes D3D12 queue submissions and the D3D11 calls of the engine's devices and writes one `R5AUDIT` block at shutdown. See [Limits](#limits) for what it does not see. Without the flag nothing is hooked. Implementation: `ogsr_engine/Layers/xrRenderDX10/r5_audit.cpp`.

| Flag | Effect |
|---|---|
| `-r5_audit` | hooks and the shutdown block |
| `-r5_audit_inject bg_submit` | one untagged empty-list submission from a new thread, in the first game frame |
| `-r5_audit_inject d3d11_call` | one `ClearState` on a new, unregistered deferred context |
| `-r5_audit_inject both` | both |
| `-r5_audit_inject query`, `deferred_list`, `translated` | see [Translated work](#translated-work-in-live) |

## Block

| Line | Meaning |
|---|---|
| `begin v=2 mode=<r4\|hybrid\|native> exe=<sha256-16>` | `native` only if no D3D11 or 11On12 device was created |
| `row <id> <n>` | the 12 preparation source-site counters |
| `queue q<n> <type> <creator>` | every queue seen |
| `ev <d3d12\|d3d11ctx\|d3d11dev> <slot> <phase> <context> <main\|worker> <view> <origin> <count> <stack>` | attributed calls |
| `stack <id> <module+rva> ...` | first stack per (slot, phase, origin) |
| `hooks ... lost=<n>` | patched slots found overwritten |
| `total ...` | sums; `d3d11_def` is recorded work and is separate from `d3d11_imm` |
| `end rows=12 events=<n> dropped=<n>` | `dropped` counts anything that did not fit a bounded table |
| `late count=<n>` | hooked calls after the block, written before the log closes |

Origins: `engine:<site>/ours` (tagged engine submission), `present-internal/dxgi` (DXGI's own submission inside an engine `Present`, at most 2 × presents + 1), `on12/on12` (D3D11On12), `untagged`, `foreign:<dll>`, `tool:<name>`, `replay/debuglayer` (the D3D12 debug layer replaying a held submission; not counted twice). D3D11 rows use `engine`, `tool:imgui`, `tool:tracy`, `runtime:<dll>`, `tool:<dll>` (overlay or capture module), `driver:<dll>` or `foreign:<dll>`. D3D11 rows use `present-internal` for calls `dxgi.dll` makes inside an engine `Present` on that thread: accepted on the immediate context for `r4` and `hybrid`, never for `native`, summed in `d3d11_present` and reported; `runtime-swapchain` is the same for calls inside the engine's `CreateSwapChain*` and `ResizeBuffers`, accepted for `--expect r4` only, summed in `d3d11_swapchain` and reported as `runtime_swapchain`. DXGI calls outside these scopes stay `runtime:dxgi.dll` and reject. Contexts: `imm`, `def<n>` (engine pool), `diag<n>` (diagnostic capture), `other<n>` (unregistered, rejected).

Acceptance of `hybrid`, `r4` and `native` needs `--reconcile <cdb.log>` and `--exe <xrEngine.exe>`:

| Option | Rule |
|---|---|
| `--reconcile` | CDB totals equal the block's; breakpoints resolved; creation hits and `R5EXT exit=0` present; no D3D11 device beyond the engine's two sites; a zero teardown tail |
| `--exe` | the first 16 hex digits of its SHA-256 equal `exe=` on the begin line |
| `--allow-tools module:Slot[,..]` | accepts that D3D11 call slot from that tool or driver module only. Every other slot, any D3D12 submission and `ExecuteCommandList` reject. Counts are listed per slot |
| `--diag phase/view[,..]` | where a diagnostic capture was requested, e.g. `game/outside` for `-level_ui_frames`. `diag<n>` work elsewhere, or off the main thread, rejects |
| `--sites-only` | preparation v=1 logs only: site rows, verdict `ACCEPT-SITES-ONLY` |

## Native acceptance (2G)

A native claim is judged from independent CDB evidence plus the process's own records:

* **CDB (independent)**: zero `on12_create` and `d3d11_create` hits, a clean `R5EXT exit=0`, a single zero teardown tail, and every total equal to the block.
* **Process records**: `mode=native`; `on12`, `device11` and `unwrap` rows 0 (no imported R4 images); engine submissions and presents present; no unattributed or unclassified submission; no translated D3D11 work; no dropped records; one `R5AUDIT end rows=12 dropped=0`; no hooked calls after the block.
Negatives that must fail: a hybrid log claimed as `--expect native`, an unknown row, a removed required row, a missing or dirty shutdown record, a CDB device creation, and a missing clean CDB exit.
Tests: `test_native_claim.py`, with the positive fixture transformed from the real hybrid run `D:/m2r/h5` (skipped when that run is absent).


## Probe stops

`-r5_no_legacy` logs end in `R5AUDIT stop <id>` and are never acceptance evidence. Ids: `invalid_flags`, `core_init`, `cancelled`, `allocator_missing`, `stage_pair`, `blender_missing`, `legacy_buffer`, `texture_load`, `pn_pair`, `guard_missing`, `render_target`, `device_reset`, `stream_unallocated`, `m2c_reload_mismatch`, `m2c_level`, `m2c_neg_frame_none`, `m2c_asset_error`. The checker also rejects `M2B error`, `M2B metadata fault`, `M2B negative`, `MDIGEST error`, `M2C error`, `M2C fault`, `M2C negative`, `M2C mismatch` and `MCAT verdict=FAIL` lines.

## Check a run

```powershell
py -3 tools/renderer_research/audit/r5audit_check.py --log <game.log> --expect <hybrid|r4|native> `
  --exe <xrEngine.exe> --reconcile <cdb.log> --route <file.route.csv> --output <report.json> `
  [--diag game/outside] [--allow-tools <module:Slot,..>]
py -3 tools/renderer_research/audit/reconcile.py --cdb <cdb.log> --log <game.log>
py -3 -B -m unittest discover -s tools/renderer_research/audit -p "test_*.py"
```

## Translated work in live

When the log says `world=static`, the checker also rejects any query call (`translated-query`), any command list recorded outside the UI reference capture and any executed list whose recording context is not a capture context (`translated-list`), whoever issued the call, tools and drivers included. `R5AUDIT executed <owner> <count>` lines give the recording context of executed lists. `-r5_audit_inject query`, `deferred_list` or `translated` (both) issue them from engine code in the first game-phase frame.

## Visibility digest

`-r5_vis_digest` writes `R5VIS` lines per replayed view: the ids of visuals that entered the view and shadow draw lists, in insertion order, the light candidates, and one line per shadow graph with its static and dynamic counts. `-r5_vis_ids <play>[,<play>..]` also lists every such visual of those replay frames. `-r5_vis_digest_neg` leaves the first static visual of each view undrawn.

```powershell
py -3 tools/renderer_research/audit/vis_compare.py --r4 <a game.log> --hybrid <b game.log> --min-views <N> [--exact] [--items <out.json>]
```

The comparison rules are in the script's header. Sun cascades are compared per cascade in emitted order; local light graphs as a subset (R4 against hybrid) or, with `--exact`, in order. Any `--items` difference fails. `--expect-views 288` also fails a one-sided view.

### R4-repeat mode and item accounting

Added by Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code in T3 Code) - 22 December 2026.

```powershell
py -3 tools/renderer_research/audit/vis_r4_repeat.py --r4 <run dir> <run dir> [...] --hybrid <run dir> [--out <out.json>]
py -3 tools/renderer_research/audit/caster_account.py --a <R4 game.log> --b <hybrid game.log> [--out <out.json>]
py -3 tools/renderer_research/audit/vis_repeat.py --r4 <log> <log> --hybrid <log> <log>
```

| Tool | Purpose | Exit |
|---|---|---|
| `vis_r4_repeat.py` | Prints the exact gate unchanged, then covers a main view's `dynamic` or `particles` difference only if R4 runs of the same build, inputs, flags and route disagree there and the hybrid value is one of theirs | 0 equal or all covered, 1 uncovered, 2 inputs rejected |
| `caster_account.py` | Classifies every one-sided visual of the `-r5_vis_ids` rows. Waives nothing | 0 equal, 1 different, 2 invalid |
| `vis_repeat.py` | Shows which fields vary within one renderer. Excuses nothing | 0 all the same, 1 otherwise, 2 bad input |

A run directory holds `game.log`, `args.txt`, `hashes.json`, `exit.txt` and one `*.route.csv`. The full input rules are in the script's header. Normal and `-r5_sfresh` runs cannot be pooled, and omission controls are rejected.

## Device creation routes

CDB breaks on `D3D11CreateDevice`, `D3D11CreateDeviceAndSwapChain`, `D3D11CoreCreateDevice`, `D3D11CreateDeviceForD3D12` and `D3D11On12CreateDevice`. Every standard route reaches `D3D11CoreCreateDevice` once from inside `d3d11.dll` (observed on this PC, with and without the debug layers), so only calls entering from outside are counted as creations. The core breakpoint must also have hit at least once per engine device. `D3D11CoreCreateLayeredDevice` is not counted: it builds the layers of a device already being created, several times each.

## Teardown tail

After the `late` line the hooks keep counting. An exe TLS callback, which runs at process detach after `atexit`, static destructors and DLL detaches, prints `R5TAIL d3d11=<n> d3d12=<n>` and up to 8 `R5TAIL call <family> <slot> <module+rva> x<n>` lines through `OutputDebugString`, so they land in the CDB log. The checker wants exactly one record after the exit breakpoint with both zero. There is no allowance: the engine's devices are destroyed before the `late` line, so any hooked call after it is unexplained.

## Limits

Acceptance is CDB-only: without a debugger `-r5_audit` still runs, but the teardown tail is not captured, and its `OutputDebugString` call under the loader lock carries a theoretical contention risk at exit.

| Not covered | What happens instead |
|---|---|
| Immediate context of a D3D11 device the engine did not create (another module, NGX, a capture tool). Its calls produce no `ev` line | CDB counts the creation, so the run rejects |
| Calls made after the TLS callback (kernel-side teardown), or in a process ended with `TerminateProcess` | no tail record, so a terminated run rejects |
| Calls on unhooked objects during teardown (a foreign device, see above), COM `Release` | not counted |
| Context state getters, queue `Signal`/`Wait`, CPU writes such as `WriteToSubresource` | not counted |
| A device created without any of the exports above (e.g. a driver-level or D3D10 route) | not counted |

## External count (CDB)

```powershell
& "C:/Program Files (x86)/Windows Kits/10/Debuggers/x64/cdb.exe" -G `
  -y "<pdb dir>;srv*D:\N8M2\sym*https://msdl.microsoft.com/download/symbols" `
  -logo <cdb.log> -cf <repo>/tools/renderer_research/audit/audit_cdb.txt <xrEngine.exe> <args> -r5_audit
```

Do not add `-g`: the script runs at the initial break. Redirect stdin from `NUL` so an unexpected break ends the session. Under a debugger the engine takes its `IsDebuggerPresent` paths.

## Device-level proof without the game

`build_warp.cmd <outdir>` builds `warp_probe.exe`, which runs the same `r5_audit.cpp` on the WARP adapter: `warp_probe.exe <hybrid|r4> -r5_audit [-r5_audit_inject both] [debug] [unscoped] [diag-late] [extradevice] [coredevice] [tail-d3d11] [tail-d3d12] [tail-dll]`.
