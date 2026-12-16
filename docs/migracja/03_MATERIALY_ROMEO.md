# GAMMA Romeo · co udostępnia profil

**Obraz składa się z kilku warstw.** Osobne skrypty poruszają modelem i kamerą. Kolejny może schować warstwę szkła. Program rysujący wnętrze potrafi przyciemnić scenę i pozostawić odbicie. W modelu porównawczym trzeba rozróżnić te zdarzenia.

## Pochodzenie i wiarygodność

Stan odczytu 15 XII 2026. Ścieżki względem korzeni Anomaly i MO2. Numery M oznaczają wiersze aktywnego `modlist.txt`, a nie stałe identyfikatory modów. `ModOrganizer.ini:3–5` wskazuje Anomaly, wybrany profil Romeo i MO2 2.5.2. Wszystkie 725 wpisów z plusem mają katalogi. Porównano luźne pliki z overwrite, włączonych modów od góry listy i bazowego gamedata, bez rozróżniania wielkości liter. Zapis M2 > M27 oznacza pierwszeństwo lewej pozycji. Nie odtwarzano pełnego VFS z archiwów, zapisu gry i pamięci procesu.

- **Dysk.** 2215 plików `gamedata/scripts/*.script`, 1538 nazw, 281 kolizji. W `gamedata/shaders/r3` 857 plików, 503 ścieżki, 249 kolizji, z czego 94 z różną zawartością. Liczby obejmują też inne funkcje. Dalej tylko elementy istotne dla obrazu.
- **Wybrana konfiguracja.** M195 (MCM Values) dostarcza `gamedata/configs/axr_options.ltx` z [mcm] od wiersza 35, przed bazowym plikiem bez tej sekcji. Dalej skrót MCM oznacza tę kopię. Wygrywający plik wskazuje oczekiwane ustawienia. Skrypty mogą zmieniać je w czasie gry.
- **Ślady wykonania.** `logs/usvfs-2026-12-15_15-43-19.log:43,1017,1990,2963,3933` potwierdza starty AnomalyDX11 przez MO2. Ostatni `appdata/logs/xray_*.log` (dalej L) wiersze 11–13, 129–136 podaje build 10171, Modded Exes 2026.12.13, R4/DX11, xrGame. L1027,1040,1059,1094 wskazuje `r__3Dfakescope 1`, `r__fakescope 0`, prekompilację i włączone sds_zoom_enable. L1203–1214,1237,1307–1325,3538,3580,3637–38,6435–6459 potwierdza SSS, TAA, 3840 × 2160 bez upscalera, tworzenie maski, scene_final, danych pozycji i rejestrację kanałów. Brak dowodu użycia konkretnego materiału w oglądanym klipie. W pamięci podręcznej występują maska i brzeg, nie potwierdzono nazwy models_scope_reticle.ps.
- **Granica wniosku.** To log wcześniejszej sesji, bez nowego uruchomienia. Brakuje wersji nagrania, aktywnej sekcji, jego ustawień i rejestracji wejścia. Przykład rozbieżności to `user.ltx:300` i MCM:6496 z hud_fov 0,64 wobec L810 z 0,65. L1112 i `user.ltx:598` z smooth_ads_transition 0 nie wyłączają animacji Lua.

## Dostawcy i konflikty

Wewnątrz modów pominięto wspólny prefiks `gamedata/`. Skróty SHA-256 pozwalają ponownie sprawdzić użyte kopie.

