# OGSR · jak powstaje klatka

Podstawa [scope-axis w chwili rozpoczęcia](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/b7e95abe35dfddf9fdbc063dfe359f3ce39d03c0) · `b7e95abe35dfddf9fdbc063dfe359f3ce39d03c0`. Numery linii dotyczą tego drzewa. Ustalenia statyczne. Kompilacja ani obecność shadera nie potwierdza, że gra użyła go w danej scenie.

**Fork ma już dwa sposoby pokazania sceny w kole.** Może użyć obrazu z głównego widoku lub ponownie narysować świat z inną projekcją (PiP). Oba mogą pokazać powiększenie. Wydzielenie ciemnego brzegu reagującego na ruch wymaga dodatkowo właściwego materiału i danych geometrii.

Skróty ścieżek w tabelach i tekście

| Skrót | Katalog |
|---|---|
| D | ogsr_engine/xr_3da |
| G | ogsr_engine/xrGame |
| X | ogsr_engine/Layers/xrRender |
| R | ogsr_engine/Layers/xrRenderPC_R4 |
| T | Game/Resources_SoC_1.0006/gamedata |
| S | Game/Resources_SoC_1.0006/gamedata/shaders/r3 |

## Warunki aktywacji

- D/EngineAPI.cpp:46–56 w CEngineAPI::Initialize wywołuje AttachRender, wybiera 4 i renderer_r4. `ogsr_engine/Layers/xrRenderDX10/dx10HW.cpp:184–200` tworzy urządzenie D3D11. R/r4.h:274 zwraca katalog r3. R4 jest wariantem silnika dla tej konfiguracji, r3 to ścieżka shaderów. Opcjonalny most prezentacji nie zmienia tego wyboru.
- T/scripts/s3dss.script:48–85,88–119 zeruje lub ustawia m.in. s3ds_param_2.w na podstawie konfiguracji. Potrzeba wywołania update() przez integrację moda lub odpowiednika. W badanym drzewie brak kompletnego bind_stalker.script. Zob. [MODDING](../MODDING.md) i `tools/setup_swr_test.ps1:287–290`. T/config/pip_scopes.ltx:1–25 zawiera przykłady w komentarzach, bez aktywnego nadpisania.
- G/Weapon.cpp:2103–2106, G/console_commands.cpp:1696 wymagają m.in. s3ds_param_2.w różnego od zera, AF_3D_SCOPES i zgodnego trybu. G/Actor.cpp:851–877 dołącza stan obiektu i przejścia. X/xrRender_console.cpp:92–129,1012–1053 ustala domyślnie r_3dss_pip=0, lens_ramp=0,5, włączone podopcje geometrii i źrenicy, pupil_tunnel=2. Włączenie samych podopcji nie włącza PiP. G/ImmersionMotion.cpp:22–52 ma g_immersion_motion=1, g_pip_aim_align=3, g_immersion_shot_axis=0. Brak pliku ustawień uruchomionego OGSR i logu z docelowego moda.
- [CLAUDE.md](../../CLAUDE.md) opisuje rodzinę pip-dlssg. Baza audytu to inna gałąź. [ARCHITECTURE.md](../ARCHITECTURE.md) w wierszach 150–156 i 207 ma przesunięte odwołania, miesza domyślne tryby 1 i 2 i opisuje rozmycie tylko centrum. Poniżej pierwszeństwo ma badany kod.

## A · przebieg aktualizacji

