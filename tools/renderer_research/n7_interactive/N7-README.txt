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
The preview omits the pretransformed stub_notransform_t / stub_default
screen pass in the world transparency lists. N7SCREEN records each omission.
Fix 2 renders deffer_base_aref_bump-hq on animated world models.
N7MODEL marks the first successful binding. Unsupported world-model
shader passes are omitted and logged as N7MODELSKIP. Their meshes
may be missing. Replay validation remains strict.
Fix 2b also applies R4 byte saturation to finite skin weights.
N7SKINCLAMP logs the first twelve affected rows. Joint bounds,
residual weight checks and replay validation remain strict.
No support claim for full campaigns, arbitrary saves, HDR output, frame
generation, device recovery or other levels. If the world goes blank
or the engine exits, check _appdata_\logs for LEVELIVE error or REJECT.
Keep copies of logs private until you have removed any personal paths.

Engine source e1f897cc50191c62c26bb0297697bf710dc0038d
Engine SHA-256 6e85f60b7f275b4ed89549fe1424c9e51dce304efac3a003e259bf5158bfb709
See LICENSE.md in this archive for copyright, conditions and disclaimer.
