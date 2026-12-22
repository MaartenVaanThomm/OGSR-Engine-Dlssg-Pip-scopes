# Ruch rąk i luneta PiP podczas celowania

Autor dokumentacji i implementacji — GPT-6 (Codex)

Gałąź `slop-ray-optics-transfer` wychodzi bezpośrednio z [pip-dlssg, b00c1ec8](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/b00c1ec8b9d1485f7619e75172e7518fa9050e61).

## Zmiany po [buildzie 414](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/3a472213c4af713371080db47acd19ab7b348aa9)

Autor aktualizacji i kodu — GPT-6 (Codex). Przegląd ruchu i optyki — GPT-6.2 Sol. Przegląd testów — GPT-6 Luna.

Najłatwiej sprawdzić nowy ruch, idąc po skosie z podniesionym karabinem. Po zatrzymaniu zmień postawę i wychyl się na bok bez ruszania myszą. Chwyt, barki i oko powinny zareagować w różnych chwilach i uspokoić się po ustaniu ruchu. Powtórz próbę z PSO i SUSAT. Przy nieruchomej postaci zachowano ustawienia odpowiedzi na obrót z wersji 414. Punktem odniesienia jest `g_immersion_ads_wpn_scale 1`.

### Ruch między krokami

- Wzorce ze Slop-Ray to [odczyt prędkości z fizyki postaci](https://github.com/smoke-0n-the-water/stalker-dlss-fg-bodycam-pip/blob/6d894ba0a3864a29a66920e13f321ce2cc364b12/src/xrGame/bodycam_actor_camera.cpp#L103-L112) i [oddzielenie ruchu w bok, w przód oraz wychylenia](https://github.com/smoke-0n-the-water/stalker-dlss-fg-bodycam-pip/blob/6d894ba0a3864a29a66920e13f321ce2cc364b12/src/xrGame/bodycam_reference/motion_frame.cpp#L77-L104). OGSR korzysta z własnej animacji rąk i własnych równań ruchu. Dobór siły i czasu tłumienia pozostaje do oceny w grze.
- `ImmersionMotion.cpp` pobiera prędkość z kontrolera postaci. Różnice wysokości kamery i przechyłu tułowia obciążają chwyt tylko podczas zmiany postawy. Stałe wychylenie pozostaje po stronie zwykłej kamery gry. `pip_ads_rig.h` rozdziela ruch między oko, ramiona i chwyt. Siła lądowania zależy od prędkości opadania i kontaktu. Złapanie drabiny anuluje oczekujący impuls.
- `CStepManager` udostępnia kolejny numer kontaktu i stronę nogi. Gdy animacja nie podaje kontaktów, rytm wynika z przebytej drogi. Spóźniony znacznik blisko ostatniego impulsu koryguje fazę bez drugiego uderzenia. Kucanie zmniejsza impuls i skraca szacowany krok. Cofanie zmienia znak ruchu w głąb.
- `ActorCameras.cpp` przesuwa fazę ADS przed odczytem pola widzenia. `HudItem.cpp` chroni przed drugim przesunięciem w tej samej klatce. Pomiędzy wywołaniami kamery aktualizacja HUD w `Actor.cpp` może uzupełnić ruch oka od czystej pozycji kamery. Ograniczono to do własnego widoku pierwszoosobowego i krótkich przerw. Sterowanie i reguły strzału pozostają w grze.

### Pomiar oka i obraz

Przy braku pomiaru `SkeletonX.cpp` używa ostatnich osi soczewki i zmiany położenia oka względem broni przez maksymalnie trzy klatki i 65 ms. Szacunek nie aktualizuje kalibracji. Powrót pomiaru w ciągu czterech klatek i 90 ms może zachować stan filtra, jeśli zgadzają się broń, sesja i geometria. Przy dłuższej przerwie shader wraca do oszacowania z pozycji chwytu. Wartości czasowe to ograniczenia tej implementacji.

W trzech shaderach PiP środek okularu jest wyznaczany z uwzględnieniem perspektywy. Gdy siatka zbliży się do zakrzywionej krawędzi, zniekształcenie słabnie tuż pod jej środkiem. Podział ruchu pomiędzy szkło i kierunek sterowania pozostał taki jak w 414. Sprawdź zgranie siatki z detalem w powiększeniu podczas wychylenia, serii i przerwanego wejścia w ADS. Kontroluj też powrót prześwitu po zmianie broni. Odbicia świata za postacią są poza zakresem.

### Próby i diagnostyka

Testy obejmują długi obrót, chód i zatrzymanie przy 30–240 kl./s, kierunek kroków, zmianę postawy, pauzę, pojedyncze lądowanie, drabinę, przerwę w pomiarze oraz odwrócenie ruchu ADS. Potrzebna jest oddzielna ocena w grze. Włączając na chwilę `g_pip_ads_log 1`, można połączyć wpisy po numerze klatki.

- `[pip_body]` pokazuje fazę ADS, prędkość postaci, kontakt nogi, liczbę impulsów kroków i lądowań oraz wynik modelu przed mnożnikami HUD. `gap=1` oznacza klatkę pomiędzy aktualizacjami kamery.
- `[pip_lens]` z `held=1` oznacza krótkie podtrzymanie pomiaru, a `fallback=1` przejście na szacunek shadera. Po próbie wyłącz zapis poleceniem `g_pip_ads_log 0`.

## Zmiany po [buildzie 412](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/d8454953d6bff9a94265ad51b30e3f8f825267f4)

Przy czasie bazowym 0,25 s pełne podniesienie zajmowało około 0,125 s. Teraz ustawienia startowe dają około 0,36 s na podniesienie i 0,30 s na opuszczenie. To czasy modelu przy ciągłym ruchu. Gra pokazuje wynik co klatkę. Jeden krok na klatkę steruje przejściem, także po przerwaniu ruchu. Zwolnienie przycisku w trakcie składania do strzału zachowuje prędkość, po czym zmienia kierunek. Chwyt, osadzenie kolby i barki mają różne czasy reakcji. Ruch z biodra i przyrządy bez PiP pozostają na ścieżce bazowej.

W poprzedniej wersji maska opierała się głównie na dodanym przesunięciu modelu. Teraz `SkeletonX.cpp` bierze środek, osie i promień z dopasowania bieżącej soczewki. `pip_ads_pupil.h` ustala odniesienie przy pełnym złożeniu i ogranicza przyspieszenie korekty oka. Do chwili pierwszego pełnego złożenia odległość spoczynkowa jest szacowana. Przy braku jednoznacznego dopasowania pozostaje oszacowanie z ruchu chwytu i położenia szkła na ekranie.

Shader oblicza część wspólną źrenic dla każdego punktu pola. Osobne otwory na dwóch głębokościach odsłaniają ściankę tubusu. Zmiana odległości zwęża pole, a przesunięcie poprzeczne przesuwa jasny obszar. W skrajnym położeniu obraz znika. Barwy rozchodzą się przy krawędzi, a jasne fragmenty obrazu PiP rozciągają się wzdłuż łuku. Nie dodano obrazu świata zza kamery. Nowa ścieżka dotyczy zwykłych lunet optycznych w trzech wariantach shaderów. Tryby termiczne, noktowizyjne i ekranowe zachowują własne przetwarzanie.

Punkty odniesienia w Slop-Ray v0.7.8-dev to [czas przejścia](https://github.com/smoke-0n-the-water/stalker-dlss-fg-bodycam-pip/blob/6d894ba0a3864a29a66920e13f321ce2cc364b12/src/xrGame/Weapon.cpp#L2929-L2976), [pomiar oka w osiach okularu](https://github.com/smoke-0n-the-water/stalker-dlss-fg-bodycam-pip/blob/6d894ba0a3864a29a66920e13f321ce2cc364b12/src/Layers/xrRenderPC_R4/svp_optics.cpp#L155-L178) i [widoczność przez źrenicę](https://github.com/smoke-0n-the-water/stalker-dlss-fg-bodycam-pip/blob/6d894ba0a3864a29a66920e13f321ce2cc364b12/gamedata/shaders/r3/svp_hooks_shadow.h#L102-L130). Rozmiary źrenic, dynamika i profil szkła są założeniami do oceny w OGSR. Nie wykorzystano binarnych profili animacji Bodycam.

## Co sprawdzić w grze

Wybierz karabin z działającą optyczną lunetą 3DSS PiP. W miejscu z pionową krawędzią tła przesuń mysz poziomo i zatrzymaj ją gwałtownie. Powtórz po skosie, potem z szybką zmianą kierunku. W trybie 2 lufa powinna wyprzedzić korpus, okular przesunąć się także w głąb, a przechył jeszcze przez chwilę wracać po zatrzymaniu. Sprawdź równocześnie, czy siatka wskazuje ten sam punkt powiększonego obrazu. Powtórz z małą korektą na nieruchomym celu. Nadmierne pływanie dyskwalifikuje ustawienie.

Przetestuj pełne i przerwane przejście do celowania, krok w bok, hamowanie, pojedynczy strzał i serię. Obserwuj, po której stronie zamyka się pole widzenia, czy prześwit wraca po uspokojeniu ruchu i czy zanika płynnie po wyjściu. Sprawdź też zmianę broni, granatnik, zwykłe przyrządy oraz powrót do ruchu z biodra.

## Porównania

Korzystaj z tej samej broni, pozycji i czułości. Zmieniaj jedną rzecz naraz po wyjściu z celowania. Zapisz dotychczasowe ustawienia. Potrzebne są włączone `r_3dss_pip`, `g_immersion_motion` i `g_immersion_ads_wpn` oraz dodatnie skale ruchu broni i ADS.

Zakresy poleceń określają `ogsr_engine/xrGame/console_commands.cpp:1835-1845` i `ogsr_engine/Layers/xrRender/xrRender_console.cpp:1016`. Wartości początkowe modelu zapisano w `ogsr_engine/xrGame/ImmersionMotion.cpp:34-35` oraz `ogsr_engine/xrGame/ImmersionMotion.cpp:90-98`.

| Polecenie i wartość początkowa | Próba |
| --- | --- |
| `g_pip_ads_mode 2` | 0 przywraca działanie bazy, 1 mocniej tłumi powrót, 2 pozwala na przejście przez pozycję spoczynkową. |
| `g_pip_ads_body 1` | 0 przywraca poprzedni model chodu liczony z przemieszczenia, wyłącza nowe reakcje na postawę i lądowanie. Nie zmienia odpowiedzi na ruch myszy. |
| `g_pip_ads_weight 1` | 0 wyłącza przemieszczenie chwytu i dodany łuk wejścia. Zakres 0–2. |
| `g_pip_ads_raise_scale 1.35` | Mnożnik czasu podnoszenia w zakresie 0,5–3. Większa wartość wydłuża ruch. |
| `g_pip_ads_lower_scale 1.1` | Mnożnik czasu opuszczania w zakresie 0,5–3. |
| `g_pip_ads_eye 1` | 0 wyłącza dodatkowy ruch oka. Zakres 0–1,5. |
| `g_pip_ads_ik 1` | 0 wyłącza korektę ramion i łokci, zachowując ruch chwytu. |
| `g_pip_ads_optics 1` | 0 pozwala porównać bazową źrenicę i obrzeże, przy zachowanej korekcie kierunku celowania. |
| `g_pip_ads_log 0` | 1 włącza wpisy na klatkę. Po krótkiej próbie przywróć 0. |

W logu połącz `[pip_input]` i `[pip_pose]` według numeru klatki. Przy zerowym wejściu po ruchu porównaj prędkość, przesunięcie, kąty, położenie oka i przesunięcie osi PiP. Para `ik=1,1` oznacza wykonaną korektę obu ramion. Zero dla danej strony oznacza pominięcie korekty, np. przy nieobsługiwanej hierarchii kości. To nadal pozwala obserwować ruch całego chwytu.

Dodatkowo `[pip_mount]` podaje prędkość przejścia, poziom złożenia, faktyczną skalę ruchu i stan korekty rąk. `[pip_lens]` podaje odległości w mm. `fallback=0` oznacza pomiar z modelu, `seated=1` oznacza kalibrację po pełnym złożeniu. `fallback=1` wskazuje na brak wiarygodnego pomiaru. Wpisy dotyczą danych wejściowych shadera. Do oceny wyglądu potrzebna jest próba wizualna.

Porównaj SUSAT i PSO przy tym samym ruchu, najpierw powoli, potem gwałtownie. Przytrzymaj pozycję, aż oko się ustabilizuje. W jasnym i ciemnym otoczeniu sprawdź początek i koniec tunelu, stronę zaciemnienia, środek siatki oraz jasną krawędź przy obwodzie. Powtórz z `g_pip_ads_optics 0`, przywróć 1 i porównaj `g_pip_ads_ik 0` z 1. Starsze nastawy `r_3dss_pip_pupil_*` dotyczą przede wszystkim poprzedniej ścieżki cienia. Mnożnik `g_immersion_ads_wpn_scale` nadal skaluje ruch chwytu.

## Przebieg i granice

- `ActorInput.cpp` rejestruje przeliczony przez grę ruch. `Actor_Weapon.cpp` przekazuje impuls strzału. Kierunek sterowania zachowuje dotychczasową ścieżkę.
- `ImmersionMotion.cpp` i `Include/pip_ads_rig.h` utrzymują osobno ruch oka, chwytu i barków. Krok pochodzi z animacji lub z przebytej drogi. Masa i kondycja zmieniają odpowiedź. `ActorCameras.cpp` stosuje odchylenie oka przy prezentacji.
- `HudItem.cpp` interpoluje wejście. `player_hud.cpp` nakłada przesunięcie i obrót wokół kotwicy po animacji. `PipArmPose.h` ustala położenia łokci dla rozpoznanych łańcuchów szkieletu pierwszoosobowego. Przy innym szkielecie pozostaje ruch modelu. Jest to animacja proceduralna.
- Trzy warianty siatki w `shaders/r3` korzystają z położenia oka względem poruszającego się okularu i z kierunku celowania w obu projekcjach. Zmiana odległości zwęża prześwit, zejście na bok przesuwa go. Rozszczepienie i rozciąganie obrazu narastają przy brzegu. Bez nowych odbić otoczenia w okularze. Pełniejsze pokrycie PiP i próbki na brzegu wymagają pomiaru kosztu GPU.

Punkty odniesienia to [Slop-Ray](https://github.com/smoke-0n-the-water/stalker-dlss-fg-bodycam-pip/tree/6d894ba0a3864a29a66920e13f321ce2cc364b12/src/xrGame) i [Bodycam Reference](https://github.com/asuparabekon/xray-monolith-bodycam/tree/c8f406d5d98199255d7eb6cb2ec807cfcd9d5cc3/src/xrGame/bodycam_reference). To własna adaptacja dla OGSR. Parametry i tryb użyte w filmie pozostają nieznane.

## Weryfikacja i powrót

GitHub Actions buduje Windows x64, wykonuje testy MSVC, w tym odpowiedź na zatrzymanie przy 30–240 kl./s, oraz kompiluje trzy shadery FXC także po odtworzeniu ich z paczki. To nie potwierdza wrażeń ze sterowania, zgodności konkretnego modelu rąk, trafień ani wyglądu w grze.

Przed podmianą zachowaj kopie plików o tych samych nazwach w `bin_x64` i `gamedata/shaders/r3`. Używaj obu katalogów z tej samej paczki. Aby cofnąć test, przywróć kopie i usuń wyłącznie pliki dodane przez tę paczkę, których przed testem nie było.
