# R4 opaque capture with verified source identity

**Author — GPT-6.3 Astra (Codex)** · 12 December 2026 · [Architecture](ARCHITECTURE.md) · [Frozen hashes and shader manifest](../../../tools/vulkan_research/opaque_proof.json)

## Scope

The R4 immediate context selected `r3/deffer_impl_flat_d.vs` and `r3/deffer_impl_flat_d.ps`, both entry `main`, profiles `vs_5_0` and `ps_5_0`, flags 8 (row major). Both have 20 ordered macros. VS opened 18 includes and PS opened 40, counting repeats. The cold compile and preprocessing traces match. Both warm stages used the private cache and reproduced the cold preprocessing digests. Both match the cache payload after its eight-byte header and the DXBC read from each archive. The historical [DX12 capture](HANDOFF.md) has identical stage binaries. Its original wrapper selection remains unknown.

The loaded D3DCompiler 47 file matches the system copy, version 10.0.26100.10068. The Windows SDK 10.0.26100.0 x64 FXC executable independently rebuilt both binaries exactly. It reported X3206 truncation warnings and X3578 about incomplete VS output initialization. Check used outputs before translating. The alternate `deffer_base_bump_d-hq.vs` also compiled to that VS digest. The pin rejects that alias even with a matching root hash for the substitute. Never use bytecode alone to choose a source.

| Private directory | Engine / play / replay | Cache | SHA-256 of draw.bin |
| --- | --- | --- | --- |
| cold-a | 900 / 314 / 332 | Both miss | c8e994dcb2b810d0df35a6f1498c7e61854c90cbdd07857f72cd7643f895891e |
| warm-a | 857 / 314 / 331 | Both hit | e891cd77656877743959e41f35b0dc7e55cab96d4504a1f77eba44f497ca602e |

Each archive is 283,574,390 bytes. The issue ledger selects main view 1, static ordinal 0, object and material 1, pass zero, base 51659, start 496878 and 339 indices. PiP ran in both frames. RT2 starts with different bytes. RT0, RT1, RT2 and packed depth differ after drawing across launches. Consequently each archive has its own reference. Use **cold-a** for first Vulkan replay, then **warm-a** as a second independent input. Require exact detached D3D11 results and exact preservation of RT3. Start Vulkan comparison at exact bytes for each format, including stencil, and separately report changed pixels and maximum absolute error by component. Any relaxation needs independent reference evidence and a new documented decision.

## Reproduction on the research PC

The build used a private D: mirror of 1a699d2ba plus the capture changes, dependencies copied without junctions or Git metadata from the DX12 build tree, and Release x64 VS 2022 MSBuild with four project workers. The local dependency SHAs are in `D:/Build/OGSR-vulkan-research/deps.txt`. Clear `NoDefaultCurrentDirectoryInExePath` in the build process so the LuaJIT project can find its batch file. The captured executable digest is in the manifest. A subsequent explicit string include for the standalone test and removal of a redundant access specifier did not enter this executable.

The [launcher](../../../tools/vulkan_research/run_capture.ps1) uses a separate PowerShell 7 mutex acquisition per game, checks the historical profile, replay and save, swaps in a private shader cache, waits for process exit and restores the dedicated installation's profile, executable and previous cache. It retains new logs and CSVs. The launch uses the existing historical LN64 profile on E: read-only. Only D: hosts this project's game. The following commands assume the standalone targets in [HANDOFF.md](HANDOFF.md) and `vulkan_proof_test` have been built.

```powershell
$r = 'D:/Build/OGSR-vulkan-research'
$t = 'tools/vulkan_research'
# Fresh captures need unused output and cache names. Never overwrite the pinned pair.
foreach ($mode in 'cold','warm') {
    pwsh -NoProfile -File "$t/run_capture.ps1" -Mode $mode -Exe "$r/engine/bin_x64/xrEngine.exe" -Output "$r/$mode-new" -Cache "$r/cache-new"
    if ($LASTEXITCODE) { throw 'capture failed' }
}
python -B "$t/verify_proof.py" "$r/cold-new" "$r/warm-new" --candidate
# Existing evidence
python -B "$t/verify_proof.py" "$r/cold-a" "$r/warm-a"
python -B "$t/test_proof_pair.py" "$r/cold-a" "$r/warm-a"
ctest --test-dir "$r/standalone" -C Release -R vulkan_proof_test --output-on-failure
foreach ($mode in 'cold','warm') {
    pwsh -NoProfile -File "$t/test_reflect.ps1" -Archive "$r/$mode-a/draw.bin"
}
pwsh -NoProfile -File "$t/run_proof_replay.ps1" -Cold "$r/cold-a" -Warm "$r/warm-a" -Evidence "$r/paired-new"
```

Candidate mode emits untrusted evidence for review. Default verification requires the committed pin. The manifest joins log, run metadata, CSV, draw and sidecar hashes per launch. The private TSV sidecar starts with vkproof1 and the compiler SHA-256, then VS and PS records. Each stage lists wrapper, entry, profile, flags, source, ordered macros, includes, preprocessed hash, optional compilation traversal and hit or miss with DXBC digest. Parent zero denotes root and positive parents refer to prior one-based include events in that traversal. Names and values here are plain ASCII without tabs or newlines. Unsupported shader configurations require a new contract.

Five offline test groups passed including the real alias, changed macro, stale preprocessing, changed include, wrong stage, wrong cache mode, changed DXBC, missing data and invalid schema. The CPU registry test forced shared hardware identity, deletion, reset and inconsistent bindings. The reflection validator detected all seven faults on each archive. This establishes the D3D11 binding and source contract for these draws. Translated reflection, resource format interpretation, image layout transitions and Vulkan rendering remain Phase 3 work.

## Detached D3D11 reference · paired-a

The original frozen11 executable SHA-256 was `ddaac34ffce4676048696c5cdb577d2f61202d229f6374c11bb076a6030c3cf1`. Each archive passed two separate normal launches with zero mismatched bytes across all five outputs. The two faults exited 1 per archive. Skipping the draw left all pixels unchanged and mismatched four outputs. Substituting current WVP for old WVP changed velocity only. RT3 stayed intact throughout. The local eight transcripts and executable digest are indexed in `paired-a/replays.json`.

| Attachment | Cold changed pixels | Warm changed pixels | Skip mismatched bytes cold / warm | WVP fault mismatched bytes cold / warm |
| --- | ---: | ---: | ---: | ---: |
| RT0 | 1,006,126 | 1,004,911 | 8,037,488 / 8,027,759 | 0 / 0 |
| RT1 | 1,006,126 | 1,004,911 | 4,024,490 / 4,019,634 | 0 / 0 |
| RT2 | 1,006,059 | 1,004,911 | 2,019,675 / 1,997,993 | 2,982,904 / 3,021,488 |
| RT3 | 0 | 0 | 0 / 0 | 0 / 0 |
| Depth and stencil | 1,006,126 | 1,004,911 | 4,016,660 / 4,011,873 | 0 / 0 |
