# A03 · Prowadzenie modelu podczas ADS w PiP

## Co zmienia wersja #362

W #360 ruch obu barków zlewał się w jedno przesunięcie, które prawie przez cały czas dochodziło do granicy. Teraz każdy bark wpływa na swoją stronę, a środek obrotu leży między dłońmi. Nawet przy nieruchomym szkielecie ruch widoku może przesuwać tył modelu względem oka. W jednym uruchomieniu można porównać obie wersje ruchu. Na nagraniu Romeo warto śledzić górny brzeg obudowy w JPG 230, 255 i 290.

[OGSR-1a62e697-362.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49896199277/artifacts/17047630425) · [Actions #362](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49896199277) · `1a62e697ba79cc236d8743148418b527b2755789`

**Stan weryfikacji 17 grudnia 2026.** Różnicę widać w obliczeniach. Nadal trzeba sprawdzić obraz w grze, szczególnie powolne ruchy, nagłe zatrzymanie i zmianę kierunku. Najnowszy sprawdzony dziennik wskazuje wersję 3.364. [Kod tej kompilacji](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/20f692fa556e66628b421d5d14bd3357f4667d18/ogsr_engine/xrGame/ImmersionMotion.cpp) pochodzi z gałęzi `scope-axis-redone` i nie zawiera `SolvePipHands` ani `g_pip_romeo_support`. Ten dziennik nie weryfikuje #362.

## Co pokazał dziennik #360

- Układ odczytał parę kości `bip01_r_upperarm` i `bip01_l_upperarm` w 2111 z 2111 zapisów. W 71 okresowych odczytach były dwa nadgarstki, rozstaw 0,2717 w jednostkach HUD i `nativeWalk=0`. Zarejestrowano masę 3,008. Samo zero nie przesądza, czy gracz się poruszał.
- W 2034 zapisach końcowej osi ścieżka była aktywna i oznaczona, bez przejęcia przez skrypt. Dla 1937 wspólnych próbek pełnego udziału (1355–1804, 1912–2737, 2809–3469) mediana kąta między osią bazy ramion i kierunkiem widoku wynosiła około 0,58°, maksimum 2,41°. Są to klatki silnika z trzech wejść w ADS.
- #360 obracał całą bazę wokół prawego barku. Oba barki zasilały wspólny wektor w proporcji 70/30 względem próbki z początku wejścia. Po przemnożeniu przez 0,20 kod ograniczał długość do 7 mm. W 1926 z 1937 próbek długość wektora po wygładzeniu przekraczała 6,95 mm. Zmiana kierunku wektora nadal była możliwa. Brak zapisu obu surowych punktów uniemożliwia odtworzenie konkretnej przyczyny nasycenia.
- Dziennik #360 potwierdzał obrót przedmiotu. Brakowało środka szkła po złożeniu transformacji. Taka sama zmiana kąta może przesuwać obudowę bardzo różnie zależnie od położenia osi obrotu.

## Źródła i wybór mechaniki

Sprawdzone pliki X-Ray Monolith z rewizji `6082a14506f6f5459081165dd5744d2e3b3a75c3` (2026.11.27) oraz lokalne dane profilu Romeo. Identyfikator pliku player_hud.cpp ma zgodny prefiks w lokalnej łatce. Dokładna rewizja lokalnego programu z 13 grudnia pozostaje nieznana.

1. [Actor.cpp](https://github.com/themrdemonized/xray-monolith/blob/6082a14506f6f5459081165dd5744d2e3b3a75c3/src/xrGame/Actor.cpp#L1289-L1294) przekazuje macierz kamery HUD. [ActorCameras.cpp](https://github.com/themrdemonized/xray-monolith/blob/6082a14506f6f5459081165dd5744d2e3b3a75c3/src/xrGame/ActorCameras.cpp#L675-L688) liczy prędkości z kolejnych kątów kamery pierwszoosobowej. Dodatni zwrot oznacza w lewo i w górę.
2. [CWeapon::UpdateHudAdditional](https://github.com/themrdemonized/xray-monolith/blob/6082a14506f6f5459081165dd5744d2e3b3a75c3/src/xrGame/Weapon.cpp#L2884-L3183) dodaje ruch boczny i nieliniowe przesunięcie lokalne. [Wartości domyślne](https://github.com/themrdemonized/xray-monolith/blob/6082a14506f6f5459081165dd5744d2e3b3a75c3/src/xrGame/HudItem.h#L16-L25) i [odczyt konfiguracji](https://github.com/themrdemonized/xray-monolith/blob/6082a14506f6f5459081165dd5744d2e3b3a75c3/src/xrGame/player_hud.cpp#L530-L575) uzupełniają ustawienia przedmiotu. Próg 7 rad/s dotyczy rozpoczęcia dodatkowego przechyłu przy obrocie. Próg lokalnego przesunięcia w ADS wynosi w profilu 0.
3. [NeedBlendAnm](https://github.com/themrdemonized/xray-monolith/blob/6082a14506f6f5459081165dd5744d2e3b3a75c3/src/xrGame/Weapon.cpp#L1446-L1458) pozwala na warstwy w ADS przy `rsAimSway`, również przy wyłączonym `blend_move_anims`. [Wybór warstw](https://github.com/themrdemonized/xray-monolith/blob/6082a14506f6f5459081165dd5744d2e3b3a75c3/src/xrGame/player_hud.cpp#L1774-L1810) uruchamia `eAimIdle` i dodatkowo ruch przy chodzeniu. W OGSR analogiczny warunek w [Weapon.cpp](../../ogsr_engine/xrGame/Weapon.cpp#L867-L876) był zakomentowany, a lista warstw nie zawierała odpowiednika `eAimIdle`. Pozostawiono wspólny wybór OGSR bez zmian, żeby nie ruszyć biodra i innych trybów.
4. [Korekta ramion w Monolith](https://github.com/themrdemonized/xray-monolith/blob/6082a14506f6f5459081165dd5744d2e3b3a75c3/src/xrGame/player_hud.cpp#L1176-L1215) może dopasować łokcie do zadanej pozycji dłoni. W pliku użytkownika Romeo jest `hud_ik_compensation 0`, `weapon_sway on`, `blend_move_anims off` i `g_use_non_linear_inertia 1`. Stan po wszystkich skryptach podczas nagrania pozostaje nieznany. Nie znaleziono potwierdzenia, że Romeo wylicza wynik z symulacji masy na stawie barkowym.
5. W profilu `defines.ltx` (M455) ustala parametry ruchu bocznego. `mod_system_pma.ltx` i `mod_system_pma_idle_aim.ltx` (M631) wybierają `walk.anm` dla obu postaw w ruchu i `idle_aim.anm` dla spoczynku. Odczyt kanałów dał okresy około 0,958 s (23 klatki, 30 Hz, mnożnik 0,8) i 8 s (120 klatek, 30 Hz, mnożnik 0,5). Druga warstwa ma zerową translację. Uwzględniono wagi 0,4 oraz 0,2. Skrypty `liz_inertia_expanded` i `clikrad_lean` mają ograniczenia w czasie zoomu. Nie dodano kolejnego losowego kołysania.

Własne funkcje okresowe przybliżają wybrane składowe. Zachowanie łokci, cała sekwencja kluczy i indywidualne nadpisania innych modeli nie zostały odtworzone. Do repozytorium nie wgrano materiałów Romeo.

## Przebieg w OGSR

1. [HudItem.cpp](../../ogsr_engine/xrGame/HudItem.cpp) podaje przechył aktualnej pozy. [UpdateWeapon](../../ogsr_engine/xrGame/ImmersionMotion.cpp#L572) pobiera obrót FirstEye i ruch aktora raz na klatkę. [Guidance](../../ogsr_engine/Include/romeo_guidance.h) odtwarza lokalne wychylenie, szybsze odwrócenie kierunku, nieliniowy powrót i kompensację przechyłu. Przesunięcie poziome ma współczynnik 0,015, pionowe 0,010 i 0,005. Krok w bok ma czas 0,35 s, zmianę wysokości 0,0023 oraz obrót wokół Y i Z.
2. [apply_pip_hands](../../ogsr_engine/xrGame/player_hud.cpp#L998-L1063) po animacji odczytuje kości dłoni obu szkieletów HUD. Współrzędne wyrażamy w układzie oka. Oś X biegnie w prawo, Y do góry, Z w głąb kadru. Punkt odniesienia to prawa dłoń plus 42% wektora do lewej. Przy jednym kontakcie pozostaje prawa dłoń lub jej punkt zastępczy.
3. [SolvePipHands](../../ogsr_engine/xrGame/ImmersionMotion.cpp#L1148) uruchamia warstwy spoczynku i kroku, każdą z narastaniem 0,4 s. Aktywna warstwa chodu OGSR wyłącza dokładanie syntetycznego kroku. Po ustaleniu ADS obie strony szkieletu aktora mają osobno aktualizowane położenie spoczynkowe ze stałą czasu 0,105 s. Pierwsza próbka wyznacza zero. Brak prawidłowej pary wyłącza wpływ barków.
4. [Rig](../../ogsr_engine/Include/romeo_hands.h) jest rozszerzeniem OGSR. Wspólne wychylenie punktów przesuwa środek. Iloczyn wektorowy odcinka między nadgarstkami i różnicy ruchu barków daje kierunek obrotu. Osobno prędkość obrotu widoku pobudza ten ruch, nawet przy stałym szkielecie. Poziomy ruch widoku zmienia głównie obrót wokół Y, pionowy wokół X. Przechył wokół Z pochodzi też z ruchu bocznego, układu dłoni i animacji. Jeden sztywny ruch zachowuje rozstaw dłoni. Nie ma zapisu do kości aktora ani osobnego rozwiązywania łokci.
5. Tłumienie krytyczne używa częstości 52 i 42 rad/s dzielonych przez pierwiastek ze stosunku masy do 3,5. Większa masa zwiększa też pobudzenie obrotu. Stałe, udział barków 18%, miękkie ograniczenie i położenie punktu obrotu to wybory projektowe OGSR. Wejście kamery pozostaje bez dodatkowego filtra. Odczucie prowadzenia przy istniejącym sprzężeniu osi PiP wymaga próby w grze.
6. Wynik trafia do obu macierzy rąk i znacznika ruchu przed przyczepieniem przedmiotu. [SkeletonX.cpp](../../ogsr_engine/Layers/xrRender/SkeletonX.cpp#L1275-L1292) rejestruje środek i normalną aktywnego szkła po przejściu do układu widoku HUD. Zachowano tor wejścia i wyjścia, zdarzenia animacji, mechanikę przy biodrze, renderowanie PiP i shadery.

## Próba liczbowa przed przekazaniem wersji

Przeliczono w pamięci 1934 sąsiednie pary próbek z trzech ciągłych odcinków pełnego ADS w #360. Każdy odcinek zaczynał od stanu zerowego. Z kierunku widoku wzięto ujemny azymut po usunięciu skoku ±π i kąt wzniesienia. Różnice podzielono przez odstępy czasu z dziennika (15–26 ms). Tak otrzymany sygnał zawiera także ruch kamery wynikający z animacji. Jest przybliżeniem wejścia FirstEye.

Porównanie izoluje obrót widoku. Użyto niezależnego przeliczenia równań z nagłówków, masy 3,008 i rozstawu 0,2717 z logu. Założono nieruchome barki, rozstaw dłoni wzdłuż Z, położenie prawej dłoni na Z = 0,23 i punkt obserwowany na Z = 0,10. W obu wariantach pominięto warstwy animacji i zdarzenia. Wartości dotyczą odległości od położenia neutralnego w płaszczyźnie XY w milimetrach układu HUD.

| Wariant w obliczeniu | Mediana | 95. percentyl | Maksimum |
| --- | ---: | ---: | ---: |
| Lokalne przesunięcie Romeo | 0,34 | 2,29 | 3,81 |
| Lokalny ruch z obrotem wokół dłoni | 1,86 | 12,93 | 18,71 |

W klatkach silnika 2998 i 3027 składowa X z podparciem zmienia się z około −18,54 do +16,85 mm. W 1742–1761 po ustaniu ruchu obliczony wkład jest praktycznie zerowy. Przy przesunięciu testowego punktu na Z = 0,20 mediana z podparciem spada do 1,23 mm, a 95. percentyl do 8,55 mm. Geometria ma duże znaczenie. Nie da się na tej podstawie wyliczyć faktycznej poprawy w pikselach względem #360 ani potwierdzić zgodności z Romeo.

## Próba rozstrzygająca

- W tej samej scenie zachować model, pole widzenia, rozdzielczość, konfigurację PiP i ustawienia renderera. Nagrać HUD i tło. Scenariusz [romeo_pip_body.imr](../../tools/immersion_test/scenarios/romeo_pip_body.imr) zawiera bezruch, krok boczny, powolny ruch, obrót, zmianę kierunku, ruch pionowy i powrót do biodra. W sekcjach `reference_pan` i `wrist_pan` powtarza ten sam sygnał odpowiednio z `g_pip_romeo_support 0` i `1`. Faza spoczynku może się różnić. Wartość domyślna to 1.
- Przy `g_pip_aim_path_log 1` połączyć po `frame` prędkość i rozkład ruchu z `[romeo_root]`, wkłady obu barków i punkt obrotu z `[romeo_contacts]`, oś przedmiotu z `[romeo_final]` i środek szkła z `[romeo_lens]`. Ostatni zapis wymaga rejestracji szkła w aktywnej ścieżce okularu i skali powyżej 1,001. Jego brak nie oznacza zerowego ruchu. Po pomiarze wyłączyć rejestrację.
- Dla obrazu śledzić na ekranie środek i górny brzeg obudowy, niezależnie dwa punkty tła. Porównać zwrot ruchu, chwilę maksimum i powrót jak w A03 (230 → 255 → 290). Nie przenosić liczby pikseli między różnymi powiększeniami. Sprawdzić możliwe nadmierne zaciemnienie przy szybkim obrocie. W tej iteracji wykorzystano wcześniejsze pomiary JPG. Nowych pomiarów, podglądów i oględzin JPG 1:1 było po 0.
- Przy zmianie `bend` bez zmiany położenia szkła sprawdzić kolejność przyczepienia i rejestracji szkła. Przy ruchu szkła bez ruchu obudowy na obrazie sprawdzić projekcję i końcową kompozycję. Przy stałym widoku i kroku powinny być widoczne odrębne wkłady obu stron, o ile porusza się szkielet. Po zatrzymaniu nie powinno być stałego docisku do granicy. Porównać też ruch po wyjściu do biodra.
- Osobno ocenić sterowanie podczas zatrzymania i nawrotu z zapisem wejścia. Ten test nadal jest do wykonania. Przełącznik 0 wyłącza wkład barków i wymuszenie kątowe, pozostawia lokalną reakcję widoku, krok, spoczynek oraz zdarzenia. Nie przywraca kodu #360.

## Kompilacja, kontrola paczki i wycofanie

Oba zadania MSBuild x64 zakończyły się powodzeniem. Release zgłosił 238 ostrzeżeń, ReleaseTracyProfiler 236, trzy kompilacje FXC łącznie 56. Listy po pominięciu numerów linii odpowiadają #360. Przeszły 83 z 83 testów, w tym 23 Romeo. Zestaw jest mniejszy po zastąpieniu testów usuniętego układu WorldArms. Nie wykonano scenariusza w grze.

ZIP ma 44 003 046 bajtów. SHA-256 `f411f09493ce6623a5ccfd4710f68fb3b3e737ff4af584a690b01ba4fdc45c72`. Sprawdzono gałąź, SHA, osiem ścieżek, sumy plików, CRC i zgodność shaderów ze źródłami. Pobrano wyłącznie archiwum. Bez instalacji i publikowania wydania.

Względem paczki #360 zmienił się tylko `bin_x64/xrEngine.exe`. W sprawdzonej instalacji 17 grudnia cztery pliki różniły się bajtowo od #362. Dla spójnej próby zachować kopię całej poniższej czwórki, użyć odpowiadających plików z #362, a po próbie przywrócić razem cztery oryginały.

- `bin_x64/xrEngine.exe`
- `gamedata/shaders/r3/3dss_reticle.ps`
- `gamedata/shaders/r3/3dss_reticle_pso.ps`
- `gamedata/shaders/r3/3dss_reticle_susat.ps`

Pozostałe cztery pliki odpowiadały paczce. Stan instalacji może się zmienić po kolejnej aktualizacji.
