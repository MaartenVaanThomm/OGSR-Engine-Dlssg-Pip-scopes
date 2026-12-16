# Pierwsza próba PiP · ruch, widoczność i łuk na szkle

Najpierw porównaj **33 → 39 → 44 → 53 → 72 → 91**. Obudowa powinna skręcić w lewo i zmniejszyć się, a szczegóły sceny pojawić się jeszcze w drodze. Na wyjściu sprawdź **448 → 449 → 466 → 480**. Scena powinna zniknąć, zanim model zejdzie na dół. Numery dotyczą [wzorca Romeo](04_WZORZEC_WIZUALNY.md). Do porównania wyrównaj początki ruchu obu nagrań.

To próba na istniejącym PiP forka. Przyjęto zgodność głównych mechanizmów lokalnej wersji Romeo i nagrania zgodnie z informacją właściciela projektu. Wersją porównawczą jest stan `scope-axis` opisany w [01](01_KOMPILACJA_BAZOWA.md), zawierający już wcześniejsze eksperymenty. Opis prostego ruchu w pierwotnym OGSR pochodzi od właściciela. Nie wyznacza zachowania naszej bazy.

## Jak odróżnić wkład zmian

Użyj osobnej instalacji testowej OGSR z zasobami tego forka i działającym PiP. Sprawdź najpierw ten sam materiał w wersji bazowej. Pakiet nie włącza PiP w ustawieniach gry. W kodzie wartość początkowa `r_3dss_pip` wynosi 0 (ogsr_engine/Layers/xrRender/xrRender_console.cpp:92,1012). Dla testu potrzebne są aktywne PiP, zgodny materiał i ruch HUD. Warunki dla geometrii opisuje [02](02_ARCHITEKTURA_OGSR.md). Zapisz dotychczasowe ustawienia, również przełączniki konsoli mogą zostać zapamiętane.

| Polecenie w konsoli | Co wyłącza wartość 0 | Co sprawdzić przy 1 |
|---|---|---|
| `g_pip_romeo_motion 0` | Nowy tor i przesunięcie podczas zmiany kierunku. Wraca poprzedni ruch forka | Model przy wejściu, obrocie i wyjściu. Przy szybkim nawrocie nie powinien skakać do początku |
| `g_pip_romeo_field 0` | Przejście widoczności i korektę wygaszania podczas wejścia | Czy obraz pojawia się na 44–49 i szybko gaśnie przy wyjściu. Po ustaleniu pozy sprawdzić 124–142 i 406–409 |
| `g_pip_romeo_glass 0` | Nowy łuk. Wraca dotychczasowe odbicie wewnętrzne | Jasna plamka w polu i smuga na brzegu na 282–285 i 311–316. Sprawdzić również niebo bez plamki |

Wszystkie trzy mają zakres 0–1 i domyślną wartość 1 (ogsr_engine/xrGame/ImmersionMotion.cpp:49–51, console_commands.cpp:1843–1845). Włączaj przez wpisanie nazwy i spacji z cyfrą 1. Przełączaj przed próbą, gdy model jest w spoczynku. Otwieranie konsoli może zakończyć ADS.

