# A03 · Ruch modelu względem tła podczas obrotu i hamowania

## Wynik porównania

W badanych fragmentach z #368 okular przemieszczał się w bok bardziej niż w materiale porównawczym. Jednocześnie jego przechył ściślej podąża za chwilową prędkością tła. W nagraniach opisanych przez gracza jako scope-axis przechył rozwija się dłużej, a obudowa jeszcze zmienia pozorną wielkość, gdy tło prawie stoi. Warto porównać 4,27–4,50 s w Astra 6.3, 14,60–15,20 s w pierwszym nagraniu scope-axis i 7,40–7,95 s w drugim. To wskazuje, że zwiększenie przesunięcia w bok nie rozwiązuje problemu.

#373 rozdziela reakcję przodu modelu, przechył i ruch w głąb na wzór scope-axis. Przy zatrzymaniu każdy z nich zachowuje własną prędkość. Nowy log obejmuje również fazę przed zatrzymaniem i wszystkie drobne korekty. Wynik w uruchomionej grze pozostaje do sprawdzenia.

## Materiał i pomiar

W folderze były trzy pliki 3840 × 2160 oznaczone 60 kl./s. Przypisanie wersji do filmów pochodzi od gracza. Obejrzano po dziewięć próbek każdego nagrania oraz odpowiednio trzy, cztery i trzy dodatkowe wycinki w podglądzie. Pomiary w pamięci na obrazie 960 × 540 obejmowały co drugą klatkę z całego filmu i ponowną analizę krótkiego odcinka już bez pomijania klatek. Nie zmieniano plików. Nie dodano nowych oględzin 1:1 ani pomiarów JPG Romeo.

| Film | Klatki źródła | Próby co drugą klatkę | Przyjęte dopasowania obudowy | Dodatkowy przebieg ciągły, indeks od 0 |
| --- | ---: | ---: | ---: | --- |
| Astra 6.3, #368 | 998 | 499 | 321 | 242–305, 64 klatki |
| scope-axis, 12.48.29.03 | 1222 | 611 | 555 | 864–933, 70 klatek |
| scope-axis, 12.50.38.04 | 1437 | 719 | 456 | 429–485, 57 klatek |

Przebiegi częściowo się pokrywają. Nie sumować ich jako niezależnych klatek. Mierzono położenie, orientację i skalę obudowy z sześciu fragmentów, z dopasowaniem szablonów i odrzucaniem odstających punktów przez RANSAC. Do analizy ogólnej przyjęto co najmniej cztery zgodne punkty, średnią korelację zgodnych szablonów od 0,72 oraz skalę od 0,90 do 1,10. To kryteria jakości śledzenia, nie kryteria zgodności gry. Duże wychylenia, opuszczenie modelu, inny wygląd okularu i przesłonięcia obniżają pokrycie. Drugi film porównawczy ma inny kształt obudowy. Skalę odnoszono do szablonu z danego filmu.

Prędkość tła przybliża mediana przepływu optycznego Lucas–Kanade z dwóch pasów po bokach kadru, poza lunetą. W analizie zależności od ruchu w poziomie odrzucono próbki z mniej niż 30 punktami tła i skokami większymi lub równymi 65 px w poziomie lub 25 px w pionie na krok. Obliczono korelację Pearsona z odwróconym znakiem ruchu poziomego tła przy przesunięciach od −3 do +10 próbek po około 33 ms. Dla każdej pary wymagano dwóch poprawnych dopasowań. To opis tych konkretnych ujęć, bez wnioskowania o opóźnieniu sprzętu.

| Film | Przesunięcie w czasie dające najwyższą bezwzględną korelację przechyłu | Korelacja | Liczba par | Analogiczny wynik dla skali |
| --- | ---: | ---: | ---: | --- |
| Astra 6.3 | ok. 33 ms | 0,896 | 300 | ok. 33 ms, −0,306 |
| 12.48 | ok. 100 ms | 0,955 | 552 | ok. 167 ms, −0,922 |
| 12.50 | ok. 100 ms | 0,874 | 419 | ok. 200 ms, −0,712 |