| Plik lub grupa | Pierwszeństwo i wersja | Skutek |
|---|---|---|
| configs/axr_options.ltx | M195 > Anomaly, c326d3e7f014296c | Aktualne grupy kluczy obok starych |
| scripts/ver_ads_eft_bs.script | M620 Non-Linear ADS, 6692d7a617c8d31a | Własna animacja HUD |
| scripts/camera_reanim_project.script | M520 Camera reanimation fixes > M974 Camera Reanimation INERTIA, 6aecdac672f410c0 | Skrypt poprawki i zasoby M974 współpracują |
| scripts/liz_inertia_expanded.script | M650 Weapon Inertia Expanded 1.5.2, ustawienia skryptowe M109 > M650 | Część składowych wygaszana w ADS |
| scripts/grok_bo_enhanced_recoil.script | M565 > M843 | Warunkowa reakcja kamery i obrazu na zdarzenie gry |
| scripts/scope_fov_mcm.script | M395 > M947 > M948 | Rozmiar HUD może pochodzić z kontekstu lub zapisu |
| scripts/z_3d_scopes.script | M395 3DSS for GAMMA 5.06, fc7328204a2e8ee8 | Dostarcza parametry grafiki |
| shaders/r3/models_scope_reticle.s oraz s3ds_scope_late.h | M2 ScreenSpaceShaders_Update_ d2026.12.15.0 > M27 Screen Space Shaders 24 > M395 | Pierwsze dwie kopie identyczne parami, 3faf19850c379020 i 7fdb7d047a159aa3, różne od M395 |
| shaders/r3/models_scope_reticle.vs i .ps | M395, PS 757b962259a4d6b3 | Rysowanie wg M395 z wejściami i nagłówkiem M2. Wersja precise PS różni się komentarzem |
| shaders/r3/screenspace_common.h, ssfx_3dss_mask i ssfx_3dss_border | M2 > M27 | Aktywacja SSS i osobna obróbka granicy |
| shaders/r3/fakescope.ps | M839 Shader Driven Scopes | Obecność pliku i nazwy scope_ca nie potwierdzają użycia. Przełącznik tej ścieżki w logu wyłączony |

## A · model i tło

1. M580 > M857 `configs/system.ltx:1` włącza M455 `configs/defines.ltx:27–48,63–73` z warstwami animacji i ruchem HUD. M954 `scripts/fluid_aim.script:52–154,169–200` obsługuje wejście i stany. Z tego nie wynika czas ruchu na filmie.
2. M620 `scripts/ver_ads_eft_bs.script:415–426` rejestruje wejście, wyjście i pierwszą aktualizację. Wiersze 99–187 oraz MCM:109–150 wybierają Play_anim, wariant 0, `Speed_Mulitplier_in` 0,5 i `Speed_Mulitplier_out` 0,7, siły 1 i 0,2. Opcje aim_anim i aim_anim_out wyłączone. Wiersze 194–266 pobierają czas obrotu, uwzględniają stan i ograniczenia, wywołują game.play_hud_anm. Alternatywa z długością animacji jest warunkowa. 271–292 oblicza powrót osobno. Plik `anims/ver/ver_hands_ads_eft_bs.anm` istnieje. Same mnożniki nie określają końcowego toru.
3. Równolegle M520 `scripts/camera_reanim_project.script:17–22,140–150,205–215` może dodać efekt kamery zoom_crp.anm na obu przejściach. Zasób i `camera_reanim_project_mcm.script:10–11` pochodzą z M974. MCM:1793 włącza crpmcm/wpn_ads. M565 `grok_bo_enhanced_recoil.script:83–185` dla obsłużonego zdarzenia zmienia kamerę, postprocess i FOV, planuje przywrócenie po 0,075 s. Nie przeliczano tego na liczbę JPG.
4. M650 `liz_inertia_expanded.script:146–220,332–333` przez wpn_aim tłumi m.in. szum, oddech i przechył. M109 `clikrad_lean.script:161–205,239–241` zeruje przechył podczas ADS. Ostrzeżenie L6228–6234 o braku apply_droop ogranicza ścieżkę przesunięć. Nie przypisujemy spokojnego dryfu automatycznie tym modułom.
5. M395 `scope_fov_mcm.script:62–89,120–124,143–220,309–318,389–401`, `configs/items/weapon_fov_values.ltx` i MCM:4206–4256 rozróżniają ustawienia grup, indywidualne i przywracane z zapisu. M169 > M515 Free_ZoomV2.script, ale M395 `free_zoom_hud_fov_patch.script:3–23` i L6228–6234 wskazują wyłączenie zapisów hud_fov z Free Zoom. Nie znamy wartości z nagrania.

## B · od ustawienia do piksela

**Widoczność modelu.** M395 `scripts/z_3dss_lens_hider.script:22–34,220–281,310–348,490–526,547–599` osobno planuje zmianę widoczności kości szkła, anulując zdarzenie przeciwne. MCM:79 hide_lenses=false dotyczy stałego ukrycia. Wśród 98 odpowiadających ścieżek LTX M395 wygrywa 94 razy, cztery wyżej położone mody przejmują resztę. W zwycięskich plikach znaleziono 104 wpisy z parą 0.1,0. Jednostkę czasu potwierdza `scripts/optimized_time_events.script:178–185,229–244,285`. Wymagane są jeszcze włączenie na konkretnej sekcji i właściwa kość. Jest to trop dla B01, nie wyjaśnia sam B04.

