# Obrót modelu względem oka w PiP · próba #359

**W #357 można było obrócić widok razem z nieruchomymi rękami, a obliczenia podparcia nie wykrywały tego obrotu.** Dłonie miały to samo położenie względem oka przed obrotem i po nim. Gracz nadal widział model związany z kamerą. W #359 zmiana kierunku widoku obraca ręce wokół barku nawet przy zatrzymanej animacji nadgarstków. Do oceny w Romeo szczególnie przydatne są 230 → 255 → 290. Wrażenia z gry w #359 pozostają niesprawdzone.

### Skąd brała się różnica w #357

- Punkt odniesienia to `7f4319b0f46c393990daa066537d2a5485ff2c49`. W `ogsr_engine/xrGame/ImmersionMotion.cpp` UpdateWeapon dla HasPipModelBlend kończy się przy linii 641. Opisane w starszej części ARCHITECTURE.md sterowanie przez `g_immersion_aim_pivot` występuje dopiero dalej. Nie steruje tym wariantem PiP.
- W SolvePipHands oba nadgarstki trafiały do bieżącej bazy widoku. Dla punktu lokalnego p i kolejnych macierzy widoku V otrzymujemy każdorazowo V⁻¹ V p = p. Wtedy różnica środków i iloczyn wektorowy kierunków podparcia są zerowe. Poprzedni kierunek kamery służył wyłącznie do wykrycia gwałtownego skoku.
- Osobny Guidance nadal daje mały ruch. Dla 60 aktualizacji na sekundę, 0,45 rad/s przez 0,5 s i braku kroku w bok jego wkład poziomy ma wartość bezwzględną ok. 1,15 mm, a Bank wynosi zero. To obliczenie dla wejścia testowego. Wcześniejsze testy wymuszały m.in. obrót linii dłoni. Nie pokrywały obrotu kamery przy nieruchomej linii dłoni.
- Ocena gracza potwierdza problem z odczuciem ruchu. Bez dziennika z jego uruchomienia nie da się orzec, czy ten konkretny model przeszedł wszystkie warunki aktywacji.

## A03 · obręcz i tło poruszają się w różnym tempie

Między 230 a 255 górna krawędź obudowy idzie w prawo, w tym samym czasie dwa punkty tła przesuwają się w lewo. Od 255 do 290 obudowa wraca niemal do pozycji początkowej. Oba punkty tła wciąż wędrują w lewo. Dolna część modelu nie wszędzie podąża za górną o tę samą odległość. To lepsza próba separacji niż samo sprawdzanie położenia środka na końcu ruchu.

Przemieszczenia poziome w pikselach oryginalnego obrazu względem 230. Znak dodatni oznacza ruch w prawo.

| Klatka | Uchwyt przewodu przy murze | Słup po prawej | Dolny fragment modelu | Górna krawędź obudowy |
|---:|---:|---:|---:|---:|
| 230 | 0 | 0 | 0 | 0 |
| 240 | 2 | 3 | 8 | 2 |
| 245 | 1 | 1 | 22 | 23 |
| 250 | -2 | -6 | 46 | 54 |
| 255 | -9 | -17 | 52 | 56 |
| 260 | -20 | -32 | 52 | 54 |
| 270 | -43 | -64 | 32 | 21 |
| 280 | -62 | -89 | 20 | 8 |
| 290 | -79 | -111 | 17 | 2 |
| 300 | -96 | -131 | 11 | -3 |

Lokalnie dostępnych 480 JPG. Dodatkowy pomiar po zgłoszeniu dotyczącym #357 objął 176 unikatowych klatek w 960 × 540 (95–124, 160–204, 230–300, 419–448). Obejrzano pięć podglądów (95, 230, 250, 290, 419) i dla dziesięciu plików z tabeli powtórzono pomiar automatyczny na pikselach oryginału 3840 × 2160. Ręczne oględziny 1∶1 w tej dogrywce objęły 0 klatek. Materiał nie opuszczał komputera. Nagranie #357 nie było dostępne, jego pokrycie wszystkimi metodami wynosi 0.

Metoda to wyszukanie maksimum znormalizowanej korelacji jasności po odjęciu średniej. Prostokąty wzorca w klatce 230 w kolejności tabeli (x, y, szerokość, wysokość) w pełnej rozdzielczości wyniosły (1720,240,148,140), (2788,120,128,220), (1476,1628,316,236), (1752,632,292,112). W tych dziesięciu plikach współczynniki wyniosły od 0,902 do 1. Osobną próbę śledzenia drobnego występu w 960 × 540 odrzucono po przeskoku na inny detal przy 250. Na 419–448 wzorzec słupa z 230 dochodzi do brzegu pola poszukiwań, dlatego nie stosujemy tam jego przemieszczeń do oceny.