1. **Krok gry.** D/device.cpp:215–256,472–507 prowadzi z on_idle do FrameMove, ImmersionReplay::OnFrame i seqFrame.Process. G/Level.cpp:379–394 → D/IGame_Level.cpp:123–130 → D/xr_object_list.cpp:154–189,101–130. Objects.Update i SingleUpdate wywołują UpdateCL na aktualizowanych obiektach, z kontrolą powtórzeń i aktualizacją rodzica.
2. **Kamera ma własny punkt aktualizacji.** D/xrSheduler.cpp:281,339–367 → G/Actor.cpp:983,1050–1052 CActor::shedule_Update → cam_Update. G/ActorCameras.cpp:275–308 zeruje przesunięcie głębokości i aktualizuje HUD FOV. G/Weapon.cpp:2133–2189 GetHudFov uwzględnia stan przejścia, skalę i przesunięcie z. G/ActorCameras.cpp:437–502 wywołuje UpdateAndApplyCamera przed C->Update i przekazuje wynik do menedżera kamer. G/ImmersionMotion.cpp:209–354 rozdziela stan ADS i tłumienie ruchu kamery. Nie utożsamiać wywołania harmonogramu z każdym wyświetlonym obrazem.
3. **Stan widoku.** G/Actor.cpp:816,851–877,909 CActor::UpdateCL wyznacza Is3dssZoomed i g_3dss_pip_fov, uruchamia PipScope_UpdateZoom i PipScope_UpdateFrame. G/Weapon.cpp:2521–2606 aktualizuje skalę, wybiera FOV ze skryptu dla dynamicznego powiększenia albo z parametrów silnika. Powyżej lens_ramp można pokazać widok już w trakcie wejścia. Przy wyjściu zapamiętane FOV wraca tylko dla tego samego obiektu. Warto zbadać przejście przerwane przed pełnym stanem.
4. **Ruch względem kamery.** G/Actor.cpp:931–946 pobiera hud_camera_Matrix, odejmuje vCameraPosition i dla aktywnej perspektywy wywołuje g_player_hud->update. G/player_hud.cpp:996–1039 → G/HudItem.cpp:889–943 CHudItem::UpdateHudAdditional. m_fZoomRotationFactor rośnie lub maleje z krokiem zależnym od czasu klatki. Przy wejściu z PiP i g_pip_aim_align > 1 funkcja PipAimInFactors rozdziela ruch poprzeczny i obrót od głębokości. Powrót korzysta ze wspólnej interpolacji. Sam współczynnik przejścia nie opisuje widocznego toru.
5. **Składanie warstw.** G/HudItem.cpp:790–842,952,995,1096,1148,1233–1275 rozdziela starsze składowe i ImmersionMotion, buduje pozę odniesienia, sprawdza zgodę na ruch i wywołuje UpdateWeapon albo ClearWeapon. G/ImmersionMotion.cpp:520–565,621–717 rozróżnia ciągłe przejście, skręt, wygasanie i dodatkowe odsunięcie przy wejściu. 722–755 uwzględnia ruch i oddech, 812–895 łączy przesunięcia i punkty obrotu z geometrii lub wartości zastępczych. 962–998 dodaje po obrocie osobny impuls wizualny z powrotem w kilku osiach. Zbieżność nazwy z Romeo nie ustala kształtu krzywej.
6. **Przekazanie do grafiki.** G/HudItem.cpp:1281–1302 publikuje s3ds_pip_rest i s3ds_pip_rest_dir względem pozy idealnej. G/player_hud.cpp:1105–1150,1207–1228,1286–1307 uwzględnia dalsze warstwy, przesunięcie, animacje i aktualizację przypiętych obiektów. G/Actor.cpp:793–813,946 dopiero po aktualizacji HUD publikuje osobno s3ds_pip_axis albo zera. Stan PiP jest odczytywany przed aktualizacją HUD, a oś po niej. Sprawdzić znaczniki jednej klatki przed przypisaniem przesunięcia czasowego. Przesunięcie cienia nie wymaga aktywnej korekty osi sceny.

## B · od materiału do ekranu