**Parametry.** MCM:77–97 wybiera chromatism, parallax_shadow, see_through i late_scope_marks, wyłącza nvg_blur i shader_switcher. `scripts/z_3dss_shared.script:51–56` i `z_3d_scopes_mcm.script:222–239` preferują scope_settings/zoom_factor=1.5 przed starym wpisem 1. `z_3d_scopes.script:156–162,225–294,327–332,419–462,654–720,834–901,1095–1101` odczytuje ustawienia, koduje flagi i po zmianie klucza aktualizuje s3ds_optics, lens, zoom, image, lenscolor. `shaders/r3/s3ds_bus_select.h:5–14` wybiera magistralę przy ready.x > 0,5 lub starsze s3ds_param. Zera startowe w L1075–1078 nie rozstrzygają pracy później. Nie każdy ruch wymaga ponownego wysłania zestawu z Lua.

**Bufory.** W M2 `src ( Developers only )/Mr.Demonized 2026.11.27.diff` (numery w samym pliku różnic, wariant bez MT) wiersze 400–415,549–608 zachowują macierz obiektu w mapScopeHUDFix i wykorzystują mProjectHud. 6312–6315 sprawdza screenspace_common.h. 6768–6780 i 6830–6831 alokują bufory. 7145–7219 na ścieżce SSS po TAA kieruje obraz do rt_sceneAA, rysuje HUD, przygotowuje dane pozycji i przy aktywnym trybie oraz niepustej kolejce wprowadza maskę, brzeg i phase_3DSSReticle. 1746–1773 kopiuje bieżący rt_sceneAA do rt_sceneFinal przed render_Reticle na rt_sceneAA. 7225–7283 i 7298–7313 prowadzą do dalszego przetwarzania i kompozycji. Alternatywa bez SSS w 7013–7025. To rekonstrukcja z łatki, nie pełne źródło grudniowego programu.

**Materiał.** Dalej ścieżki pod `shaders/r3/`.

- `ssfx_3dss_mask.vs:24–29`, `.ps:17–19` i `ssfx_3dss_border.s:5`, `.ps:15–39` domykają mikroszczelinę na podstawie sąsiadów i L_ambient. Taka poprawka brzegu nie tłumaczy szerokiego cienia.
- M2 `models_scope_reticle.s:1–33` wiąże s_prev_frame z $user$scene_final i pozycję z $user$upscaled_pos, wnętrze, brud, odbicie i stencil 254. M395 `models_scope_reticle.vs:18–35` dostarcza UV i osie. Nazwa s_prev_frame nie dowodzi opóźnienia o klatkę ani drugiej kamery.
- M395 `models_scope_reticle.ps:190–214,509–533,698–800,1001–1015,1039–1043` wykorzystuje precision_skew_frame, V_tangent, owc_anchor, m_hud_params.x i powiększenie. Współrzędne znaku, granicy i próbkowania sceny mogą się różnić. Funkcja fisheye nie dowodzi wygięcia całej sceny.
- Wiersze 955–999 rozdzielają mark_shadow, mark_shadow_blue i shadow_texture zależną od projekcji, flag oraz powiększenia. 247–284 daje pierwszeństwo rozmyciu, dalej 17 próbek RGB albo próbka pojedyncza. W `configs/mod_system_3dss_defaults.ltx:1–12` bazowe s3ds_chroma_power i s3ds_dirt_intensity są zerowe. Przy aktywnej fladze pozostaje składnik od FOV w PS:257–258. Niebieska warstwa PS:969–971,1081 ma osobną drogę.
- PS:576–622,665–688,1054–1118 uwzględnia trzy próbki kierunkowe odbicia, światło, kąt, winietę, kolejność znaku i cienia zależną od FFP i typu, połysk i brud. M395 `textures/wpn/scope_utility/reflection.dds` jest mapą sześcienną 256² na ścianę, inside.dds i dirt.dds mają 512², DXT5. To możliwe źródło powtarzalnego wzoru B05. Nie wykazano zgodności konkretnego piksela z teksturą.
- **Konflikt późnego znaku.** `scripts/z_3dss_scope_late.script:14–54,62–65` po warunkach widoku tworzy UI, następnie żąda późnego rysowania. Wygrywający M2 `s3ds_scope_late.h:26–29` zwraca jednak stale 0 z late_lane(). W PS:1142–1158 ta ścieżka nie odkłada znaku. Sprawdzić rzeczywiście załadowany wariant i cache.
- **Filtry całości.** W łatce 6984 wymagane ssfx_motionblur.y > 0, w L1187 i user.ltx:673 jest 0. L878,1225–1226 zgłasza włączone DOF i zerową siłę, user.ltx:710–711 ma inne liczby, MCM:4554–4561,6465 siły zerowe. `ssfx_weapons_dof.script:57–72,460–471` oraz `ssfx_001_mcm.script:36–51` mogą je zmienić. Nie da się wyprowadzić rozmycia z samej flagi.

