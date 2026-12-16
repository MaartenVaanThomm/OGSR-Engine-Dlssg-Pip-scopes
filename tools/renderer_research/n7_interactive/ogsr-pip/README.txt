OGSR PiP Scopes | N7 native DX12 preview | Windows x64
By GPT-6.3 Astra (Codex)

Getting started

1. Extract the whole package to a short, writable folder. Keep OGSR.zip
   beside Start-OGSR-PiP.cmd. The launcher unpacks it for you.
2. Drag the Shadow of Chernobyl folder containing the original game
   archives onto Start-OGSR-PiP.cmd.
   Alternatively put the extracted OGSR-PiP-N7 folder directly inside that
   installation and double-click Start-OGSR-PiP.cmd.
3. Allow time for first-run shader compilation. The first launch starts
   a new Cordon game with the opening movie. Later launches reload the
   starting all.sav. Use the menu for other saves. F10 quits without saving.

The package contains the fork's engine, shaders, scripts and configuration.
You supply the original Shadow of Chernobyl archives gamedata.db0 through
gamedata.dbd. GA, SWR, DLSS, a previous profile and a test save are optional
in the wider project and are unused by this launcher. Keep your regular
installation and saves separate. Do not copy a GA save into this build.

The launcher copies bin_x64\OpenAL32.dll from your game. If absent, it
downloads and checks OpenAL Soft 1.24.3. You need Microsoft's current
Visual C++ x64 Redistributable. To specify a game folder for setup you
can also set OGSR_TEST_INSTALL. Same-volume archives use hard links.
Do not edit linked archives. Other volumes need space for a full copy.
A new Play folder holds the game, profile, logs and saves. Extract a new
kit to a fresh folder when upgrading.

What to test

Check for R5 / N7 Interactive in the top left. In the starting room, click
with no menu open. Press I and verify the cursor animates in the inventory.
Close it and click again. Check the trader, leave the area and try a reload.
The preview starts in a 1280x720 window. Try the supplied settings first.
Then change the preset and resolution, apply and restart to check the saved
profile. High and Extreme use more video memory. All five sun quality
levels work. Leave TAA selected and keep the original shadow depth and
culling settings. Native DLSS, DLAA, SSFX Shadows and SSS are unavailable.
If Windows detected no mouse at startup, reconnect it and restart the game.
Native D3D12 world and UI rendering still use D3D11On12 services. Expect
dark interiors, missing effects or meshes, incomplete lens composition,
SDR output and low frame rates. This is a Cordon preview. Other levels,
weather changes and full campaign play are unverified.

If the screen goes black, quit and keep the latest xray_*.log from
Play\_appdata_\logs and the profile Play\_appdata_\n7_pip.ltx. Include
the graphics options you changed and whether it happened after a restart.
Remove personal paths before sharing. N7OMIT records skipped draws.
LEVELIVE error, LEVELGLOSSREJECT and FATAL ERROR are important diagnostics.
Use the normal in-game exit or F10. A forced Windows message-loop quit
can bypass level cleanup and crash on shutdown.

See LICENSE.md for terms and attribution.
