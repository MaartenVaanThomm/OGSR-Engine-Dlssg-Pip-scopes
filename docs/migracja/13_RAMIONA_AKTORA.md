# Ramiona aktora i niezależna orientacja rąk w PiP

**Dziennik #359 wykluczył wyłączenie animacji w pięciu zarejestrowanych wejściach w ADS.** Model zmieniał orientację, ale podstawę rąk nadal wyznaczało oko. Poprzedni zawias korzystał z barku na modelu HUD, który obracał się z kamerą. W tej próbie ręce zachowują własną orientację w świecie gry. Ruch obu barków postaci może zmienić ich położenie także przy nieruchomym widoku.

## A03 · dowód i zakres zmiany

Dla wersji 3.359 i `wpn_lr300_m1` sprawdzono 1470 wpisów romeo_joint, 1332 wpisy romeo_final i 50 próbek nadgarstków. We wszystkich parach z końcową macierzą było `active=1 tagged=1 script=0`. W próbkach dłoni obie kości były dostępne. Wartość `bone=1` odnosiła się do ramienia lub obojczyka modelu HUD. Nie potwierdzała kontaktu ze szkieletem aktora.

W 1156 klatkach ze skalą zapisaną jako 1,000 mediana wychylenia starego zawiasu wyniosła ok. 0,43°, a mediana przemieszczenia prawego nadgarstka od zawiasu ok. 3,00 mm. W 2725 i 2752 składowa pozioma końcowej osi modelu wyniosła odpowiednio ok. +2,35° i −2,31°. W 2852–2861 poziome wychylenie zawiasu zmalało co do wartości bezwzględnej z 1,059° do 0,008° w ok. 154 ms. Bez zapisu wejścia nie wiemy, kiedy gracz zatrzymał mysz. To przebieg stanu animacji. Nie mierzy odczuwalnej zwłoki ani położenia pikseli na ekranie.

Wzorzec do porównania pozostaje ten sam. W Romeo na 230 → 255 → 290 górna krawędź obudowy zmienia położenie o 0 → +56 → +2 piksele, podczas gdy oba śledzone punkty tła dalej wędrują w lewo. [Wcześniejszy pomiar i ograniczenia](12_SEPARACJA_HUD.md). Brak nowego materiału wizualnego w tym etapie, dodatkowe pokrycie metodą automatyczną, podglądami i oględzinami 1∶1 wynosi po 0 klatek. Zastosowany mechanizm jest projektem OGSR. Nie przypisujemy go silnikowi Romeo.

## Co wyznacza pozycję i orientację

Ścieżki względem `ogsr_engine/`.

1. `xrGame/Actor.cpp` w CActor::UpdateCL oblicza kości aktora (:838) przed przekazaniem macierzy HUD do player_hud::update (:936–949). `xrGame/HudItem.cpp` zachowuje tę macierz przy wejściu do UpdateHudAdditional i przekazuje ją do UpdateWeapon. Nie zmieniono kamery, sterowania ani animacji postaci w świecie.
2. `xrGame/ImmersionMotion.cpp` w ReadActorArms pobiera parę punktów z Visual() aktora. Przelicza je przez XFORM() do przestrzeni świata z początkiem przesuniętym do kamery. Sprawdza poprawność współrzędnych, rozstaw i odległość. Nie wywołuje dodatkowo CalculateBones. Odrzucenie wszystkich par pozostawia zastępczy punkt podparcia. Nie należy wtedy przypisywać ruchu modelowi ciała.
3. `Include/romeo_guidance.h` w WorldArms przechowuje trzy osie w świecie i prędkość kątową. Kierunek widoku wyznacza cel dla ramion. W kolejnej klatce obracamy zachowaną bazę rąk. Uwzględniamy masę, zwiększamy siłę powrotu przy większym błędzie i ograniczamy rozjazd osi do 0,042 rad przy skali 1. Przy przerwie, skoku kierunku, zmianie przedmiotu lub ponownym wejściu odtwarzamy stan. Nie dodano filtru wejścia myszy.
4. Pozycja bazuje na prawym barku. Obie strony uczestniczą w przeniesieniu zmian pozycji względem początkowej pozy. Wagi 70% i 30%, udział 20%, limit 7 mm i dynamika obrotu są założeniami tej próby. Punkt zawieszenia jest podatny. Jest to powiązanie ze szkieletem postaci, bez osobnego rozwiązywania kątów w stawach łokciowych i bez zmiany animacji źródłowych.
5. UpdateWeapon wyodrębnia lokalną pozę HUD przez odwrócenie początkowej macierzy widoku. Składa ją z nową bazą ramion przed dołączeniem dłoni i przedmiotu. Wspólna transformacja jest uwzględniona w znaczniku ruchu. Z poprzedniej warstwy Guidance został krok w bok. Usunięto przesuwanie od prędkości widoku, dodatkowy przechył od szybkiego obrotu oraz późniejszy zawias Shoulder z #359.
6. `xrGame/player_hud.cpp` w apply_pip_hands nadal odczytuje animowane nadgarstki. SolvePipHands oblicza ich dodatkowy ruch w nowej bazie rąk, dzięki czemu nie liczy zmiany orientacji drugi raz. Przy przejęciu rąk przez skrypt pomija nową bazę. Zachowano mechanizmy przy biodrze, przejścia, shadery, ustawienia gry i renderer PiP. Inna poza może zmienić widok przez szkło.