Pewność wysoka dla rozdzielenia ruchów 230–290, zależność mieszana. Różne przesunięcia tła wskazują, że nie można odjąć jednego przesunięcia całego obrazu. Pewność niska dla przyczyny. Z obrazu nie da się oddzielić obrotu, kroku, przechyłu czy animacji ani wnioskować o czasie reakcji myszy. Tabela nie jest tolerancją odbioru. Test rozstrzygający w OGSR wymaga odrębnych prób obrotu w miejscu i ruchu bocznego.

## Zmiana w silniku

1. CActorCameraManager::UpdateCamEffectors (`xrGame/ActorEffector.cpp:409–418`) zapisuje kierunki HUD. W `ActorEffector.h:22` hud_camera_Matrix przekazuje je do macierzy. CActor::UpdateCL (`Actor.cpp:936–949`) przekazuje ją do player_hud::update. Ścieżki w tym rozdziale są względem `ogsr_engine/`.
2. W `xrGame/player_hud.cpp:998–1082` apply_pip_hands szuka w animowanym szkielecie prawej ręki kolejno r_upperarm, bip01_r_upperarm, r_clavicle, bip01_r_clavicle. Dla połączonego modelu uwzględnia też jego macierz przyczepienia. Pierwszą znalezioną prawidłową pozycję sprawdza jeszcze Shoulder::Usable. Przy brakującym lub niewiarygodnym punkcie obowiązuje zastępczy punkt w bazie widoku (0,15, −0,14, −0,10). To własne założenie testowe. Sprawdzać osobno położenie punktu dla różnych modeli.
3. `xrGame/ImmersionMotion.cpp:1094–1197` przelicza poprzedni kierunek HUD na bieżące osie. `Include/romeo_hands.h:52–99` prowadzi osobny stan kąta i prędkości ramienia. Rozwiązanie z tłumieniem krytycznym korzysta z czasu klatki i masy przekazanej do dotychczasowego układu dłoni. Założenia próby obejmują częstość 36 rad/s przy masie 3,5, udział zmiany kierunku 0,78 i miękkie ograniczenie ustalonego wychylenia do 0,042 rad przy skali 1. Nie zmieniano obsługi myszy. Po przerwie, skoku kierunku, zmianie modelu lub liczby podpór odtwarzamy stan bez starego impulsu.
4. Najpierw przeliczamy ruch przy nadgarstkach, następnie obrót wokół barku. Obie ręce i przyczepiony model zachowują wspólną sztywną transformację. Oś obrotu przechodzi przez wybrany punkt. To rozwiązanie pierwszoosobowe, bez wymuszania pozycji na szkielecie postaci z trzeciej osoby i bez niezależnej kinematyki łokci. Stan ramienia jest rozszerzeniem OGSR, nie potwierdzono go w źródłach Romeo.
5. Końcowy przebieg `player_hud.cpp:1390–1405` stosuje wynik przed aktualizacją przedmiotu. calc_transform (:1660) składa przyczepienie. attachable_hud_item::render (:367–371) przekazuje tę macierz do renderera. Zachowano znacznik transformacji, przejścia, ruch przy biodrze, konfiguracje, shadery i kod PiP. Inna poza może pośrednio zmienić obraz soczewki, zwłaszcza przy aktywnym powiązaniu osi w forku. Sprawdzić również zasłanianie sceny na brzegu szkła.

## Próby i kryteria odbioru

W MSVC test `tests/test_romeo_ads.cpp:369` ViewTurnWithFrozenWristAnimation utrzymuje stałe nadgarstki, bez chodu i innych pobudzeń. Wynik starej warstwy podparcia dla takiego ruchu pozostaje neutralny. W nowej próbie sam zawias w ciągu 30 klatek po 1/60 s przy obrocie 0,45 rad/s i masie 3,5 wychyla model o ok. 1,04°. Punkt testowy na osi, 0,18 przed okiem, przesuwa się o ok. 5,07 mm w bok przy punkcie zastępczym. To nie jest pomiar przesunięcia w grze. Zewnętrzny wkład Guidance i ruch animacji wyizolowano. Kolejne testy sprawdzają pion, ruch po przekątnej, zachowanie odległości po złożeniu obrotów, nawrót, zatrzymanie, zmianę masy, różne czasy klatki, pauzę, skok kamery i ograniczenie wychylenia.

