# Porównanie filmu z #344 z materiałem Romeo i druga próba PiP

**W #344 model pokonuje większość drogi w bok w około 0,1 s. Potem zbyt długo patrzymy przez mały, rozmyty fragment szkła.** W Romeo przy odsłanianiu sceny model nadal wędruje w górę. Pośrodku przejścia maleje, a później wraca w prawo i rośnie. Dwa podobne położenia końcowe nie wystarczają do oceny ruchu.

[Próba #344](07_PROBA_PIP.md) · [kod porównywany z filmem](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/tree/6e23dbbb288b3c7040861e9f894abf0dc09f3368) · [zmiany drugiej próby](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/compare/234bd15a9e2bcafba2e6d419115d5045ebf3830f...36230fd0949b8b0400a7340cc82cd20dbbb2232e)

## Materiał i ograniczenia

- Nagranie oznaczone przez autora jako #344 ma 3840 × 2160, HEVC, 1108 zdekodowanych klatek od 0 do 18,450 s według czasu prezentacji. Odstępy około 14,8–18,4 ms. Podgląd całego odcinka co 0,6 s obejmował 31 obrazów. Sprawdzono dokładniej wejście, wyjście i wybrane ruchy w środku, w tym sąsiednie klatki 1,067–1,250 s i 16,833–17,016 s. Dla 302 próbek co trzecią klatkę w zakresie 1,8–16,86 s dopasowano fragment górnej obudowy do wzorca z początku tego zakresu. Krok przesunięcia 8 px. Dodatkowo dopasowano okrąg w 20 punktach przy wejściu i wyjściu.
- Romeo obejmuje 480 ponownie odczytanych JPEG 3840 × 2160. Powtórzono lokalne dopasowanie obwodu dla 480 plików. Powrócono wzrokowo do 44 wskazanych pozycji z wejścia, ruchu i wyjścia, z tego 16 w powiększonych wycinkach. Pierwsze oględziny w pełnej skali opisuje [04](04_WZORZEC_WIZUALNY.md). Nowe porównanie dotyczy kształtu i ruchu. Nie liczono nowych kontroli w skali 1∶1.
- Dopasowanie wyszukuje jasny skok na krawędzi okręgu w 128 kierunkach na obrazie 960 × 540. Punkt startowy pochodził z oględzin albo z poprzedniego dopasowania. Poniżej podano orientacyjne środki w pikselach oryginalnego kadru od lewego górnego rogu. Algorytm może przeskoczyć z obudowy na brzeg szkła, zwłaszcza w rozmyciu lub przy zmianie kąta. Nie porównujemy dokładnych promieni różnych modeli. Ujęcia różnią się pozą, tłem, kadrowaniem i ruchem kamery. Brak zapisu wejścia, ustawień i pełnego logu uruchomienia #344. Nie przypisujemy różnic opóźnieniu sterowania.
- Instalację Romeo ponownie sprawdzono w aktywnym profilu. Odczytano lokalnie M620 `scripts/ver_ads_eft_bs.script:194–266,271–292,299–400` i M395 `shaders/r3/models_scope_reticle.ps:157–176,760–800,969–985,1001–1043,1054–1089`. Oznaczenia według [03](03_MATERIALY_ROMEO.md). Czas warstwy animacji jest modyfikowany przez skrypt, a widoczność obliczana m.in. z kierunku w przestrzeni szkła. Kod nie dowodzi identycznej konfiguracji w filmie. Nagranie i podglądy pozostały lokalne.

## Różnice i kontrprzykłady

| ID | Obserwacja w #344 | Romeo | Ocena i sprawdzenie |
|---|---|---|---|
| R1 · ruch | 1,067 s około (2930,1170), 1,166 s (1930,1110), 1,216 s (1780,1070). Dominujący ruch w bok. | 33 (2040,1730), 39 (1780,1440), 43 (1790,1230), 53 (1800,1040). Ruch poziomy wyhamowuje przy dalszym wznoszeniu. | Wysoka pewność różnicy. Część wynika z pozy początkowej. W #349 sprawdzić osobno początek, chwilę dojścia w poziomie i dalsze wznoszenie. |
| R2 · mieszany | 1,116–1,166 s czerń, 1,183 s małe okno. Na 1,333–1,567 s lewa część pozostaje rozmyta, prawa zasłonięta. 1,650 s odsłonięcie, 1,700 s ponowne mocne przygaszenie, od około 1,800 s stabilniej. | 43–49 pierwsze szczegóły sceny, na 53–60 scena pozostaje widoczna przy mniejszej obudowie. 68–83 znak i wnętrze nadal się zmieniają. | Wysoka dla przebiegu, średnia dla podziału przyczyn. Porównać pole włączone i wyłączone przy identycznym torze. Oddzielić zmianę ostrości od jasności. |
| R3 · ruch | 2,5–3,8 s scena przechodzi od jasnego nieba do konstrukcji. Dopasowanie górnej części obudowy nie wykazało przesunięcia przy kroku 8 px. W 6,8–8,5 s poziom zmienia się o około jeden krok. | 90–124 i 151–190 także mają odcinki spokojne. Przy 125–150 oraz 191–244 widać większe zmiany pozy i wielkości. | Umiarkowana pewność wniosku o reakcji modelu. Nie znamy prędkości wejścia gracza. Sprawdzić tę samą powolną i szybką zmianę widoku w obu buildach. |
| R4 · mieszany | Przy 12,950 s obudowa unosi się i scena niemal znika. Około 13,050 s obraz wraca. Przy 15,300 s i 15,750 s widać też przejściowe rozmycie. | 124 → 129 → 135 → 138 → 142 oraz 203–209 pokazują przygaszenie i powroty, z innym rozkładem światła. | Zjawisko występuje również w #344. Brak podstaw, by wymuszać drugie przygaszenie zegarem. Sprawdzić, czy pozostała reakcja na gwałtowny ruch po ustaleniu pozy. |
| R5 · obraz mieszany | 2,600–3,200 s i 14,550–15,150 s szerokie zagięcie prostych elementów, miejscami podwójny jasny kontur na obwodzie. | 282–285 i 310–316 widać wąski kolorowy łuk. W #344 brak analogicznego źródła w podobnej scenie. | Wysoka dla zagięcia, nierozstrzygnięta dla zgodności kolorowego łuku. Sprawdzić kratownicę na tle nieba i osobno małe jasne źródło w czterech sektorach. |
| R6 · ruch | 16,866 s jeszcze otwarte pole, 16,883 s rozszczepiona sylwetka, 16,900 s ciemne szkło daleko na prawo. Około 17,000 s powraca podstawowy materiał. Dół około 17,166 s (2950,1290), powrót do 17,350 s. | 448 → 449 widok gaśnie od razu. 454 (2280,1370), 466 (2260,1810), 480 (2090,1550). | Szybkie zniknięcie jest pożądane. Kierunek i rozkład czasu modelu różne. Przy 1,083 i 16,883 s widać nakładające się kontury. Przyczyna nierozstrzygnięta. Powtórzyć bez generowania klatek i porównać sąsiadów. |

## Diagnoza i zmiany w 36230fd0

1. **R1, R6.** W #344 łuk był dodawany do przesunięcia wykładniczego. Przy czasie obrotu 0,2 s i stałej poziomej 0,03 s wzór pokonuje ok. 96% drogi w 0,1 s. To przykład z kodu, bez założenia takiej wartości w filmie. Dodatkowo rozmiar korzystał z szybkiego zegara zoomu. Teraz `ogsr_engine/Include/pip_dlssg_math.h:468–529` określa osobne wagi osi i skali. `ogsr_engine/xrGame/HudItem.cpp:925–959` przejmuje pozycję przy zmianie kierunku, a `Weapon.cpp:2137,2179–2182,2545–2548` korzysta z osobnego postępu modelu. Stan zoomu i współczynnik myszy pozostają na poprzedniej ścieżce. Wejście próbnie 0,72 s, wyjście 0,52 s. Przy standardowym mnożniku poziom dochodzi do celu po ok. 0,166 s, pion po 0,310 s, a skala kończy narastać po ok. 0,677 s. To czasy wag, po których nadal mogą działać inne warstwy. Pozycja spoczynkowa pozostaje właściwa danemu modelowi.
2. **R2, R4.** Poprzedni test sprawdzał jedynie, czy widać środek. Nawet przy dodatnim wyniku większość szkła mogła być ciemna. W `ogsr_engine/Layers/xrRender/SkeletonX.cpp:1365–1392` podczas wejścia zmniejszono wpływ przesunięcia i zmiany głębokości, a małe odchylenia powodują mniej rozmycia. `pip_romeo.h` otwiera pole według postępu wizualnego. Zachowano możliwość pełnego zasłonięcia po ustaleniu pozy oraz szybkie zamknięcie przy wyjściu. Odbicia zza postaci pozostają osobnym zadaniem.
3. **R3.** W `ogsr_engine/xrGame/ImmersionMotion.cpp:829–830` niewielkie obroty silniej przesuwają model, a wzrost przy gwałtownym ruchu stopniowo maleje. Ryzyko zbyt częstego zasłonięcia przy ruchu. Sprawdzić wraz z R4.
4. **R5.** W trzech shaderach 3dss_reticle z `gamedata/shaders/r3` i wspólnym `pip_romeo.h` zagięcie rozpoczyna się przy 81% promienia zamiast 56%, maksymalna wartość przesunięcia maleje z 0,38 do 0,115. Obniżono udział słabo nasyconych konturów w łuku. Istnieje ryzyko osłabienia białych świateł. Porównać z wyłączonym g_pip_romeo_glass.

## Co sprawdzić najpierw

Na kopii testowej OGSR powtórzyć to samo wejście na tle tej samej konstrukcji. Zatrzymać kamerę, wykonać powolny obrót, potem krótki szybszy zwrot i powrót. Opuścić model, następnie sprawdzić szybkie przerwanie wejścia. Zachować rozdzielczość, FOV, materiał oraz ustawienia PiP. Porównać pierwszą czytelną klatkę, ruch obudowy po niej i moment powrotu do spoczynku. Osobno ocenić sterowanie. Nie dopasowywać ruchu całego obrazu do różnicy w położeniu wyjściowym pomiędzy modelami.

Użyć przełączników z [07](07_PROBA_PIP.md), kolejno g_pip_romeo_motion, g_pip_romeo_field i g_pip_romeo_glass, przywracając 1 po każdej próbie. Trzy zera odtwarzają wcześniejszą ścieżkę forka. Do bezpośredniego porównania z #344 potrzebny jest osobno zachowany pakiet #344 z kompletem shaderów. Nie mieszać wersji.

## Wynik #349 · 16 grudnia 2026

[OGSR-36230fd0-349.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49788645204/artifacts/16994189892) · [GitHub Actions](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49788645204) · [kod](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/36230fd0949b8b0400a7340cc82cd20dbbb2232e) · `36230fd0949b8b0400a7340cc82cd20dbbb2232e`

- Windows 2022 x64, MSBuild Release i ReleaseTracyProfiler zakończone powodzeniem. Odpowiednio 238 i 236 ostrzeżeń, po zero błędów. Polecenia i konfiguracja jak w [07](07_PROBA_PIP.md). Do paczki trafił Release.
- Testy jednostkowe 67/67, w tym 7 dla Romeo. FXC skompilował trzy shadery, 56 ostrzeżeń łącznie, żadne nie wskazuje bezpośrednio pip_romeo.h. Kompilacja poza grą nie obejmuje wszystkich wariantów ustawień.
- Nowe testy `tests/test_romeo_ads.cpp` sprawdzają kolejność głównego ruchu i wagę widoczności poza centrum. W dodatkowym obliczeniu sprawdzono średnią funkcji PupilVisibility na 785 349 punktach koła jednostkowego (krok 0,002). Testowe przesunięcie 0,36, promień 0,08, próg 2,5, głębokość 0,8, nachylenie zerowe, współczynnik przesunięcia dalszego koła 0,15, szerokości 0,08 i 0,30, pełna korekta wejścia. Średnia wzrosła z 0,350 do 0,929. Wynik dotyczy jednej maski przy zadanych danych. Nie jest pomiarem powierzchni obrazu na filmie ani prognozą zgodności z Romeo.
- Sprawdzono gałąź, pełny SHA, sumę archiwum, osiem ścieżek, sumy SHA-256 z logu, CRC oraz zgodność treści shaderów z Git po ujednoliceniu końców wierszy. Plik ma 43956626 bajtów. SHA-256 `3aa5ee9d2fc865d94bb4d86eb2d39cdd8a93bb0e42cd210bc56a4d7f32a5e499`.
- **Przejście z #344 i powrót.** Przy wyłączonej grze na kopii testowej zachować poprzednie wersje pięciu zmienionych plików i zastąpić je razem, względem katalogu gry. Powrót przez przywrócenie kompletu tych samych pięciu plików z #344 lub z kopii. Trzy biblioteki DLL są identyczne. Nie wykonano instalacji ani podmiany plików gry.
- **Brak testu w uruchomionej grze dla #349.** Film użytkownika dokumentuje wyłącznie #344. W dostępnych katalogach brak osobnego stanowiska OGSR do odtworzenia ujęcia. Nie potwierdzono poprawy wizualnej, wpływu na czas klatki ani odczucia sterowania.

| Ścieżka w ZIP | Zmiana od #344 | SHA-256 |
|---|---|---|
| `bin_x64/xrEngine.exe` | zmieniony | `d84346e44862f5c257667d0f128a9d924259fdfe7b8ac7b78c2eb13a3bc90d3c` |
| `bin_x64/nvngx_dlss.dll` | bez zmian | `be6e434a94ca32499515eb62ca0e6c274526055d568d0426e4c652dcdfb6ee6e` |
| `bin_x64/OpenAL32.dll` | bez zmian | `c5b7aa0c5237c4d202f798fe7825f59af5bb4b9a1ac1e654e7011908843fbb83` |
| `bin_x64/dbghelp.dll` | bez zmian | `3ce12537291b46af6914ea6865f176d9528cd7707c752fca8be96ad2a7562220` |
| `gamedata/shaders/r3/3dss_reticle.ps` | zmieniony | `ccb61ee2fcfc896e14672ce038da7ac5f9d1dcaee8967c7fa5064192b81f94d8` |
| `gamedata/shaders/r3/3dss_reticle_pso.ps` | zmieniony | `5cb270204f721630a9178ff089f004c0be872d9c8bd0f403b88506d60c34046a` |
| `gamedata/shaders/r3/3dss_reticle_susat.ps` | zmieniony | `7e6d7cb44b3073498e85effbe61aaf2fb1a29cdeba7df794b78e79bc1acb5e0a` |
| `gamedata/shaders/r3/pip_romeo.h` | zmieniony | `e6f117a6df79e20683a7b513ab0d19d393ef16b9760a4ef3bd2e1173d1c7957b` |