1. Wykonaj dwa przebiegi porównawcze w osobnych procesach, ten sam zapis, ten sam numer wejścia, te same ustawienia. Powtórz z nowym silnikiem i trzema zerami. Różnica pomiędzy powtórkami pokaże naturalny rozrzut.
2. Włącz sam ruch, następnie dodaj pole. Dopiero potem włącz łuk. Z kompletu wyłączaj po jednej zmianie i przywracaj ją przed kolejnym porównaniem. Korekta widoczności na wejściu wymaga jednocześnie ruchu i pola. Wariant z samym polem nie włącza tej korekty.
3. Dla każdego zestawu wykonaj spokojne wejście, zmianę kierunku, zatrzymanie, wyjście i krótki nawrót. Sprawdź też zmianę modelu oraz tryb bez PiP. Nie powinno zostawać przesunięcie z poprzedniego wejścia. Rozdziel warunki dla trzech materiałów, bez zakładania identycznej geometrii.
4. Utrzymaj ustawienia HUD, FOV, rozdzielczość i filtry. Zacznij bez generowania klatek. Zapisuj czas klatki CPU/GPU, środek i rozmiar obudowy, chwilę odsłonięcia, stronę i zakres zaciemnienia, położenie plamki i smugi. Oddziel ocenę obrazu od kolejności i odczucia sterowania. Zapis wejścia jest potrzebny do oceny opóźnienia.
5. Scenariusz `tools/immersion_test/scenarios/romeo_pip.imr` zawiera znaczniki romeo_in, romeo_turn, romeo_out, romeo_reverse. Do porównań z zapisem gry na wydzielonym stanowisku służą `tools/immersion_test/run_replay.ps1` i `analyze.py`. Narzędzie zapisuje pliki na stanowisku testowym. Osobno powtórz istniejące ads_flick_30, ads_flick_144 i ads_walk. Testy równego czasu krzywej nie obejmują całego harmonogramu aktualizacji gry.

## Co zmienia kod

- **Tor modelu.** `ogsr_engine/Include/pip_dlssg_math.h:458–540`, RomeoPath i RomeoTransition. Wejście ma roboczo 0,72 s, wyjście 0,39 s. W fazie wejścia ruch w bok osiąga maksimum przy 18%, do góry przy 39%, w głąb przy 43%, a mała korekta w przeciwnym kierunku przy 86%. Przy wyjściu maksimum w prawo wypada przy 26%, w dół przy 69%. Nawrót przejmuje poprzednią pozę i ogranicza nowe wychylenie. To parametry do sprawdzenia na obrazie. W lokalnym zasobie `ver_hands_ads_eft_bs.anm` M620 są 23 klucze w przedziale 0–22 przy 30 Hz, a skrypt zmienia tempo. Wykorzystano obserwację przebiegu, bez kopiowania animacji.
- **Ruch podczas ADS.** `ogsr_engine/xrGame/HudItem.cpp:925–942` rozdziela tempo osi. `ImmersionMotion.cpp:566,677–684,731,826–835` zastępuje wcześniejsze odsunięcie na kwalifikującym się modelu PiP i dodaje wygasające przesunięcie zależne od istniejących sprężyn obrotu. Zostają m.in. odmiany dojścia do pozy, oddech i wcześniejsza praca kamery. Skala i czas krzywej korzystają z g_immersion_aim_mount oraz g_immersion_aim_mount_time. Zerowa skala samej krzywej pozostawia zmienioną interpolację HUD. Wyłącznik całej zmiany jest w tabeli.
- **Widoczność.** `HudItem.cpp:1318–1319` przekazuje fazę wejścia z aktualnego slotu. `ogsr_engine/Layers/xrRender/SkeletonX.cpp:1365–1380` w trybie źrenicy 2 ogranicza wpływ dużego przesunięcia poprzecznego na cień, przesunięcie sceny i rozmycie. Przy pełnej korekcie limit wynosi 0,45 iloczynu promienia i progu zaniku. Znika między 58% a 86% wejścia. Po dojściu do pozy pierwotny model ponownie może całkowicie zgasić obraz. Nie zaprogramowano drugiego przygaszenia z 138 na stałe.
- **Warstwy.** `Actor.cpp:892–896,907` i `ogsr_engine/Layers/xrRenderPC_R4/r4.cpp:120` przekazują stan bez przebudowy renderowania PiP. W `gamedata/shaders/r3/pip_romeo.h:8–17` otwarcie przesuwa się zależnie od widoku. Wygaszenie obejmuje scenę i znak przed połyskiem i brudem. Po wyjściu z ADS przy nadal dodatnim postępie przejścia obraz znika. Po powrocie do zera zostaje dotychczasowe szkło.
- **Łuk.** `pip_romeo.h:21–56` bierze 7 kierunków po 3 próbki z przedniego widoku PiP na zakrzywionym brzegu, zachowuje barwę i tłumi jednolite tło. Dotychczasowa ścieżka używała 15 próbek. Koszt GPU i migotanie przy małych punktach wymagają pomiaru. Nie ma informacji o rodzaju obiektu. Bardzo jasna krawędź także może wywołać smugę. Miejsca użycia w shaderach 3dss_reticle.ps:872,996, 3dss_reticle_pso.ps:1094,1252 i 3dss_reticle_susat.ps:1122,1280. Wariant ogólny nie dostaje przez to geometrii źrenicy PSO i SUSAT.