## Pomiary kontrolne

Test WorldArmsSameEyeDifferentBody przesuwa obie podpory o 25 mm przy nieruchomym widoku. Po pół sekundy w 60 aktualizacjach na sekundę przesunięcie podstawy rąk wynosi ok. 5 mm. WorldArmsOwnOrientation obraca samo oko o 0,015 rad. W pierwszej klatce ruch osi rąk jest mniejszy niż ruch oka. Oddzielne testy obejmują udział lewego barku, zachowanie odległości dłoni, zmianę masy, nawrót, zatrzymanie, obrót wokół trzech osi, przejście przez granicę azymutu, częściową wagę, niepełny szkielet, pauzę i skok kamery.

Poniższe wartości pochodzą z niezależnego przeliczenia równań obu wersji dla pojedynczej osi w podwójnej precyzji. Ruch trwa pół sekundy, masa w teście wynosi 3,5, krok 1/60 s. Porównujemy tylko kąt względem oka, przy nieruchomych podporach w układzie oka. Pominięto przesunięcie od starego Guidance i lokalne warstwy animacji. Liczby nie są pomiarami gry.

| Prędkość widoku [rad/s] | Zawias #359 [°] | Nowa baza rąk [°] |
|---:|---:|---:|
| 0,05 | 0,124 | 0,2659 |
| 0,15 | 0,3695 | 0,7439 |
| 0,45 | 1,0434 | 1,6831 |
| 0,9 | 1,7565 | 2,4064 |
| 4 | 2,4052 | 2,4064 |

Największa względna różnica występuje przy powolnym obrocie. Przy szybkich obrotach ograniczenie pozostaje zbliżone. W dodatkowym przeliczeniu 120 kombinacji sześciu prędkości, pięciu mas i 30/60/120/144 aktualizacji na sekundę po pół sekundy zmieniano kierunek, po kolejnych 0,5 s zatrzymywano ruch. W tych próbach znak kąta zmienił się w ciągu maksymalnie 100 ms od nawrotu. Po zatrzymaniu nie zaobserwowano ponownego wzrostu amplitudy w próbkach. Nie przesądza to o odczuciu sterowania.

## Odbiór w grze

- [Scenariusz romeo_pip_body.imr](../../tools/immersion_test/scenarios/romeo_pip_body.imr) ma 13 znaczników i 18,3 s poza przygotowaniem. Sprawdzono składnię, pary naciśnięć i zwolnień oraz zerowe sumy zadanych przesunięć w obu osiach. Na oddzielnych kopiach testowych zachować ten sam zapis, model, rozdzielczość, pole widzenia, limit, skalowanie, generowanie klatek i czułość. Wykonać dwie próby #359 dla kontroli powtarzalności i nową próbę. W obu wersjach użyć identycznego scenariusza.
- Porównać hip_before i hip_after, wejście i wyjście, kroki bez obracania widoku, micro_pan, pan, reverse i stop. Obserwować tło, obręcz i dolną część modelu. Sprawdzić ciągłość przy zmianie pozycji postaci, zasłanianie sceny w szkle, nawrót i powrót do spoczynku. Osobno ocenić sterowanie przy wyłączonej diagnostyce.
- W dzienniku z `g_pip_aim_path_log 1` zestawić wpisy `[romeo_root]`, `[romeo_hands]` i `[romeo_final]` o tym samym numerze frame. Po krótkiej próbie wyłączyć przez `g_pip_aim_path_log 0`. Wpis root zastępuje joint. Kody actor to 1 dla pary `bip01_*_upperarm`, 2 dla `bip01_*_clavicle`, 3 dla `*_upperarm`, 4 dla `*_clavicle`, 0 dla punktu zastępczego. Porównać world i eye, następnie turn (wektor obrotu w radianach) i body_mm (wkład ruchu ciała przed przemnożeniem przez skalę). Wartość axis w final obejmuje również animację lokalną i przyczepienie modelu.
- Próby w grze, koszt klatki i potwierdzenie odczytu kości na instalacji gracza pozostają niewykonane. Dostępny był dziennik poprzedniej wersji. Nie ma ustawionej osobnej instalacji testowej OGSR. Nie rozpakowywano paczki ani nie zmieniano gry użytkownika.