Korelacja nie rozdziela działania kamery, ruchu rąk, zmian perspektywy i wpływu projekcji HUD. Nie znamy rzeczywistej historii myszy w tych filmach. Tempo i kierunki obrotów różnią się między próbami. Trzy filmy nie są zsynchronizowane z logami.

## Sprawdzenie krótkich odcinków

- **Astra 6.3.** Między 4,267 a 4,400 s współrzędna X środka dopasowanej obudowy względem szablonu zmienia się z −24,6 do +27,8 px w podglądzie. W 4,500 s wynosi +11,4 px. W 4,267 s zgodne są cztery z sześciu punktów. Widać szybką zmianę strony, mimo że tło hamuje bez porównywalnego nawrotu.
- **12.48.** Największy poziomy ruch tła w tym fragmencie wypada przy 14,750 s. Przechył osiąga maksimum przy 14,867 s, X przy 14,900 s, a skala minimum przy 14,917 s. Między 14,600 i 14,867 s zmiana przechyłu wynosi około 3,31°. Gdy tło już prawie stoi, przechył i rozmiar obudowy nadal wracają. W 15,200 s przechył jest bliski początkowemu.
- **12.50.** Około 7,633 s tło niemal się zatrzymało, a przechył wynosi około −1,27° względem szablonu. W 7,700 s obudowa nadal odchodzi w bok. W 7,950 s przechył jest bliski zeru. W tym filmie relacja między samym X a ruchem tła jest słabsza. Najbardziej powtarzalne są przechył oraz późniejsza zmiana skali.

## Diagnoza #368

Oba dostarczone logi mają wersję 3.368 i aktywne podparcie. W pierwszym jest 7 par wpisów `romeo_stop` / `romeo_lens`, w drugim 15. W klatkach silnika 416 i 418 pierwszej sesji środek szkła ma X około −7,54 i −7,68 mm w układzie HUD. W drugiej sesji pomiędzy 767 a 769 X rośnie z +3,56 do +5,23 mm, a w 776 maleje do +0,82 mm. Przesunięcie docierało do szkła. Samo stwierdzenie, że geometria się ruszała, nie odpowiadało na pytanie o odczucie prowadzenia.