## Co pozostaje otwarte

Odbicie świata zza postaci na wygaszonym szkle (B05) prowadzi osobno drugi współautor. Nie dodano tylnego widoku, nowych zasobów ani zmian w konfiguracji gry. Nie przenoszono skryptów i shaderów Romeo. Pozostają do potwierdzenia m.in. zgodność czasowa, rozmycie przy dużym odejściu, dolny fragment B03, zachowanie szybkich nawrotów, wydajność i odczucie sterowania. Nie przypisujemy barwnych obwódek konkretnej przyczynie.

## Weryfikacja obliczeń i ograniczenia

- `tests/test_romeo_ads.cpp` obejmuje kolejność faz, ciągłość pozy przy nawrocie, wspólny punkt czasu przy 30/60/120/144 kl./s, powrót do spoczynku oraz wpływ przejścia na widoczność. Ostatni test używa przykładowego przesunięcia 0,36 promienia szkła, promienia źrenicy 0,08 i progu 2,5. Bez korekty stosunek 4,5 powoduje pełne zgaśnięcie. W trakcie wejścia jest ograniczony do 1,125. To przypadek testowy, bez pomiaru wymiarów modelu z nagrania.
- Dodatkowo przeliczono w pamięci wzór łuku dla jednolitego pola i punktu o jasności `0,03 + 0,95 × exp(−d²/0,002)` w czterech położeniach (obie współrzędne ±0,35 promienia). Przy kroku jednego stopnia i setnej szerokości pasa odpowiedź powyżej umownego poziomu 0,1 była w zakresach 30–60°, 120–150°, 210–240° i 300–330°. Na jednolitym polu 0,67 odpowiedź wyniosła zero. To sprawdzenie uproszczonego wzoru w lokalnych współrzędnych szkła, przed kompozycją. Granica 0,1 posłużyła tylko do streszczenia wyniku. Nie określa zgodności z nagraniem. Najjaśniejsza część nie zawsze wypada dokładnie na środku sektora, trzeba obserwować skoki przy ruchu.
- Weryfikacja w uruchomionym OGSR, porównanie obrazów, ręczna ocena sterowania i pomiar GPU pozostają niewykonane. Brak wskazanej odrębnej instalacji testowej z danymi gry i zapisem. Lokalne materiały Romeo pozostały tylko do odczytu.

## Instalacja i wycofanie

Paczka jest nakładką na zgodną kopię testową OGSR. W katalogu głównym mają być widoczne `bin_x64` oraz `gamedata`. Zachowaj kopie istniejących plików z listy poniżej i zanotuj, których wcześniej nie było. Odtwórz strukturę ZIP względem tego katalogu przy wyłączonej grze. Upewnij się, że plików nie zasłania inna warstwa zasobów. Plik `pip_romeo.h` jest zależnością wszystkich trzech nowych shaderów.

Aby wycofać próbę, zamknij grę, przywróć poprzednie wersje plików oraz ustawienia, usuń z kopii testowej wyłącznie dodane przez tę paczkę pliki, których wcześniej nie było. Sam [ZIP bazowy](01_KOMPILACJA_BAZOWA.md) nie przywraca shaderów. Trzy zera w konsoli wystarczają do porównania zachowania bez zmiany plików.

