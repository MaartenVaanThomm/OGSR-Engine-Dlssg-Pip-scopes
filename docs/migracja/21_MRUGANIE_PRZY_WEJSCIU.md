# #392 · Ponowne zamknięcie okularu przy wejściu w ADS

W #391 po otwarciu widoku luneta na moment ciemniała nawet przy nieruchomej myszy. Końcowy ruch podnoszenia broni uruchamiał ten sam cień co odejście oka od osi. Poprawka oddziela ruch wejścia od wychylenia podczas celowania. Zachowuje animację modelu, współczynniki sprężyn, dotychczasowe tempo otwierania pola i czułość cienia.

## Obserwacje

Materiał lokalny `mruganie.mp4`, 3840 × 2160, 736 klatek, około 60 kl./s. Pomiar jasności środkowego kwadratu 360 × 360 px na każdej klatce. Podgląd 32 klatek całej sekwencji i dwa zbliżenia klatka po klatce, 79–86 oraz 187–194. Numeracja od 1.

- Na tle nieba powtórne przyciemnienie widać na klatkach 81–85, 188–192 i 292–297. W pierwszej próbie średnia szarość w środku spada z około 222 do 16 i wraca do około 223.
- Na ciemniejszym tle ten sam spadek powtarza się w okolicach klatek 457, 570 i 669. Zmiana tła nie usuwa objawu.
- W logu 3.391 przy zerowym ruchu myszy znormalizowane odchylenie oka sięga 2,635 i 2,660 w klatkach **silnika** 728 i 894. Próg całkowitego zaciemnienia wynosił 2,5. Numerów logu nie przypisujemy wprost do klatek filmu.

## Przyczyna i zmiana

[W #391](20_RUCH_OBRAZU_W_ADS.md) geometria okularu zaczyna przejmować obraz pod koniec wejścia. Rozmiar modelu osiąga docelową wartość, gdy [końcowe dosunięcie](../../ogsr_engine/Include/romeo_ads.h#L42) jeszcze trwa. Na szczycie gestu przesunięcie w pionie wynosi 2,8 mm. Przy promieniu 13,456 mm i ustawieniu źrenicy 0,08 samo to wystarcza do przekroczenia progu 2,5.

[HUD](../../ogsr_engine/xrGame/HudItem.cpp#L1309) przekazuje aktualną pozycję odniesienia do [UpdateWeapon](../../ogsr_engine/xrGame/ImmersionMotion.cpp#L818). [ApplyHudGesture](../../ogsr_engine/Include/romeo_ads.h#L181) w trybie osi uwzględnia ten sam gest w widocznym modelu i w pozycji odniesienia. Różnica obu pozycji nie zawiera już końcowego dosunięcia. Następnie [ComposePipPan](../../ogsr_engine/xrGame/ImmersionMotion.cpp#L838) nakłada wychylenie tylko na model. Nie ma dodatkowego zegara, zerowania sprężyn ani blokady reakcji na mysz. Po ustaleniu pozy pozostaje ścieżka #391. Przy nawrocie wspólny gest wygasa razem z animacją.

## Weryfikacja

- [Testy regresji](../../tests/test_romeo_ads.cpp#L892) odtwarzają przekroczenie progu przy poprzednim punkcie odniesienia i sprawdzają widoczność po poprawce dla 30, 60, 120 i 144 kroków na sekundę. Drugi test obejmuje odwrócenie animacji, dodatkowe przesunięcie i wcześniejszy wariant bez osi.
- Niezależne obliczenia na macierzach pojedynczej precyzji dla 8192 orientacji kamery i przesunięć podstawy. Dla maksymalnego gestu przesunięcia w płaszczyźnie szkła wynik w jednostkach promienia źrenicy wynosił około 2,681 przed korektą i poniżej 0,00006 po niej. Dodatkowe przesunięcie o 1 mm dawało około 0,929. Model obliczeniowy pomija animację kości i kolizję ze ścianą.
- Do potwierdzenia w grze pozostaje powtórzenie wejść na jasnym i ciemnym tle, mały obrót myszy w trakcie dosuwania i szybkie przerwanie wejścia. Po odsłonięciu pola przy nieruchomej myszy obraz powinien pozostać otwarty. Obrót powinien nadal wywołać cień. W logu `[romeo_pupil]` należy porównać `eye` z danymi `[romeo_input]` i `[romeo_pan]` z tej samej klatki.

## Kompilacja i cofnięcie

[OGSR-6453c463-392.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50648521774/artifacts/17374854361) · [Actions #392](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50648521774) · `6453c463c7dcd924d213d25b53b09f3fdb828c2d`

Release x64 i ReleaseTracyProfiler x64 zakończyły się bez błędów. W logach pozostały odpowiednio 238 i 236 ostrzeżeń. Przeszło 103/103 testów, w tym 43 z grupy Romeo. FXC skompilował 3/3 materiały ze źródeł i 3/3 z ZIP-u. SHA-256 archiwum `585e1f077b3f1e9e80cbf42d96d8fc3af303df232feba7d8c406387316344ab3`. Sprawdzono CRC, nazwy, sumy wszystkich 11 plików i zgodność shaderów ze źródłami na GitHubie.

Względem kompletnej instalacji #391 zmienia się wyłącznie `bin_x64/xrEngine.exe`. Przy zamkniętej grze zachować poprzedni plik przed podmianą. Do cofnięcia wystarczy przywrócić EXE z #391. Gry nie uruchamiano i instalacja pozostała bez zmian.
