# A03 · Co dzieje się po zatrzymaniu widoku w PiP

## Zmiana w #368

W #366 przód modelu wyprzedzał dłonie, ale po zatrzymaniu widoku sam obrót szybko wygasał bez odbicia. Zmiana prędkości widoku nie napędzała bezpośrednio ruchu środka chwytu. W #368 środek zachowuje prędkość, przechodzi przez pozycję spoczynkową i wraca z małym odbiciem. Przy ruchu w bok dochodzi przechył, a przy ruchu w pionie zmienia się także odległość od oka. Wyprzedzanie przodu działa jak poprzednio.

To zachowanie potwierdza test z kontrolowanym sygnałem. Wielkość rzeczywistego wychylenia na ekranie, czytelność obrazu w lunecie i odczucie gracza nadal wymagają sprawdzenia. W tej iteracji nie dodano nowych pomiarów, podglądów ani oględzin JPG 1:1. Odniesieniem pozostaje obserwacja [A03](04_WZORZEC_WIZUALNY.md), m.in. JPEG 230, 255 i 290. Bez danych wejścia nie znamy chwili puszczenia myszy w materiale Romeo.

## Diagnoza

1. Log wersji 3.366 z 10:29 potwierdza rejestrację okularów LR300 i VAL. Brak zapisów `romeo_root`, `romeo_final` i `romeo_lens` uniemożliwia pomiar zatrzymania w tej sesji. Log z 11:08 jest z wersji 3.367, która zgłasza nieznane polecenia `g_pip_romeo_motion` oraz `g_pip_romeo_support`. Tych sesji nie wolno łączyć w jeden pomiar.
2. [Kod #366](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/c689cb3eec7fa4f8b715ae187087d1a425bb5228/ogsr_engine/Include/romeo_hands.h) miał dwa tory tłumione krytycznie. Obrót widoku pobudzał różnicę położeń dłoni. Wspólny ruch był zależny od barków i zdarzeń. Dla nieruchomych barków przesunięcie środka po samym obrocie pochodziło głównie z lokalnej reakcji [Guidance](../../ogsr_engine/Include/romeo_guidance.h). Po ustaniu prędkości malało do zera. Przechył od samego obrotu miał też wysoki próg rozpoczęcia.
3. [X-Ray Monolith, Weapon.cpp](https://github.com/themrdemonized/xray-monolith/blob/6082a14506f6f5459081165dd5744d2e3b3a75c3/src/xrGame/Weapon.cpp#L3074-L3183) akumuluje ruch na dwóch osiach, szybciej kasuje wychylenie przy nawrocie i stopniowo wraca do zera. Lokalny `defines.ltx` z Grizzy’s Guns Inertia pozwala na reakcję od małych prędkości. Warstwy spoczynku i ruchu z Procedural Movement Animations są niezależne od hamowania. Nie znaleziono w tym kodzie potwierdzenia konkretnej sprężyny z odbiciem. Dodany tor jest własną odpowiedzią OGSR na opisane odczucie. Nie jest pomiarem fizyki Romeo.

## Jak powstaje ruch

[Carry i Suspended](../../ogsr_engine/Include/romeo_hands.h) zachowują przesunięcie i prędkość między klatkami. Ruch kamery FirstEye przeliczany jest na zmianę prędkości względnej chwytu i przechyłu. Przy nagłym zatrzymaniu prędkość widoku znika, a stan dłoni pozostaje. Rozwiązanie równania sprężyny dla stałej prędkości bazy podczas kroku nie wymaga różniczkowania zaszumionego wejścia. Układ reaguje również na łagodne hamowanie i częściowy nawrót. Nie ma impulsu od timera ani losowania.

- X odpowiada za ruch boczny, Y za pionowy, Z za ruch do oka i od oka. Obrót wokół Z ma własny czas powrotu. Dodatkowy tor nie zmienia wcześniejszych składowych wyprzedzenia wokół X i Y. Przesunięcie i obrót obu dłoni są składane sztywno, z zachowaniem rozstawu chwytu.
- Użyto częstości 16 i 19 rad/s dla masy odniesienia 3,5 oraz względnego tłumienia 0,62 i 0,60. Większa masa wydłuża powrót. Ograniczenia 14 mm i 0,052 rad obejmują tylko nowy wkład w układzie HUD przed skalowaniem. To ustawienia eksperymentalne.
- [SolvePipHands](../../ogsr_engine/xrGame/ImmersionMotion.cpp) sumuje ruch z poprzednim wynikiem podparcia i warstwami animacji. Brak odrębnego filtrowania wejścia kamery. Pozostawiono obsługę biodra, dotychczasowe przejścia, reakcję na zdarzenia, oś PiP i shadery. Faktyczna praca obrazu względem celu zależy również od ustawień istniejącej osi PiP.

## Próba porównawcza w CI

[Test C++](../../tests/test_romeo_ads.cpp) podaje na wejście poziomy obrót 1 rad/s przez pół sekundy, następnie 0. Ustawiono masę 3,008, rozstaw 0,2717, uproszczone dłonie wzdłuż Z i testowy punkt z tyłu na Z = 0,10. Uwzględniono reakcję lokalną oraz obrót wokół dłoni. Pominięto zmianę pozy barków, animację chodu i spoczynku oraz zdarzenia. W obu wariantach działa identyczne wyprzedzenie. Poniższe wyniki w milimetrach układu HUD pochodzą z uruchomienia przy 60 krokach na sekundę. Zmiana znaku wskazuje przejście przez środek.

| Czas od zatrzymania | Bez nowego ruchu | Z nowym ruchem |
| ---: | ---: | ---: |
| 16,7 ms | +10,550 | +7,273 |
| 50 ms | +5,242 | −1,095 |
| 83,3 ms | +2,577 | −3,664 |
| 150 ms | +1,008 | −1,778 |
| 250 ms | +0,392 | +0,749 |
| 500 ms | 0,000 | −0,037 |

Sprawdzono także kierunek pierwszego wychylenia i powrót przy 30, 60, 120 i 144 krokach/s, krótkie ruchy w obu kierunkach, hamowanie w pionie, głębokość, wpływ masy, pauzę, zachowanie odległości między dłońmi, wyłączenie efektu i wielokrotne nawroty. Granice w testach wykrywają regresje równań. Nie wyznaczają dopuszczalnej różnicy obrazu względem materiału.

## Próba w grze

Wystarczy zwykły tryb PiP i domyślnie aktywne `g_pip_romeo_support 1` oraz `g_pip_romeo_momentum 1`. Zatrzymać ruch widoku po obrocie poziomym, pionowym i skośnym. Oceniać osobno przesunięcie obudowy, chwilę odbicia i sterowanie po zatrzymaniu. Sprawdzić, czy szybki nawrót nie powoduje niezamierzonego zaciemnienia okularu.

Przełączenie samego `g_pip_romeo_momentum 0` wyłącza nowy tor i zeruje jego stan. Wartość 1 przywraca go. Porównanie wymaga tego samego modelu, powiększenia, rozdzielczości, konfiguracji renderera i ruchu widoku. [Scenariusz](../../tools/immersion_test/scenarios/romeo_pip_body.imr) zawiera `stop_legacy`, `stop_carry` i `stop_pitch`. Nie uruchomiono go w grze. Instalacja pozostała tylko do odczytu.

Domyślnie silnik rejestruje do trzech prób hamowania na uruchomienie, maksymalnie po osiem próbek. W pełnym ADS po ruchu powyżej 0,18 rad/s trwającym co najmniej 50 ms zapis zaczyna się przy prędkości poniżej 0,03 rad/s. Próg dotyczy tylko logowania. Kolejny obrót może przerwać próbę. Pole `speed` pochodzi z widoku FirstEye, a nie z urządzenia wejściowego. Łączyć `[romeo_stop]` z `[romeo_lens]` po numerze klatki. Pierwszy zapis opisuje wkład nowego ruchu, drugi mierzy środek szkła w przestrzeni HUD przy aktywnej rejestracji okularu. Pełny zapis przez `g_pip_aim_path_log 1` znosi limit trzech prób. Po teście ustawić 0.

## Weryfikacja i powrót do poprzedniego stanu

[OGSR-4f69a842-368.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50035821639/artifacts/17107803532) · [Actions #368](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50035821639) · `4f69a84233f9b5759e4f1a4227faf97006d5c10b`

Release i ReleaseTracyProfiler zakończyły się bez błędów. Zgłoszono odpowiednio 238 i 236 ostrzeżeń. Przeszło 88 z 88 testów, w tym 28 Romeo. FXC skompilował wszystkie trzy warianty z repozytorium i ponownie po rozpakowaniu ZIP-u. Każdy przebieg zgłosił 56 ostrzeżeń. Liczby ostrzeżeń są takie jak w #366.

ZIP ma 44 010 038 bajtów. SHA-256 `9429bd02bb71c748da0299e5533757e4624f2661549d544f27a2cb589c82f101`. Zweryfikowano gałąź i commit, jedenaście ścieżek, sumy SHA-256 paczki i plików, CRC oraz zgodność siedmiu zasobów z Git. W EXE potwierdzono obecność nazwy przełącznika i obu komunikatów diagnostycznych. Kontrola statyczna nie dowodzi wykonania danego fragmentu w grze.

Względem kompletnego #366 zmienił się tylko `bin_x64/xrEngine.exe`. W sprawdzonej instalacji 17 grudnia różniły się następujące pliki.

- `bin_x64/xrEngine.exe`
- `gamedata/shaders/r3/3dss_reticle.ps`
- `gamedata/shaders/r3/3dss_reticle_pso.ps`
- `gamedata/shaders/r3/3dss_reticle_susat.ps`
- `gamedata/shaders/r3/pip_eyecup.h`
- `gamedata/shaders/r3/3dss.s`

Przed podmianą zachować kopię zastępowanych plików poza grą. Użyć spójnego zestawu z paczki #368 i potwierdzić w logu wersję 3.368. Przywracając poprzednią instalację, odtworzyć wszystkie zachowane pliki razem. Do samego porównania kinetyki wystarczy przełącznik. Automatycznej instalacji nie wykonywano.