## Wynik z 16 grudnia 2026

[GitHub Actions #344](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49777157898) · [kod 6e23dbbb](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/6e23dbbb288b3c7040861e9f894abf0dc09f3368) · `6e23dbbb288b3c7040861e9f894abf0dc09f3368` · `feature/romeo-ads-optics`

- Windows 2022, x64, MSBuild po Update_Components.cmd. Polecenie `msbuild Engine.sln /t:Rebuild /p:Configuration=Release /p:Platform=x64`. Zmienna CONFIGURATION_GA odpowiednio Release i ReleaseTracyProfiler. Obie konfiguracje zakończone powodzeniem. Kolejno 238 i 236 ostrzeżeń, po zero błędów. Liczby jak w bazie. Do ZIP trafiła tylko wersja Release.
- `tests\run_tests.cmd` zakończono wynikiem 65/65, w tym 5 nowych testów Romeo. Z katalogu shaderów r3 uruchomiono FXC z `/T ps_5_0 /E main` na każdym z trzech plików .ps. Sukces dla wszystkich trzech. W logu 56 ostrzeżeń FXC (X3206, X3081, X3570, X4000), w tym o możliwych niezainicjowanych wartościach. Żadne nie wskazuje bezpośrednio pip_romeo.h. Kompilacja w tej konfiguracji nie sprawdza wszystkich wariantów makr w grze.
- Wcześniejsza [próba #343](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49776569745) przeszła 64 testy i kompilację. Wersja #344 dodaje test widoczności i korektę wejścia oraz ogranicza działanie nowego szkła poza ADS. Do testów wybrano wyłącznie #344.
- [OGSR-6e23dbbb-344.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49777157898/artifacts/16990155544) · 43969580 bajtów · SHA-256 `d251f8269da096750ed5a3397b4bd9ac5e7949860c8c495c56304b9aa09e1281`. Sprawdzono gałąź, SHA, ścieżki, sumę archiwum, CRC i zgodność ośmiu sum z logiem Release. Po ujednoliceniu końców linii cztery pliki shaderów odpowiadają obiektom Git. ZIP zapisano bez rozpakowywania do gry.

| Ścieżka w ZIP | Bajty | SHA-256 |
|---|---:|---|
| `bin_x64/xrEngine.exe` | 32174592 | `61cbcabe84be560584e127deda824c31cf6bedf058b453338c04cc4d2d1f269f` |
| `bin_x64/nvngx_dlss.dll` | 58977904 | `be6e434a94ca32499515eb62ca0e6c274526055d568d0426e4c652dcdfb6ee6e` |
| `bin_x64/OpenAL32.dll` | 3785728 | `c5b7aa0c5237c4d202f798fe7825f59af5bb4b9a1ac1e654e7011908843fbb83` |
| `bin_x64/dbghelp.dll` | 2308520 | `3ce12537291b46af6914ea6865f176d9528cd7707c752fca8be96ad2a7562220` |
| `gamedata/shaders/r3/3dss_reticle.ps` | 39720 | `bfce7d196a6bcb29902f4a9733549881cf97ab5ae3b1b953bf93f642264611d0` |
| `gamedata/shaders/r3/3dss_reticle_pso.ps` | 54048 | `51eb91ec692e47e591cf3e8d768e78794dd04c31392017c1158c35c312f0a681` |
| `gamedata/shaders/r3/3dss_reticle_susat.ps` | 55794 | `851688c0f72a390c93c32bbc0fbc9c69ba47dcd6b3a590a1eea4a601e6667536` |
| `gamedata/shaders/r3/pip_romeo.h` | 2513 | `822e470e5e0e2d32935a806136c6790c82f708c76037e1fdc7833be8c7edbcad` |
