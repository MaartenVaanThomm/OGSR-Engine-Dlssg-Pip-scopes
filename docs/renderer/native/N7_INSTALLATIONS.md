# Running N7 with OGSR and with Gunslinger Addon

By GPT-6.3 Astra (Codex), 16 December 2026.

Use **OGSR alone** for ordinary gameplay, image comparisons, stability and performance. Use **OGSR + Gunslinger Addon (GA)** for scopes and picture-in-picture (PiP). This test split applies to R5 DX12 and Vulkan. The launchers below are for the DX12 preview. Match the R4 control to the same data, save, settings and route as the backend under test.

| | OGSR PiP Scopes fork alone | OGSR + GA scope fixture |
|---|---|---|
| Game data | Original Shadow of Chernobyl archives plus this fork's resources | Working GA installation with its own archives, scripts, models and matching fork resources |
| Launcher | [Start-OGSR-PiP.cmd](../../../tools/renderer_research/n7_interactive/ogsr-pip/Start-OGSR-PiP.cmd) beside `OGSR.zip` | [Start-N7.cmd](../../../tools/renderer_research/n7_interactive/Start-N7.cmd) beside the GA `fsgame.ltx` |
| Profile | Supplied `Play/_appdata_/n7_pip.ltx` | Creates `_appdata_/n7_interactive.ltx` from the GA copy's `user_ogsr.ltx` on first launch |
| Save | New game unless `Play/_appdata_/savedgames/all.sav` exists | Requires a compatible GA `_appdata_/savedgames/test.sav` for direct load |
| Observed shader library | Binary `shaders.xr` | Text `shaders.ltx` |
| Cordon catalog with surface detail | 41 geometry buffers, 312 textures, 98,682,496 texture bytes | 50 geometry buffers, 403 textures, 244,023,348 texture bytes |
| Cordon catalog with N7 local lighting | 666 textures, 318,425,772 bytes, `--ogsr-local` | 1,036 textures, 821,693,396 bytes, `--local` |

These are measured fixture counts. An addon or different level can change them. Keep separate writable folders, shader caches, profiles, logs and saves. Never copy a save between the two data sets. The fork name includes PiP Scopes even when GA is absent.

## OGSR alone

1. Extract the [OGSR-only kit](../../../tools/renderer_research/n7_interactive/ogsr-pip/README.txt) into a fresh writable directory. Supply the original 14 archives, `gamedata.db0` through `gamedata.dbd`, and the Microsoft Visual C++ x64 runtime. Drag the directory containing the archives onto the launcher, or put the kit directly under that directory and double-click the launcher.
2. Setup builds an isolated `Play` directory. It links the archives on the same volume or copies them across volumes. Leave linked archives unchanged. It copies OpenAL32 from the source or verifies and extracts OpenAL Soft 1.24.3. The kit supplies the engine, configuration, scripts and shaders. It requires no GA, SWR, DLSS DLLs, existing profile or test save.
3. Let first-run shader compilation finish. Normal startup includes the movie and a brief black transition. Automated tests skip the movie or load a compatible save. For manual checks use the menu to load other saves. Restart after a preset change. The supplied profile uses TAA, low sun quality, SSFX Shadows and SSS off, and frame generation off.
4. On an upgrade use a fresh kit folder. An existing `Play/.n7-pip-ready` bypasses extraction, so replacing only the nested ZIP leaves the old executable installed. The [packaging script](../../../tools/renderer_research/n7_interactive/ogsr-pip/New-OgsrPreview.ps1) takes an optimized x64 Release executable and exports tracked fork resources from HEAD.

## OGSR + GA for scope tests

1. Make a separate writable copy of working GA. Keep its file layout, archives and matching runtime DLLs. The [historical GA kit](../../../tools/renderer_research/n7_interactive/N7-README.txt) checks for OpenAL32, nvngx_dlss and nvngx_dlssg beside the engine even with frame generation disabled. This launcher check was one source of the apparent baseline dependency.
2. Use the matching fork shaders and `config/pip_scopes.ltx` with a fresh shader cache. The reference used the summer addon. Keep the original engine and put the preview at `bin_x64/xrEngine-N7.exe`. Use a separate dry daytime Cordon save suitable for the scope test. Preserve existing saves.
3. Launch with the GA script. If regenerating settings, move only the generated preview profile aside while the game is closed. Follow the [scope plan](../../SCOPE_TEST_PLAN.md) for paired checks. N7 lens composition remains incomplete. Earlier [GA evidence](N7_EFFECTS.md) covers a different fixture from the [OGSR-only route](N7_OGSR_BUNKER.md).

## Renderer differences that mattered

* **Library and weather.** R4 prefers the text shader library when present. Without it, native loading reads the active binary blender metadata in memory, including cutout thresholds and terrain channels. The base install also supplied mipmapped weather DDS files. Loading validates the mip count and keeps mip zero for each face.
* **Terrain.** The GA level uses `levels\l01_escape_*` names. The base level uses `levels\escape_*`. Both use the same four-channel terrain blender. Resolve the loaded class and its actual mask, detail images and scale. The no-blend asphalt family legitimately uses the same asphalt detail in all four channels.
* **World and UI.** OGSR exposed additional static and animated material variants, progressive forward geometry, additive light planes, a destination-preserving pass and a cursor backed by an animated texture sequence. The preview also needs the actual preset shadow dimensions, including 4096² near and middle maps on Extreme.
* **First person.** The GA reference used dedicated HUD shaders. The OGSR-only equipment fixture used ordinary flat and bump materials, including two-weight skinning. Keep the first-person projection and depth range while validating the real shader pair, texture stages and weights. Check an equipped save as well as a fresh game.

## Evidence to collect

Use the shared T3 test lock for each automated game, GPU or focus run. Keep it through process exit and cleanup. Label the data set, build hash, preset, save and route. Preserve the latest `_appdata_/logs/xray_*.log` from the affected copy and remove personal paths before sharing it. Check `N7OMIT`, `LEVELIVE error`, `REJECT`, `FATAL ERROR` and the D3D12 debug summary. An absent omission marker does not establish visual fidelity. Compare the actual R4 G-buffer as well as the reduced control. Keep the [lifetime profiles](../../../tools/renderer_research/level_life/README.md) separate.
