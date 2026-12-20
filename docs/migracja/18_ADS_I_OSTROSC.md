# PiP po próbie #366 · wyjście, dwa sierpy, hamowanie i ostrość

## Co zmienia się w grze

Wyjście prowadzi prosto do pozycji przy biodrze. Rozpoczęcie i zatrzymanie obrotu daje krótką reakcję rąk. Po przeciwnej stronie ostrego sierpa pojawia się miękki cień. Wzmocnienie zaciemnienia, ruch dłoni i utrata ostrości mają oddzielne ustawienia. Stan obrazu i odczucie sterowania wymagają jeszcze oceny w uruchomionej grze.

Punktem odniesienia gracza jest [#366](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49935018184), commit `c689cb3eec7fa4f8b715ae187087d1a425bb5228`. Lokalna suma SHA-256 paczki zgadzała się z raportem #366. Zdalna gałąź zawierała dodatkowo #368 i #373, a jej stan przed pracą to `98bf1c81d97708af555b99bc16bc3131dc0b70b8`. Ich warianty prowadzenia zachowano. Domyślne `g_pip_romeo_366 1` wybiera wyprzedzenie i ruch obu barków jak w #366, bez równoległego uruchamiania Carry ani PanMotion. Przełączenie na 0 udostępnia poprzednie ustawienia `g_pip_romeo_momentum` i `g_pip_romeo_pan`.

## Sterowanie z konsoli

Polecenia poniżej przywracają nowe wartości domyślne. Zakresy podaje [tabela konsoli](../../.github/PIP_DLSSG.md) oraz [rejestracja poleceń](../../ogsr_engine/xrGame/console_commands.cpp#L1847-L1853).

```text
g_pip_romeo_366 1
g_pip_brake 1
g_pip_blackout 2.5
g_pip_move_blur 0.55
g_pip_move_time 0.16
g_pip_shot_blur 0.8
g_pip_shot_time 0.22
```

- `g_pip_brake` (0–2) skaluje tylko dodatkowe wychylenie rąk przy zmianie prędkości myszy. Wymaga podparcia. 0 pozwala ocenić ruch z #366 bez tego dodatku.
- `g_pip_blackout` (0–8) skaluje odchylenie w przesłonie podczas ruchu. 1 zachowuje skalę odchylenia z #366. Miękki cień pozostaje. 0 osłabia wkład ruchu do zera przy pełnym pobudzeniu. Bez myszy mnożnik wraca do 1. Pozostałe źródła zaciemnienia, w tym zamknięcie tunelu, mają własne sterowanie.
- `g_pip_move_blur` i `g_pip_shot_blur` (0–1) określają siłę utraty ostrości. 0 wyłącza dany składnik. Współczynniki `g_pip_move_time` i `g_pip_shot_time` (0.03–1.5 s) określają czas spadku do 10% amplitudy po ustaniu pobudzenia. Mniejsza liczba przyspiesza powrót. Kolejny impuls może podtrzymać rozmycie. Przy nakładaniu wybierana jest silniejsza z obu wartości.
- Próba wymaga PiP i aktywnego trybu Romeo. Dla wariantu domyślnego sprawdzić `g_immersion_motion 1`, `g_pip_romeo_motion 1`, `g_pip_romeo_support 1`, `g_pip_romeo_field 1` i `g_pip_romeo_glass 1`. Rozmycie działa w standardowej ścieżce obrazu PiP, przed nałożeniem siatki. Termowizja i osobny tryb rozmycia noktowizji mają własne ścieżki.

## Pięć zmian i dowody

1. **A05, wyjście.** W #366 funkcja Gesture wprowadzała dodatkowe obniżenie o 0,038 jednostki HUD. Ruch kończył się później od interpolacji wysokości, co powodowało widoczną korektę. [Controller::Step](../../ogsr_engine/Include/romeo_ads.h) wygasza teraz wszystkie osie, obrót, pozostałość gestu i ruch kamery tą samą wagą od aktualnego położenia. Otwarcie optyczne wygasa oddzielnie. Wejście pozostało takie jak w #366. Własny ruch gracza lub kolizja nadal mogą zmienić tor widoczny na ekranie.
2. **B04, drugi sierp.** [romeo_view](../../Game/Resources_SoC_1.0006/gamedata/shaders/r3/pip_romeo.h#L45-L73) zachowuje profil ostrego brzegu. Na przeciwległej stronie przesunięty okrąg nakłada gradient. Proporcja 60% dotyczy głębokości widocznego sierpa na średnicy przy połowie zaciemnienia w otwartym okularze. W #388 pełny gradient miał 60%, ale przy połowie zaciemnienia zostawało około 30%. W #389 ten pomiar wyznacza środek gradientu. Przy prawie zerowym wychyleniu maska łagodnie zanika. Przy prawie pełnym zasłonięciu oba brzegi tracą odrębność.
3. **B04, czułość.** Mnożnik działa na odchylenie geometryczne maski. Nie zmienia położenia modelu ani współrzędnych sceny i siatki. Przy zatrzymaniu jego nadwyżka spada do 10% po 0,24 s. Przyspieszanie i zwalnianie wpływa na rzeczywisty wynik. Obrót o 90° wykonany powoli i szybko może dać inne maksimum.
4. **A03 i B08, mysz.** [ActorInput.cpp](../../ogsr_engine/xrGame/ActorInput.cpp) mierzy zmianę kątów przed i po obsłużeniu myszy. [Brake](../../ogsr_engine/Include/romeo_hands.h) wykorzystuje tłumiony ruch pobudzany zmianą prędkości. Podczas jednostajnego obrotu dodatkowe wychylenie zanika. Przy zatrzymaniu następuje wychylenie przeciwne i słabszy powrót. Widok kamery nie jest opóźniany przez ten układ. [ImmersionMotion.cpp](../../ogsr_engine/xrGame/ImmersionMotion.cpp) liczy reakcję raz na klatkę i przekazuje osobno rozmycie. Ustawienie siły ruchu rąk na 0 pozostawia możliwość testu samej ostrości.
5. **A04 i B08, strzał.** Zdarzenie [OnShot](../../ogsr_engine/xrGame/WeaponMagazined.cpp#L833-L846) wywołuje Pulse. Nowa obwiednia pozostaje aktywna również przy `g_pip_kick 0`. [HudItem.cpp](../../ogsr_engine/xrGame/HudItem.cpp) zapisuje oba składniki ostrości, a [wiązanie w rendererze](../../ogsr_engine/Layers/xrRender/Blender_Recorder_StandartBinding.cpp) podaje je do `pip_romeo_fx`. Osiem próbek jest pobieranych tylko przy aktywnym rozmyciu. Koszt GPU w grze jest niezmierzony.

## Kontrola liczbowa

Niezależne przeliczenie maski w pamięci na siatce 1400 × 1400, w obrębie koła. Pełne otwarcie, stałe odchylenie oka 0,15 promienia, zerowy dodatkowy przechył, bez impulsu strzału, pełny udział czułości. Powierzchnia oznacza odsetek koła z zaciemnieniem co najmniej 50%. Głębokości w tabeli to ułamki promienia mierzone na tej samej średnicy.

| Czułość | Ostry | Miękki | Powierzchnia |
| ---: | ---: | ---: | ---: |
| 1 | 0,0669 | 0,0402 | 6,3% |
| 2,25 | 0,2068 | 0,1241 | 20,2% |
| 2,5 | 0,2348 | 0,1409 | 23,1% |
| 4 | 0,4027 | 0,2416 | 39,8% |

To przykład dla jednego wychylenia. Suwak nie gwarantuje stałego procentu dla każdej lunety. Na siatce 192 × 192 sprawdzono 198 kombinacji sześciu odchyleń i 33 ustawień czułości od 0 do 8. Dla stałego odchylenia średnie zaciemnienie nie zmalało przy zwiększaniu mnożnika.

Osobna próba obliczeniowa przy 120 krokach/s, masie 3,5 i poziomym ruchu 0,8 rad/s przez 0,5 s wykazała po 42 ms około +1,85 mm dodatkowego przesunięcia. Po 42 ms od zatrzymania wychylenie wynosiło −1,85 mm, po 167 ms +0,27 mm. To wkład samej sprężyny, bez pozostałych ruchów modelu. Nie mierzono rzeczywistego opóźnienia sterowania.

## Kompilacja i paczka

[OGSR-009e0e6c-389.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50635232650/artifacts/17369784481) · [Actions #389](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50635232650) · `009e0e6ccefb3dee5cfa7dc157351bcf35a4b3b2`

Na runnerach Windows 2022 wykonano `tests\run_tests.cmd`, `Update_Components.cmd` oraz `msbuild Engine.sln /t:Rebuild /p:Configuration=Release /p:Platform=x64`. Zadania Release i ReleaseTracyProfiler zakończyły się powodzeniem. Odnotowano odpowiednio 238 i 236 ostrzeżeń. Przeszło 97/97 testów, w tym 37 Romeo. Nowe testy obejmują tor po przerwanym wejściu, odwrotny impuls przy zatrzymaniu, ruch pionowy, pauzę, ograniczenia i oddzielny powrót ostrości, w tym ponowny strzał przy wyłączonej animacji odrzutu. Trzy shadery skompilowano w FXC jako ps_5_0, zarówno w repozytorium, jak i z ZIP-u. W obu przebiegach pozostało po 56 ostrzeżeń. Obraz i koszt w grze pozostają niezweryfikowane.

Archiwum zawiera 11 plików i ma 44 003 238 bajtów. Suma SHA-256 wynosi `8a83815e40741c295aa007e1152972d3d9f88856661b20164b773c8a1ac5e814`. Przed zapisem potwierdzono gałąź, SHA, ścieżki, CRC i sumy plików, siedem zasobów względem Git oraz obecność nazw poleceń w EXE. Po zapisie ponownie sprawdzono sumę ZIP-u. W instalacji sprawdzono odczytem także 556 pozycji z drzewa shaderów r3. Wszystkie znalezione różnice w tych pozycjach są pokryte paczką.

Względem czystego #366 różnią się wyłącznie pierwsze dwa pliki poniżej. W instalacji w chwili porównania różniła się cała piątka. Przed podmianą zachować ich kopię poza grą. Użyć tych pięciu plików z ZIP-u z zachowaniem ścieżek. W celu wycofania przywrócić pięć zachowanych oryginałów razem. Powrót do #366 wymaga spójnej paczki #366.

- `bin_x64/xrEngine.exe`
- `gamedata/shaders/r3/pip_romeo.h`
- `gamedata/shaders/r3/3dss_reticle.ps`
- `gamedata/shaders/r3/3dss_reticle_pso.ps`
- `gamedata/shaders/r3/3dss_reticle_susat.ps`

## Próba w grze

Nie uruchamiano gry ani nie zapisywano nic w instalacji. W celu porównania zachować ten sam model, miejsce, FOV, rozdzielczość i ustawienia renderera.

1. Wyjść z ADS w bezruchu i po przerwanym wejściu. Oceniać osobno zejście obudowy i zamknięcie pola. Przy `g_pip_aim_path_log 1` sprawdzić `height` w `[romeo_fx]` i pozycję szkła w `[romeo_lens]`. Po próbie wyłączyć rejestrację.
2. [Próba ruchu](../../tools/immersion_test/scenarios/romeo_pip_body.imr) zawiera powtórzenie przy ustawieniach kontrolnych i domyślnych. Aby odseparować wpływ każdej zmiany, powtórzyć ruch poziomy i pionowy, zmieniając tylko jeden parametr na raz. Porównać `g_pip_brake 0` i `1`, następnie czułość 2.25 oraz 4. Sprawdzić kolejność startu, zatrzymania i krótkiej odpowiedzi w drugą stronę. Nie oceniać opóźnienia sterowania na podstawie samego toru HUD.
3. [Próba zdarzeń](../../tools/immersion_test/scenarios/romeo_pip_pulse.imr) wyłącza rozmycie od ruchu i porównuje strzał kontrolny, pojedynczy i serię. Dla próby samej myszy ustawić `g_pip_shot_blur 0`. Zestawić pola `move` i `shot` w `[romeo_fx]` z obrazem sceny przez szkło i czytelnością siatki. Przywrócić własne ustawienia po próbach. Scenariusze zawierają komendy zmieniające stan konsoli.