Najdłuższe z sześciu okien kończy się przy 241 ms. Poprzedni rejestrator uruchamiał się dopiero po przekroczeniu progów i przerywał zapis przy kolejnej korekcie. Nie ma pełnego dobiegu, ruchu przed zatrzymaniem ani danych wejściowych. [Wynik testu #368](16_PED_PO_ZATRZYMANIU.md) pokazywał przejście przez środek w obliczeniach. Nowe nagrania przemawiają przeciw traktowaniu wielkości tego przejścia jako miary ciężaru.

## Kod i decyzje

Podstawą porównania są [ImmersionMotion.cpp z gałęzi scope-axis](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/b7e95abe35dfddf9fdbc063dfe359f3ce39d03c0/ogsr_engine/xrGame/ImmersionMotion.cpp#L718-L778) oraz [dwie osie obrotu w tej wersji](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/b7e95abe35dfddf9fdbc063dfe359f3ce39d03c0/ogsr_engine/xrGame/ImmersionMotion.cpp#L858-L956). Odczytano rewizję `b7e95abe35dfddf9fdbc063dfe359f3ce39d03c0`. Nie ustalano SHA nagranych wersji. Na bazie niczego nie zapisano.

1. [PanMotion](../../ogsr_engine/Include/romeo_pan.h) używa filtrowanej prędkości widoku z istniejącej ścieżki kamery i tego samego rozwiązania sprężyny co scope-axis. Dla podstawowych ustawień współczynniki częstości obrotu, przechyłu i głębokości wynoszą 16,5, 10,8 i 15 przed uwzględnieniem sztywności i masy. Z jest napędzane przez wcześniejszy kąt według `AdsPushZ`. Dzięki temu przy równym obrocie utrzymuje się przechył, a głębokość dochodzi później. Nie dodawano opóźnienia do kamery.
2. [ComposePipPan](../../ogsr_engine/xrGame/ImmersionMotion.cpp) obraca wokół punktu pomiędzy prawą dłonią i przodem modelu. Osobno wyznacza oś przechyłu z modelu. Pojedynczy obrót całego chwytu nie zastępuje już obu osi. Wyłączono w tym trybie poprzednie boczne przesunięcie od prędkości widoku i dynamiczny tor `Carry`. W spoczynku obrót kamery nie zasila po raz drugi ruchu barków mierzonych w układzie oka. Pozostawiono warstwy animacji Romeo, dotychczasowe przejścia oraz reakcje na zdarzenia.
3. [Końcowa reakcja przodu](../../ogsr_engine/Include/romeo_hands.h) w trybie 1 zachowuje 18% szybkiej składowej #368 po ograniczeniu amplitudy, gdy nie ma wkładu barków. To wybór projektowy do sprawdzenia. W trybie 2 pozostaje sam tor prowadzenia z bazy wraz z pozostałymi warstwami PiP Romeo. Tryb 0 odtwarza tor #368. Wybrany fragment zachowania scope-axis dotyczy obrotu myszą w ADS, bez przenoszenia całej obsługi biodra, kamery czy optyki.

## Próba obliczeniowa i sprawdzenie z filmem

[Test C++](../../tests/test_romeo_ads.cpp) używa syntetycznego obrotu z wygaszeniem, przy 30 krokach na sekundę. Największa prędkość wypada w próbce 5, największy obrót w 7, przechył w 8, głębokość w 10. W próbce 13 przy zerowym wejściu przechył wynosi jeszcze −0,719°, a przesunięcie w głąb 4,549 mm. To odpowiedź samego toru prowadzenia na zadany sygnał. Nie obejmuje projekcji, geometrii dłoni, warstw animacji i pracy użytkownika w grze.

Dodatkowo przeliczono w pamięci sygnał z klatek 864–920 filmu 12.48. Wzięto poziomy ruch tła ze zmienionym znakiem i przeskalowano jego maksimum kolejno do 0,5, 1, 1,33 i 2 rad/s. Te cztery warianty sprawdzają wrażliwość na nieznaną skalę wejścia. Przyjęto 60 kroków/s, współczynnik masy 0,952, filtr 18 ms, ustawienia bazowe i zerowy ruch pionowy. W niezależnym przeliczeniu równań dla każdego wariantu szczyty przypadły na indeksy 885 (wejście), 889 (obrót), 892 (przechył) i 896 (głębokość). W tym samym fragmencie filmu skrajny przechył przypada na 892, a najmniejsza skala na 895. Zgodność kolejności w jednym ujęciu uzasadnia wybór przebiegu czasowego. Nie dowodzi zgodności amplitudy, wielkości obrazu, opóźnienia sterowania ani końcowego działania w grze.

## Log porównawczy

Przez pierwsze 30 s łącznego działania toru PiP, najwyżej 4800 kroków na uruchomienie, silnik zbiera próbki również podczas ruchu i kolejnych nawrotów. `g_pip_aim_path_log 1` pozwala kontynuować rejestrowanie po limicie. Wartość 0 przywraca limit. Wpisy łączyć przez `frame`, rozdzielając sesje gry, przedmioty, tryby i zerowania stanu. Udział modelu sprawdzać przez `scale`.

| Wpis | Co sprawdzić |
| --- | --- |
| `romeo_input` | Numer i czas klatki, identyfikator przedmiotu, tryb, reset, udział, suma zmian myszy i liczba wywołań obsługi w grze, prędkości widoku oraz sygnał po filtrze. Przy resecie agregaty myszy są odrzucane. |
| `romeo_pan` | Obrót, przechył, ruch w głąb, prędkości sprężyn, punkty obrotu i ruch aktora. |
| `romeo_hands_step` | Dodatkowy ruch dłoni po animacji, w tym wkład starego toru. |
| `romeo_final` | Czy aktywna ścieżka dotarła do macierzy przedmiotu i jaki jest kierunek jego osi. |
| `romeo_lens` | Środek, normalna, promień i skala aktywnego okularu w przestrzeni HUD. |

`mouse` i `events` pochodzą z [IR_OnMouseMove](../../ogsr_engine/xrGame/ActorInput.cpp) dla aktywnego modelu PiP. Są to sumy względnych zmian raportowanych przez grę, bez pozycji kursora na pulpicie. Zera przy braku zdarzeń trzeba odróżniać od znoszących się zmian w tej samej klatce. `view` używa kolejności poprzedni–bieżący, a `filtered` bieżący–poprzedni i zegara aktualizacji kamery. Przed porównaniem odwrócić znak jednej serii. Rozbieżność zegarów może wskazać powtarzanie tej samej próbki. Zapis nie mierzy czasu od urządzenia do wyświetlacza.

Jeżeli po ustaniu wejścia nadal pracują sprężyny, porównać ruch osi i środka szkła. Przy ruchu obudowy bez zmiany osi sprawdzić translację i przechył. Kierunek osi sam nie wykrywa obrotu wokół niej. Jeżeli środek szkła zmienia położenie, a obudowa na filmie pozostaje nieruchoma, sprawdzić końcową projekcję i kompozycję. Brak rejestracji szkła w danej klatce pozostawić jako brak danych.

## Weryfikacja i powrót do poprzedniego stanu

[OGSR-a94ebb1e-373.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50048964390/artifacts/17115472156) · [Actions #373](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50048964390) · `a94ebb1ec441deb05133a45c14203663b5648f51`

Kompilacje Release i ReleaseTracyProfiler zakończyły się bez błędów, odpowiednio z 238 i 236 ostrzeżeniami. Przeszło 92 z 92 testów, w tym 32 dotyczące Romeo. FXC skompilował trzy warianty z repozytorium i ponownie po rozpakowaniu ZIP-u. Każdy przebieg zgłosił 56 ostrzeżeń. Liczby ostrzeżeń odpowiadają #368. Gry nie uruchamiano. Instalacja pozostała tylko do odczytu.

ZIP ma 44 007 832 bajty. SHA-256 `a3d12cdacce33376dfa7a13a7af96504aa4bb094d967fd888f9baf5f4a777df4`. Zweryfikowano gałąź i commit, jedenaście ścieżek, sumy SHA-256 paczki i plików, CRC oraz zgodność siedmiu zasobów z Git. W EXE odszukano nazwę przełącznika i pięć oznaczeń logu. Nie oznacza to, że każdy wpis powstanie w dowolnym trybie gry.

Względem kompletnego #368 zmienił się tylko `bin_x64/xrEngine.exe`. W sprawdzonej instalacji 17 grudnia różniły się następujące pliki.

- `bin_x64/xrEngine.exe`
- `gamedata/shaders/r3/3dss_reticle.ps`
- `gamedata/shaders/r3/3dss_reticle_pso.ps`
- `gamedata/shaders/r3/3dss_reticle_susat.ps`
- `gamedata/shaders/r3/pip_eyecup.h`
- `gamedata/shaders/r3/3dss.s`

Przed podmianą zachować oryginały poza grą. Użyć spójnego zestawu z #373. W razie wycofania przywrócić razem wszystkie zastąpione pliki. Nie łączyć shaderów z innym nagłówkiem okularu.

## Próba w grze

W logu sprawdzić oznaczenie 3.373 i `mode=1`. Z tą samą lunetą wykonać powolny obrót, krótki szybki ruch i zatrzymanie, zmianę kierunku oraz ruch pionowy. W pierwszej próbie pozostać w miejscu. Porównać chwilę maksymalnego przechyłu i powrót obudowy ze wskazanymi fragmentami. Osobno ocenić sterowanie po zatrzymaniu, wyprzedzanie przodu, obraz wewnątrz okularu i ewentualne zbyt częste zaciemnienia.

Do próby A/B pozostawić `g_pip_romeo_support 1`, `g_pip_romeo_momentum 1` i `g_immersion_ads_wpn 1`. Ustawienie `g_pip_romeo_pan 0` przywraca prowadzenie #368, `2` pozwala ocenić tor bazowy bez szybkiej składowej, `1` przywraca domyślny wariant #373. Po zmianie odczekać do ustalenia pozy. [Scenariusz](../../tools/immersion_test/scenarios/romeo_pip_body.imr) powtarza ten sam sygnał w sekcjach `previous_pan`, `axis_pan` i `axis_fast_front`. Nie wykonano go w grze.
