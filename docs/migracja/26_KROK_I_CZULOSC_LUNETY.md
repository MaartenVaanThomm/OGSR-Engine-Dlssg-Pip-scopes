# Ruch obrazu przy chodzie i czułość winiety

Podczas kroku obraz podąża za środkiem okularu, a oko przesuwa się względem tunelu w przeciwnym kierunku. Przy obrocie broni można osobno ustawić, jak łatwo pojawia się cień. Wartości początkowe obu ustawień to 1. Większa czułość winiety nie zmienia ruchu modelu, progu utraty ostrości, myszy ani kierunku strzału.

## Ustawienia i zakres

W konsoli wpisz np. `g_pip_blackout 0.25`. Po zmianie powtórz ten sam ruch. Ustawienia są mnożnikami odchylenia. Pokrycie szkła zmienia się nieliniowo.

| Polecenie | Działanie |
| --- | --- |
| `g_pip_blackout 0` | Pomija obrót na sprężynach w obliczeniu cienia. Pozostają inne przyczyny zaciemnienia. |
| `g_pip_blackout 0.25` | Duża tolerancja przy gwałtownym ruchu. |
| `g_pip_blackout 1` | Skala obrotu z #396. |
| `g_pip_blackout 4` lub `8` | Wyraźniejszy cień przy małych korektach. Przy 32 nawet drobny ruch może zamknąć pole. |
| `g_pip_walk_optics 0` | Wyłącza nowe przesunięcie obrazu i cień od kroku. Animacja broni zostaje. |
| `g_pip_walk_optics 1` lub `2` | Zwykła lub zwiększona reakcja na krok. |

Pełne działanie dotyczy PSO i SUSAT przy aktywnym okularze 3D, polu Romeo, `g_pip_scope_axis 1` i `r_3dss_pip_pupil_tunnel 2`. Przy `g_pip_springs 0` brak obrotu na sprężynach do wzmocnienia. Przy `g_immersion_shot_axis 1` obraz prowadzi istniejąca oś strzału, więc od kroku dodajemy tylko cień. Tryb ekranowy bez geometrii oraz przejścia przy wejściu i strzale zachowują poprzednie sterowanie przez `PipResponse` z limitem 8. Nie zmieniano shaderów ani konfiguracji gry.

## Diagnoza i mechanizm

W #396 `CHudItem::UpdateHudAdditional` zapisywał odniesienie dla oka przed animacją chodu i rozwiązaniem pozy dłoni. Środek szkła mógł się poruszać bez równoważnego ruchu obrazu. `PipResponse` dodatkowo mieszał czułość z wartością 1 zależnie od niedawnego ruchu myszy. Zmniejszało to zakres regulacji podczas małych korekt i powrotu broni.

1. `CImmersionMotion::UpdateWeapon` porównuje pozy przed i po `ComposePipPan`. Przesunięcie oka i różnica kierunku obejmują też przechył wokół lufy. `MountedPupilAxis` dodaje do istniejącego odchylenia różnicę pomnożoną przez ustawienie pomniejszone o 1. Dzięki temu 1 pozostawia dotychczasowe obliczenie. Zmiana dotyczy obu brzegów cienia i utraty całego pola. Wspólne przesunięcie przy kroku w bok nie jest mnożone.
2. `player_hud::update` zapamiętuje transformację sprzed warstw chodu. `CImmersionMotion::SolvePipHands` cofa warstwę natywną na potrzeby pomiaru lub wydziela krok `romeohands::Layers` przy braku tej warstwy. W obu pozach zachowuje ruch spoczynkowy, odpowiedź barków i impuls strzału. Wariant zastępczy korzysta z istniejącego `AnyMove()` na ziemi. Nie dodano osobnych cykli dla pozycji kucznej i niskiego skradania.
3. `pec_update_view` zna położenie faktycznie wyświetlanego szkła. `ProjectWalkOptics` rzutuje kierunek do środka bez kroku na aktualną płaszczyznę. Różnica w osiach szkła steruje obrazem i położeniem oka. Obliczenie w jednej klatce eliminuje akumulację błędu. Parametry robocze dla małych przesunięć to 0,85 udziału ruchu szkła dla obrazu i 0,42 dla oka po przeliczeniu na promień źrenicy. Łagodne ograniczenie do 0,25 promienia obrazu i 1,1 promienia źrenicy chroni przed dużym skokiem samego kroku. Ruchy mogą się wzajemnie dodawać lub znosić.

## Obliczenia na logu #396