## Kompilacja i powrót do #359

[OGSR-5d04cd00-360.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49888136276/artifacts/17042087088) · [Actions #360](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49888136276) · `5d04cd00798746f085cb2e9f332a1d4bb750a2c4`.

Gałąź `feature/romeo-ads-optics`, Windows 2022, MSVC. Po przygotowaniu zależności zgodnie z `.github/workflows/push.yml` oba zadania x64 uruchomiły polecenie

```cmd
msbuild Engine.sln /t:Rebuild /p:Configuration=Release /p:Platform=x64
```

Dla CONFIGURATION_GA=Release wynik to 0 błędów i 238 ostrzeżeń. Dla ReleaseTracyProfiler wynik to 0 błędów i 236 ostrzeżeń. Przeszło 90/90 testów w `tests\run_tests.cmd`, w tym 30 z grupy Romeo. Zastąpiono testy usuniętej warstwy i dodano 10 prób WorldArms. FXC skompilował 3/3 shadery `ps_5_0` z 56 ostrzeżeniami. Po pominięciu numerów linii i czasu ostrzeżenia są takie jak w #359.

Pobrano paczkę Release o rozmiarze 43993505 bajtów. SHA-256 archiwum `68276b65b981b5f70e2ed3c055d561c18a06bd7a4c0866ce6cca7a528ef6f7be`. Sprawdzono gałąź, SHA, ścieżki, SHA-256 wszystkich plików, CRC, zgodność shaderów z Git po ujednoliceniu końców linii i zawartość obu paczek. W EXE potwierdzono obecność tekstu romeo_root i brak poprzedniego romeo_joint. Sama obecność tekstu nie potwierdza aktywacji w grze.

| Ścieżka w ZIP | Względem #359 | SHA-256 |
|---|---|---|
| `bin_x64/xrEngine.exe` | zmieniony | `a0580c442475c59aed225c1f492aea9cc5384e3623c71d281d1104f786d428ea` |
| `bin_x64/nvngx_dlss.dll` | bez zmian | `be6e434a94ca32499515eb62ca0e6c274526055d568d0426e4c652dcdfb6ee6e` |
| `bin_x64/OpenAL32.dll` | bez zmian | `c5b7aa0c5237c4d202f798fe7825f59af5bb4b9a1ac1e654e7011908843fbb83` |
| `bin_x64/dbghelp.dll` | bez zmian | `3ce12537291b46af6914ea6865f176d9528cd7707c752fca8be96ad2a7562220` |
| `gamedata/shaders/r3/3dss_reticle.ps` | bez zmian | `30774e703836779ce3136801d4dc458a0e9e677e4ea7ac1f81fbb44de8568926` |
| `gamedata/shaders/r3/3dss_reticle_pso.ps` | bez zmian | `56614e4baf2f6576e23fc0d3fdc627dfd90d04b82289f7ba3c6622315c5bdf57` |
| `gamedata/shaders/r3/3dss_reticle_susat.ps` | bez zmian | `bbaeb853a9b93c2145fced45cd7b7773d4134aa427f9bbd9dd9f262d84e738d0` |
| `gamedata/shaders/r3/pip_romeo.h` | bez zmian | `50750e2a557185ac9345347e246bc49e8d9abd114b04e5943fe4ea36c41c3e50` |

Na instalacji zgodnej z #359 przy zamkniętej grze zachować kopię `bin_x64/xrEngine.exe` poza katalogiem gry i wymienić ten jeden plik. Powrót przez przywrócenie kopii lub tego samego pliku z [#359](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49878013921/artifacts/17036264497) przy wyłączonej grze.
