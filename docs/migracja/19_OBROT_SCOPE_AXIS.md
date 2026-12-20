# A03 · Obrót w ADS PiP według scope-axis

W #390 ruch modelu po obrocie myszy korzysta domyślnie ze sprężyn `scope-axis`. Przód i tył modelu obracają się wokół wspólnego punktu. Przechył ma własną oś i wolniejszą odpowiedź. Po zatrzymaniu sprężyny zachowują dotychczasową prędkość. Nie występuje dodatkowe bujnięcie z #389.

## Zakres

Z gałęzi `scope-axis` odczytano wyłącznie kod dotyczący ruchu i sprężyn. Punktem odniesienia był commit `b7e95abe35dfddf9fdbc063dfe359f3ce39d03c0`. Poprzedni stan gałęzi roboczej to `09cc183e738af0b05f66cc242dcc14e501ec3c45`. Zachowano wyjście z ADS, ustawienia optyki oraz poprzednie warianty jako opcję porównawczą.

- [Prędkość widoku](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/b7e95abe35dfddf9fdbc063dfe359f3ce39d03c0/ogsr_engine/xrGame/ImmersionMotion.cpp#L272-L290) jest ograniczana i wygładzana ze stałą czasu 18 ms. Ten tor był już wspólny dla obu wersji.
- [Cele i sprężyny w bazie](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/b7e95abe35dfddf9fdbc063dfe359f3ce39d03c0/ogsr_engine/xrGame/ImmersionMotion.cpp#L727-L776) odwzorowuje [PanMotion](../../ogsr_engine/Include/romeo_pan.h). W pełnym ADS dla samej myszy wkład przesunięcia X/Y jest zerowy. Obrót w poziomie i pionie ma częstość bazową 16,5, przechył 10,8, a ruch w głąb 15 rad/s. Częstości uwzględniają sztywność i masę. Skala działa przed krokiem sprężyn. Głębokość zależy od poprzedniego kąta.
- [Geometria z bazy](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/b7e95abe35dfddf9fdbc063dfe359f3ce39d03c0/ogsr_engine/xrGame/ImmersionMotion.cpp#L833-L902) trafia do [ComposePipPan](../../ogsr_engine/xrGame/ImmersionMotion.cpp#L598-L661). Domyślny punkt obrotu leży w 30% drogi od dłoni do przedniego punktu modelu. Oś przechyłu przechodzi przez ten drugi punkt. Przy braku danych dla kości działa przeliczenie z pozy ADS.
- W nowym wariancie nie sumujemy obrotu z szybkim wyprzedzeniem nadgarstków, boczną reakcją na obrót, pędem Carry ani przesunięciem Brake. Pozostawiono sygnał rozmycia i odrębne warstwy ruchu postaci. Próba dotyczy ustalonego ADS. Nie przenoszono animacji przejść z bazy.

## Weryfikacja

[Test ScopeAxisMouseParity](../../tests/test_romeo_ads.cpp) odtwarza oddzielnie wzory dla pełnego ADS w bazie i porównuje z wynikiem PanMotion. Oba obliczenia korzystają ze wspólnego rozwiązania pojedynczej sprężyny. Dla 30, 60, 120 i 144 kroków na sekundę oraz skali 0,45, 1 i 1,9 porównano 2124 kroki po cztery wartości. Test potwierdza zgodność odpowiedzi na zadane prędkości. Nie mierzy końcowej projekcji szkła ani odczucia w grze.

Do porównania w jednej sesji użyć `g_pip_scope_axis 1` i `g_pip_scope_axis 0`. Przy 0 działają poprzednie ustawienia, w tym `g_pip_romeo_366 1` i `g_pip_brake 1` z #389. Przy 1 pozostawić aktywne `g_immersion_ads_wpn 1`. Zmieniać tryby w spoczynku. [Scenariusz](../../tools/immersion_test/scenarios/romeo_pip_body.imr) powtarza identyczny poziomy ruch w sekcjach `brake366` i `scope_axis`, następnie sprawdza pion i nawrót. W logu `[romeo_pan]` pole `scopeAxis=1` oznacza nowy tryb. Zestawić jego przebieg z `[romeo_lens]` po numerze klatki. Nie wykonano próby w grze ani oceny nagrania.

## Wynik

[OGSR-884f9571-390.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50641654698/artifacts/17373550389) · [Actions #390](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50641654698) · `884f95716f89db5ce28e7f13ae0b0224ad9e7b9a`

Obie kompilacje x64 zakończyły się bez błędów. Release zgłosił 238 ostrzeżeń, ReleaseTracyProfiler 236. Przeszło 98/98 testów, w tym 38 Romeo. Trzy shadery skompilowano przed pakowaniem oraz z rozpakowanego ZIP-u. Archiwum ma 44 003 850 bajtów, SHA-256 `db406600de098238c9fac0adfced8cf4381c307dc380a8925545edc1f0e4069e`. Sprawdzono gałąź, SHA, CRC, ścieżki i sumy 11 plików. Przy przejściu z #389 wystarczy zachować kopię i podmienić `bin_x64/xrEngine.exe`. Przywrócenie kopii cofa zmianę. Pozostałe dziesięć plików jest identycznych. Nie modyfikowano instalacji.
