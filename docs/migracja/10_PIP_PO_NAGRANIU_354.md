# PiP po obejrzeniu #354

**W nagraniu obraz znika gwałtownie przy opuszczaniu modelu, a podczas serii pozostaje czytelny.** Wejście ma bardzo szybki ruch w bok. W #355 rozłożono go na dłuższy odcinek. Pole w szkle otwiera się od małego przesuniętego otworu i zwęża przy wyjściu. Przy obrocie obudowa ma się wyraźniej odchylać, a po zatrzymaniu szybko wrócić. Impulsy po strzałach w grze mogą się teraz nakładać. To założenia do sprawdzenia na nowym nagraniu.

[Wersja nagrana #354](09_ROMEO_ODDZIELNY_ADS.md) · [Zmiany w kodzie](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/compare/01d89ab9e76ea80c98079d070559fcff2a444e93...7b5d6e420f931e5b5ed4641cc0721fd4bb6bdb05) · [Wzorzec i identyfikatory](04_WZORZEC_WIZUALNY.md)

## Obraz z #354

Jeden lokalny plik HEVC 3840 × 2160, czas prezentacji 0–19,701 s. Numery filmu liczone od zera, JPEG Romeo od jedynki. Zdekodowano 1183 klatki i dla każdej obliczono jasność i zmianę jasności środka w pomniejszeniu 480 × 270. Obejrzano 40 podglądów całej sceny co 30 klatek oraz 168 kolejnych wycinków w odcinkach 67–108, 427–450, 502–519, 623–640, 683–694, 896–907 i 1090–1131. Serie podglądów zachodzą na siebie. W skali 1∶1 sprawdzono 17 różnych klatek (71–73, 238, 240, 242, 300, 330, 350, 357, 359, 437–439, 685–687). W kilku wycinkach kadru widoczna była głównie obudowa lub tło. Wszystkie podglądy pozostały w pamięci. Punkty odniesienia Romeo pochodzą z wcześniejszej analizy 480 JPEG.

| ID i zależność | Film #354 i porównanie | Ocena i sprawdzenie |
|---|---|---|
| A02, A05 · ruch | 71–73 (1,183–1,216 s) obudowa szybko przesuwa się w bok. Na 72 jej obrys traci kształt. Powtórzyć dla 503–514. Porównać z JPEG 33–53, 448–480. | Wysoka pewność widocznej zmiany. Przyczyna rozmazania na 72 nieustalona. Porównać tę samą sekwencję przy identycznej bazowej liczbie klatek z generowaniem klatek i bez niego. Nie ustalono, czy było aktywne. |
| B01 · mieszany | Na 436–437 (7,266–7,284 s) widok bardzo szybko ciemnieje. Między 442 i 443 wygląd okularu się przełącza, podobnie 1096–1097. Przy wejściu na 513–516 pojawia się obraz. | Duża pewność kolejności. W Romeo także występuje szybki zanik 448–449. Zgodnie z uwagą gracza w tej próbie wyjście ma pokazywać krótkie zwężanie. Sprawdzić ruch granicy pola wewnątrz obudowy. |
| A03 · mieszany | Przy obrocie na 115–434 obudowa zmienia pozycję. Wzorzec 95–124 i 160–204. Gracz ocenia ruch jako zbyt sztywno związany z kamerą. | Średnia pewność co do wielkości przesunięcia. Porównać identyczne wejście sterujące i hamowanie. Film nie mierzy opóźnienia myszy. |
| A04, B04 · mieszany | 685–687 (11,417–11,451 s) widać rozjaśnienie i ruch tła w środku, znak jest czytelny. Wzorzec 126–155 i 205–220 ma zasłonięcia oraz powrót widoczności. | Wysoka pewność dla tych kadrów. Nie ma śladu zdarzeń gry przypisanego do każdego błysku. Sprawdzić przy stałym tle osobno reakcję modelu i obrazu po jednym oraz kilku zdarzeniach. |
| B07–B09 · mieszany | Na 350, 357, 359 widać zagięcie roślinności w wąskim pasie. Brak porównywalnego źródła z JPEG 282–285. | Dopisano rozdzielenie kanałów na życzenie gracza. Przyczyna barwnych obwódek w oryginalnym nagraniu pozostaje nierozstrzygnięta. Porównać neutralną linię przy brzegu i w centrum, także poza szkłem. |

**Pomiar ruchu.** Dla 585 klatek dopasowano górny wycinek obudowy 94 × 32 px w obrazie 480 × 270, według średniego błędu bezwzględnego co drugi piksel, z krokiem przesunięcia odpowiadającym 8 px oryginału. Na 115–434 względem 115 przesunięcie w poziomie wynosiło od −184 do +192 px i w pionie od −72 do +32 px. Metoda nie rozdziela przesunięcia, zmiany skali i obrotu. Dla 650–914 użyto nowego wzorca z 650. W krótszym oknie 680–696 różnica między skrajnymi położeniami to 0 px w poziomie i 16 px w pionie w granicach rozdzielczości pomiaru.

**Pomiar zasłonięcia.** W centralnym kwadracie 100 × 100 px po pomniejszeniu na 437 około 53% pikseli miało jasność poniżej 14 w skali 0–255. Dla każdego z 213 kadrów 668–880 udział ten wyniósł po obcięciu do pełnych procentów 0%. To lokalne porównanie z widoczną czernią z tego samego filmu. Nie wyklucza cienia na brzegu, wpływu dymu ani przesunięcia koła. Wartość 14 nie jest progiem odbioru.

## Mechanizmy i ograniczenia

- **A02, A03, A05.** W `ogsr_engine/Include/romeo_ads.h` zmieniono Gesture i Controller::Step. Poziome dojście trwa teraz 34% czasu wejścia zamiast 20,5%. Ograniczono początkowe opuszczenie warstwy oraz rozłożono zmianę rozmiaru na dłuższy czas. Nawroty przejmują również bieżące otwarcie. Wzmocniono reakcję obudowy na obrót, skracając stałe czasowe wygładzenia z 85 i 95 do 52 i 58 ms. Znak i scena mają wspólną, mocniejszą kompensację ruchu obudowy. Nie dodano filtra wejścia myszy. Ruch przy biodrze pozostaje na poprzedniej ścieżce.
- **B01.** W #354 flaga wyjścia od razu zerowała otwarcie. `ogsr_engine/xrGame/Weapon.cpp` w GetHudFov korzysta przy wyjściu z wartości dla widoku ADS, ponieważ OnZoomOut zeruje zoom od razu. PipScope_UpdateZoom utrzymuje podczas zmiany rozmiaru bufor i tryb optyczny. W `Actor.cpp` rozmiar obudowy jest odświeżany po aktualizacji HUD. `romeo_view` wylicza przecięcie dwóch pól, w tym przesuwającego się otworu. Czas otwierania to 30% przejścia po wstępie, zamykania 20,5% powrotu. Dłuższy czas aktywności PiP może podnieść koszt przejścia.
- **A04, B04.** W #354 kolejny impuls nadpisywał wiek poprzedniego, a dodatkowy cień zależał od pionowego wychylenia. `WeaponMagazined.cpp` w OnShot przekazuje teraz zdarzenie do aktywnego sterownika przed wyszukiwaniem slotu w ImmersionMotion. Controller::UpdateWaves sumuje do ośmiu krótkich przebiegów, ogranicza amplitudę, dodaje jeden powrót o mniejszej amplitudzie i osobno liczy zasłonięcie. `g_pip_kick` skaluje tylko ruch modelu na tej ścieżce. W `HudItem.cpp` druga składowa `s3ds_pip_romeo_view` przesyła teraz zasłonięcie 0–1. Wymaga wspólnej aktualizacji programu i shaderów. Przy wyłączonym sterowniku lub braku zgody HUD na bezwładność ta reakcja nie jest aktywna. Nie potwierdzono ustawień z filmu.
- **B07–B09.** W `gamedata/shaders/r3/pip_romeo.h` funkcja romeo_front zaczyna uginać obraz od 79% promienia, wcześniej od 85,5%. Maksymalny współczynnik przesunięcia wzrósł z 0,092 do 0,145. W pasie dochodzą dwa pobrania dla czerwieni i błękitu. Nie rozdziela się kolorów znaku. Efekt działa w zwykłym widoku PiP z aktywnym szkłem, niezależnie od starej opcji chromatycznej. Tryby specjalne mogą korzystać z własnego próbkowania. Nie dodano odbić zza kamery.

## Sprawdzenie przed uruchomieniem gry

Porównano reakcję poziomą sterownika ze stanem #354 dla 80 ms stałej wartości wejściowej 0,16 rad/s, przy pełnym ADS bez chodu, po czym wyzerowano wejście na 160 ms. Wartość bezwzględna dodatkowego przesunięcia X po 80 ms wzrosła z 2,659 do 6,329 mm w jednostkach modelu. Po kolejnych 160 ms pozostało 0,292 mm względem 0,405 mm poprzednio. To obliczenie jednej składowej, bez projekcji, obrotu i interpolacji wyświetlanego obrazu.

Niezależnie przeliczono maskę dla 196 321 próbek koła jednostkowego z krokiem 0,004, przy zerowej głębokości, przesunięciu i składowych stycznych oraz pełnym udziale tunelu. Dla otwarcia 0, 0,25, 0,50, 0,75 i 1 średnia przepuszczalność bez impulsu wyniosła odpowiednio 0,000, 0,052, 0,250, 0,597 i 0,972. Dla pełnego otwarcia 43 ms po syntetycznym zdarzeniu uzyskano następujące wartości.

| Wejście do testu | Zasłonięcie ze sterownika | Średnia przepuszczalność |
|---|---|---|
| Pojedynczy impuls 0,6 | 0,525 | 0,766 |
| Pojedynczy impuls 1,0 | 0,875 | 0,087 |
| Pojedynczy impuls 1,6 | 1,000 | 0,000 |
| Dwa impulsy 1,0 z odstępem 90 ms, pomiar po drugim | 1,000 | 0,000 |

To sprawdzenie równań z pominięciem GPU. Przepuszczalność dotyczy sceny przed połyskiem i pozostałymi warstwami szkła. Tabela nie przewiduje jasności nagrania. Szczególnie istotne jest sprawdzenie, czy pojedyncze zdarzenie nie zasłania zbyt dużo i czy seria pozostawia przerwy w zasłanianiu.

## Próby w grze do wykonania

1. Na tej samej scenie dla #354 i #355 zanotować rozdzielczość, ustawienia generowania klatek, skalowania i blokady klatek, model HUD oraz materiał. Upewnić się, że działają 3DSS PiP i ruch HUD, a `g_immersion_motion`, `g_pip_romeo_motion`, `g_pip_romeo_field` i `g_pip_romeo_glass` mają wartość 1. Sprawdzić również wartość `g_pip_kick`.
2. Uruchomić [romeo_pip.imr](../../tools/immersion_test/scenarios/romeo_pip.imr). Zestawić normalne wejście i wyjście z nawrotem w połowie, spoczynek przy biodrze przed i po cyklu, ruch przy wolnym obrocie i zatrzymanie. Na granicy szkła obserwować linię na tle nieba. Sprawdzić wszystkie trzy materiały, czas klatki i zdarzenia tuż przed przełączeniem widoku.
3. [romeo_pip_pulse.imr](../../tools/immersion_test/scenarios/romeo_pip_pulse.imr) zawiera odcinki spoczynku, pojedynczego naciśnięcia, przytrzymania i powrotu. Używa wejścia gry. Liczba wywołań OnShot zależy od stanu gry. Sprawdzono składnię poleceń względem istniejącego scenariusza fire.imr, unikatowość siedmiu markerów i pary wciśnięcie–zwolnienie. Scenariusz dodano po kompilacji, nie wchodzi do ZIP.
4. Powtarzać próby, wyłączając na raz tylko jedną funkcję. Przy `g_pip_kick 0` i aktywnym sterowniku powinno pozostać samo zasłanianie związane ze zdarzeniem. `g_pip_romeo_field 0` przywraca poprzednią projekcję i cień. `g_pip_romeo_glass 0` przywraca poprzedni sposób rysowania krawędzi. Wyłączenie `g_pip_romeo_motion` zmienia też źródło danych dla pola. Przywracać pierwotne wartości po każdej próbie.
5. Osobno ocenić odczuwalny ciężar, zatrzymanie i ewentualne wrażenie pływania. Brak osobnego stanowiska OGSR do prób. Nie wykonano instalacji testowej, odtworzenia scenariuszy, pomiaru kosztu klatki ani kontroli wizualnej #355 w grze.

## Kompilacja, instalacja testowa i powrót

[OGSR-7b5d6e42-355.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49842803457/artifacts/17023551336) · [Actions #355](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49842803457) · `7b5d6e420f931e5b5ed4641cc0721fd4bb6bdb05`

- Zdalnie na `feature/romeo-ads-optics` w obu zadaniach wykonano `msbuild Engine.sln /t:Rebuild /p:Configuration=Release /p:Platform=x64`. Zmienna CONFIGURATION_GA odpowiednio Release i ReleaseTracyProfiler. Drugi log zawiera TRACY_ENABLE. Zero błędów, 238 i 236 ostrzeżeń. ZIP pochodzi z Release. Publikacja wydania pominięta.
- Wynik 74/74 testów, w tym 14 w tests/test_romeo_ads.cpp. Dodano sprawdzenie reakcji na obrót i zatrzymanie, nakładania bez wyzerowania, reakcji pola przy wyłączonym ruchu po strzale, nawrotu w trakcie otwierania i ograniczenia amplitudy dla kilku częstotliwości aktualizacji. Dostosowano testy przejść do stopniowego zwężania.
- FXC ps_5_0 skompilował trzy pełne materiały. Odnotowano 56 ostrzeżeń, w tym X4000 o możliwości użycia niezainicjalizowanych zmiennych. Po pominięciu numerów wierszy i czasu zestawy ostrzeżeń w FXC i obu zadaniach MSBuild są takie same jak w #354.
- Sprawdzono gałąź, SHA i numer uruchomienia. ZIP ma 43981990 bajtów, SHA-256 `152282e6be308b7241bc507ec5c766f1afe33c12b0675a0e92888d648a91c7d6`. Zweryfikowano sumy ośmiu plików z logu, ich ścieżki, CRC oraz zgodność treści shaderów z Git po ujednoliceniu końców wierszy. Porównano zawartość z #354 w pamięci. Zapisano lokalnie tylko ZIP.
- Przy wyłączonej grze zachować na kopii testowej #354 poprzednie wersje pięciu zmienionych plików z tabeli. Zastąpić te pięć plików razem, względem katalogu gry. Przywrócić razem z kopii lub #354, aby wycofać próbę. DLL są identyczne.

| Ścieżka w ZIP | Zmiana od #354 | SHA-256 |
|---|---|---|
| `bin_x64/xrEngine.exe` | zmieniony | `cf24797b8de1f3200157c9a26703c253440e2317d1cca7f283c8f47ac366f249` |
| `bin_x64/nvngx_dlss.dll` | bez zmian | `be6e434a94ca32499515eb62ca0e6c274526055d568d0426e4c652dcdfb6ee6e` |
| `bin_x64/OpenAL32.dll` | bez zmian | `c5b7aa0c5237c4d202f798fe7825f59af5bb4b9a1ac1e654e7011908843fbb83` |
| `bin_x64/dbghelp.dll` | bez zmian | `3ce12537291b46af6914ea6865f176d9528cd7707c752fca8be96ad2a7562220` |
| `gamedata/shaders/r3/3dss_reticle.ps` | zmieniony | `30774e703836779ce3136801d4dc458a0e9e677e4ea7ac1f81fbb44de8568926` |
| `gamedata/shaders/r3/3dss_reticle_pso.ps` | zmieniony | `56614e4baf2f6576e23fc0d3fdc627dfd90d04b82289f7ba3c6622315c5bdf57` |
| `gamedata/shaders/r3/3dss_reticle_susat.ps` | zmieniony | `bbaeb853a9b93c2145fced45cd7b7773d4134aa427f9bbd9dd9f262d84e738d0` |
| `gamedata/shaders/r3/pip_romeo.h` | zmieniony | `50750e2a557185ac9345347e246bc49e8d9abd114b04e5943fe4ea36c41c3e50` |
