# #396 · Przechył wokół lufy i sztywność w ADS

Przy obrocie poziomym w ADS PiP broń ponownie przechyla się wokół osi lufy, jak w [#392](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/6453c463c7dcd924d213d25b53b09f3fdb828c2d/ogsr_engine/xrGame/ImmersionMotion.cpp#L630-L660). Ruch w poziomie i pionie zachowuje punkt obrotu na spuście. Nie wraca osobne przesunięcie w głąb. Nie zmieniono biodra, wejścia i wyjścia z ADS, progu utraty ostrości, reakcji na strzał ani shaderów.

## Ustawienia

Wariant z `g_pip_scope_axis 1`, `g_pip_trigger_pivot 1` i `g_pip_springs 1` korzysta z nowych mnożników. Mają one wpływ na szybkość reakcji i powrotu. Przy długim jednostajnym ruchu docelowe kąty pozostają takie same. Krótkie ruchy mogą dać nieco większe wychylenie, bo model szybciej dochodzi do celu.

| Komenda | Zakres | Domyślnie | Działanie |
| --- | --- | --- | --- |
| `g_pip_roll_stiffness` | 0–2.5 | 1.40 | Częstotliwość sprężyny przechyłu względem #392. 0 wyłącza tylko przechył i zeruje jego prędkość. |
| `g_pip_turn_stiffness` | 0.5–2.5 | 1.12 | Częstotliwość sprężyn przy spuście względem #395. |

[Mnożniki początkowe](../../ogsr_engine/Include/romeo_pan.h#L9) i [rejestracja poleceń](../../ogsr_engine/xrGame/console_commands.cpp#L1860). Aby porównać z #395 bez wymiany plików, ustawić `g_pip_roll_stiffness 0` i `g_pip_turn_stiffness 1`. `g_pip_springs 0` wyłącza wszystkie trzy sprężyny myszy. Starszy wariant `g_pip_trigger_pivot 0` zachowuje poprzednią geometrię i własną reakcję wzdłuż Z.

## Przebieg

[ComposePipPan](../../ogsr_engine/xrGame/ImmersionMotion.cpp#L674) niezależnie odczytuje położenie spustu i punkt lufy. Dla przechyłu wykorzystuje współrzędne X i Y punktu wylotu w lokalnym układzie HUD. W razie braku danych pozostaje oś zastępcza z pozy celowania lub wartości domyślne. [ApplyBoreRoll](../../ogsr_engine/Include/romeo_pan.h#L77) składa obrót wokół lokalnej osi Z z obrotem na spuście w kolejności z #392. Sam przechył zachowuje położenie punktów leżących na osi lufy. Punkt spustu może przemieszczać się wskutek przechyłu.

[PanMotion](../../ogsr_engine/Include/romeo_pan.h#L136) zachowuje kierunek, cel i tłumienie przechyłu z #392. Zwiększona jest częstotliwość własna. Ustawienia powrotu i odbicia z #394 nadal dotyczą poziomu i pionu. Przechył ma niezależne tłumienie, więc nie powiela dodatkowego odbicia.

## Weryfikacja

[Testy](../../tests/test_romeo_ads.cpp#L1269) sprawdzają zgodność przebiegu przechyłu przy mnożniku 1 z #392, szybszą reakcję przy tych samych kątach ustalonych, wyłączenie przechyłu bez zakłócania pozostałych osi oraz położenie punktów lufy.

W pomocniczej symulacji wykorzystano czas klatki i filtrowane prędkości z logu #395. Z 1751 próbek 1374 przypadały na pełne ADS z włączonymi sprężynami. Przyjęto współczynnik masy 1,091, sztywność bazową 1,2, tłumienie 0,85, mnożnik powrotu 1,3 oraz odbicie 0,25. Odtworzenie zapisanego wychylenia w poziomie i pionie dla #395 miało średni błąd bezwzględny poniżej 0,000001 rad. Dla przechyłu użyto obliczeń #392 na tym samym wejściu.

Porównanie dotyczy mediany czasu do zejścia poniżej 20% wychylenia sprzed zatrzymania. Do próby wybrano co najmniej 5 kolejnych klatek ruchu danej osi i 17 klatek bez dalszego ruchu, przy kącie początkowym powyżej 0,001 rad w starszym wariancie.

| Składowa | Liczba prób | Poprzednie ustawienia | #396 |
| --- | ---: | ---: | ---: |
| Przechył | 9 | 222 ms | 154 ms |
| Poziom | 7 | 85 ms | 68 ms |
| Pion | 6 | 85 ms | 68 ms |

To symulacja sprężyn na zapisanym wejściu. Nie mierzono opóźnienia sterowania. Do oceny w grze pozostał ruch na tle pionowej krawędzi, szybka zmiana kierunku i zatrzymanie. Sprawdzić również obrót wyłącznie w pionie po ustaniu poprzedniego ruchu. Powinien pozostawić zerowy przechył. W `[romeo_pan]` porównać `pivot`, `axis`, trzeci kąt i `z`. Dla SIG 550 oczekiwane są `anchor=spusk`, osobna oś przechyłu i `z=0`.

## Kompilacja i cofnięcie

[OGSR-d67e9352-396.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50679410581/artifacts/17387868035) · [Actions #396](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50679410581) · `d67e9352cbbd11343bec538d52e2bf1034cfda39`

Release x64 i ReleaseTracyProfiler x64 zakończyły się bez błędów. W logach pozostały odpowiednio 238 i 236 ostrzeżeń. Przeszło 118/118 testów, w tym 58 z grupy Romeo. FXC skompilował 3/3 materiały ze źródeł i 3/3 z ZIP-u. SHA-256 archiwum `a4bb2340618cec798ab66d624f1ef839da6867b407be3a0b55bc76703de6757d`. Sprawdzono CRC, nazwy, sumy wszystkich 11 plików i zgodność shaderów ze źródłami na GitHubie.

Względem kompletnej instalacji #395 zmienia się tylko `bin_x64/xrEngine.exe`. Przy zamkniętej grze zachować poprzednią wersję EXE. Jej przywrócenie cofa aktualizację. Gry nie uruchamiano i instalacja pozostała bez zmian.