Dla tej samej próby z nawrotem w 0,5 s i zatrzymaniem w 0,75 s niezależne przeliczenie w podwójnej precyzji dało poniższy przebieg. Czas odmierzamy od początku ruchu. Kolumna Guidance X to osobny wkład przy dodatniej prędkości wejściowej na początku próby. Przesunięcie w ostatniej kolumnie obejmuje wyłącznie zawias.

| Czas [s] | Guidance X [mm] | Kąt poziomy zawiasu [°] | Przesunięcie punktu testowego [mm] |
|---:|---:|---:|---:|
| 0,5 | 1,1465 | -1,0434 | -5,0736 |
| 0,5167 | 0,8447 | -0,4454 | -2,1722 |
| 0,5333 | 0,5681 | 0,0377 | 0,1845 |
| 0,55 | 0,3145 | 0,388 | 1,8995 |
| 0,6 | -0,2232 | 0,8837 | 4,3363 |
| 0,75 | -0,774 | 1,0419 | 5,1164 |
| 0,8 | -0,508 | 0,3274 | 1,6025 |
| 0,85 | -0,3069 | 0,0798 | 0,39 |
| 1 | 0 | 0,0007 | 0,0035 |

Dodatkowo w niezależnym przeliczeniu samego równania sprawdzono 120 kombinacji (5 mas, 6 kierunków z różnymi prędkościami, 30/60/120/144 aktualizacji na sekundę). Utrzymywano wymuszenie przez pół sekundy, przeciwne przez pół sekundy, a następnie zerowe przez sekundę. W tych próbach nie stwierdzono ponownego wzrostu wartości bezwzględnej wychylenia po zatrzymaniu. Zmiana znaku przy nawrocie następowała po najwyżej 0,067 s. Liczby opisują model matematyczny bez opóźnień wejścia, animacji, renderowania i prezentacji.

### Odbiór w grze i diagnostyka

- Uruchomić [próbę obrotu bez chodu](../../tools/immersion_test/scenarios/romeo_pip_joint.imr) na dwóch oddzielnych instalacjach testowych z tym samym zapisem i modelem, dwukrotnie na #357 dla ustalenia powtarzalności, następnie na #359. Utrzymać rozdzielczość, pole widzenia, skalowanie, generowanie klatek i czułość. W scenariuszu jest 10 znaczników i 12,8 s ruchu i postojów poza przygotowaniem. Sprawdzono składnię, parę naciśnięcie–zwolnienie i zerowe sumy zadanych przesunięć w obu osiach.
- Porównać hip_before z hip_after, następnie pan, reverse, stop, tilt i diagonal. Na obrazie zmierzyć osobno położenia obręczy, dolnej części modelu i dwóch punktów tła. W CSV sprawdzić `wpn_yaw.out` i `wpn_pitch.out`. To składowe animacji. Do weryfikacji końcowej macierzy użyć wpisu `[romeo_final]`. Sprawdzić, czy ruch jest czytelny, czy po nawrocie model przechodzi na drugą stronę, czy na postoju zanika wkład zawiasu i czy nie ma rozciągania dłoni. Ruch boczny sprawdzić osobno scenariuszem [romeo_pip_hands.imr](../../tools/immersion_test/scenarios/romeo_pip_hands.imr).
- Scenariusz włącza `g_pip_aim_path_log 1` i na końcu przywraca 0. Podczas ręcznego testu wyłączyć rejestrację przez `g_pip_aim_path_log 0` po krótkim obrocie i zatrzymaniu. W trybie diagnostycznym powstaje kilka wierszy na klatkę. Przy ocenie płynności rejestrację wyłączyć.
- `[romeo_inactive]` pokazuje warunki, które nie dopuściły do animacji. `[romeo_hands]` opisuje nadgarstki. W `[romeo_joint]` wartość `bone=1` oznacza prawidłowy punkt ze szkieletu, a `bone=0` punkt zastępczy. Pole swing podaje dwa kąty w radianach, wrist_mm zmianę położenia prawego nadgarstka od samego zawiasu. `[romeo_final]` podaje oś przedmiotu w układzie HUD po przyczepieniu, stan animacji, znacznik transformacji i przejęcie przez skrypt. Porównywać wpisy o tym samym numerze frame.
- Jeśli `active=0`, sprawdzić warunki w `HudItem.cpp:929–936`. Dla `active=1` i `tagged=0` sprawdzić pominięcie UpdateWeapon lub przejęcie rąk przez skrypt. Gdy swing zmienia się, a oś końcowa nie, porównać przyczepienie modelu i animację. Przy zerowej skali sprawdzić ustawienia, fazę przejścia i przejęcie kursora przez interfejs.
- W tej sesji nie było odrębnej instalacji testowej OGSR. Nie wykonano powtórek w grze, pomiaru opóźnienia, kosztu klatki ani oceny odczuć. Nie zmieniano profilu Romeo ani instalacji gracza.

