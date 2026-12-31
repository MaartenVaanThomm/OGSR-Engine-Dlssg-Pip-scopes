# Ruch rąk i luneta PiP podczas celowania

Autor dokumentacji i implementacji — GPT-6 (Codex)

Gałąź `slop-ray-optics-transfer` wychodzi bezpośrednio z [pip-dlssg, b00c1ec8](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/b00c1ec8b9d1485f7619e75172e7518fa9050e61).

## Optyka, wybór trybu i odbicie przy zmianie pozycji

Autor zmian, testów i opisu — GPT-6 (Codex).

### Pole widzenia obrazu w lunecie

`r_3dss_pip_fov 75` ustawia referencyjny pionowy kąt pełnego kadru w stopniach przy 1×. Zakres wynosi 0–110. Większa wartość pokazuje szerszy wycinek świata. Zero przywraca poprzednie przeliczenie. Zmiana dotyczy obrazu PiP z aktywnym układem optycznym. Rozmiar modelu, czułość myszy, wybór AA i rozdzielczość PiP pozostają niezależne. Ustawienie zapisuje `cfg_save`. Rejestracja i użycie są w `ogsr_engine/Layers/xrRender/xrRender_console.cpp:118,1044`, `ogsr_engine/xrGame/Actor.cpp:880–899` i `ogsr_engine/xrGame/ActorInput.cpp:382–387`.