## Źródła, pliki binarne i licencje

`meta.ini:4–14` przy M2, M27, M395, M620 i M650 zawiera wersje lub nazwy archiwów, miejscami odsyłacze. M520 nie ma własnego meta.ini. W M395 naliczono m.in. 62 .script, 373 .ltx, 17 .ps, 7 .vs, 22 .s, 13 .h, 2082 .ogf, 988 .dds, 323 .anm i 210 .omf. Samo występowanie zasobu nie oznacza użycia.

W Anomaly, overwrite i aktywnych modach znaleziono 46 luźnych .cpp, wszystkie w M2. 43 dotyczą SDK Streamline 2.11.1, pozostałe to FSR3Wrapper.cpp, NGXWrapper.cpp i r4_rendertarget_phase_ssfx.cpp. Dwie łatki z 27 XI, także MT. Zmiana player_hud.cpp w 7661–7684 dotyczy setashand. Brak pełnego składania macierzy HUD, pełnego xrGame i R4 oraz potwierdzonego przypisania łatki do kompilacji.

`Anomaly/bin/AnomalyDX11.exe` i kopia M2 `bin/Anomaly 1.5.3/AnomalyDX11.exe` mają SHA-256 `3214dde5f264f585eb299ea10e801cd95f6e47fbfe2464fa0f5ec036e274f0a0`. Warianty MT różnią się. W badanym zestawie nie odnaleziono luźnych xrGame.dll i xrRender_R4.dll mimo nazw z logu. W bin są m.in. nvngx_dlss.dll, sl.common.dll, sl.dlss.dll, sl.interposer.dll i sl.reflex.dll. Obecność nie dowodzi aktywnego DLSS.

M620 LICENSE:3 podaje CC0 1.0, M395 `scripts/z_3dss_lens_hider.script:6` CC BY-SA 4.0, `hidebone_sig550_foregrip.script:4` CC BY-NC-SA 3.0. SDK ma własne license.txt i 3rd-party-licenses.md. Nie ustalono wspólnej licencji dla HLSL, całej paczki i animacji. Wnioski służą do niezależnego porównania zachowania. Nie przeniesiono kodu ani zasobów.

## Uzupełnienie 16 grudnia 2026 · publiczny kod i warstwy ruchu

Odnaleziono [publiczne źródła X-Ray Monolith](https://github.com/themrdemonized/xray-monolith/tree/6082a14506f6f5459081165dd5744d2e3b3a75c3). W łatce M2 prefiks obiektu wejściowego player_hud.cpp zgadza się z wydaniem 2026.11.27. Odpowiedni fragment UpdateHudAdditional jest zgodny też z gałęziami dev i dev-mt z 13 grudnia. Dokładny commit lokalnej binarki pozostaje nieustalony.

Ustawienia M455 wymagają uwzględnienia zmian DLTX z M631. W `mod_system_pma.ltx` i `mod_system_pma_idle_aim.ltx` chód w ADS korzysta z walk.anm, spoczynek z idle_aim.anm. W lokalnym user.ltx włączono nieliniową bezwładność oraz kołysanie. [Raport z porównania źródeł i plików](11_RUCH_RAK_ADS.md) rozdziela ustawienia profilu, możliwe zmiany skryptowe i własną symulację OGSR. Nie przenoszono plików z instalacji.