| Faza | Przepływ i źródło |
|---|---|
| Wybór programu | X/ResourceManager_Scripting.cpp:577–592,615,653 czyta pliki .s i element_N. X/ResourceManager.cpp:119–132 wybiera definicję Lua, następnie C++ lub stub_default. X/ResourceManager_Resources.cpp:188–221,268–313 i R/r4.cpp:845–903 obsługują źródło, cache z CRC i kompilację D3DCompile |
| Wariant szkła | S/models_lense_scope.s:1–3 → S/3dss.s:1–71. Maska i głębokość, wybór na podstawie t_base. Dla susat dedykowane GS i PS, dla 3dss_pso specjalny PS, poza nimi ogólny. E2 czyta $user$generic_combine, E4 czyta $user$generic_combine_scope |
| Rozpoczęcie renderowania | D/device.cpp:315–331 seqRender.Process → G/Level.cpp:447–452 CLevel::OnRender → Calculate i Render. R/r2_R_calculate.cpp:563–575 najpierw próbuje RenderPipScopePass, później CalculateInternal widoku głównego |
| Opcjonalny obraz PiP | R/r2_R_calculate.cpp:410–561 wymaga aktywnego widoku, świata i FOV > 1, pomija m.in. reset i precache. Zachowuje mView, zmienia projekcję i obszar renderowania z uwzględnieniem osi, wywołuje CalculateInternal i Render, przywraca stan i oznacza gotowość. R/r4_R_render.cpp:257,303–327,404–425,557–569 pomija HUD i jitter w dodatkowym widoku |
| Geometria główna | X/r__dsgraph_build.cpp:241–266 odkłada iScopeLense do kolejek dla E0, E1 i E2/E4 oraz wywołuje PipEyecup_OnLensInserted. Poza aktywnym widokiem tylko E3 i S/3dss_lplanes.ps:12–22 z s_base. R/r4_R_render.cpp:404–425 rysuje HUD i głębokość. X/r__dsgraph_render.cpp:376–386 wybiera kolejkę |
| Kompozycja | R/r4_rendertarget_phase_combine.cpp:170–264 zawiera kompozycję, dystorsję i bloom. W PiP opcjonalne SMAA, kopia lub resolve do rt_Generic_combine_scope i wcześniejszy powrót. R/r4_rendertarget_phase_bloom.cpp:78–88 pomija tu aktualizację adaptacji. W głównej gałęzi combine:265–326 sprawdza gotowość PiP lub Phase3DSSUpscale, wykonuje PhaseAA, potem r_dsgraph_render_scope_sorted na rt_Postprocess_0. E4 możliwe też bez PiP, patrz X/RenderTargetPhaseAA.cpp:974–988 |
| Filtry i prezentacja | combine:329–416 → phase_blur, warunkowy SSFX bloom, DOF i LUT bez termowizji, warunkowe efekty całego kadru, combine_2, RenderFlares, phase_pp i phase_flares. Przy Is3dssZoomed wektor m_blur pozostaje zerowy, phase_fakescope jest zakomentowane. R/r4_rendertarget_phase_PP.cpp:83–124 i S/postprocess.ps:25–39 mogą zmienić jasność, nasycenie i szum. combine:421–480 przygotowuje opcjonalne dane generowania klatek. D/device.cpp:96–107 → End → R/r4.cpp:1021,1099–1103 → dx10HW.cpp:680–692 PresentSwapChain |

## Wspólny punkt A i B

X/SkeletonX.cpp:890–899,1511–1538 wymaga PiP, 3d_body, eyecup, skali K > 1,001, pasującej nazwy tekstury, szkieletu i poprawnej kalibracji. Rejestracja jest ograniczona do jednej na klatkę. X/SkeletonX.cpp:1250–1406 w pec_update_view porównuje pozycję i oś z odniesieniem. Tryb 2 rozdziela odchylenie poprzeczne, nachylenie, odległość i rozmycie. X/Blender_Recorder_StandartBinding.cpp:886–895 wiąże stałe. S/deffer_model_hud_bump.vs:27–41 i S/deffer_model_hud_flat.vs:24–38 modyfikują bieżącą i poprzednią geometrię. S/3dss_base.gs:20–63 i S/3dss_reticle.gs:34–77 skalują otwór i powierzchnię wokół środka UV.

R/r4.cpp:62–75 przekazuje s3ds_pip_params. S/pip_eyecup.h:21–41 pip_pupil_visibility łączy miękkie przyciemnienie, ostrzejszy sierp i utratę całego pola. S/3dss_reticle_pso.ps:662–676,846–863,959–1006 odróżnia współrzędne sceny i znaku. Przy aktywnej źrenicy znak pozostaje na szkle. Wariant z parametrem y=2 pomija dodatkowe cyfrowe powiększenie. Wiersze 1034–1099 obejmują rozmycie także załamanego brzegu, dyspersję oraz odbicie z próbek obrazu. 1132–1255 nakłada cień na scenę ze znakiem, pozostawiając połysk i zabrudzenie wyżej. Porównać S/3dss_reticle_susat.ps:691–702,1031–1118,1245–1274. S/3dss_reticle.ps:658–677,793–810,838–881,906–944 ma własną obróbkę bez pip_pupil_visibility.

**Wniosek.** Taki sam ruch może uruchomić różne warianty obrazu, a ten sam środek obręczy w 2D nie przesądza o obrocie i odległości. Przed porównaniem z [Romeo](03_MATERIALY_ROMEO.md) potwierdzić istniejącą ścieżkę na logu i przechwyceniu jednej klatki. Najpierw porównać zachowanie bazy, potem decydować o zmianach.
