# Romeo · osobny ruch i obraz w PiP po obejrzeniu #349

**W #349 przy obracaniu widoku poruszała się głównie scena w kole.** Obudowa pozostawała blisko środka. Po wyjściu widoczne było czarne koło, a przy wejściu otwór w szkle bardzo szybko się rozszerzał. Poprzednie próby nadal korzystały ze sprężyn, dodatkowego ruchu wejścia i cienia z wcześniejszej wersji forka. W kolejnej próbie aktywne PiP korzysta z osobnego sterownika ruchu i wspólnej projekcji szkła. Pozostały zachowanie przy biodrze, geometria modeli i istniejący renderer PiP.

[Filmowana wersja #349](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/36230fd0949b8b0400a7340cc82cd20dbbb2232e) · [zmiany względem gałęzi po #349](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/compare/31148c87b7944ff243648bcfff06dac4a2e61d85...4a36c0046aac1bebebed8f8ee298dede9026ac34) · [wzorzec Romeo](04_WZORZEC_WIZUALNY.md)

## Co pokazało nagranie

Plik przypisany przez autora do #349, HEVC 3840 × 2160. Lokalnie zdekodowano 998 klatek, od 0 do 16,617 s według czasu prezentacji. Wykonano przegląd w 36 punktach, 50 podglądów przejść oraz 24 wycinki wejścia i ruchu. Próbki mogą się pokrywać. Nie wykonywano nowej oceny drobnych detali w skali 1∶1. Podglądy pozostały w pamięci. Dla źródła wykorzystano wcześniejszy pomiar wszystkich 480 JPEG i sprawdzone punkty odniesienia z [08](08_POROWNANIE_NAGRANIA.md).

| ID | #349 | Wzorzec i ocena | Test rozstrzygający |
|---|---|---|---|
| P1 · ruch | 1,101–1,250 s i 13,933–14,083 s, model szybko mija środek w poziomie. Niewielka droga w pionie. | 33, 39, 43, 53, 72. Wysoka pewność różnicy w przebiegu, inna pozycja przy biodrze. | Porównać wysokość obudowy w chwili przejścia przez środek, późniejsze odsunięcie i powrót. |
| P2 · mieszany | 1,250 s niemal czarne pole, 1,266 s widoczny fragment, 1,301 s pole niemal pełne. | 43–49, 53–60, 68–83. Wysoka pewność kolejności. Różne tło ogranicza porównanie jasności. | Zmierzyć odstęp między pierwszą widoczną sceną i końcem zmiany skali. |
| P3 · ruch | 1,9–12,55 s. Dopasowanie górnej części obudowy co trzecią klatkę, 213 próbek, krok 8 px. Przesunięcia względem początku od około −16 do +8 px w poziomie i pionie. Przy 3,284 i 4,234 s widać przesuwające się zasłonięcie. | 90–124 i 151–190 także mają fragmenty spokojne. Przy 125–150 oraz 191–244 wzorzec obejmuje większe zmiany. Umiarkowana pewność wniosków o reakcji na obrót, brak zapisu wejścia. | Na tym samym zapisie porównać spokojny obrót, zmianę kierunku i zatrzymanie. Dopasowanie okna obudowy nie mierzy oddzielnie zmiany skali. |
| P4 · obraz mieszany | 5,151 i 6,101 s, na obwodzie zaginają się jasne elementy konstrukcji. 8,466 i 10,301 s częściowe zaciemnienie i utrata ostrości. | 282–285 i 310–316. Wysoka pewność dla istnienia zagięcia. Nie ma odpowiadającej niebieskiej anomalii. Ocena łuku otwarta. | W tym samym materiale obejrzeć linię na tle nieba i odizolowane jasne źródło w każdym sektorze. |
| P5 · mieszany | 12,650–13,151 oraz 15,267–15,566 s. Po zgaśnięciu sceny widoczna czarna tarcza, później wraca zwykły materiał przy biodrze. | 448–449 i 454–480. Wysoka pewność szybkiego zaniku. W Romeo powierzchnia pozostaje widoczna. | Oddzielnie ocenić zanik sceny, opadanie i powrót. Odbicie zza kamery prowadzi drugi współautor. |

## Z czego wynika zmiana

Oznaczenia M według [03](03_MATERIALY_ROMEO.md). Ponownie odczytano aktywne pliki i zbadano przebiegi lokalnych animacji. Do projektu nie włączono plików ani kodu z instalacji.

- M620 `scripts/ver_ads_eft_bs.script:194–292,352–400` wiąże prędkość warstwy z czasem przejścia, z innymi modyfikatorami przy wejściu i wyjściu. W `ver_hands_ads_eft_bs.anm` 23 klucze przy 30 Hz, największe odsunięcie około siódmego interwału, przejście przez pozycję spoczynkową i mała korekta w końcówce. Do tego M520 `camera_reanim_project.script:140–148` uruchamia M974 `zoom_crp.anm`, 26 kluczy, oddzielne zmiany kątowe. To czasy materiału przed modyfikacją tempa.
- M455 `configs/defines.ltx:27–48,63–73` rozdziela ruch boczny, bezwładność, impuls wizualny i ruch przy chodzeniu. M650 `liz_inertia_expanded.script:146–178,332–333` ogranicza część dodatkowych zmian w ADS. W nowej próbie nie ma wymuszonego kołysania w nieruchomym widoku. Dokładne działanie zamkniętego kodu wykonawczego Romeo pozostaje nieznane.
- M395 `shaders/r3/models_scope_reticle.ps:157–176,525–533,760–800,969–985,1001–1043` łączy projekcję lokalną, kierunek widoku, znak, pole i próbkowanie. Nowy wariant wykorzystuje położenie środka ekranu przeliczone do współrzędnych szkła. To własne przybliżenie dla bufora PiP OGSR. Nie zakłada znajomości wszystkich wartości użytych w nagraniu.

## Granice w kodzie

1. `ogsr_engine/Include/romeo_ads.h:48–153` zawiera Gesture, Camera i Controller. Jeden stan na przedmiot HUD. Wejście przy standardowej skali czasu trwa od 0,69 do 0,84 s, wyjście od 0,48 do 0,60 s. Wybór zależy od czasu obrotu z danych modelu. Ręce, kamera, widoczność i rozmiar mają różne przebiegi. Model reaguje na obrót widoku, ruch boczny i chód. Nawrót przejmuje bieżącą pozę. Czas i amplitudy są robocze.
2. `ogsr_engine/xrGame/HudItem.cpp:925–955,1334` aktualizuje stan najwyżej raz na klatkę i przekazuje go do szkła. `ImmersionMotion.cpp:365,495,575,1066` pobiera wartości wejściowe przed wygładzeniem. Dla aktywnego sterownika osobno stosuje ruch kamery, transformację modelu i odpowiedź wizualną na zdarzenie gry. Funkcja kończy pracę przed wywołaniem starego ruchu modelu. Stary ruch kamery może być liczony w tle, ale jego wynik nie jest dodawany podczas działania nowego sterownika.
3. Po zakończeniu wyjścia obowiązuje dotychczasowa ścieżka przy biodrze. Nie zmieniano bazowych pozycji ani danych modeli. Główny blok ruchu w UpdateWeapon od odczytu zoomu do końca funkcji jest zgodny z `scope-axis`. Zachowano wcześniejszy kod także dla widoków poza zakresem PiP i prób porównawczych. Z #349 pozostały połączenia skali modelu z GetHudFov i PipScope_UpdateFrame, rejestracja poleceń, pakowanie oraz test FXC.
4. `ogsr_engine/Layers/xrRender/SkeletonX.cpp:1300` pomija stary model źrenicy podczas działania nowego pola. W `gamedata/shaders/r3/pip_romeo.h:26–109` romeo_view, romeo_uv, romeo_front i romeo_composite obsługują trzy materiały. Położenie pola i znaku wynika z tej samej projekcji. Rozmiar sceny zależy również od odsunięcia. Kolor przy brzegu pochodzi z dziewięciu próbek przedniego widoku w tym samym sektorze. Przy zasłonięciu pozostaje przygaszona powierzchnia zależna od światła otoczenia. Brak tylnej kamery. Warianty specjalne, w tym termowizja i tryby dodatkowego rozmycia, zachowują własne gałęzie próbkowania.
5. Ryzyka obejmują zmianę pozy na granicy z ruchem przy biodrze, reakcję na różne czasy HUD, odczyt stanu kamery z poprzedniej aktualizacji, odchylenia projekcji na mocno zakrzywionych modelach i różnice pomiędzy materiałami. Wymagany test w grze na tych samych ustawieniach.


## Co da się przewidzieć przed nagraniem

Poniższa tabela przelicza czasy z kodu #354 przy pełnym przejściu ze spoczynku i standardowym tempie. Do porównania przyjęto umownie początek na 33, a powrót na 449. Kolumna po prawej to numer startowy powiększony o czas razy 60 i zaokrąglony. Numery te służą do szukania odpowiednich momentów. Nie są pomiarem #354 ani zapisem momentu kliknięcia. Źródło kończy się na 480.

| Zdarzenie w sterowniku | Czas od początku danego przejścia w ms | Orientacyjne położenie na osi wzorca |
|---|---|---|
| Maksymalne początkowe opuszczenie warstwy | 66–80 | 37–38 |
| Początek otwierania pola | 135–164 | 41–43 |
| Koniec przesunięcia w poziomie między pozami HUD | 141–172 | 41–43 |
| Koniec otwierania pola przed uwzględnieniem zasłonięcia | 213–259 | 46–49 |
| Największe odsunięcie warstwy modelu | 228–277 | 47–50 |
| Koniec przesunięcia w pionie między pozami HUD | 317–386 | 52–56 |
| Końcowa korekta głębokości | 600–731 | 69–77 |
| Koniec zmiany rozmiaru HUD | 635–773 | 71–79 |
| Koniec ruchu dodatkowego | 690–840 | 74–83 |
| Najniższy punkt warstwy przy wyjściu | 264–330 | 465–469 |
| Powrót do ruchu przy biodrze | 480–600 | 478–485 |

We wzorcu widać pierwsze punkty na 44. W obliczeniu pole zaczyna się otwierać nieco wcześniej, jednak przesunięcie obudowy może jeszcze zasłaniać widok. Podobnie największe odsunięcie dodatkowej warstwy nie musi odpowiadać najmniejszemu rozmiarowi obudowy na ekranie. Na wynik wpływają także pole widzenia, ruch bazowy i perspektywa. Dlatego pierwsze porównanie wymaga obserwacji obudowy i sceny na tym samym nagraniu.

## Jak odróżnić wkład zmian

1. Na tej samej kopii testowej i zapisie co #349 zanotować ustawienia, rozdzielczość, pole widzenia i aktywny materiał. Na początek zostawić włączony PiP, `g_immersion_motion 1` i `g_pip_romeo_motion 1`, `g_pip_romeo_field 1`, `g_pip_romeo_glass 1`. To wartości domyślne czterech przełączników ruchu i efektów. Zachowane ustawienia mogą je nadpisać. Ruch wymaga także zgody HUD na bezwładność oraz aktywnego modelu 3DSS z PiP.
2. Przy nieruchomym widoku nagrać kilka pełnych wejść i wyjść oraz nawrót w połowie. Sprawdzić drogę obudowy, chwilę pojawienia się sceny, zmianę rozmiaru, zanik i powrót. Osobno porównać spoczynek i chód przy biodrze przed i po cyklu. Sprawdzić, czy nie ma skoku przy przejęciu ruchu.
3. Dodać wolny obrót, zmianę kierunku, zatrzymanie i krok boczny. Śledzić na tym samym ujęciu tło, górę obudowy, środek pola i znak. Sprawdzić źródło światła przesuwane w kadrze względem obręczy. Powtórzyć na trzech materiałach. Wzorzec odstępów między zdarzeniami dają P1–P5. Nie oczekiwać tych samych współrzędnych początkowych przy różnym ułożeniu modelu przy biodrze.
4. Między przebiegami w spoczynku zmieniać tylko jeden przełącznik na 0 i przywracać go na 1 przed kolejną próbą. `g_pip_romeo_motion` przywraca poprzednią drogę ruchu, `g_pip_romeo_field` dawną projekcję i zasłanianie, `g_pip_romeo_glass` dawny sposób pobierania obrazu. Zmiana ruchu wpływa na obraz także przez geometrię. Dla kontroli użyć rzeczywistej paczki #349, bo wyłączenie wszystkich trzech funkcji omija również poprawki z #349.
5. Oddzielnie zapisać odczucia ze sterowania i czasy klatek. W katalogu scenariuszy rozszerzono `romeo_pip.imr` o wolny obrót oraz ruch boczny. Scenariusz wymaga odtworzenia w grze. Materiał bez rejestracji wejścia nie wystarcza do wyznaczenia opóźnienia sterowania.

## Kompilacja i kontrola paczki

[OGSR-4a36c004-354.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49828674757/artifacts/17015167555) · [Actions #354](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49828674757) · `4a36c0046aac1bebebed8f8ee298dede9026ac34`

- Na gałęzi `feature/romeo-ads-optics` zadania Release i ReleaseTracyProfiler zakończone powodzeniem. W obu przypadkach polecenie `msbuild Engine.sln /t:Rebuild /p:Configuration=Release /p:Platform=x64`. Zmienna CONFIGURATION_GA wybiera wariant. W drugim logu potwierdzono definicję TRACY_ENABLE. Zero błędów, odpowiednio 238 i 236 ostrzeżeń. ZIP pochodzi z Release. Publikacja wydania pominięta.
- Przeszło 69 z 69 testów, w tym 9 z tests/test_romeo_ads.cpp. Obejmują spoczynek przy biodrze, kolejność otwierania, oddzielny czas kamery, wyjście, nawrót, zgodność czasu przy 30/60/120/144 aktualizacjach na sekundę, powolny obrót, ruch boczny z impulsem i wielokrotne nawroty.
- FXC skompilował trzy pełne materiały w profilu ps_5_0. Łącznie 56 ostrzeżeń (33 × X3206, 6 × X3081, 6 × X3570, 11 × X4000), w tym możliwe użycie niezainicjalizowanych zmiennych. Żadne nie wskazuje na pip_romeo.h. W obu logach MSBuild i w FXC zestawy ostrzeżeń po pominięciu czasu i numerów wierszy zgadzają się z odpowiadającymi logami #349.
- Niezależnie przeliczono uproszczoną maskę dla płaskiego koła o promieniu 430 px, przy pełnym otwarciu, zerowym impulsie, głębokości i składowych stycznych. Średnia maski dla przesunięć (0, 0), (90, 30) i (350, 20) px wyniosła odpowiednio 0,909, 0,803 i 0,000. Wyniki w tej precyzji powtórzyły się przy obrocie układu o 0°, 30°, 90° i −40°. Test sprawdza rachunek projekcji w zadanych warunkach. Nie mierzy działania GPU, rozmiaru otworu ani jasności na nagraniu.
- Zweryfikowano gałąź, SHA, numer uruchomienia, rozmiar 43972020 bajtów i SHA-256 archiwum `639850da7a108d7b4f69e96fd816fc92293246bdcd20575db5ae3d56179b0f8c`. Sprawdzono osiem ścieżek, sumy z logu dla wszystkich plików, CRC oraz zgodność treści shaderów z Git po ujednoliceniu końców wierszy. Porównano rozpakowane w pamięci dane z #349.
- **Zmiana i powrót.** Przy wyłączonej grze na kopii testowej #349 zachować wersje pięciu zmienionych plików z tabeli. Zastąpić te pięć plików łącznie względem katalogu gry. Przywrócić cały zestaw z kopii lub #349, aby wycofać próbę. DLL są identyczne. Zapisano lokalnie tylko ZIP.
- **Do potwierdzenia w grze** pozostają zgodność ze wzorcem, płynność, koszt klatki i sterowanie. Brakuje osobnego stanowiska OGSR do prób. Nowej wersji nie uruchomiono w grze. Pierwsze porównanie powinno pokazać nieruchome wejście, wolny obrót, zatrzymanie i wyjście w jednym ujęciu.

| Ścieżka w ZIP | Zmiana od #349 | SHA-256 |
|---|---|---|
| `bin_x64/xrEngine.exe` | zmieniony | `d67d5cc857fccbb92e6d612c59c4eccd3ce6675fb53e7701ee27703871a4b159` |
| `bin_x64/nvngx_dlss.dll` | bez zmian | `be6e434a94ca32499515eb62ca0e6c274526055d568d0426e4c652dcdfb6ee6e` |
| `bin_x64/OpenAL32.dll` | bez zmian | `c5b7aa0c5237c4d202f798fe7825f59af5bb4b9a1ac1e654e7011908843fbb83` |
| `bin_x64/dbghelp.dll` | bez zmian | `3ce12537291b46af6914ea6865f176d9528cd7707c752fca8be96ad2a7562220` |
| `gamedata/shaders/r3/3dss_reticle.ps` | zmieniony | `f0d7c8e6e701909d091bf55ea4c30c4f8fdf3db261d004a274ebf5e7ff6975c5` |
| `gamedata/shaders/r3/3dss_reticle_pso.ps` | zmieniony | `dca6e26ddf6d5e5188fcd7bd6c194fa0afee9ab7fa6856c70d041de2a9118707` |
| `gamedata/shaders/r3/3dss_reticle_susat.ps` | zmieniony | `3c54b7bb440993610718a5247ad19f5da0f7e3b5baacad609f125a5a03f3dd18` |
| `gamedata/shaders/r3/pip_romeo.h` | zmieniony | `1c6ab2c0e9e7dce3b0132a6ebfd9869ae90e8ad81a98190e6869fc4f5c6afaf6` |
