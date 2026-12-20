# #395 · Wyłącznik sprężyn i próg utraty ostrości

W ADS PiP można wyłączyć sprężyste wychylenia od obrotu myszy i nadal korzystać z rozmycia przy większej korekcie celowania. Małe poprawki kierunku powinny pozostawić obraz ostry. Chód i strzały działają niezależnie od progu myszy.

## Konsola

| Polecenie | Domyślnie | Działanie |
| --- | --- | --- |
| `g_pip_springs` | 1 | 0 wyłącza wychylenia od myszy wraz z powrotem i odbiciem. 1 przywraca wybrany wcześniej wariant. |
| `g_pip_move_threshold` | 0.5 | Zakres 0–5 stopni. Przy 0 wystarczy każda korekta jak w #394. Większa wartość wymaga większej zmiany kierunku w ciągu 100 ms. |

[Rejestracja poleceń](../../ogsr_engine/xrGame/console_commands.cpp#L1858) i [wartości początkowe](../../ogsr_engine/xrGame/ImmersionMotion.cpp#L64). `g_pip_move_blur` i `g_pip_move_time` nadal regulują siłę oraz szybkość wyostrzania po ruchu. `g_pip_shot_blur` i `g_pip_shot_time` działają osobno. `g_pip_return_speed 0` przywraca sprężyny z #393. Wyłączenie ich w całości wymaga `g_pip_springs 0`.

## Przyczyna i zmiany

W #394 sam sygnał zmiany kąta przywracał pełne ustawione rozmycie. W logu w klatce silnika 574 przy zmianie około 0,008° odczyt `move` wynosił 0,55. To samo następowało przy drobnych korektach w klatkach 620, 622 i 624.

- [AimFocusGate](../../ogsr_engine/Include/romeo_ads.h#L91) liczy długość sumy wektorów obrotu z ostatnich 100 ms. Ruchy w przeciwnych kierunkach się znoszą. Wejście pochodzi z obrotu myszy po uwzględnieniu czułości. Ruch animacji modelu, sprężyny i odrzut kamery nie doliczają się do progu.
- Po przekroczeniu progu efekt podtrzymuje się do spadku poniżej 60% tej wartości. Przy ustawieniu domyślnym odpowiada to 0,3°. Po 16 ms bez ruchu myszy aktywny pomiar zaczyna się od nowa i obraz wyostrza się zgodnie z czasem użytkownika. Eliminuje to ponowne pobudzenie przez pojedynczą korektę tuż po dużym obrocie. Zmiana progu czyści historię pomiaru.
- [PanMotion::SetEnabled](../../ogsr_engine/Include/romeo_pan.h#L77) zeruje kąty i prędkości. [UpdateWeapon](../../ogsr_engine/xrGame/ImmersionMotion.cpp#L788) wyłącza też starsze reakcje na obrót, zachowując obliczenia obrazu. [SolvePipHands](../../ogsr_engine/xrGame/ImmersionMotion.cpp#L1426) pomija dodatkową reakcję rąk na obrót. Zostają chód, strzały i animacja wejścia oraz wyjścia z ADS. Ruch z biodra i shadery pozostały bez zmian.

## Sprawdzenie

W pomocniczej symulacji użyto 1754 próbek z logu #394. Odtworzono zmianę kąta z czasu klatki i prędkości widoku w klatkach z ruchem myszy. Jest to przybliżenie, bo log nie zawiera osobno kątów wszystkich zdarzeń. W pełnym ADS bez chodu zidentyfikowano 83 odcinki kolejnych klatek z ruchem, w tym 36 jednoklatkowych. Dla progu 0,5° rozmycie otrzymywało pobudzenie w 17 odcinkach. Żaden z 36 odcinków jednoklatkowych nie uruchomił efektu. Większa korekta od klatki 577 przekroczyła próg w 580. To kontrola jednego zapisu, bez oceny obrazu na żywo.

[Testy](../../tests/test_romeo_ads.cpp#L1155) obejmują zmianę stanu sprężyn podczas ruchu, stabilność progu przy 30–240 krokach na sekundę, przeciwne ruchy, skos, próg podtrzymania, pauzę przed drobną korektą i niezależną reakcję na strzał.

W grze porównać wolne korekty i szybszy obrót przy progu 0, następnie 0.5. Powtórzyć przy `g_pip_springs 0`. Sprawdzić zatrzymanie i ponowne włączenie sprężyn na nieruchomym widoku. Wpisy `[romeo_pan]` podają `springs`, `correctionDeg`, `threshold` i `gate`. Przy wartości progu 0 pomiar zostaje pominięty. Faktyczne siły przed shaderem pokazują pola `move` i `shot` we wpisach `[romeo_fx]`.

## Kompilacja i cofnięcie

[OGSR-18af9958-395.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50675254880/artifacts/17386651790) · [Actions #395](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50675254880) · `18af995815a2e337b96d6f554de715bc6165010b`

Release x64 i ReleaseTracyProfiler x64 zakończyły się bez błędów. W logach pozostały odpowiednio 238 i 236 ostrzeżeń. Przeszło 114/114 testów, w tym 54 z grupy Romeo. FXC skompilował 3/3 materiały ze źródeł i 3/3 z ZIP-u. SHA-256 archiwum `243c08ff457067262aac498d16710fbebf5818d9b52426f55df75a94b7516c37`. Sprawdzono CRC, nazwy, sumy wszystkich 11 plików i zgodność shaderów ze źródłami na GitHubie.

Względem kompletnej instalacji #394 zmienia się tylko `bin_x64/xrEngine.exe`. Przy zamkniętej grze zachować poprzednią wersję EXE. Jej przywrócenie cofa aktualizację. Gry nie uruchamiano i instalacja pozostała bez zmian.
