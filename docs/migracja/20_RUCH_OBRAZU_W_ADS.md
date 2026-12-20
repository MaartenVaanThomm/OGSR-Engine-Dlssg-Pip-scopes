# #391 · Ruch obrazu pod siatką w ADS

W #390 obudowa odchyla się pod wpływem myszy. W środku nadal widać prawie całe szkło. Na filmie z `scope-axis` scena przesuwa się pod znakiem, okno widzenia na moment się zwęża i otwiera ponownie wraz z powrotem broni. W #391 przywracamy to powiązanie dla PSO i SUSAT. Zgodność odczucia w grze pozostaje do sprawdzenia.

## Dowód z trzech nagrań

Numery liczone od 1 w każdym filmie osobno. Trzy pliki 3840 × 2160, nominalnie około 60 kl./s. Przegląd po 16 równomiernie rozłożonych klatek na film oraz zbliżenia wybranych obrotów. Śledzenie punktów obudowy i tła przepływem optycznym z dopasowaniem transformacji w 960 × 540. Pomiar jasności w oryginalnym rozmiarze. Nie zakładamy tych samych ruchów myszy lub tej samej sceny.

| Materiał | Pokrycie pomiaru | Gdzie widać różnicę |
| --- | --- | --- |
| #366 | 1–393 z 393 | 57–91. Obudowa się porusza, znak zostaje blisko środka ekranu, widok prawie cały czas otwarty. |
| #390 | 91–406 z 448, środkowa część w ADS | 149–181 oraz 227–251. Wyraźny przechył obudowy, słaba odpowiedź wewnątrz. Między 170 i 174 tło praktycznie stoi, przechył jeszcze maleje. |
| `scope-axis` | 1–547 z 547 | 97–131. Zaciemnienie rośnie, zmienia kształt i zanika. W 213–242 widać niemal zamknięty tunel na 226. Kolejny przykład na 292. |

W kole o promieniu 325 px wokół śledzonego środka mierzyliśmy udział pikseli o szarości poniżej 24/255. To wskaźnik porównawczy, zależny też od treści sceny i kompresji. Na wzorcu w klatkach 97, 110, 123 było odpowiednio 0,9%, 48,4% i 1,8%. Maksimum wyniosło 81% w 226. W #390 maksimum w badanym odcinku to 8,2% w 169, w #366 około 1,1%. Zmiana progu na 16 lub 32 zachowuje kierunek różnicy. Te liczby nie są wymaganym procentem zasłonięcia. Nie wyznaczamy z nich opóźnienia sterowania.

## Dlaczego poprzedni test to przepuścił

Lokalny log 3.390 zawiera 1749 wpisów `romeo_pan`. Tryb `scopeAxis=1` działał. W klatce silnika 875 obrót poziomy wynosił −0,040777 rad, przechył 0,123713 rad, a skala okularu 1,5. Numer klatki w logu nie określa numeru klatki filmu. Wszystkie 11 plików z #390 zgadzało się z instalacją co do zawartości.

