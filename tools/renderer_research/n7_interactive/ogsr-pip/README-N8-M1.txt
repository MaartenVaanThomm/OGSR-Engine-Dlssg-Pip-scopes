OGSR PiP Scopes | R5 DX12 | N8 M1 vanilla preview | Windows x64 Release
By GPT-6.3 Astra (Codex)

1. Extract the entire OGSR-PiP-N8-M1 folder somewhere writable. Keep
   OGSR.zip beside Start-OGSR-PiP.cmd. Do not unpack the inner ZIP.
2. Drag the folder containing the original Shadow of Chernobyl archives
   gamedata.db0 through gamedata.dbd onto Start-OGSR-PiP.cmd. You can
   also put this kit inside that folder and double-click the launcher.
3. Allow time for shader compilation, the opening movie and the brief
   dark transition. The first launch starts a new game in Cordon.
   Later launches use Play\_appdata_\savedgames\all.sav when available.
   Load other saves from the menu. F10 quits without saving.

Use a fresh folder, separate from N7, Gunslinger Addon (GA) and SWR.
No previous OGSR install, addon or test save is needed. The launcher
uses hard links on the same volume when possible. Do not edit the linked
archives. Otherwise allow room for a full copy. Install the Microsoft
Visual C++ x64 Redistributable. If bin_x64\OpenAL32.dll is missing from
the source, the launcher downloads and verifies OpenAL Soft 1.24.3.

Look for R5 / N8 M1 at the top left. Try the supplied 1280x720 window
and TAA first. To increase quality, select a preset and resolution,
apply and restart. Keep TAA on. Check moving foliage, weapon motion,
exposure, bloom and HUD clarity. This vanilla kit omits GA scope assets.

Experimental hybrid renderer, SDR only. Some services use D3D11On12.
Native DLSS, DLAA, frame generation, SSFX Shadows and SSS are unsupported.
Expect missing effects or draws and possible slowdowns. Testing covers
Cordon. Other areas, weather changes and a full playthrough are unverified.

For problems, save the latest Play\_appdata_\logs\xray_*.log and
Play\_appdata_\n8_m1.ltx before restarting. Redact personal paths.
Include your GPU, driver, location, settings and steps to reproduce.
N7OMIT is the renderer's existing marker for a skipped draw.
See LICENSE.md for terms and attribution.