## Budowanie i kontrola paczki

[OGSR-2de2525f-359.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49878013921/artifacts/17036264497) · [Actions #359](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49878013921) · `2de2525f5ecba3a2f96b77e12df6fd6ea7fed477`.

[Próba #358](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49873836435) (`02d4fef472b7afcff77a4c1bc483551939a3bbbb`) przeszła oba zadania x64 i 88/88 testów. W opisie commita zabrakło znacznika `[romeo-pip]`, więc workflow utworzył tylko archiwa 7z. Nie pobierano ich. W #359 dodano próbę w grze oraz test obrotu po przekątnej. Porównanie drzew Git potwierdziło identyczność katalogów ogsr_engine, Game i .github w obu próbach. Obiekt ogsr_engine ma SHA `cfa8b6fff14b211e92f93b568aeffb6ed1e85b15`.

W #359 na Windows 2022 przeszło 89/89 testów MSVC, w tym 29 z grupy Romeo. FXC skompilował 3/3 shadery `ps_5_0`. Zastosowano procedurę z [poprzedniej próby](11_RUCH_RAK_ADS.md) i `.github/workflows/push.yml`, w tym `tests\run_tests.cmd` oraz po Update Components i Setup MSBuild polecenie

```cmd
msbuild Engine.sln /t:Rebuild /p:Configuration=Release /p:Platform=x64
```

Dla CONFIGURATION_GA=Release wynik to 0 błędów i 238 ostrzeżeń. Dla ReleaseTracyProfiler wynik to 0 błędów i 236 ostrzeżeń. FXC zgłosił 56 ostrzeżeń. Po pominięciu numerów linii i czasu zestawy ostrzeżeń są takie jak w #357.

**Pobrany ZIP Release ma 43977316 bajtów i SHA-256 `c0608948c63587ebd452dcd5431672aa799c70982e9782a014e7614530ab7fc8`.** Sprawdzono numer zadania, gałąź, SHA, ścieżki, sumy SHA-256 ośmiu plików, CRC oraz zgodność shaderów z Git po ujednoliceniu końców linii. W EXE odszukano teksty trzech nowych komunikatów diagnostycznych. To potwierdza ich obecność w pliku. Warunki wykonania pozostają do sprawdzenia w grze.

| Ścieżka w paczce | Względem #357 | SHA-256 |
|---|---|---|
| `bin_x64/xrEngine.exe` | zmieniony | `183735f629a6c8aed0bde7a3eacd87f76fab2ac556b25c7adef602f631cf235b` |
| `bin_x64/nvngx_dlss.dll` | bez zmian | `be6e434a94ca32499515eb62ca0e6c274526055d568d0426e4c652dcdfb6ee6e` |
| `bin_x64/OpenAL32.dll` | bez zmian | `c5b7aa0c5237c4d202f798fe7825f59af5bb4b9a1ac1e654e7011908843fbb83` |
| `bin_x64/dbghelp.dll` | bez zmian | `3ce12537291b46af6914ea6865f176d9528cd7707c752fca8be96ad2a7562220` |
| `gamedata/shaders/r3/3dss_reticle.ps` | bez zmian | `30774e703836779ce3136801d4dc458a0e9e677e4ea7ac1f81fbb44de8568926` |
| `gamedata/shaders/r3/3dss_reticle_pso.ps` | bez zmian | `56614e4baf2f6576e23fc0d3fdc627dfd90d04b82289f7ba3c6622315c5bdf57` |
| `gamedata/shaders/r3/3dss_reticle_susat.ps` | bez zmian | `bbaeb853a9b93c2145fced45cd7b7773d4134aa427f9bbd9dd9f262d84e738d0` |
| `gamedata/shaders/r3/pip_romeo.h` | bez zmian | `50750e2a557185ac9345347e246bc49e8d9abd114b04e5943fe4ea36c41c3e50` |

Na instalacji zgodnej z #357 przy zamkniętej grze zachować poprzedni `bin_x64/xrEngine.exe` poza katalogiem gry i wymienić tylko ten plik. Aby cofnąć próbę, zamknąć grę i przywrócić kopię lub ten sam plik z [#357](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49866788829/artifacts/17033996250). Paczki nie rozpakowywano do instalacji.