[Poprzedni test](19_OBROT_SCOPE_AXIS.md) kończył się na wyjściu sprężyn. W [rendererze #390](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/884f95716f89db5ce28e7f13ae0b0224ad9e7b9a/ogsr_engine/Layers/xrRender/SkeletonX.cpp#L1312-L1324) aktywne pole Romeo zerowało `PEC_P/E/F`. Jednocześnie materiały PSO i SUSAT wyłączały `pupil3d`. Odejmowanie tego samego przesunięcia od znaku i sceny kompensowało ruch obudowy. W [wersji odniesienia](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/b7e95abe35dfddf9fdbc063dfe359f3ce39d03c0/Game/Resources_SoC_1.0006/gamedata/shaders/r3/3dss_reticle_susat.ps#L1028-L1034) przesuwa się scena, znak pozostaje na szkle.

## Zakres poprawki

1. [PipResponse](../../ogsr_engine/xrGame/ImmersionMotion.cpp) przekazuje w W wartość 0 bez aktywnego HUD, 1 dla pola ekranowego i 2 przy pełnym udziale geometrii. [AdsPupilRoute](../../ogsr_engine/Include/pip_dlssg_math.h) płynnie dołącza geometrię na końcu wejścia od 0,96 do 1 skali modelu. Po puszczeniu myszy udział pozostaje pełny. Przy zamykaniu pola i impulsie strzału wraca dotychczasowe sterowanie przejściem. Zakres przejścia jest decyzją projektową do sprawdzenia przy szybkim odwróceniu kierunku ADS.
2. [pec_update_view](../../ogsr_engine/Layers/xrRender/SkeletonX.cpp) liczy różnicę położenia oka względem pozy celowania, kąt i odległość w osiach szkła. Przy `g_pip_blackout 1` działa skala odniesienia. Mnożnik ruchu zmienia cień, bez wzmacniania przesunięcia sceny. Brak danych pozy przy aktywnym polu Romeo przywraca pole ekranowe.
3. [PSO](../../Game/Resources_SoC_1.0006/gamedata/shaders/r3/3dss_reticle_pso.ps) i [SUSAT](../../Game/Resources_SoC_1.0006/gamedata/shaders/r3/3dss_reticle_susat.ps) przesuwają scenę względem siatki i korzystają z `pip_pupil_visibility`. Łączymy dwa osobne wyniki, żeby uniknąć podwójnego zaciemnienia. Przy pełnej geometrii proporcje sierpów wynikają z pozy i kąta jak w bazie. Stałe 60% dotyczy poprzedniej maski.
4. Zachowano obliczenia sprężyn, animację biodra i wyjścia, obróbkę brzegu szkła, sterowanie rozmyciem i tor strzału. Ogólny materiał bez muszli 3D nadal używa pola ekranowego.

## Kontrola

- Warunki w sprawdzonych ustawieniach to `g_pip_scope_axis 1`, `g_pip_romeo_field 1`, `g_pip_blackout 1`, `r_3dss_pip_pupil_tunnel 2`, `r_3dss_pip_pupil 1` i aktywna muszla 3D. Wartość domyślna czułości wynosi teraz 1. Silnik respektuje zapisane wartości.
- [Testy](../../tests/test_romeo_ads.cpp) obejmują wybór geometrii z przejściem, brakiem pozy i strzałem, dwie strony wychylenia, krawędź ostrą i gradient oraz zanikanie po zatrzymaniu obrotu przy 30, 60 i 120 krokach na sekundę. Są to obliczenia po stronie CPU. Kompilacja FXC sprawdza poprawność shaderów.
- Pomocnicza rekonstrukcja z logu #390 na siatce 160 × 160 dla czterech przybliżeń pozy spoczynkowej wskazuje możliwość pełnego zamknięcia przy gwałtownym obrocie w klatce silnika 875 i ponownego otwarcia w 900. Do przybliżenia użyto osi, środka i promienia szkła oraz przechyłu. Brakuje dokładnych baz UV i macierzy pozy odniesienia w tym logu. To prognoza, bez pomiaru obrazu #391.
- Próba w grze powinna objąć małą korektę, szybki obrót w obie strony i zatrzymanie przy nieruchomej postaci. Sprawdzić ruch znaku względem obudowy i sceny, powrót po zatrzymaniu oraz brak drugiej maski przy strzale i zejściu z ADS. Wpis `[romeo_pupil]` zawiera udział geometrii, przesunięcie obrazu, położenie oka i dalekiego końca tubusu. W pełnym ADS oczekujemy `mix=1` i `exit=1`. Zapis obejmuje początkowe okno diagnostyczne lub okres działania `g_pip_aim_path_log 1`. Brak wpisu poza tym oknem niczego nie rozstrzyga.

## Kompilacja i cofnięcie

[OGSR-d3522a7a-391.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50645392001/artifacts/17374910138) · [Actions #391](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50645392001) · `d3522a7a93cad67a6ec9ecbe6d5bddedee929cce`

Release x64 i ReleaseTracyProfiler x64 zakończyły się bez błędów. Odpowiednio 238 i 236 ostrzeżeń kompilacji silnika. Testy 101/101, w tym 41 z grupy Romeo. FXC skompilował 3/3 materiały ze źródeł i 3/3 z ZIP-u. Lista 56 ostrzeżeń FXC w zadaniu testów zgadza się z #390 po pominięciu ścieżek i numerów linii. SHA-256 ZIP-u `ad45cd1240ca44e0d94c870c15975e3b00ee73f9d64bd2dca9e4f6e3b687a120`. Sprawdzono rozmiar, CRC, nazwy, sumy SHA-256 wszystkich 11 plików i zgodność shaderów ze źródłami na GitHubie.

Dla kompletnej instalacji #390 zmieniły się tylko cztery pliki. Przed podmianą zachować ich kopię. Przy zamkniętej grze aktualizować razem cały zestaw. Cofnięcie polega na przywróceniu tych samych czterech plików z #390.

- `bin_x64/xrEngine.exe`
- `gamedata/shaders/r3/3dss_reticle_pso.ps`
- `gamedata/shaders/r3/3dss_reticle_susat.ps`
- `gamedata/shaders/r3/pip_romeo.h`

Nie uruchamiano gry ani nie zmieniano jej instalacji.