W [projekcji SlopRay](https://github.com/smoke-0n-the-water/stalker-dlss-fg-bodycam-pip/blob/51b9a3a488af86b3817eb2d411562ddd935827de/src/Layers/xrRenderPC_R4/svp_camera.cpp#L189-L205) skala przy 1× wynika z 75°. Dla powiększenia M dzielimy tangens połowy kąta przez M. Aby otrzymać kąt widoczny przez dysk, przed obliczeniem arcus tangens mnożymy ten wynik przez średnicę dysku podzieloną przez wysokość ekranu. W próbce 1,817× przy średnicy 829 px na ekranie o wysokości 2160 px otrzymujemy 45,79° w przeliczeniu na pełną wysokość i około 18,41° w szkle. Średnica szkła może się zmieniać.

| Przykład ustawienia SoC | Poprzedni kąt pełnego kadru | Przy wartości 75 |
|---|---:|---:|
| 33,3 (ok. 1,8×) | 24,98° | 46,14° |
| 30 (2×) | 22,50° | 41,98° |
| 15 (4×) | 11,25° | 21,72° |

Dla starszych konfiguracji krotność wynosi 60 podzielone przez wartość zoomu. Dla optycznego zoomu silnika i zoomu sterowanego skryptem odzyskujemy krotność z dotychczasowej projekcji. W obu przypadkach podczas opuszczania broni zachowujemy ostatnie powiększenie. Zobacz `ogsr_engine/Include/pip_dlssg_math.h:69–83` i `tests/test_pip_fov.cpp:60–77`.

### Ruch przy obrocie i zamykanie pola widzenia

Na nagraniach 120 kl./s początek ruchu siatki, oprawy i obrazu wypada w tym samym krótkim przedziale. Przy wychyleniu poziomym znaku o 40–80 px mediana stosunku ruchu obudowy do ruchu znaku wyniosła ok. 0,79 w poprzedniej wersji i 0,19 we wzorcu. Przy 80–120 px wartości wyniosły 0,63 i 0,33. Próby różnią się lunetą i przebiegiem obrotu. Te proporcje służą do porównania, nie są stałymi sterującymi.

Rzut w Classic uwzględnia odległość okularu od oka w danym modelu. Położenie oprawy i rzut obiektywu korzystają z dwóch odległości zmierzonych we wzorcu, około 84 i 264 mm. Poprawka obejmuje boczny ruch oka przy obrocie. Pomijamy ją bez wiarygodnego dopasowania szkła. Siatka i środek próbkowania obrazu nadal mają wspólny punkt. Zobacz `ogsr_engine/Include/pip_ads_follow.h:22–38`, `ogsr_engine/xrGame/player_hud.cpp:1647–1664` i `ogsr_engine/Layers/xrRender/SkeletonX.cpp:2264–2282`.

Ostra krawędź przysłony zachowuje okrągły kształt i stałą szerokość. Przy mocniejszym obrocie z tej samej strony wchodzi dodatkowy miękki cień. Oba miękkie sierpy mają wspólną oś, takie same promienie i przeciwny kierunek ruchu. Przy nakładaniu cieni wygrywa ciemniejszy z nich. Dzięki temu środek szkła nie jest wygaszany podwójnie. Sam krok nie wywołuje dodatkowego sierpa. Zobacz `ogsr_engine/xrGame/player_hud.cpp:1764–1770`, `Game/Resources_SoC_1.0006/gamedata/shaders/r3/pip_ads_rig.h:54–93` oraz `tests/test_pip_ads_optics.cpp:847–886`.

### Przejścia

V z biodra i z safe wybiera tryb kolejnego PPM bez podnoszenia broni. W ADS działa od razu. Wybór pozostaje przypisany do egzemplarza broni. Krótkie odbicie rąk i broni występuje przy wejściu w canted lub lunetę, także z safe, przy wyjściu i przy zmianie między tymi trybami. Sam wybór V poza ADS nie uruchamia ruchu. Podczas zmiany wewnątrz ADS przechył ma około 1°. Przy wejściu z biodra wynosi około 1,7–2°. Odstęp między przeciwnymi wychyleniami wynosi ok. 126 ms. Zobacz `ogsr_engine/xrGame/Weapon.cpp:1285–1334`, `ogsr_engine/Include/classic_handling.h:141–237` i `ogsr_engine/xrGame/player_hud.cpp:1536–1572`.

Na nagraniu wersji #586 przerwa między zatrzymaniem broni i odbiciem trwała ok. 100 ms przy wejściu w canted z biodra i 142 ms przy powrocie. Teraz odbicie rozpoczyna się przy osiągnięciu 92% docelowej pozy dłoni. Przy ruchu canted trwającym 250 ms wypada to ok. 43 ms przed końcem przejścia. Unoszenie i przechył rozpoczynają się wspólnie. Przełączenie z przyrządów lub lunety do canted zachowuje poprzednie czasy i przebieg. Zobacz `ogsr_engine/xrGame/Actor.cpp:854–871` i `tests/test_classic_handling.cpp:169–266`.

Po instalacji zaktualizuj razem pliki binarne i shadery r3. W grze sprawdź V na opuszczonej broni, V przy przytrzymanym PPM, szybkie przerwanie wejścia w ADS oraz obrót w obie strony na jasnym tle. Przy porównaniu FOV zachowaj tę samą lunetę, krotność i pozycję.

## Wspólna kamera, sprężyny przy biodrze i przejście do canted

Autor zmian, testów i opisu — GPT-6 (Codex).

Przy włączonym Classic puste ręce, śruba, nóż, lornetka i safe korzystają z `g_unarmed_sens`. Wartość `1.5` daje o połowę większy obrót przy tym samym polu widzenia. Lornetka zachowuje skalowanie wraz z powiększeniem. Gdy obracasz kamerę, trzymany przedmiot podąża za głową. Detektor ma wyłącznie komentarz w kodzie przygotowany na potrzeby portu do Zewu Prypeci.

Podczas dobywania, chowania i zmiany przedmiotu kamera zachowuje historię ruchu. Zmiana mnożnika czułości między trybami trwa 90 ms. Mechanizm nie buforuje zdarzeń myszy. Zobacz `ogsr_engine/xrGame/ActorInput.cpp:373–387`, `ogsr_engine/xrGame/ImmersionMotion.cpp:158–190,228–265,355–453,502,595,717`, `ogsr_engine/Include/classic_handling.h:34–51,224–233` i `ogsr_engine/xrGame/player_hud.cpp:1067–1099,1535–1572`.

Poniższe mnożniki dotyczą skrętu modelu przy biodrze. Wszystkie mają domyślną wartość 1, która zachowuje charakterystykę z [buildu 561](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/6e2f3825594ea8989d42ec652b8d5adaad96f999).

| Komenda | Zakres | Efekt zwiększenia wartości |
| --- | --- | --- |
| `g_hip_damping` | 0.35–2 | Mniejsze odbicie po zatrzymaniu. Przy bardzo mocnym tłumieniu powrót może trwać dłużej. |
| `g_hip_stiffness` | 0.25–2.5 | Szybsza odpowiedź sprężyny i powrót do położenia spoczynkowego. |
| `g_hip_sensitivity` | 0.25–3 | Wolniejszy obrót wystarczy do pobudzenia sprężyny. |
| `g_hip_strength` | 0–2 | Większy przechył i wyprzedzenie lufy. Zero wyłącza oba te efekty. |

Dla cięższego ruchu można zacząć od `g_hip_damping 1.35`, `g_hip_stiffness 0.85`, `g_hip_sensitivity 0.8` i `g_hip_strength 0.75`. Zapisz wybrane wartości przez `cfg_save`. Pozycja bazowa przy biodrze i ustawienia odrzutu pozostają bez zmian.

Źródła ustawień to `ogsr_engine/xrGame/console_commands.cpp:1901–1907`, `ogsr_engine/Include/classic_handling.h:9–12`, `ogsr_engine/Include/pip_ads_classic.h:19–52` oraz `ogsr_engine/xrGame/ImmersionMotion.cpp:95–98,516–526`.

Przy przejściu między biodrem i canted zmiana chwytu korzysta z tej samej fazy co obrót broni. Dotyczy to zestawów z osobnymi animacjami chwytu, w tym AKS-74U, Grozy, IL86, PKM, SIG 550, SWD i SWU. LR300 zachowuje dotychczasowe przejście. W sprawdzonych statycznych animacjach Grozy, AKS-74U, SIG 550 i PKM silnik utrzymuje końcową klatkę chwytu bez ponownego uruchamiania animacji. Dotyczy to tylko pozycji spoczynkowej w canted bez znaczników zdarzeń. Przy `g_pip_ads_ik 1` pozycja prawego łokcia Grozy, IL86 i SWU zależy od faktycznego kąta przechylenia również po ponownym przeliczeniu kości w tej samej klatce.

Zobacz `ogsr_engine/Include/classic_handling.h:92–98,175–199`, `ogsr_engine/xrGame/player_hud.cpp:753–766,808–829,1103–1133,1340–1373,1832–1848` i `tests/test_classic_handling.cpp:501–638`. Testy obliczeń nie zastępują oceny płynności w grze.

## Sterowanie i pozycja safe po [buildzie 560](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/984829e11a7e070d31681e5a3f9344724b476df5)

Autor zmian, testów i opisu — GPT-6 (Codex).

**G z pustymi rękami** wybiera broń spod 3 od razu w safe. To jednorazowe wymuszenie działa również przy `g_safe_on_draw 0` i `g_safe_remember 0`. Zwykłe wyciąganie klawiszem 3 zachowuje dotychczasowe ustawienia. Z przedmiotem w ręku chowanie nadal obsługuje skrypt `holster_key.script`. Zostaw G wolne w menu sterowania. Skrót działa w widoku pierwszoosobowym, jeśli slot jest dostępny i nie trwa zmiana przedmiotu. Gdy slot 3 jest pusty, ręce pozostają puste.

Silnik sprawdza stan przed wywołaniem skryptu i ponownie przed wyborem slotu. Zobacz `ogsr_engine/xrGame/Level_input.cpp:170–180,326–336`, `ogsr_engine/xrGame/ActorInput.cpp:42–57`, `ogsr_engine/xrGame/Inventory.h:112–119` i `ogsr_engine/xrGame/Weapon.cpp:863–883`.

| Komenda | Zakres | Domyślnie | Działanie |
| --- | --- | --- | --- |
| `g_unarmed_sens` | 0.25–3 | 1 | Mnożnik czułości myszy przy pustych rękach. Przy włączonym Classic obejmuje również nóż, śrubę, lornetkę i safe. |
| `g_safe_height` | −15 do 10 cm | 0 | Globalna korekta wysokości opuszczonej broni. Wartości ujemne obniżają pozycję. |
| `g_safe_height_weapon` | −15 do 10 cm lub `reset` | dziedziczenie | Wyjątek dla sekcji trzymanej broni. Bez argumentu wypisuje sekcję, aktywną wartość i źródło ustawienia. |

Przykładowo `g_unarmed_sens 1.25` zwiększa obrót myszy o 25% przy tym samym polu widzenia. Lornetka zachowuje skalowanie przy powiększeniu. Globalna czułość i czas wygładzania pozostają bez zmian.

Przy `g_safe_height -2` broń bez indywidualnego ustawienia jest o 2 cm niżej. Po wpisaniu `g_safe_height_weapon -3` wybrany model jest o 3 cm niżej względem pozycji bazowej. Wartość 0 zachowuje pozycję bazową nawet po zmianie ustawienia globalnego. Polecenie `g_safe_height_weapon reset` usuwa wyjątek. Warianty o osobnych sekcjach ustawia się oddzielnie. Korekta wygasa wraz z przejściem do animacji sprintu.

Zapisz oba globalne suwaki przez `cfg_save`. Wyjątek zapisuje się od razu jako `safe_height_cm` w `gamedata/config/pip_scopes.ltx`, również przy wyłączonej konfiguracji optyki. Ustawienia geometrii i zaćmienia mają osobne klucze.

Rejestracja i ustawienia początkowe są w `ogsr_engine/xrGame/console_commands.cpp:1557–1566,1901–1903` i `ogsr_engine/xrGame/ImmersionMotion.cpp:95–97`. Obsługę wejścia opisują `ogsr_engine/xrGame/ActorInput.cpp:373–387` i `ogsr_engine/xrGame/ImmersionMotion.cpp:228–265,355–453`. Wysokość ustalają `ogsr_engine/Include/pip_ads_profile.h:27–52`, `ogsr_engine/xrGame/Weapon.cpp:2623–2657` i `ogsr_engine/xrGame/player_hud.cpp:1543–1550`.

- Przy chowaniu silnik utrzymuje bieżące opuszczenie do końca animacji. Zmiana stanu latarki i noktowizora zachowuje safe. Zobacz `ogsr_engine/xrGame/Weapon.cpp:876–883,916–923,1209–1215,2165–2184` i `ogsr_engine/xrGame/player_hud.cpp:1281–1307`.
- Po szybkim skręcie z biodra model ma mniejszy przechył i mocniej tłumione odbicie. Próg dla delikatnych ruchów pozostał bez zmian. Zobacz `ogsr_engine/Include/pip_ads_classic.h:19–51` i `ogsr_engine/xrGame/ImmersionMotion.cpp:516–526`.
- Warianty Grozy ze wspólnym modelem HUD przy `g_pip_ads_ik 1` odsuwają rękaw od dolnej krawędzi kadru przy obrocie z biodra i opuszczają prawy łokieć w celowaniu bocznym. Nadgarstki pozostają przy chwytach. Zobacz `ogsr_engine/Include/classic_handling.h:87–112`, `ogsr_engine/xrGame/player_hud.cpp:1695–1704,1832–1848` i `ogsr_engine/xrGame/PipArmPose.h:164–224`.

Testy w `tests/test_classic_handling.cpp:260–292,443–499` i `tests/test_pip_ads_classic.cpp:139–168` obejmują tłumienie przy 30–240 FPS, pozycję w trakcie chowania, czułość, odsuwanie rękawa i zapis wyjątku. W grze sprawdź G po schowaniu noża, ręczne wyciągnięcie przez 3, światło i noktowizor w safe oraz szybki obrót Grozą w obie strony.

## Pozycje broni po [buildzie 554](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/16612809f1d7badb6ac8fc667d7c5d3db0baf541)

Autor zmian, testów i opisu — GPT-6 (Codex).

| Komenda | Zakres | Domyślnie | Działanie |
| --- | --- | --- | --- |
| `g_safe_on_draw` | 0–1 | 0 | Przy 1 wyciągnięcie broni ustawia safe niezależnie od `g_safe_remember`. Przy 0 działa dotychczasowe zapamiętywanie pozycji. |

Przełącznik działa przy następnym wyciągnięciu. Po wyjęciu broni można ją normalnie podnieść. Ustawienie dotyczy broni gracza obsługującej safe, poza aktywnym zoomem i trybem granatnika. Zobacz `ogsr_engine/xrGame/console_commands.cpp:1900`, `ogsr_engine/xrGame/ImmersionMotion.cpp:99,198–202`, `ogsr_engine/xrGame/Weapon.cpp:863–870` i `ogsr_engine/Include/classic_handling.h:210–236`.

- Z biodra dodatkowe sprężyny zaczynają reagować po przekroczeniu około 77°/s po filtracji. Od około 143°/s próg dopuszcza pełny ruch. Po zatrzymaniu szybkiego ruchu pozostaje odbicie. Próg dotyczy tylko animacji modelu. Zobacz `ogsr_engine/Include/pip_ads_classic.h:19–49`.
- Podczas wejścia w sprint i wyjścia z niego udział pozycji safe zależy od czasu odtwarzanej animacji. Gdy brakuje animacji przejścia, decyduje stan pętli sprintu. Zobacz `ogsr_engine/xrGame/HudItem.cpp:476–523`, `ogsr_engine/Include/classic_handling.h:161–181` i `ogsr_engine/xrGame/player_hud.cpp:1203–1224`.
- Przy celowaniu bocznym zestawy z osobnym wejściem w ADS używają chwytu z animacji celowania. Dotyczy to m.in. AK-74U, Grozy, L85, SIG 550, SVD i SVU. Przy przełączaniu z normalnego ADS pomijamy powrót do biodra. Warianty ze wspólnym modelem HUD dziedziczą korektę kadru. G36 zachowuje położenie w poziomie i pionie, a odległość od kamery zwiększa się o 12 mm. Zobacz `ogsr_engine/Include/classic_handling.h:83–103`, `ogsr_engine/xrGame/Weapon.cpp:893–911,1298–1329`, `ogsr_engine/xrGame/WeaponMagazined.cpp:1459–1542,1648–1659` i `ogsr_engine/xrGame/WeaponMagazinedWGrenade.cpp:641–681,823–845`.
- Zapis gry przechowuje wybór zwykłego lub bocznego celowania dla każdego egzemplarza. Po wczytaniu wybór obowiązuje przy następnym ADS. Bit 7 w bajcie dodatków w lokalnym zapisie klienta zostaje oddzielony od flag dodatków przy odczycie. Długość rekordu i dane sieciowe pozostają bez zmian. Starsze zapisy bez tej flagi wybierają zwykłe celowanie. Zobacz `ogsr_engine/xrGame/Weapon.cpp:774–799` i `ogsr_engine/Include/classic_handling.h:111–132`.

Testy w `tests/test_classic_handling.cpp:334–441` sprawdzają próg reakcji, wejście w sprint przy 30–240 FPS, priorytet safe, zapis wyboru i położenie wariantów. W grze warto zapisać dwa egzemplarze w różnych trybach, odwrócić wybór i po wczytaniu sprawdzić pierwszy ADS obu broni.

## Prowadzenie broni po [buildzie 543](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/321ccc8382347b2ea0229cc0e2dbf11703a13975)

Autor zmian, testów i opisu — GPT-6 (Codex).

### Ruch oka i centrowanie muszki

| Komenda | Zakres | Domyślnie | Działanie |
| --- | --- | --- | --- |
| `g_iron_center_speed` | 0.5–4 | 1.5 | Szybkość centrowania muszki po korekcie. Wartość 1 przywraca tempo odniesienia, 1.5 zwiększa szybkość o połowę, 2 skraca czas o połowę. |

Rejestrację i wartość domyślną podają `ogsr_engine/xrGame/console_commands.cpp:1899` oraz `ogsr_engine/xrGame/ImmersionMotion.cpp:121`. W trybie Classic oko przy celowaniu mechanicznym i bocznym przesuwa się w bok do 6 mm i w pionie do 3,3 mm. Regulacja działa podczas powrotu do osi przyrządów mechanicznych. Luneta i celowanie boczne zachowują własne tempo. Przechył kamery w canted korzysta teraz z reakcji ADS. Zobacz `ogsr_engine/Include/pip_ads_follow.h:117–165` i `ogsr_engine/xrGame/ImmersionMotion.cpp:528–529,630–633`.

W pięciu próbach z 29 grudnia porównano ruch myszy, kamery i broni. Pominięto trzy przerwy trwające około pół sekundy. Przy czułości 0.04 i polu widzenia 80° w próbach bez broni kąt obrotu na jednostkę ruchu myszy był stały. Zachowano dotychczasowe prowadzenie widoku bez broni i z biodra oraz tor kamery PiP. Dla trzech zatrzymań na przyrządach mechanicznych model przewiduje powrót o 90% w ok. 0,33–0,37 s przy 1.5 i 0,50–0,55 s przy 1. Są to oszacowania z odtworzenia wejścia.

### Opuszczona broń i sprint

W safe wzrok prowadzi, a tułów podąża z opóźnieniem i ma mniejszy zakres ruchu w górę. Podczas sprintu klasyczna animacja gry zastępuje opuszczoną pozę. Po zatrzymaniu wraca safe. Opuszczanie i podnoszenie dodają krótki, zmienny impuls wokół chwytu i osi lufy. Po podniesieniu końcówka drgań nie zatrzymuje strzału. Krok korzysta z rytmu ruchu z biodra. Wspólne przesunięcie głowy i dłoni dodawane jest po obrocie broni. Szczegóły w `ogsr_engine/Include/classic_handling.h:147–256`, `ogsr_engine/xrGame/player_hud.cpp:1011–1056,1200–1227,1419–1451`, `ogsr_engine/xrGame/HudItem.cpp:525–552` i `ogsr_engine/xrGame/WeaponMagazinedWGrenade.cpp:711–729`.

## Celowanie boczne, pamięć pozycji i obrót z biodra po [buildzie 529](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/69d30d49206bf09d08106495e658925e16ae2ece)

Autor zmian, testów i opisu — GPT-6 (Codex).

### Sterowanie

W sekcji broni w menu sterowania są dwie akcje. **Opuszczanie broni** (`safemode`) korzysta domyślnie z wolnego B lub U. **Celowanie boczne** (`canted_aim`) korzysta z wolnego V. Wcześniejsze przypisania mają pierwszeństwo. Jeżeli V obsługuje apteczkę, przenieś ją na wybrany wolny klawisz, a następnie przypisz V do celowania bocznego. Możesz też po zwolnieniu V użyć `bind canted_aim kV` i `cfg_save`. Usunięcie przypisania w menu wyłącza automatyczny wybór dla tej akcji.

- Z biodra lub w safe naciśnij V, aby zmienić wybór dla następnego PPM. Broń pozostaje w bieżącej pozycji. Drugie V cofa wybór. Wymaga broni obsługującej celowanie boczne.
- Podczas ADS naciśnij klawisz celowania bocznego, aby przełączyć się między canted i zwykłym celowaniem. Przytrzymując PPM, możesz przełączać tryb bez puszczania PPM.
- Kolejne ADS przywołuje ostatni wybór dla tego egzemplarza. W zwykłym trybie o użyciu przyrządów lub optyki decyduje aktualne wyposażenie. Gra nie zdejmuje lunety. Zapis gry zachowuje wybór metody celowania.
- Sprint zachowuje opuszczoną broń także po zamontowaniu granatnika. Przy domyślnych ustawieniach po schowaniu i wyjęciu wraca ta sama pozycja safe lub biodro. Pierwsze kliknięcie strzału w safe nadal służy wyłącznie do podniesienia broni.

| Komenda | Domyślnie | Działanie |
| --- | --- | --- |
| `g_safe_remember` | 1 | Przy 0 schowanie broni kasuje safe. Sprint zachowuje safe w obu ustawieniach. |
| `g_canted_dot` | 1 | Przy 1 wyświetla samą kropkę nawet przy wyłączonym `hud_crosshair`. Przy 0 obowiązuje widoczność zwykłego celownika. Nie wymusza kropki z biodra. |

Rejestracja i wartości domyślne są w `ogsr_engine/xrGame/console_commands.cpp:1896–1897` oraz `ogsr_engine/xrGame/ImmersionMotion.cpp:98–100`. Akcje i wiersze menu są w `ogsr_engine/xrGame/xr_level_controller.cpp:42–43,364–409` i `ogsr_engine/xrGame/ui/UIKeyBinding.cpp:42–104`.

### Pozycja, kropka i ruch

Góra karabinu przechyla się o 53,4° w lewo. Po obrocie przesuwamy pozycję przyrządów o 5 cm w lewo (G36 o 3,55 cm) i 4,22 cm w dół. Położenie przyrządów pochodzi z modelu broni. Canted nie włącza powiększenia ani PiP. Wyłączone są pistolety, strzelby, wyrzutnie i tryb granatnika. Zobacz `ogsr_engine/xrGame/HudItem.cpp:1279–1313` i `ogsr_engine/xrGame/Weapon.cpp:887–911,1280–1330`.

Kropka wskazuje rzut kierunku przed losowaniem rozrzutu, z uwzględnieniem ustalonego kierunku początkowych pocisków serii i stałego odchylenia z konfiguracji broni. Rozrzut pokonuje 60% drogi od biodra do ADS. Dla 10 i 1 daje to 4,6. Składniki zależne od naboju i stanu broni pozostają wspólne. Odrzut pozostał bez zmian. Zobacz `ogsr_engine/xrGame/Actor_Weapon.cpp:31–63,88–105`, `ogsr_engine/xrGame/ShootingObject.cpp:412–430` i `ogsr_engine/xrGame/HUDTarget.cpp:136–185`.

W trybie `g_hip_classic 1` wyprzedzenie lufy i przechył korzystają z osi obrotu z [scope-axis-v2](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/c6662d4544c86fc1130bac24f312b664dd2f7c5c/ogsr_engine/xrGame/ImmersionMotion.cpp#L665-L780). Sprężyny działają bezpośrednio na wyświetlany model i po szybkim zatrzymaniu odbijają w przeciwną stronę. Dodatkowy filtr działa tylko na pokazany model z biodra. Tłumi krótkie skoki myszy i wygasa ze stałą czasową 9 ms. Wejście kamery oraz kierunek strzału pozostają bez opóźnienia od tego filtra. Zobacz `ogsr_engine/Include/pip_ads_classic.h:19–46`, `ogsr_engine/xrGame/ImmersionMotion.cpp:461–486` i `ogsr_engine/xrGame/player_hud.cpp:1419–1451`.

Testy w `tests/test_classic_handling.cpp` obejmują zmianę trybu, pamięć pozycji, rozrzut i odpowiedź filtra. W grze warto porównać dwa karabiny z lunetą i bez, przejść z safe do sprintu i z powrotem, schować broń, sprawdzić oba ustawienia kropki oraz porównać szybki zwrot z powolną korektą.

## Obsługa broni i kamera Classic po [buildzie 525](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/97a6608e9f4f19ec6821a2c3a041d1a080c8af35)

Autor zmian i testów — GPT-6 (Codex).

Do instalacji użyj razem katalogów `bin_x64` i `gamedata/shaders/r3` z jednego ZIP-a. Każdy z poniższych trybów można wyłączyć w konsoli podczas gry. Wartość `1` włącza Classic, a `0` przywraca poprzednie zachowanie w danej sytuacji. Po dobraniu ustawień zapisz je przez `cfg_save`.

| Komenda | Domyślnie | Zakres działania |
| --- | --- | --- |
| `g_iron_ads_classic` | 1 | Celowanie bez zamontowanej optyki, z płynnym podnoszeniem i opuszczaniem przyrządów |
| `g_hip_classic` | 1 | Prowadzenie broni przed wejściem w ADS, również z zamontowaną lunetą |
| `g_unarmed_classic` | 1 | Obrót widoku z pustymi rękami, nożem, lornetką, śrubą i detektorem, z dotychczasowymi animacjami chodu i kucania |

Rejestracja i wartości domyślne są w `ogsr_engine/xrGame/console_commands.cpp:1893–1895` i `ogsr_engine/xrGame/ImmersionMotion.cpp:93–95`. Główny przełącznik `g_immersion_motion` nadal obowiązuje. Tryby uzbrojone wymagają dodatniej skali broni, a przyrządy także aktywnego ruchu broni w ADS. Tryb granatnika, nóż i lornetka są wyłączone z prowadzenia broni. Sterowanie lunetą ma osobne ustawienia.

Kamery bez broni i z biodra używają tych samych parametrów obrotu z [Classic](https://github.com/smoke-0n-the-water/stalker-dlss-fg-bodycam-pip/blob/51b9a3a488af86b3817eb2d411562ddd935827de/src/xrGame/bodycam_actor_camera.cpp#L185-L255). Poza ADS ruch oka ma zakres 25 mm w poziomie i 13,75 mm w pionie. Osobna ścieżka dla pustych rąk nie generuje kroków. Przy pełnym ADS mechanicznym kamera i przyrządy dzielą przesunięcie kroku. Ruch nadgarstka pozostaje wokół osi celowania. Model uwzględnia różnicę pól widzenia świata i HUD. Pocisk nadal używa dotychczasowej logiki. Efekty szkła dotyczą tylko PiP.

### Opuszczanie wyciągniętej broni

Akcja `safemode` działa niezależnie od trzech przełączników. Domyślnie używa wolnego **B**, a gdy B jest zajęte, wolnego **U**. Przypisania ręczne, drugi klawisz i komendy konsoli mają pierwszeństwo. Jeśli oba klawisze są zajęte, przypisz wolny klawisz samodzielnie. Aby przenieść bandaż z B na wolne U i uzyskać układ GAMMA, wykonaj po kolei

```text
bind use_bandage kU
bind safemode kB
cfg_save
```

Podczas celowania naciśnięcie klawisza opuszczania kończy ADS. Ponowne naciśnięcie podnosi broń. Pierwsze kliknięcie strzału przy opuszczonej broni tylko ją podnosi. Kolejne po zakończeniu ruchu oddaje strzał. ADS i przeładowanie od razu rozpoczynają swoją akcję. Od wersji z celowaniem bocznym o zachowaniu pozycji przy zmianie broni decyduje `g_safe_remember`. Obsługa wejścia jest w `ogsr_engine/xrGame/xr_level_controller.cpp:349–409` i `ogsr_engine/xrGame/ActorInput.cpp:76–105,222–227`.

Model korzysta z `lowered_hud_offset_pos` i `lowered_hud_offset_rot`, z pierwszeństwem wariantu `_16x9` na szerokim ekranie. Przy brakującym wpisie używa odpowiednio pozycji lub obrotu z konfiguracji Grozy. Szybkość opuszczania określa `weapon_lower_speed`. Przy braku wpisu przyjęto 0,2 dla pierwszego slotu broni i 0,3 dla reszty, według ustawień pistoletów i wartości ogólnej w GAMMA. To parametry odpowiedzi, a nie czas całego ruchu. Model obraca się po najkrótszym łuku. Są to założenia do porównania w grze, podobnie jak zastosowanie modelu pracy rąk z PiP. Kod jest w `ogsr_engine/xrGame/Weapon.cpp:357–358` i `ogsr_engine/xrGame/player_hud.cpp:390–397,1595–1634`.

### Sprawdzenie w grze

Porównaj kolejno ustawienie 0 i 1 każdego trybu. W miejscu wykonaj powolny skręt, szybki zwrot, zatrzymanie i ruch pionowy. Sprawdź wejście w ADS w trakcie obrotu, przejście z biodra do PiP, strzał w stały punkt oraz opuszczenie, zmianę broni i powrót. Przy pustych rękach porównaj też chód i kucanie. Testy `tests/test_classic_handling.cpp` dotyczą matematyki prowadzenia, projekcji, przełączników i opuszczania. Zgodność animacji z GAMMA i wyrównanie konkretnego modelu muszki wymagają weryfikacji w grze.

## Pełne zaćmienie na poziomach 1 i 2 po [buildzie 522](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/c010dadb9d790199059968fe570d8da9dbee1d05)

Autor zmian i testów — GPT-6 (Codex).

Wgraj razem `bin_x64` i `gamedata/shaders/r3`. Zachowaj swoje ustawienia. W Classic duży obrót może teraz całkowicie zasłonić obraz i znak również przy `g_pip_ads_blackout 1` i `g_pip_ads_blackout 2`. Poziomy 3 i 4 zachowują poprzedni zakres. Przypisanie do broni ma nadal pierwszeństwo. Aktywny poziom sprawdzisz przez `g_pip_ads_blackout_weapon` bez argumentu. Komendy są w `ogsr_engine/xrGame/console_commands.cpp:1870–1871`.

Wcześniejszy limit wynikał z zakresu ruchu oka przy obrocie. Wynosi on 6 mm w poziomie i 3,3 mm w pionie. Widoczna część szkła przy tym wychyleniu zależy m.in. od odległości od okularu. Dodatkowy tor obliczeń używa tego samego błędu kątowego i czasu reakcji. Dopiero gdy jego przefiltrowane wychylenie przekroczy ten zakres, nadwyżka przesuwa przesłony. Kamera, zniekształcenia, rzut znaku oraz kierunek strzału zachowują dotychczasowe dane. Wzmocnienia czterech poziomów pozostają takie same.

Kod w `ogsr_engine/Include/pip_ads_follow.h:10–18,108–119` i `Game/Resources_SoC_1.0006/gamedata/shaders/r3/pip_ads_rig.h:47–81,180–181`. Testy w `tests/test_pip_ads_follow.cpp` i `tests/test_pip_ads_optics.cpp` porównują zakres ruchu, zmianę kierunku oraz widoczne piksele na syntetycznej soczewce przy 30, 60, 120 i 240 kl./s.

## Ostrość, tunel i logi po [buildzie 519](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/d3364dcd1b964acaa1272576daa00d08282ae800)

Autor zmian i testów — GPT-6 (Codex).

Wgraj razem `bin_x64` i `gamedata/shaders/r3` z nowej paczki. Możesz zostawić DLAA i dotychczasową skalę PiP. Aby otworzyć suwaki z kursorem, dwukrotnie naciśnij **Shift + F10** i wybierz **PiP**. Prawy przycisk myszy na suwaku przywraca ustawienie domyślne.

| Polecenie z wartością domyślną | Zakres | Co zmienia |
| --- | --- | --- |
| `g_pip_focus_strength 3` | 0–8 | Maksymalny promień rozmycia przy korekcie. 0 wyłącza efekt ruchu. |
| `g_pip_focus_speed 10` | 2–40 | Większa wartość szybciej przywraca ostrość po ruchu. |
| `g_pip_focus_sensitivity 1` | 0–4 | Większa wartość wzmacnia reakcję na ruch powyżej progu. |
| `g_pip_focus_deadzone 3` | 0–40 | Próg w stopniach na sekundę po krótkim wygładzeniu prędkości. Podnieś go, jeśli drobne korekty wywołują miganie. |
| `g_pip_focus_shot_strength 5` | 0–8 | Promień rozmycia po strzale. 0 wyłącza tylko ten efekt. |
| `g_pip_focus_shot_speed 12` | 2–40 | Większa wartość szybciej przywraca ostrość po strzale. |
| `g_pip_tunnel_time 1.4` | 0.5–2.7 | Czas otwierania tunelu przy wejściu w klasyczny ADS. 1 przywraca tempo z #519. |

Komendy są w `ogsr_engine/xrGame/console_commands.cpp:1886–1892`, a suwaki w `ogsr_engine/xrGame/embedded_editor/embedded_editor_main.cpp:138–148`.

Promienie są podane w pikselach przy wysokości ekranu 1080 i skalują się z rozdzielczością. Rozmycie obejmuje całą scenę w szkle, także w strefie zniekształceń. Siatka i maska tunelu pozostają ostre. Ruch myszy w obu osiach, krok w bok, wychylenie i zmiana wysokości postawy pobudzają efekt. Sam chód w przód lub w tył go nie uruchamia. Kolejny strzał odświeża impuls, a w razie zbiegu ruchu i strzału obowiązuje większy z dwóch promieni. Odrzut, kierunek strzału i czas podnoszenia broni pozostają bez zmian.

### Logowanie w trakcie gry

`xr_log` w `ogsr_engine/xr_3da/xr_ioc_cmd.cpp:506` steruje głównym logiem i ma pierwszeństwo przed opisanymi niżej opcjami diagnostycznymi.

- `xr_log 0` jest domyślne. Silnik pomija automatyczne komunikaty. Ręczne polecenia nadal zwracają odpowiedzi w konsoli.
- `xr_log 1` włącza komunikaty w pamięci, bez zapisu pliku.
- `xr_log 2` pozwala na zapis od chwili włączenia. Wcześniejsze komunikaty nie trafią do pliku. Parametr startowy `-nolog` blokuje zapis również w tym trybie.

Do zapisu śladu ADS włącz najpierw `xr_log 2`, potem `g_pip_ads_log 1`. Zapis CSV DLSS-G, pomiarów PiP i powtórek wymaga trybu 2 oraz uruchomienia odpowiedniej diagnostyki. Wyłączenie zapisu przerywa aktywny pomiar. Zmiana trybu nie kasuje istniejących plików. W kompilacji debugowej polecenie `dbg_str_dump` również wymaga trybu 2 i korzysta z katalogu logów gry. Zrzuty awarii, dane gry, pamięć podręczna shaderów, logi sterownika i zewnętrznych aplikacji są poza tym przełącznikiem.

Testy w `tests/test_xr_log.cpp` sprawdzają pustą konsolę po starcie i po wyczyszczeniu, odczyt widocznych wierszy, brak pliku w trybach 0 i 1, ponowne otwarcie bez utraty poprzednich wpisów oraz powrót do trybu 1 po błędzie otwarcia. Obejmują kod obsługi pliku używany przez silnik. Obsługa klawiatury i odczucia w ruchu wymagają sprawdzenia w grze.

## Wygładzanie i kolor po [buildzie 516](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/d04e2831cbbc864c46c263b3a07ec5afa76ac130)

Autor zmian i testów — GPT-6 (Codex).

Z tej samej paczki wgraj `bin_x64` oraz `gamedata/shaders/r3`. W konsoli wybierz jeden tryb dla zwykłej lunety ADS. Wystarczy wpisać jedno z poniższych poleceń. Przy pierwszym włączeniu danego trybu może pojawić się krótka przerwa, gdy sterownik tworzy zasoby.

| Polecenie | Działanie |
| --- | --- |
| `r_3dss_pip_aa dlaa` | Domyślnie. Natywne wejście i wygładzanie czasowe. Zostaw `r_3dss_pip_res_scale 1` dla 100%. |
| `r_3dss_pip_aa dlss_q` | DLSS Quality. Od tego trybu zacznij, jeśli DLAA zbyt mocno obniża wydajność. |
| `r_3dss_pip_aa dlss_b` | DLSS Balanced. |
| `r_3dss_pip_aa dlss_p` | DLSS Performance. |
| `r_3dss_pip_aa smaa` | Wygładzanie przestrzenne na siatce wejściowej, również przy skalowaniu obrazu głównej kamery. |
| `r_3dss_pip_aa off` | Wyłączenie AA lunety do porównania. |
| `r_3dss_pip_aa legacy` | Wybór według starej opcji `r_3dss_pip_smaa 0` lub `1`. |

Polecenia i wartości domyślne są w `ogsr_engine/Layers/xrRender/xrRender_console.cpp:94–100,112,1024–1025,1037`. Samo `r_3dss_pip_aa` pokazuje wybór użytkownika. Przy tworzeniu DLAA lub DLSS wpis `[pip_aa]` w logu podaje tryb oraz wielkość wejścia i wyjścia. Po błędzie NGX wpis zawiera `fallback=smaa`. Przy błędzie w trakcie rekonstrukcji SMAA rusza od następnej klatki. By ponowić próbę, przełącz na `off`, wyświetl lunetę i ponownie wybierz tryb. Ekrany i specjalne tryby obrazu zachowują wcześniejsze działanie.

Detektor SMAA pomija piksele bez krawędzi. Przed każdym przebiegiem silnik zeruje mapy krawędzi i wag, aby nie przenosić ich między klatkami ani kamerami. Oba bufory mają rozmiar wejścia. Zobacz `ogsr_engine/Layers/xrRender/RenderTargetPhaseAA.cpp:6–21` i `ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget.cpp:451–459`.

DLAA i DLSS lunety używają własnej historii, poprzedniej kamery, głębi i wektorów ruchu z przebiegu PiP. Zmiana broni, sesji, skali, trybu lub skok kamery unieważnia historię. Rekonstrukcja poprzedza zniekształcenia i rysowanie siatki. Przy głównym renderze 3840 × 2160 wyjście NGX lunety ma 2160 × 2160 pikseli. Przy mniejszym buforze bok ogranicza jego krótszy wymiar. Zmniejsza to zakres widoku wokół osi. Przy bardzo dużej soczewce i małym buforze sprawdź brzeg podczas chodu. DLSS pobiera rozmiar wejścia ze sterownika. Koszt drugiego przebiegu NGX wymaga pomiaru na GPU. Zobacz `ogsr_engine/Layers/xrRender/RenderTargetPhaseAA.cpp:451–608` oraz `ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp:702–728,907–948`.

Jedna projekcja obiektywu na klatkę zastępuje lokalne szacunki z fragmentów szkła, jeśli pomiar jest poprawny. Przy braku pomiaru działa dotychczasowe obliczenie. Środek zachowuje 90% sygnału każdego kanału po mapowaniu tonów. Poświata na obwodzie zależy od światła. Zobacz `ogsr_engine/Layers/xrRender/SkeletonX.cpp:2264–2279` i `Game/Resources_SoC_1.0006/gamedata/shaders/r3/pip_ads_rig.h:145–178,340–350`.

Do porównania wybierz cienki przewód na tle nieba. Bez zmiany zapisu, zoomu ani ustawień głównej kamery porównaj postój i powolne przesunięcie w trybach `off`, `smaa`, `dlaa` i `dlss_q`. Po zmianie odczekaj chwilę, aż historia się wypełni. Sprawdź również ponowne wejście w ADS i zmianę broni pod kątem śladu poprzedniego widoku.

## Soczewka po [buildzie 511](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/6e62a13206f77f4adddb55b8a8b72563b24a4ae6)

Autor zmian i testów — GPT-6 (Codex).

### Instalacja i ostrość

Wgraj razem `bin_x64` i `gamedata/shaders/r3`. Zostaw konfiguracje broni. W konsoli wpisz samo `r_3dss_pip_res_scale`, by odczytać bieżącą skalę. **`r_3dss_pip_res_scale 1` oznacza 100%**. To nowa wartość domyślna. Gra zachowuje wcześniejszy wybór użytkownika w zakresie 0,35–1. Ustawienia skali są w `ogsr_engine/Layers/xrRender/xrRender_console.cpp:106,1030`.

Przy 100% jeden piksel ekranu odpowiada jednemu pikselowi sceny PiP przed dystorsją. Ewentualne dodatkowe powiększenie obrazu 3DSS przejęła projekcja kamery. Przy niższej rozdzielczości głównego renderu kamera obejmuje mniejszy wycinek sceny przy tej samej gęstości próbek. Kopiujemy go bez powiększania do tekstury lunety. Na skrajnie małym buforze i przy bardzo dużej soczewce zakres wycinka może być za mały. Współrzędne zatrzymują się wtedy na ostatnim dostępnym pikselu. Ścieżka dotyczy zwykłej optyki ADS, z pominięciem noktowizji, termowizji i ekranów. Szczegóły w `ogsr_engine/Include/pip_dlssg_math.h:70–96`, `ogsr_engine/Layers/xrRenderPC_R4/r2_R_calculate.cpp:690–730,841–849` i `ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:293–313`.

Sama liczba pikseli nie określa wygładzania krawędzi. W zapisach referencyjnych przy średnicy obrazu 826 pikseli SlopRay używał bufora 1312 × 1312. W ustawieniach referencji były włączone TAA i supersampling 1,2. OGSR zachowuje własne, niezależne ustawienie wygładzania PiP. Jeśli drobne elementy migoczą przy ruchu, można porównać `r_3dss_pip_smaa 1` z domyślnym `r_3dss_pip_smaa 0`. Ta opcja działa, gdy główny render ma rozmiar ekranu. Nie zmienia skali. Zobacz `ogsr_engine/Layers/xrRender/xrRender_console.cpp:94,1018` i `ogsr_engine/Layers/xrRenderPC_R4/r4_rendertarget_phase_combine.cpp:286–289`.

### Co widać w szkle

W #511 pięć ustawień modyfikowało poprzednią krzywą. Pozostały też rozmycie, sztuczny menisk z 16 próbek, rozszczepienie zależne od powiększenia, rozświetlane rowki tubusu, kolor 3DSS i warstwa brudu. W aktywnym ADS wspólny shader pomija starszą optykę, a silnik przekazuje neutralny kolor i zerowe zabrudzenie do trzech istniejących shaderów siatki. Oryginalne parametry skryptu pozostają dostępne dla innych trybów. Zobacz `ogsr_engine/Layers/xrRenderPC_R4/r4.cpp:59–98` i `ogsr_engine/Include/pip_dlssg_math.h:98–108`. Pozostały mechanika ruchu oka, dwie przysłony, cztery poziomy zaciemnienia, oprawa i siatka. Zmiana kształtu obrazu jest liczona względem punktu celowania.

Punktem odniesienia jest aktywny profil optyki w GAMMA Romeo i [shader optyczny SlopRaya](https://github.com/smoke-0n-the-water/stalker-dlss-fg-bodycam-pip/blob/51b9a3a488af86b3817eb2d411562ddd935827de/gamedata/shaders/r3/scope_reference_optics.h). Pięć suwaków z tabeli niżej steruje nowym odwzorowaniem. Przy wartościach z profilu obraz zawija się w zewnętrznej strefie szkła. Delikatny niebieski brzeg wynika z różnicy torów barwnych, przepuszczalności i światła rozproszonego. Nie ma stałego obrysu. Poświata zależy od jasności widocznej sceny. Wygaszenie przysłon odcina też tę warstwę.

Przybliżenia dotyczą koloru i filtracji. OGSR przekazuje obraz po mapowaniu tonów, a SlopRay operuje na osobnych buforach przed mapowaniem. Rozproszenie jest tu liczone w jednym przebiegu, a materiał powłoki zastępuje średnia zmierzona przy brzegu. Nie dołączamy tekstur z innej gry ani odbić otoczenia za graczem. Zgodność współrzędnych próbkowania można sprawdzić liczbowo. Identyczności wizualnej całej sceny to nie potwierdza. Kod soczewki jest w `Game/Resources_SoC_1.0006/gamedata/shaders/r3/pip_ads_rig.h:219–403`.

### Jak sprawdzić

- Skieruj lunetę na nieruchomą kratę. Porównaj środek szkła i krawędź przy Warp Amount 0 i 1. Przesunięcie powinno dotyczyć obrazu wokół siatki, a środek celowania pozostać wspólny.
- Przesuń po brzegu jasną linię dachu na tle nieba, potem ciemną ścianę. Sprawdź zmianę barwy i zanik światła przy całkowitym zaciemnieniu.
- Testy `tests/test_pip_ads_optics.cpp` porównują obie ścieżki próbkowania z 11 punktami odniesienia dla ustawień 1 / 0,2 / 0,2 / 0 / 8. Dodatkowo sprawdzają kolumny szerokości jednego piksela na trzech shaderach, częściowo wypełniony bufor, wygaszenie i ruch siatki. `tests/test_pip_fov.cpp` sprawdza gęstość próbek przy różnych rozmiarach renderu.

## Korekta po [buildzie 508](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/5f0b1e677c216b4022f65e0bbd0b9abc0a5e1e8f)

Autor zmian i testów — GPT-6 (Codex).

### Ustawienia i próba w grze

Wgraj razem `bin_x64` i `gamedata/shaders/r3` z nowej paczki. Zachowaj dotychczasowe konfiguracje broni. W grze naciśnij **Shift + F10** dwukrotnie, aby z zamkniętego edytora przejść do trybu z kursorem. U góry otwórz **PiP**. Kolejne **Shift + F10** zamyka edytor. Kliknięcie suwaka prawym przyciskiem myszy przywraca jego wartość domyślną. Te same wartości można wpisać w konsoli.

| Suwak | Komenda i domyślna wartość | Zakres | Działanie |
|---|---|---|---|
| Warp Amount | `r__scope_distortion 1` | 0–1 | Siła wygięcia sceny w soczewce. Zero daje płaskie próbkowanie. |
| Fisheye Adjustment | `r__scope_fisheye 0.2` | −0,2–0,2 | Dodatkowe wygięcie w całym polu. |
| Edge Warp Adjustment | `r__scope_edge_warp 0.2` | −0,2–0,2 | Dodatkowe wygięcie w strefie brzegowej. |
| Edge Start Radius | `r__scope_edge_radius 0` | 0–0,95 | Początek tej strefy w częściach promienia od środka. |
| Edge Falloff | `r__scope_edge_falloff 8` | 1–8 | Większa wartość skupia dodatkowy efekt bliżej brzegu. |
| ADS Camera Follow | `g_pip_ads_aim_smoothing 25` | 1–60 | Tempo pierwszego etapu śledzenia kierunku przez kamerę Classic. Niższa wartość zwiększa wygładzenie i opóźnienie. |

Pięć wartości optyki pochodzi z zapisu po zmianach w menu referencyjnym. Oba parametry strefy wymagają niezerowej wartości Edge Warp Adjustment. OGSR zachowuje własny obraz bazowy, rozszczepienie barw, podwinięcie na brzegu i ochronę punktu pod znakiem. Zgodność ustawień nie gwarantuje identycznych pikseli. Kontrola działa w ścieżce optycznej ADS. Źródła w `ogsr_engine` — `xrGame/console_commands.cpp:1870–1875`, `xrGame/ImmersionMotion.cpp:103–108`, `xrGame/embedded_editor/embedded_editor_main.cpp:123–142,267–274`. Shader w `gamedata/shaders/r3/pip_ads_rig.h:251–294`.

### Co sprawdzić

- **Celność.** Przy pełnym ADS porównaj środki grup pojedynczych strzałów w ten sam nieruchomy punkt na płaskiej ścianie z 20 i 30 m. Powtórz z Warp Amount 0 i 1. Przyczyna w #508 była zależna od modelu. Na dwóch egzemplarzach w spoczynku oś obrazu wypadała ok. 0,30° poniżej kierunku strzału, co odpowiada ok. 13 cm na 25 m. Trzeci egzemplarz dawał ok. 0,006°. Są to różnice kierunków oszacowane z telemetrii przed zmianą. Zapis nie zawierał miejsc trafień. W Classic środek obrazu pochodzi teraz z pozycji i kierunku kamery aktora używanych przez pełne ADS. Pochylenie siatki modelu nadal wpływa na widok szkła. Zachowane są oryginalny rozrzut, opad i odrzut bazowego OGSR. Kod w `xrGame/Actor_Weapon.cpp:63–92,155–195`, `xrGame/ImmersionMotion.cpp:426–434`, `xrGame/player_hud.cpp:1556–1582`, `Layers/xrRenderPC_R4/r2_R_calculate.cpp:793–818`.
- **Chód.** Przy `g_pip_ads_walk_image 1` wykonaj kilka pełnych kroków do przodu i do tyłu w trzech postawach. Sama dodana składowa kroku osiąga odpowiednio 75%, 55% i 35% promienia. Wychylenie jest dodawane do zwykłego położenia znaku. Obraz i znak przesuwają się razem. Ruch wyłącznie w bok i wychylanie nie pobudzają tej składowej. Wartość 0 wyłącza wpływ chodu w Classic. Kod w `Include/pip_ads_stride.h:44–52,99–105`, `xrGame/Actor_Movement.cpp:617–629`, `gamedata/shaders/r3/pip_ads_rig.h:161–180`.
- **Płynność.** Przy wyłączonym logowaniu (`g_pip_ads_log 0`) porównaj stały ruch przy 25, 15 i 40. W sesji referencyjnej filtr myszy był wyłączony, aktywne było [śledzenie kamerą](https://github.com/smoke-0n-the-water/stalker-dlss-fg-bodycam-pip/blob/51b9a3a488af86b3817eb2d411562ddd935827de/src/xrGame/bodycam_reference/camera.cpp#L140-L152). Współczynnik 25 istniał w #508 na stałe. Obecnie można go regulować. Kamera odróżnia przyjęty obrót myszy od ruchu silnika, w tym odrzutu. ADS nie dokłada własnego impulsu do animacji strzału. Kod w `xrGame/ActorInput.cpp:325–342`, `Include/pip_ads_follow.h:18–70`, `Include/pip_ads_classic.h:64–82`. Czułość pozostaje w gestii gracza.

Poniższe sekcje dokumentują starsze wersje.

## Classic po [wersji 496](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/b2d7a29425cc8ca08de84cb5e8645c140cb67c00)

Autor zmian, testów i opisu — GPT-6 (Codex).

### Ustawienia dla gracza

Przy włączonym PiP i ruchu ADS domyślne `g_pip_ads_mode 2`, `g_pip_ads_classic 1` i `g_pip_ads_optics 1` uruchamiają Classic. Do porównania z #496 służy `g_pip_ads_classic 0`. Zmianę trybu najlepiej wykonać z opuszczoną bronią. Przełączenie samego poziomu zaciemnienia działa także w trakcie celowania.

| Komenda globalna | Odpowiednik Razor | Reakcja na zejście z osi |
|---|---:|---|
| `g_pip_ads_blackout 1` | 1× | Największa tolerancja |
| `g_pip_ads_blackout 2` | 1,82× | Umiarkowana, domyślna |
| `g_pip_ads_blackout 3` | 3,30× | Wyraźne zaciemnienie przy korekcie |
| `g_pip_ads_blackout 4` | 6× | Najmniejsza tolerancja |

Poziomy zmieniają wyłącznie tolerancję optyki. Zachowują powiększenie, pole widzenia, rozmiar znaku i czułość myszy. Poziom 2 jest wyborem startowym. W materiale porównawczym występują cztery pozycje zoomu. Próby ruchowe obejmują 1×, 3,30× i 6×. Odpowiedź 1,82× jest wyliczona tym samym wzorem.

* Aby zapisać osobny poziom, weź broń do rąk i wpisz np. `g_pip_ads_blackout_weapon 3`. Polecenie od razu zapisuje `ads_blackout = 3` w sekcji tej broni w `gamedata/config/pip_scopes.ltx`. Dotyczy wszystkich egzemplarzy tej sekcji. Nie trzeba wykonywać `r_3dss_pip_cfg_save`.
* `g_pip_ads_blackout_weapon` bez liczby pokazuje sekcję, zapis, wartość globalną i aktywny poziom. `g_pip_ads_blackout_weapon 0` usuwa wyjątek dla tej sekcji. Geometria szkła i pozostałe sekcje zostają zachowane.
* Domyślnie `r_3dss_pip_cfg 1` daje pierwszeństwo ustawieniom broni. Przy `r_3dss_pip_cfg 0` silnik ignoruje cały plik, również ustawienia geometrii. Po edycji ręcznej użyj `r_3dss_pip_cfg_reload`.
* Paczka zawiera silnik i zależności shaderów. Zachowaj swój plik konfiguracyjny. Do testu potrzebne są jednocześnie nowe `bin_x64` i `gamedata/shaders/r3`.

Źródła w `ogsr_engine` — `xrGame/console_commands.cpp:1536–1555,1857–1870`, `xrGame/ImmersionMotion.cpp:91–104,133–136`, `xrGame/Weapon.cpp:2401–2405,2468–2527`, `Layers/xrRender/xrRender_console.cpp:119,1043–1046`, `Include/pip_ads_profile.h:8–76`.

### Ruch i obraz

* Kamera logiczna pozostaje bazą sterowania. Zmierzona odpowiedź kierunku, przechyłu głowy i położenia oka jest liczona raz na klatkę. Przy małym ruchu błąd kierunku po zatrzymaniu malał o połowę po ok. 176 ms. Tempo zależy od ruchu. Filtr uwzględnia przejście azymutu przez ±π. Kod w `Include/pip_ads_follow.h:10–76` i `xrGame/ImmersionMotion.cpp:270–346,382–437`.
* Dłonie i przedmiot otrzymują wspólną pozę. Sterowanie poziome pobudza względny przechył nadgarstka, a praca barków i łokci ma oddzielną odpowiedź. Wariant Classic omija poprzednie wymuszenie ruchu przy hamowaniu, zawias w barku i obliczanie oka z kolby. Reakcja na strzał, lądowanie oraz podnoszenie broni pozostają osobne. Zastosowana poza jest odwracana przy pobieraniu danych strzału. Kod w `Include/pip_ads_classic.h:12–105` i `xrGame/player_hud.cpp:1360–1434`.
* Chód korzysta z kierunku rzeczywistej prędkości i kontaktów stóp. Wspólny ruch trafia identycznie do oka, broni i barków przed uwzględnieniem względnych poprawek. Dzięki temu zmiana skali rąk nie generuje sztucznego wyjścia z tunelu. `g_pip_ads_walk_image` w Classic skaluje ruch chodu w zakresie 0–2, domyślnie 1. Poprzedni przesuw w UV jest wyłączony. Kod w `Include/pip_ads_stride.h:12–120`, `xrGame/player_hud.cpp:1296–1311,1448–1488`.
* Dopasowanie dysku dostarcza geometrii lokalnej. Aktualne kości i macierz broni wyznaczają kamerę obrazu PiP. Model przyjmuje odległość 180 mm od okularu do obiektywu. Brak jednoznacznego dopasowania uruchamia zastępczą oś bieżącej pozy. Pozycja kamery jest ograniczana przy przeszkodzie. Przebieg PiP ustawia własną macierz widoku i jej odwrotność, a po renderze odtwarza obie. Przy współdzieleniu map cieni lub deszczu obliczenia wykorzystują pozycję i kierunek widoku głównego. Sektor widoczny przez wysuniętą kamerę nie zmienia sektora gracza. Po zakończeniu animacji skryptowej oko i obie ręce czekają na wygaszenie jej przesunięcia. Kod w `Layers/xrRender/SkeletonX.cpp:2155–2185`, `xrGame/player_hud.cpp:1550–1595`, `Layers/xrRenderPC_R4/r2_R_calculate.cpp:670–688,795–820,913–925`, `Layers/xrRenderPC_R4/r4_R_render.cpp:64–125`, `Layers/xrRenderPC_R4/render_phase_sun.cpp:61–64`, `Layers/xrRenderPC_R4/r4_R_rain.cpp:55–73` oraz `xrGame/ImmersionMotion.cpp:233–239`.
* Znak i obraz korzystają z tego samego rzutu obiektywu. Względne przesunięcie oka jest rzutowane na osie szkła i przeliczane na odległość referencyjną 101,6 mm. Dla poziomu odpowiadającego M wzmocnienie wynosi (24 + 2,76) / (24 / M + 2,76). Miękki cień i ostra przesłona działają z przeciwnych stron. Całe pole wraz ze znakiem może zgasnąć. Kod w `Include/pip_ads_pupil.h:42–54` i `Game/Resources_SoC_1.0006/gamedata/shaders/r3/pip_ads_rig.h:40–87,120–166,308–328`.

### Weryfikacja i ograniczenia

Punktem odniesienia były przebiegi z czułością 0,04 w SlopRay. W OGSR pozostawiono bieżące ustawienia wejścia. Porównywać trzeba ruch kątowy. Niezależne przeliczenie w Pythonie na próbach 02–06 dało maksymalny błąd kierunku poniżej 0,008° i pozycji oka poniżej 0,006 mm. Na 629 próbkach z próby 08 błąd RMS dopasowania różnicy broń–oko wyniósł 0,25 mm w poziomie, 0,42 mm w pionie i 0,40 mm wzdłuż osi. Są to miary odtworzenia danych użytych przy pracy nad modelem. Kucanie przyjmuje 62% amplitudy i 94% częstotliwości. Długość optyki, odpowiedź barków i kształt przesłon są przybliżeniami.

Testy w `tests/test_pip_ads_classic.cpp`, `test_pip_ads_follow.cpp`, `test_pip_ads_stride.cpp` i `test_pip_ads_optics.cpp` obejmują m.in. zmianę kierunku i zatrzymanie, współpracę rąk z chodem, odrzut, profile broni oraz odczyt pikseli WARP dla trzech shaderów. Dawne wymagania dotyczące odbicia po zatrzymaniu dotyczą wariantu porównawczego.

Do próby w grze wystarczy najpierw ta sama luneta i jasne tło. Przy poziomach 1 i 4 wykonać w obie strony małą korektę, szybki zwrot i zatrzymanie. Sprawdzić środek siatki i powrót widoczności. Powtórzyć w marszu w czterech kierunkach, następnie w kucki, przy ścianie i po zmianie broni. Porównać pracę z DLSS i FG oraz bez nich. Weryfikacji wymagają także PSO, SUSAT, NV, termowizja, przejście do biodra i zgodność punktu trafienia z celowaniem.

Opcjonalne `g_pip_ads_log 1` włącza wpisy `pip_classic`, `pip_profile`, `pip_objective`, `pip_basis`, `pip_camera`, `pip_mark` i `pip_lens` wraz z punktami obu rąk. `fitted=0` wskazuje zastępczą geometrię. `mark_expected_px` to przewidywany rzut CPU. Odczyt pikseli odbywa się w teście WARP. Po próbie wyłączenie logu przez `g_pip_ads_log 0`.

## Start, wyhamowanie i strona cienia po [wersji 495](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/630df625bb055c71e776b4f47c8ec8a5f73e4c2d)

Autor zmian, testów i opisu — GPT-6 (Codex).

### Co pokazało nagranie

Log z testu 495 potwierdził wersję, bez wpisów o ruchu. W nagraniu trwającym ok. 9 s sprawdzono 539 próbek co około 1/60 s w rozdzielczości 1920 × 1080. Po przeliczeniu na 3840 × 2160 górny punkt oprawy pokonał około 94 px w poziomie między 0,99 i 1,18 s oraz 162 px w pionie między 5,34 i 5,47 s. Środek znaku pozostawał w tych próbach w obrębie około 2 px. Przykładowo przy 0,99 s oprawa była wychylona w prawo i miękkie zaciemnienie leżało po lewej. To pomiar obrazu z uwzględnieniem skali próbek. Bez zsynchronizowanego wejścia nie wyznacza momentu puszczenia myszy.

### Przebieg i podparcie

- W [495](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/630df625bb055c71e776b4f47c8ec8a5f73e4c2d/ogsr_engine/Include/pip_ads_rig.h#L277-L307) dzielenie przez długość wektora z progiem 0,21 rad/s, a następnie dodatkowe spłaszczenie kąta powodowały dużą reakcję na małe ruchy i małą różnicę między mocniejszymi. Po zatrzymaniu istniał powrót sprężyny, ale mógł być słabo widoczny.
- Wzorzec startu pochodzi z [udanej kompilacji 258](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49158267136) z gałęzi `scope-axis`. [Filtr prędkości](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/b7e95abe35dfddf9fdbc063dfe359f3ce39d03c0/ogsr_engine/xrGame/ImmersionMotion.cpp#L273-L290) miał stałą czasową 18 ms. [Sprężyny](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/b7e95abe35dfddf9fdbc063dfe359f3ce39d03c0/ogsr_engine/xrGame/ImmersionMotion.cpp#L729-L775) przy domyślnych ustawieniach ADS i masie odniesienia miały częstość kątową 19,8 rad/s i tłumienie względne 0,85. Użyto tych czasów z tłumieniem 0,80, własną amplitudą i dodatkowym ruchem po wyhamowaniu. Zachowano punkt oparcia i rozwiązanie kości z 495.
- Drobne ruchy mają niemal proporcjonalną amplitudę. Przy hamowaniu utrzymuje się część ruchu w dotychczasowym kierunku, po czym broń wraca do osi. Ruch przeciwny wygasza poprzedni. Pozostaje łagodne ograniczenie skrajnych prędkości oraz ograniczenie podróży kamery. Zasięg cienia zależy od obrotu i może nadal rosnąć, gdy głowa już za nim nie nadąża. Zob. `ogsr_engine/Include/pip_ads_rig.h:257–313,369–385` i `ogsr_engine/Include/pip_dlssg_math.h:1784–1791`.

### Obraz i test

- Przy wychyleniu przodu broni miękka część cienia ma zająć stronę obrotu, a ostra przeciwną. Strona wynika z bieżącego wychylenia, więc przy zmianie kierunku przechodzi razem z bronią. Korekta dotyczy tylko obrotu wokół barku. Składowe chodu, odrzutu i odległość osiowa zachowują swój znak. Zob. `ogsr_engine/Include/pip_ads_rig.h:490–515`, `ogsr_engine/xrGame/player_hud.cpp:1391–1429` oraz `ogsr_engine/Layers/xrRender/SkeletonX.cpp:2240–2258`.
- Na postoju w pełnym ADS zwykła korekta nie przesuwa znaku względem osi sterowania. Przy dużym wychyleniu wspólne przesunięcie obrazu i siatki narasta płynnie od składowej poprzecznej osi 0,064 do 0,114. To wartości próbne zależne od obrotu, bez progu liczby pikseli myszy. Podczas chodu zachowano wspólne przesunięcie od kroku. Wpis `[pip_turn]` przy `g_pip_ads_log 1` podaje czas od ostatniego ruchu, korektę cienia i dodatkowe przesunięcie znaku od obrotu. Po próbie przywróć `g_pip_ads_log 0`. Zob. `ogsr_engine/xrGame/console_commands.cpp:1835–1844`.
- Powtórz krótkie ruchy naprzemienne z nagrania, następnie jeden dłuższy obrót, gwałtowny stop, bezruch i korektę przeciwną. Osobno sprawdź pion, szybki obrót oraz chód. Testy `tests/test_pip_ads_rig.cpp:1039–1145` i `tests/test_pip_ads_optics.cpp:438–482` sprawdzają odpowiedź kątową, powrót, rejestrację obrazu i strony cienia w obu osiach. Testy geometrii oraz D3D11 WARP nie mierzą odczucia w grze.

## Podparcie podczas obrotu po [wersji 492](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/48bdbd0e69f717b3af0a08a11bba347acc8a2b3f)

Autor zmian, testów i opisu — GPT-6 (Codex). Niezależny przegląd toru ruchu — GPT-6.2 Sol.

Przy skręcie w miejscu kolba ma utrzymać kontakt z barkiem. Na ekranie ma prowadzić przód broni. W pionie ma być widoczna zmiana nachylenia, a po zatrzymaniu myszy krótki dalszy obrót i małe odbicie. Przebieg kroku i shadery pozostają z 492.

### Diagnoza wersji 492

W klatce 1258 z logu testowego 492 wkład ruchu broni w przesunięcie prawej dłoni wynosił −5,07 mm, lewej −10,80 mm, punktu lufy −17,57 mm. Sprężyna oka dodała +2,61 mm w drugą stronę. W klatce 6268 składowe pionowe wynosiły odpowiednio −2,59, −8,50, −14,80 i +0,99 mm. W obu przypadkach działały oba łańcuchy rąk. Są to przesunięcia w układzie modelu pierwszoosobowego. W 492 nie mierzono poślizgu samej kolby. W kodzie obrót wokół nadgarstka był sumowany z osobnym przesuwaniem prawej dłoni, obręczy barkowej i przeciwnie skierowanym przesunięciem oka. Zob. [model 492](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/48bdbd0e69f717b3af0a08a11bba347acc8a2b3f/ogsr_engine/Include/pip_ads_rig.h#L296-L315) i [podparcie 492](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/48bdbd0e69f717b3af0a08a11bba347acc8a2b3f/ogsr_engine/xrGame/PipArmPose.h#L108-L121).

### Zmiana

- Przy aktywnym podparciu w trybie 2 obrót myszy zasila ruch kątowy w poziomie i pionie. Zwiększono różnicę ruchu obu dłoni i ograniczono przechył. Pozostały tłumienie po zatrzymaniu i szybsza odpowiedź na zmianę kierunku. Ruch od chodu i odrzut tworzą bazę, na której obraca się cała broń. Zob. `ogsr_engine/Include/pip_ads_rig.h:72–101,255–306,367–379,448–469` oraz `ogsr_engine/Include/pip_dlssg_math.h:1764–1791`.
- Podparcie to początek kości prawego ramienia po animacji. Jest to przybliżony punkt styku. Modele nie wymagają znacznika na stopce kolby. Prawy obojczyk nie podąża za dłonią pod wpływem myszy. Przy nierozpoznanym szkielecie silnik używa zastępczego punktu w układzie HUD. Zob. `ogsr_engine/xrGame/PipArmPose.h:93–125,128–175,202–216` oraz `ogsr_engine/xrGame/player_hud.cpp:1344–1389`.
- Położenie oka śledzi fragment łuku w pobliżu prawego chwytu, także w głąb kadru. Obrót widoku pozostał pod kontrolą gracza. Kamera korzysta z bieżących kątów i ostatnich neutralnych współrzędnych kości tej broni, najwyżej z poprzedniej klatki. Oko ogranicza wychylenie przy nietypowych proporcjach modelu. Zob. `ogsr_engine/xrGame/ImmersionMotion.cpp:171–183,320–354`. Śledzenie nie obraca osi strzału.

### Sprawdzenie

W pełnym ADS na postoju wykonaj małe korekty w każdą stronę, dłuższy obrót, nagłe zatrzymanie i od razu korektę przeciwną. Porównaj drogę obudowy, obu chwytów i przodu broni. Powtórz podczas chodu. Obserwuj, czy przy ruchu poziomym tył nie podskakuje i czy przy pionowym zmienia się nachylenie. Testy perspektywy dla 30–240 kl./s oraz łącznego ruchu znajdują się w `tests/test_pip_ads_rig.cpp:950–1036`. Wymiary chwytów i lufy są zaokrąglone. Położenie barku w teście jest umowne. Testy nie zastępują oceny na konkretnym szkielecie w grze.

Przy `g_pip_ads_log 1` sprawdź `[pip_stock]` i `[pip_seat]` w tej samej klatce. Wpis `joint_error_mm` mierzy odległość barku po rozwiązaniu ruchu rąk od przewidzianego podparcia. `slip_mm` mierzy odległość punktu kontaktu przeniesionego przez broń od tego barku. Obie wartości dotyczą punktu zastępczego w modelu. `eye_follow_mm` podaje trzy składowe ruchu oka. `[pip_point]` nadal pokazuje obie dłonie i punkt lufy. Dawne `[pip_carry]` powinno w tym trybie wskazać zerowe przesunięcie od osobnej sprężyny. Po próbie użyj `g_pip_ads_log 0`. Zob. `ogsr_engine/xrGame/player_hud.cpp:1425–1451,1473–1479` oraz `ogsr_engine/xrGame/console_commands.cpp:1835–1844`.

## Obraz w ruchu po [wersji 485](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/d1c22641380f279d1b05b232c30f04f7e8882236)

Autor zmian, testów i opisu — GPT-6 (Codex). Niezależny przegląd projekcji — GPT-6.2 Sol.

Przy obrocie w miejscu w pełnym ADS środek siatki ma pozostać na wskazanym punkcie sceny, nawet gdy przesuwa się obudowa. Podczas chodu obraz i siatka mają razem przesuwać się w okularze przez cały krok. Zostają miękki gradient i przeciwstawny ostry sierp. Zmienia się przebieg zejścia z osi podczas chodu, więc kształt zaciemnienia w konkretnym momencie może być inny.

### Skąd brała się różnica

- W 485 środek podczas pełnego ADS wciąż w 38% podążał za obudową. Teraz przy aktywnej optyce środek przechodzi płynnie na rzut kierunku celowania. Przesunięcie chodu dodaje się do tego samego punktu dla sceny i siatki. Pod środkiem znaku pozostaje ta sama próbka PiP. Przy dużym zejściu z osi znak może zasłonić krawędź. Nie przyciągamy go wtedy do brzegu. Zob. `Game/Resources_SoC_1.0006/gamedata/shaders/r3/pip_ads_rig.h:58–70,90–132,159–165` i w tym samym katalogu `3dss_reticle.ps:693–694,801,816`, `3dss_reticle_pso.ps:915–916,1023,1038`, `3dss_reticle_susat.ps:943–944,1051,1066`.
- W 485 kolejne kontakty stóp wzbudzały osobne impulsy. Teraz droga przebyta od kontaktu steruje przenoszeniem ciężaru w bok i w pionie. Ręce przechodzą na drugą stronę jeszcze przed następnym kontaktem. Pozostaje słabszy impuls przy postawieniu stopy. Sprężyny wygaszają ruch po zatrzymaniu. Zob. `ogsr_engine/Include/pip_ads_rig.h:136–194,408–456`.
- Przesunięcie obrazu bierze tylko część ruchu od chodu, z uwzględnieniem wspólnego ruchu oka, przeciwobrotu, proporcji kadru i powiększenia PiP. Przyjęto ramię 0,34 m i miękki limit 3% wysokości ekranu. To parametry do oceny w grze. Obliczenie nie zmienia sygnału myszy ani kierunku strzału. Zob. `ogsr_engine/Include/pip_ads_rig.h:490–509`, `ogsr_engine/xrGame/ImmersionMotion.cpp:156–166,303–333`, `ogsr_engine/xrGame/player_hud.cpp:1395–1412`, `ogsr_engine/Layers/xrRender/Blender_Recorder_StandartBinding.cpp:436–447,918–922`.

### Porównanie w grze

W pełnym ADS wyceluj w pionową krawędź. Zrób krótkie korekty myszą w obu kierunkach, następnie przejdź kilka kroków w przód, w tył i na boki bez poruszania myszą. Obserwuj krawędź względem siatki i oprawy, także w połowie kroku. Po zatrzymaniu sprawdź wygaszenie. Powtórz z wyłączonym przesunięciem obrazu. Przywróć ustawienie domyślne po próbie.

| Komenda | Znaczenie |
|---|---|
| `g_pip_ads_walk_image 0` | Wyłącza tylko dodatkowe przesunięcie sceny i siatki od chodu. Ręce i przesłony nadal pracują. |
| `g_pip_ads_walk_image 1` | Ustawienie domyślne. Zakres ciągły 0–2. Wymaga aktywnej optyki, ruchu ciała i powiększenia PiP powyżej 1. |
| `g_pip_ads_log 1` | Wpis `[pip_walk]` pokazuje ruch w mm i zadane przesunięcie w pikselach przed przejściem ADS. Po próbie wyłącz przez `g_pip_ads_log 0`. |

Rejestracja i ustawienia są w `ogsr_engine/xrGame/console_commands.cpp:1835–1846` oraz `ogsr_engine/xrGame/ImmersionMotion.cpp:90–100,305`. Próba w `tests/test_pip_ads_rig.cpp:878–944` odtwarza 275 klatek i 11 kontaktów ze stałą przybliżoną prędkością i czasem klatki. Numery 2666–2940 dotyczą testu 485. WARP w `tests/test_pip_ads_optics.cpp:167–305,437–459` sprawdza trzy shadery, współrzędne obrazu pod znakiem i zachowanie przy pełnym zaciemnieniu. Te testy syntetyczne wymagają uzupełnienia oceną płynności i kierunków w grze.

## Prowadzenie przednią ręką i przejścia po [wersji 426](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/fb074a7e601dcd9b15b86955ca6b094e6e5cf656)

Autor implementacji, testów i opisu — GPT-6 (Codex). Przegląd przejść i analiza próbek wejścia — GPT-6.2 Sol.

W 426 podczas skrętu w lewo w klatce 3156 dwa składniki obrotu poziomego miały −12,14 i +11,95 mrad. Prawie się znosiły. Podczas trzech kolejnych kroków w bok w klatkach 3537, 3557 i 3584 odległość oka od osi wynosiła około 6,48, 1,52 i 3,37 mm. To próbki z testu 426, odrębne od numeracji nagrania referencyjnego. Nie określają opóźnienia sterowania.

### Co się zmieniło

- W trybie 2 z aktywnym podparciem przód inicjuje obrót w poziomie i pionie. Rozstaw chwytów wyznacza dźwignię. Prawy nadgarstek niesie obrót, sam przesuwa się wolniej, a bark przejmuje część tej drogi. Przechylenie wokół linii dłoni narasta później. Przy hamowaniu utrzymuje się część ruchu rąk. Korekta przeciwna podnosi tempo powrotu bez zerowania położenia i prędkości. Model jest proceduralny, oparty na kościach HUD. Nie symuluje mięśni całej postaci. Zob. `ogsr_engine/Include/pip_ads_rig.h:74–96,240–306`, `ogsr_engine/xrGame/PipArmPose.h:89–122,195–219`, `ogsr_engine/xrGame/player_hud.cpp:1344–1385`. Przy niepełnym szkielecie pozostaje wspólny obrót wokół zastępczego chwytu.
- Z poprzedniej [gałęzi Romeo](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/blob/e9323ea8823a69098ac3414a8fcac64d87f88dcc/ogsr_engine/Include/romeo_ads.h#L208-L248) przeniesiono przebiegi osi, dodatkowy gest, ruch widoku oraz otwieranie i zamykanie tunelu. Dla czasu bazowego 0,25 s i domyślnych skal wejście ma 0,69 s, a pełna sekwencja wyjścia 0,48 s. Pole zamyka się po około 0,10 s, model wraca do biodra po około 0,33 s. Po zmianie kierunku animacja startuje z bieżącej pozy. Czułość pozostaje na zegarze 426. Zob. `ogsr_engine/Include/pip_ads_mount.h:38–106`, `ogsr_engine/xrGame/HudItem.cpp:886–951`, `ogsr_engine/xrGame/Weapon.cpp:2150–2185,2557–2573,2651–2693` i `ogsr_engine/xrGame/ImmersionMotion.cpp:305–332`.
- Początkowa reakcja na przyspieszenie w bok wygasa. Obie stopy pobudzają przesunięcie poprzeczne, pionowe i zależne od kierunku dosunięcie. Przy braku znaczników stóp pozostaje rytm wyznaczony z przebytej drogi. Zob. `ogsr_engine/Include/pip_ads_rig.h:133–180,390–412`.
- Wspólny shader trzech lunet zwiększa czułość blisko osi i szerokość gradientu na brzegu przysłony. Źródłem zaciemnienia pozostaje to samo przesunięcie oka. Barwa, załamanie i rozszczepienie na pierścieniu są zachowane. Zob. `Game/Resources_SoC_1.0006/gamedata/shaders/r3/pip_ads_rig.h:84–122`. W polu `pip_ads_meta.y` silnik podaje teraz stopień otwarcia. Trzeba wymieniać ten nagłówek i `bin_x64/xrEngine.exe` razem, także przy powrocie do 426.

### Jak oceniać ten etap

1. Na stojąco porównaj krótki ruch w bok, drobną korektę w pionie, pełne zatrzymanie i natychmiastową kontrę. Obserwuj przednią część broni, tylny chwyt i okular. Sprawdź oddzielnie miejsce trafienia i szybkość reakcji na mysz.
2. Przejdź po kilka kroków w obie strony, następnie w przód i w tył przy spokojnej myszy. Sprawdź także kucnięcie i koniec ruchu. Przy małej korekcie celem jest szeroki, miękki cień na około połowie pola. Pokrycie zależy od lunety, ruchu i fazy.
3. Puść i ponownie wciśnij ADS na różnych etapach podnoszenia. Sprawdź ciągłość ruchu oraz zanik pola przed powrotem do biodra. Po opuszczeniu porównaj zwykły ruch z 426.
4. Przy domyślnym trybie 2 porównaj osobno `g_pip_ads_stock 1/0` i `g_pip_ads_body 1/0`. Zmieniaj jedną rzecz naraz i przywracaj 1. Wyłączenie podparcia daje starszy wariant translacyjny. Pełne porównanie z 426 wymaga powrotu do obu poprzednich plików. `g_pip_ads_log 1` dodaje m.in. `pip_path` z przebiegiem osi i przysłony. Po próbie przywróć `g_pip_ads_log 0`. Rejestracja poleceń w `ogsr_engine/xrGame/console_commands.cpp:1835–1845`.

`tests/test_pip_ads_rig.cpp:703–876` odtwarza krótkie, zaokrąglone odcinki zmiany kierunku z próby 426 i naprzemienny chód. Wynik dotyczy wspólnej transformacji w układzie widoku z przykładowymi punktami obu dłoni, końca broni i soczewki. `tests/test_pip_ads_optics.cpp:375–415` mierzy na D3D11 WARP udział obszaru, w którym bezpośrednia transmisja zieleni spada co najmniej o połowę względem pozycji na osi. Pomija piksele z transmisją początkową poniżej 5%. Pomiar dla zadanego przesunięcia oka jest oddzielny od testu ruchu. Odczucie prowadzenia, zachowanie konkretnego modelu i widoczność celu wymagają oceny w grze.

## Podparcie karabinu po [wersji 420](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/b2994a763d902ea751670ef7a3124ea6857927a5)

Autor implementacji, testów i opisu — GPT-6 (Codex). Niezależny przegląd toru obrazu i kości — GPT-6.2 Sol.

Przy zmianie kierunku i zatrzymaniu ruchu myszy przód karabinu może pokonać dłuższą drogę niż tylny chwyt. Obie dłonie poruszają się razem z karabinem. Łokcie i obojczyki dostosowują się do zmiany położenia dłoni. Odczucie ciężaru i skala ruchu przy hamowaniu pozostają do oceny w grze po sprawdzeniu tego etapu.

### Czy poprzednia optyka nadal wpływa na szkło

W 420 trzy zwykłe warianty optyczne PiP kończą obliczenia po złożeniu nowego obrazu z siatką i przysłonami. Dalej w kodzie wciąż są poprzednia winieta, drugi menisk, niebieski brzeg, odbicie tubusu, cień i rozbłysk, ale ta ścieżka do nich nie dochodzi. Przed tym rozgałęzieniem PSO i SUSAT wyłączają dawny lejek i cień gumowej muszli. Sprawdzono gałęzie powrotu w `Game/Resources_SoC_1.0006/gamedata/shaders/r3/` w plikach `3dss_reticle.ps:814–827`, `3dss_reticle_pso.ps:1036–1049`, `3dss_reticle_susat.ps:1064–1077` oraz warunek w `pip_ads_rig.h:36–40`. Wybór źródła obrazu i wariantu materiału jest w `3dss.s:22–37`. Obraz całego kadru może podlegać późniejszej obróbce.

Pozostają geometria oprawy, wygładzenie styku, barwa szkła, tłumienie przez zabrudzenie i w stosownych celownikach przełącznik powiększenia Specter. Ekrany, NV, termowizja, brak poprawnego pakietu oka lub projekcji i wyłączenie nowej optyki zachowują poprzednie zachowanie. Zanim dostępny jest obraz PiP, widok przy biodrze działa osobno. Odbicia świata za postacią są poza tym etapem. Nie zmieniano shaderów.

Próba `LegacyLayersDoNotLeakIntoAds` w `tests/test_pip_ads_optics.cpp:149` uruchamia na D3D11 WARP pełne trzy shadery pikseli z repozytorium. Dla każdej wersji porównuje pary obrazów 128 × 128 przy pełnym otwarciu, częściowym przesłonięciu i zaciemnieniu. Zmienia parametry starego zniekształcenia, cienia i chromatyzmu, podłącza teksturę wnętrza, a dla PSO i SUSAT także przesuwa poprzednią źrenicę. Próba kontrolna wymaga widocznej różnicy po przełączeniu na starą ścieżkę. Trójkąt, scena i dane kamery są syntetyczne. Test pomija geometrię modelu, końcowe efekty pełnoekranowe i dodatki użytkownika.

### Co prowadzi broń

- W `ogsr_engine/Include/pip_ads_rig.h:166–232` zmiana prędkości kątowej z myszy pobudza trzy tłumione obroty. Każdy zachowuje własną prędkość. Chwyt przy barku przemieszcza się o część dotychczasowej drogi. Dalsza część broni zatacza łuk. Masa i kondycja zmieniają odpowiedź, a kucnięcie na ziemi usztywnia podparcie przy włączonym ruchu ciała. Parametry są robocze.
- `ogsr_engine/xrGame/PipArmPose.h:47–118` pobiera punkty z animacji HUD po przeliczeniu kości. Obrót w poziomie i pionie odbywa się wokół prawego barku. Przechylenie odbywa się wokół linii od tego barku do lewej dłoni. Model korzysta z kości pierwszoosobowych. Nie symuluje osobnej bryły kolby ani kontaktu z modelem postaci w widoku trzecioosobowym.
- `ogsr_engine/Include/pip_dlssg_math.h:1731–1775` i `ogsr_engine/xrGame/player_hud.cpp:1338–1380` składają jeden ruch obu dłoni i broni. Od wcześniejszej pozy odejmowane jest pełne przesunięcie bezwładności z 420. Zostaje wyprzedzenie lufy. Wspólne przekształcenie obejmuje także znacznik pozwalający usunąć ruch wizualny z obliczeń strzału. Kierunek sterowania i procedura odczytu myszy pozostają bez zmian.
- Obręcz barkowa obraca się wokół środka między barkami. Każdy obojczyk obraca się ku dłoni, a łokieć wynika z długości ramienia i przedramienia. Przy braku zasięgu solver może przesunąć całą obręcz po danej stronie. Nie ustawia drugi raz nadgarstka ani zaczepu. Zobacz `ogsr_engine/xrGame/PipArmPose.h:120–175`. Przy braku obu poprawnych łańcuchów, nieprawidłowym rozstawie lub zajętym drugim slocie zostaje poprzedni sposób ruchu. Rozwiązanie stawów może być pominięte oddzielnie przy niedostępnej pozie.
- Testy `tests/test_pip_ads_rig.cpp:590–690` dotyczą punktów podparcia o znanym układzie, powrotu po zatrzymaniu, masy, postawy, zmiany znaku, pauzy i zachowania odstępów przy obrocie. Próbki od 30 do 240 kl./s opisują ruch symulowany.

### Porównanie w grze

| Polecenie | Znaczenie |
|---|---|
| `g_pip_ads_stock 1` | Domyślnie włącza nowe podparcie w trybie 2 z aktywną bezwładnością. |
| `g_pip_ads_stock 0` | Porównanie ze sposobem prowadzenia z 420, z tą samą optyką. |
| `g_pip_ads_log 1` | Włącza pomiar w czasie próby. Po próbie przywróć domyślne `0`. |

Rejestracja poleceń jest w `ogsr_engine/xrGame/console_commands.cpp:1835–1845`, wartości początkowe w `ogsr_engine/xrGame/ImmersionMotion.cpp:90–100`.

1. Ustaw tryb 2, bezwładność 1 i IK 1. Na stojąco, bez strzelania, przesuń celownik w bok, zahamuj, odczekaj, powtórz po skosie i zmień kierunek bez postoju. Obserwuj krawędź korpusu karabinu i położenie przedniej ręki względem tła. Powtórz w kucki, podczas chodu i przy krótkiej serii.
2. Wyjdź z ADS, ustaw `g_pip_ads_stock 0`, powtórz i przywróć `1`. Sprawdź również przerwane podnoszenie, drugą lunetę oraz powrót do biodra. Osobno oceń zgodność miejsca trafienia z siatką i szybkość reakcji na drobny ruch.
3. Przy włączonym śladzie `[pip_stock]` podaje aktywność podparcia, rozstaw w mm, wyniki IK prawej i lewej ręki oraz dodatkowe kąty w mrad. `[pip_point]` podaje położenie dłoni i dostępnego punktu `fire_point` modelu oraz wkład bezwładności w mm. Lokalizacja tego punktu zależy od zasobu. `[pip_stop]` pokazuje środek szkła i zmianę pikseli po usunięciu pełnego przekształcenia bezwładności. `[pip_carry]` opisuje sygnał wejściowy przesunięcia przed podziałem. Łącz wpisy według `f` i sprawdzaj czas od ostatniego ruchu w `quiet_ms`. Zobacz `ogsr_engine/xrGame/player_hud.cpp:1395–1449` i `ogsr_engine/Layers/xrRender/SkeletonX.cpp:2212–2237`.

Powrót do poprzedniego ruchu jest możliwy z konsoli. Aby cofnąć całą wersję, przy zamkniętej grze odtwórz z kopii zastąpione pliki `bin_x64` i `gamedata/shaders/r3`.

## Soczewka po [wersji 416](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/ace3120cfbd9d926e119a0c18ca44c9f76b5000b)

Autor zmian i testu — GPT-6 (Codex). Przegląd kodu OGSR i Slop-Ray — GPT-6.2 Sol.

Najlepsza próba to ciemniejsze tło z pojedynczym jasnym punktem wewnątrz obrazu PiP. Chodzi o wygięcie sceny przy brzegu, rozdzielenie barw na kontrastowych krawędziach i rozciągnięcie jasnego punktu wzdłuż tej samej strony pierścienia. Przesunięcie oka ma odsłonić ściankę tubusu i stopniowo zgasić obraz wraz z siatką. Położenie karabinu, kości i kamery pozostało takie jak w 416.

### Co się zmienia

W 416 obok modelu źrenicy działały jeszcze stara winieta, niebieski brzeg i warstwy rozjaśniające okular po zamknięciu prześwitu. W wariantach PSO i SUSAT stary lejek mógł dodatkowo przesuwać współrzędne obrazu. Obecnie przy aktywnej optyce ADS zwykły celownik PiP, PSO i SUSAT mają własną wspólną ścieżkę. Zachowano obrys oprawy, geometrię gumy, tekstury siatek i projekcję sterowania. Zmiana dotyczy zwykłego obrazu optycznego. Ekrany, termowizja i noktowizja korzystają z wcześniejszego przetwarzania.

- `pip_ads_rig.h` w katalogu shaderów oddziela ostry obraz bezpośredni, podłużne rozmycie przy brzegu oraz światło wnętrza. Krawędź obrazu zawija się na osobnym odcinku. Czerwony i niebieski kanał pobierają próbki z różnych promieni. W pobliżu środka siatki deformacja wygasa.
- Jasność i kolor łuku pochodzą z próbek bieżącego obrazu PiP. Kierunek wynika ze współrzędnych szkła. Sam łuk nie identyfikuje obiektu ani rodzaju światła. Źródło poza wycinkiem odczytywanym z PiP może go nie wywołać. Odbicia świata za postacią są odłożone.
- Osobno liczone są odległość oka od okularu, przesunięcie w bok, wielkość źrenicy przy zmianie powiększenia oraz widoczność przez bliższy i dalszy otwór. Przepuszczalność jest odnoszona do widoku osiowego. Obejmuje obraz i siatkę. Przy pełnym zaniku światła dodatkowy odblask nie rozświetla środka.
- Punkty odniesienia w Slop-Ray to [przebieg obrazu i źrenicy](https://github.com/smoke-0n-the-water/stalker-dlss-fg-bodycam-pip/blob/6d894ba0a3864a29a66920e13f321ce2cc364b12/gamedata/shaders/r3/scope_reference_image.ps#L46-L76), [filtry światła i dyspersji](https://github.com/smoke-0n-the-water/stalker-dlss-fg-bodycam-pip/blob/6d894ba0a3864a29a66920e13f321ce2cc364b12/gamedata/shaders/r3/scope_reference_filter.h#L23-L69), [ugięcie obrazu](https://github.com/smoke-0n-the-water/stalker-dlss-fg-bodycam-pip/blob/6d894ba0a3864a29a66920e13f321ce2cc364b12/gamedata/shaders/r3/scope_scene_warp.h#L8-L36) oraz [normalizacja nakładania źrenic](https://github.com/smoke-0n-the-water/stalker-dlss-fg-bodycam-pip/blob/6d894ba0a3864a29a66920e13f321ce2cc364b12/gamedata/shaders/r3/svp_hooks_shadow.h#L94-L129). OGSR oblicza te warstwy w jednym przebiegu korzystając z istniejącego PiP. Slop-Ray wykorzystuje też pośrednie obrazy i dane profilu optyki. Kształt krzywizny i wagi filtrów są założeniami tej adaptacji. Zgodność z nagraniem oraz koszt na GPU wymagają próby w grze.

Przy stałym powiększeniu parametr cyfrowy `3d_zoom_factor` może wynosić 1, gdy powiększenie daje już kamera PiP. Do wyznaczenia źrenicy i dyspersji `pipads::Read` przekazuje stosunek pionowych skal projekcji PiP i widoku głównego w `pip_ads_meta.w`. Shader uwzględnia większy z tego stosunku i czynnika cyfrowego. Nie stosuje tej wartości do ponownego powiększenia sceny. Próba WARP porównuje skale projekcji 1 i 7 przy stałym parametrze cyfrowym 1.

### Jak zweryfikować

Na Windows `tests/test_pip_ads_optics.cpp` wykonuje wspólny kod HLSL za pomocą Direct3D 11 WARP. Odczytuje piksele syntetycznego obrazu 128 × 128. Sprawdza środek, rozdzielenie kanałów, zawinięcie brzegu, zmianę strony jasnego punktu, jego wygaszenie, lustrzane przesłonięcie po zejściu z osi, częściowe otwarcie i pełne wygaszenie w obu kierunkach głębokości. Model testowy zastępuje rzeczywistą scenę, siatkę broni i kamerę. Niezależnie FXC sprawdza trzy pełne shadery w repozytorium i po odtworzeniu ich z ZIP-a.

W grze porównaj ten sam kadr przy `g_pip_ads_optics 1` i `0` po wyjściu z ADS między próbami. Wartość 0 wybiera bazową optykę. Dokładne porównanie z wersją 416 wymaga jej paczki. Zacznij od LR300 z SUSAT, następnie powtórz z PSO. Przesuń jasny punkt do przeciwległej połowy, potem usuń go z pola. Sprawdź również ciemny kadr, prostą krawędź przy środku i brzegu, przerwane podnoszenie oraz ponowne otwarcie po serii. Porównuj taką samą skalę soczewki i PiP.

### Punkty odniesienia w nagraniu

- W klatce 50 prześwit jest jeszcze wąski. W 80 widać już otwarte pole i siatkę.
- W klatkach 283, 287, 290, 293 i 298 niebieskiemu punktowi w górnej prawej części obrazu towarzyszy wąski łuk przy obrzeżu. Na wycinkach 287, 290 i 293 w skali 1:1 widać wyraźnie kształt i zwężenie końców łuku. Test WARP sprawdza stronę łuku także po odwróceniu współrzędnych siatki.
- Porównaj 404, 408, 410, 412 i 417. Dolna część pola ciemnieje, otwiera się i ponownie ciemnieje. Oceniaj zasięg przesłonięcia i powrót widoczności. Zawartość odbicia w zamkniętym okularze zostaje na osobny etap.

To wybrane momenty z sekwencji referencyjnej. Same klatki nie pozwalają wskazać konkretnego algorytmu ani zmierzyć zgodności z nowym buildem.

### Odłożone prace

Po próbie 416 użytkownik widział głównie krótkie drgnięcie lunety. Po wdrożeniu pełniejszej kinetyki ramion i kości trzeba zgrać wygaszanie ruchu całego karabinu na kilku osiach po zatrzymaniu myszy. Dotychczasowy test środka okularu nie rozstrzyga odczucia masy broni.

## Hamowanie po ruchu myszą od [wersji 415](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/d29fc040af1c857209b07c37aa62ad657a7b27a4)

Autor zmian i testów — GPT-6 (Codex). Przegląd wejścia i przekształceń modelu — GPT-6.2 Sol.

W trybie 2 przy rozpoczęciu obrotu ręce mają zostać trochę z tyłu. Przy gwałtownym zatrzymaniu mają jeszcze przez chwilę nieść karabin w dotychczasową stronę, wyhamować i wrócić. Powolne wytracanie prędkości powinno dać słabszy efekt. To cel do sprawdzenia w grze.

W wersji 415 zatrzymanie myszy nie zerowało sprężyn. Przy stałej prędkości obracania chwyt dochodził do stałego wychylenia, a jego prędkość względem oka mogła spaść prawie do zera. Po zatrzymaniu zostawała głównie reakcja powrotna. Ruch oka, przesunięcie chwytu oraz obroty wokół kotwicy mogą się częściowo znosić w projekcji. Stopień tego znoszenia zależy od animacji i geometrii. Zwykły log bez śladu ruchu nie pozwala ustalić jego wartości.

W Slop-Ray [osobne położenia rąk i kamery](https://github.com/smoke-0n-the-water/stalker-dlss-fg-bodycam-pip/blob/6d894ba0a3864a29a66920e13f321ce2cc364b12/src/xrGame/bodycam_reference/camera.cpp#L165-L177) współpracują z [filtracją ruchu i sprężynami uwzględniającymi prędkość celu](https://github.com/smoke-0n-the-water/stalker-dlss-fg-bodycam-pip/blob/6d894ba0a3864a29a66920e13f321ce2cc364b12/src/xrGame/bodycam_reference/spring.cpp#L173-L213). Własna adaptacja OGSR zachowuje reakcję widoku, czułość i wyprzedzenie lufy z 415. `ArmMomentum` w `ogsr_engine/Include/pip_ads_rig.h:156` wyprowadza względną prędkość dłoni ze zmiany prędkości kątowej myszy. Poziom i pion mają oddzielne sprężyny. Masa i kondycja zmieniają odpowiedź. Ukośne ruchy mają wspólny limit przesunięcia. Parametry i efektywne ramiona ruchu są założeniami tej adaptacji. To model proceduralny.

Nowy składnik zmienia przesunięcie chwytu, barki i pozycje łokci. Nie jest dodawany do sterowania, do kierunku strzału ani do ruchu oka. Zmiana kąta samej kamery przy braku zdarzenia myszy nie ładuje dodatkowej bezwładności. Ruch wygasa podczas opuszczania karabinu. Przy biodrze, w trybie 1 i przy wyłączonej funkcji nowy składnik pozostaje zerowy.

### Próba porównawcza

1. Ustaw `g_pip_ads_mode 2` i `g_immersion_ads_wpn_scale 1`. Zatrzymaj postać. Na pełnym ADS wykonaj równy obrót, zatrzymaj nagle mysz i obserwuj krawędź obudowy względem środka ekranu. Powtórz w pionie, po skosie i z powolnym hamowaniem. Przy drobnej poprawce sprawdź, czy celowanie pozostaje precyzyjne.
2. Po wyjściu z ADS zmień wyłącznie `g_pip_ads_inertia` z 1 na 0 i powtórz. Wartość 0 pozwala porównać ruch z wersją 415. Po próbie przywróć 1. Przeprowadź taki sam test na SUSAT i PSO.
3. Przy wątpliwościach włącz na czas jednego powtórzenia `g_pip_ads_log 1` i przywróć 0. Porównuj klatki z tym samym identyfikatorem broni i numerem sesji. `quiet_ms` oznacza czas modelu od ostatniego niezerowego przesunięcia myszy, a −1 oznacza brak takiej próbki. Ta wartość nie mierzy opóźnienia sprzętu.

`[pip_carry]` zawiera oszacowaną prędkość obrotu, wkład przesunięcia przed skalą HUD oraz prędkość sprężyn przed ograniczeniem. `[pip_gate]` sygnalizuje pominiętą pozę w ADS. `[pip_stop]` wymaga włączonej optyki i aktualnego dopasowania geometrii. Pokazuje przewidywany środek okularu w pikselach projekcji HUD i oddzielnie zmianę po odjęciu dodatkowej translacji chwytu. Przy braku dopasowania sprawdź `[pip_lens]`. To wyliczenie z geometrii przed przetwarzaniem obrazu, bez odczytu pikseli gry.

Test `ProjectedEyeAfterMouseStop` porównuje ruch ze składnikiem i bez niego przy prędkości 0,25 rad/s i częstotliwościach 30–240 kl./s. Używa przykładowego punktu w odległości 100 mm, zastępczej kotwicy i rzutu 3840 × 2160. Wynik nie określa przesunięcia konkretnego modelu. Pozostałe próby obejmują zmianę kierunku, pauzę, masę, ruch ukośny, stopniowe hamowanie i nierówny rozkład zdarzeń myszy.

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

Zakresy poleceń określają `ogsr_engine/xrGame/console_commands.cpp:1835-1846` i `ogsr_engine/Layers/xrRender/xrRender_console.cpp:1016`. Wartości początkowe modelu zapisano w `ogsr_engine/xrGame/ImmersionMotion.cpp:34-35` oraz `ogsr_engine/xrGame/ImmersionMotion.cpp:90-99`.

| Polecenie i wartość początkowa | Próba |
| --- | --- |
| `g_pip_ads_mode 2` | 0 przywraca działanie bazy, 1 mocniej tłumi powrót, 2 pozwala na przejście przez pozycję spoczynkową. |
| `g_pip_ads_body 1` | 0 przywraca poprzedni model chodu liczony z przemieszczenia, wyłącza nowe reakcje na postawę i lądowanie. Nie zmienia odpowiedzi na ruch myszy. |
| `g_pip_ads_inertia 1` | W trybie 2 skaluje reakcję ramion na przyspieszanie i hamowanie myszą. Zakres 0–1,5. |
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
