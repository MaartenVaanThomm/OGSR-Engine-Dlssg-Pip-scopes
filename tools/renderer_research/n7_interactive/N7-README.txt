OGSR Engine | N7 interactive Cordon preview | Windows x64
By GPT-6.3 Astra (Codex), 15 December 2026

Use a separate, writable OGSR Gunslinger Addon (GA) installation.
This is a noncommercial engine preview. It contains no game data, saves
or third-party runtime DLLs. Keep your regular installation and saves separate.

Setup
1. Prepare a working copy of GA with this fork's matching runtime DLLs in
   bin_x64, including OpenAL32.dll, nvngx_dlss.dll and nvngx_dlssg.dll.
   Use the shaders and config/pip_scopes.ltx from the tagged source under
   Game/Resources_SoC_1.0006/gamedata. Use a fresh shader cache.
   The test copy used S.G.C_Summer.sq_addons and the default fsgame.ltx
   layout with _appdata_ inside the game folder.
2. Use an existing working _appdata_\user_ogsr.ltx with your controls and
   resolution. In the separate copy, save a dry daytime game on Cordon as
   test.sav in _appdata_\savedgames. Do not overwrite an existing save.
   The launcher loads this save directly. Other locations, inventories,
   equipment and weather can reach unsupported render paths.
3. Extract the N7 ZIP next to fsgame.ltx. Start-N7.cmd belongs in the
   game root. bin_x64\xrEngine-N7.exe sits beside the standard engine.
   Keep the installation path short. Double-click Start-N7.cmd.
4. Expect black frames during loading. Look for R5 / N7 Interactive
   in the top-left corner. Use your normal keyboard and mouse controls.
   F10 quits directly from gameplay without saving.

The launcher creates _appdata_\n7_interactive.ltx from user_ogsr.ltx
on first launch and applies the preview graphics settings. To regenerate
it, move the preview profile aside while the game is closed. Leave the
graphics settings unchanged during a run. Launch the original xrEngine.exe
to return to the default renderer.

Scope
This is the N7 renderer with live input and normal simulation timing.
Native D3D12 world and UI rendering still use D3D11On12 services.
Expect low frame rates, dark interiors, incomplete lens composition,
SDR output, missing postprocessing and possible material differences.
Fix 3 omits unsupported draws before submission in the interactive
preview. This covers world-model shaders and unsupported combinations
of shaders, render states or projections in the particle, transparent,
distortion, emissive, forward and wallmark paths. Some meshes and effects
can be absent, including first-person sprites. N7OMIT records the first
and power-of-two occurrences per diagnostic bucket. N7MODEL records
the first deffer_base_aref_bump-hq binding. N7SKINCLAMP logs the first
twelve finite skin weight corrections for R4 byte packing. Invalid data,
resource failures and GPU errors can still stop rendering. Replay
validation remains strict.
Fix 4 keeps the first 64 local shadow maps in range order, stopping
before a point light would be split. Excess lights still illuminate
the scene without local shadows or projected textures. N7LIGHTBUDGET
logs the requested and retained shadow map counts per affected view.
Fix 5 extends the preview fallback to first-person attachments. If a
shader or mesh layout is unsupported, the affected part may be absent.
Supported parts and the world continue rendering. Look for N7OMIT with
the equipment category and shader names in the log.
No support claim for full campaigns, arbitrary saves, HDR output, frame
generation, device recovery or other levels. If the world goes blank
or the engine exits, check _appdata_\logs for LEVELIVE error or REJECT.
Keep copies of logs private until you have removed any personal paths.

Engine source 5ed40069205dde527396cf7b26512adfa41cf14f
Engine SHA-256 686727e10dda30b033202d6dd0bc193b8cf74b9da031fd9010b6e013deb81661
See LICENSE.md in this archive for copyright, conditions and disclaimer.