Wszystkie 1754 próbki prowadzenia miały `moving=0`. Z 1723 wpisów źrenicy 1718 miało pełny udział geometrii i zerowy impuls rozmycia od strzału. Dla czterech takich próbek policzono średnie krycie maski na siatce 320 × 320 w kole. Przybliżenie przypisuje zmierzone składowe boczne oka i końca tunelu obrotowi, pozostawiając głębokość bez zmian. Stary log nie zawiera osobnego pomiaru obrotu. Numery dotyczą klatek silnika, nie materiału referencyjnego. Nie oceniano nowych nagrań.

| Klatka silnika | 0,25 | 1 | 4 | 8 |
| --- | ---: | ---: | ---: | ---: |
| 1484 | <0,1% | 0,1% | 3,4% | 15,4% |
| 1796 | <0,1% | 0,5% | 16,4% | 50,4% |
| 713 | 0,3% | 9,8% | 97,5% | 100% |
| 919 | 7,7% | 89,5% | 100% | 100% |

## Próba w grze

- Porównaj tę samą broń, powiększenie, rozdzielczość i pionową krawędź przy nieruchomej postaci. Wykonaj drobną korektę, szybki obrót i zatrzymanie przy 0,25, 1 oraz 8. Sprawdź, czy cień wygasa wraz z powrotem broni i czy samo ustawienie nie zmienia położenia znaku.
- Z nieruchomą myszą porównaj krok do przodu, w bok i zatrzymanie dla chodu, kucania i niskiego skradania przy `g_pip_walk_optics 0` i `1`. Sprawdź kierunek ruchu sceny względem obudowy, powrót do spoczynku i brak migania przy przejściu między pozycjami. Sprawdź także jednoczesny obrót, strzał, przerwane wejście w ADS oraz zmianę broni.
- `g_pip_aim_path_log 1` włącza dłuższy zapis. Zestawiaj `romeo_pan`, `romeo_lens`, `romeo_optics` i `romeo_pupil` według numeru klatki. Wpis `romeo_optics` pojawia się przy aktywnej warstwie kroku lub zmienionej czułości obrotu. Po próbie przywróć `g_pip_aim_path_log 0`.

## Weryfikacja #409

[OGSR-a02da20f-409.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50869226921/artifacts/17468108491) · [Actions #409](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50869226921) · `a02da20f1e946d7a0a598c99d6f8e72d0b4d8aab`

Baza prac na gałęzi `feature/romeo-ads-optics` to `e24b51be168553d440784b2a5087e67933d9079d` z kodem #396. Zmienione pliki obejmują `ImmersionMotion.cpp/.h`, `player_hud.cpp/.h`, `console_commands.cpp`, `romeo_guidance.h`, `pip_dlssg_math.h`, `SkeletonX.cpp` i `tests/test_romeo_ads.cpp`.

GitHub Actions, Windows Server 2022, po `Update_Components.cmd` i ustawieniu zmiennych według [workflow](../../.github/workflows/push.yml). W obu zadaniach wykonano `msbuild Engine.sln /t:Rebuild /p:Configuration=Release /p:Platform=x64`. Zmienna `CONFIGURATION_GA` odróżnia warianty. Release i ReleaseTracyProfiler zakończone z 0 błędów, odpowiednio 238 i 236 ostrzeżeń. Release #396 również miał 238 ostrzeżeń.

`tests\run_tests.cmd` zakończono z wynikiem 121/121. Dodane próby sprawdzają rozdzielenie źródeł cienia, kierunek projekcji, ograniczenie, wyłączenie efektu, wariant osi strzału oraz wygaszenie warstwy przy 30, 60 i 120 kl./s. FXC skompilował trzy shadery ze źródeł oraz trzy po odtworzeniu zależności z paczki. Testy nie obejmują uruchomienia gry. Zachowanie przy zmianach postawy i komfort celowania pozostają do oceny w grze.

Weryfikacja ścieżek i skrótów 11 plików na runnerze zakończyła się powodzeniem. SHA-256 ZIP-a `7357db894cdd7d2c54a0a9b3e8dee38fd1bc283e98784ebd10b4fe25dbbfe498` odpowiada artefaktowi. Względem pełnego #396 zmienił się tylko `bin_x64/xrEngine.exe` (SHA-256 `3D22C5B3C3948917A0C95B211A67281D06BA3B7FB2291C08260ECE309FA1F1F2`). Zapisz kopię dotychczasowego EXE przed wymianą. Do wycofania przywróć poprzedni plik i pierwotną wartość `g_pip_blackout`. Aby odtworzyć domyślną optykę #396 bez wymiany EXE, ustaw `g_pip_walk_optics 0` i `g_pip_blackout 1`.
