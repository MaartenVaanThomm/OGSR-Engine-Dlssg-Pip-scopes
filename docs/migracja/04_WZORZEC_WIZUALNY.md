# Wzorzec wizualny · pierwsza seria

## Uzupełnienie po audycie · 16 grudnia 2026

Opis kadrów poniżej zachowuje kolejność pierwszych oględzin. Właściciel projektu rozpoznaje w B07 łuk utworzony przez obraz świecącej anomalii w tym samym sektorze szkła, rozciągnięty na zakrzywionym brzegu. Na 282–285 i 311–316 sprawdzać wspólny kierunek i niezależnie odległość od środka. Dla B05 wskazał odbicie świata zza postaci widoczne na zasłoniętym okularze, również na początku. To wyjaśnienia przekazane po analizie, bez zapisu buforów z gry. B05 pozostaje poza [pierwszą próbą](07_PROBA_PIP.md).

## Zapis pierwotny

**Najłatwiej zobaczyć różnicę w tempie na 33 → 44 → 53 → 72 i 448 → 449 → 466.** W drodze do środka koło najpierw ucieka w lewo. W środku już widać scenę, chociaż model nadal się układa. Przy powrocie scena znika między dwoma sąsiednimi plikami, a model jeszcze długo opada. Na 124 → 129 → 135 → 138 → 142 warto patrzeć równocześnie na dach, obręcz i kreski wewnątrz. Powrót czytelności następuje falami.

## Materiał i pokrycie

Źródło opisane jako YouTube 4K60. Oś to numer N w `frame_NNNNNN.jpg`. Orientacyjnie (N−1)/60 s od początku, ok. 8 s całości przy ciągłym eksporcie. Brak wejścia gracza, czasu symulacji i gwarancji zgodności wersji. Przeprowadzono odczyt lokalny w pamięci, bez filmu pośredniego.

| Metoda | Liczba unikalnych klatek | Kontrola |
|---|---:|---|
| Pliki | 480 | 1–480 bez luk ani dodatkowych nazw, 311 257 994 bajty |
| Pełne dekodowanie JPEG i sprawdzenie wymiarów | 480 | Wszystkie 3840 × 2160, znacznik końca, SHA-256 pliku i osobno zdekodowanych pikseli. Obie serie unikalne |
| Pomiary | 480 | 479 różnic między sąsiadami, przybliżony środek obręczy, wygląd środka i kontrola tła |
| Podgląd całego kadru | 480 | Ponumerowane partie 1–98, 95–194, 191–290, 287–386, 383–480. Przejścia bez pomijania plików |
| Powtórny przegląd | 480 | Wycinek środkowy 1–121, 120–241, 240–361, 360–480, uzupełniony większymi widokami. Poza ADS dół modelu bywa poza wycinkiem, kontrola z pierwszej serii |
| Wycinki 1∶1 bez zmiany rozmiaru | 59 | 42–49, 70, 72, 74, 76, 78–81, 99, 104, 124–125, 127, 129, 135, 138, 150, 176, 180, 204, 214, 238, 265, 280, 282–285, 311–314, 316, 344–345, 351, 358, 360, 385, 390, 400, 409, 416, 418, 430–431, 446–450 |

Liczby w wierszach nakładają się. Nie oglądano każdego piksela 480 obrazów w skali 1∶1. Różnica to średnia bezwzględna różnica RGB po redukcji do 192 × 108 w skali 0–255. Najbliższe pary 430/431 (0,106), 175/176 (0,281), 123/124 (0,305). Dla porównania 448/449 daje 7,982, a 472/473 daje 14,116. Możliwe powielenie obrazu przed kompresją lub nierówny rytm eksportu. Nie usuwano żadnego pliku.

## Chronologia

Pierwszy opis utrwalony w pamięci przed analizą kodu ruchu i efektów, po sprawdzeniu instrukcji i CI. Zachowano pierwotne przybliżenia.

1–30 koło nisko na prawo od środka, ciemne z bladą górą, faluje, widać więcej jasnej powierzchni.

31–43 rośnie i idzie w górę i w lewo, przekracza środek poziomy.

44–60 pojawia się fragment sceny z pomarańczową plamą, jeszcze zanim obręcz przestanie się przemieszczać.

61–78 powrót w prawo, w środku widać przez chwilę element od dołu.

79–94 nagły wzrost skali wewnątrz, na zewnątrz wciąż widać te same budynki.

95–125 wolne zmiany.

126–141 i 204–220 obręcz skacze, znika scena, zostaje blada góra i ciemna kreska, z boku przelatuje złoty kształt.

Obraz wraca nierówno.

142–203 ciemny pas z lewej stopniowo zmienia szerokość.

221–269 wewnątrz znów więcej tła i grubszy ciemny brzeg.

270–316 niebieskie plamki w środku, potem zanik.

317–342 spokojniej.

343–354, 357–365, 385–394, 397–418 kolejne zasłonięcia o różnych długościach, z niepełnym powrotem między ostatnimi.

419–448 widok otwarty.

449–469 szybkie zejście w prawo i w dół z zanikiem sceny niemal natychmiast, potem cofnięcie.

470–480 silnie rusza się też tło.

### Co zmienił drugi przebieg

- **1–43.** Już przed wyraźnym podnoszeniem koło idzie do góry i wraca (1, 16, 33). Największa zmiana kierunku na 33–39. Poprzeczna krawędź podstawy prostuje się względem ekranu, choć pion ściany wciąż jest skośny. Między 43 i 53 obwód chwilowo maleje. To rozdziela ruch w bok, orientację i zmianę skali.
- **44–94.** Na 44 widać jasne punkty i zarys od dołu, 45–46 fragment ognia, 47–49 poziomą kreskę na jego tle. 50–62 koło stosunkowo małe, przyciemnione po bokach. 63–74 rośnie, od dołu wchodzi szary kształt z czarnym prostokątem. Na 76–81 wypada dołem, a pomarańczowa ściana i postacie nadal rosną na 81–91. Krawędź dachu na zewnątrz nie rośnie tak samo.
- **95–125 i 156–204.** Model powoli płynie. Scena, cienki środek znaku i grubsze odcinki są czytelne, ruch postaci trwa niezależnie. Szary pas z lewej na 180, 220, 229 i 237 ma fakturę i górny narożnik odsłaniany przy zmianie skali. Przynajmniej część pasa to obiekt sceny. Nie mierzyć jego szerokością cienia obwódki.
- **126–155.** 126 zaczyna się zmiana rozmiaru, 127 zostaje fragment sceny i linii, 128–133 dominuje wzór przypominający pień na tle nieba. 134 odsłania dół, 135 jest wyraźniejsza niż 137–138. Ponowne odsłonięcie ok. 141–144, słabsza zasłona ok. 148–152. Podobnie 204 → 205–212 → 213–215 → 216–217 → 220, lecz z innym rozkładem w czasie.
- **221–342.** W 230–254 pole obejmuje coraz więcej sceny. Od 255 ciemnieje szczególnie po prawej i na dole, przez scenę przebija ukośny wzór. Na 265 ogień jest widoczny mimo osłabienia znaku. Od ok. 273 pojawiają się błękity. W 282–285 wyraźnie oddzielone łuk i plamki nad ogniem. Na 311–314 plamki zbliżają się do prawego górnego łuku i wizualnie zlewają, po 316 słabną. Podobne punkty były na 44–49 i przy lewym brzegu na 76–80. Nie jest to pojedynczy epizod.
- **343–418.** 343–344 częściowe zakrycie, 345–349 utrata rozpoznawalnej sceny, od 350 powrót. Podobnie 357–358 → 359–362 → 363–365. W 366–384 zmienia się położenie sceny za kreską. 385–387 narastanie, ok. 388–391 zakrycie, 392–396 odsłonięcie. 397–405 kolejny zanik, na 406–409 scenę i znak widać tylko częściowo. Po 410 ponowne zasłonięcie, 417–418 wyraźny powrót. Ruchome złote drobiny poza kołem np. 128, 205 i 344 są tylko znacznikami zdarzeń.
- **419–480.** 419–448 wyraźna scena i niewielki dryf. 449 koło nadal duże, scena i znak już nieczytelne. W 449–454 szybki odjazd w prawo, w 455–467 dalsze opadanie przy prawie stałym x. Po 467 zwrot w górę. W końcówce zmienia się również przechył całego obrazu. Nie widać ostatecznego uspokojenia po wyjściu.

## Punkty kontrolne dla ruchu i obrazu

Środek ciemnej obręczy szacowano przez dopasowanie okręgu na 128 kierunkach, szukając przejścia od ciemnego pasa do jaśniejszego rantu na trzech skalach. Start z przybliżenia na 1, ponowna inicjalizacja przy skoku na 449. To współrzędne obrazu od lewego górnego rogu, zaokrąglone do dziesiątek pikseli. Różne współśrodkowe krawędzie, perspektywa i zasłonięcia przesuwają wynik nawet o kilkadziesiąt pikseli. Nie używać jako wyznacznika głębokości, dokładnego promienia ani tolerancji odbioru.

| N | x, y około | Co porównać |
|---|---|---|
| 1 → 16 → 33 | 2120,1680 → 2180,1430 → 2030,1720 | wcześniejsza fala |
| 39 → 43 → 53 | 1780,1450 → 1790,1230 → 1810,1040 | zatrzymanie w poziomie mimo dalszego wznoszenia |
| 72 → 91 → 124 | 1890,1140 → 1910,1100 → 1930,1100 | dojście od lewej i zmiana skali sceny |
| 131 → 137 → 160 | 1950,1190 → 1890,1030 → 1920,1100 | przejście na przeciwną stronę i uspokojenie |
| 200 → 250 → 290 | 1920,1110 → 1980,1110 → 1930,1070 | przesunięcie w prawo i cofnięcie |
| 400 → 418 → 448 | 1960,1220 → 1930,1140 → 1930,1120 | powrót po kilku zasłonięciach |
| 454 → 466 → 480 | 2270,1360 → 2250,1800 → 2100,1550 | zejście i zwrot |

Kontrola tła przez dopasowanie fragmentu górnej konstrukcji z klatki 120 na obrazie 480 × 270. Od 33 do 39 przesunięcie wzorca w prawo wynosi ok. 4 piksele miniatury, gdy obręcz idzie w lewo o ok. 245 pikseli oryginału. Na 448–450 położenie wzorca jest praktycznie stałe. Porównanie lokalne, bez pełnej stabilizacji kamery. Przy dużym obrocie na końcu dopasowanie traci wiarygodność.

W stałym kwadracie x=1740–2099, y=900–1259 średnia jasność L wynosi na 124/127/129/135/137 kolejno 42,2 / 34,0 / 30,5 / 47,2 / 38,3. W kontrolnym fragmencie zewnętrznym x=2690–2969, y=860–1119 pozostaje między 61,3 a 62,1. W 344 → 345 → 351 środek daje 39,2 → 31,3 → 49,1 przy 42,5 → 42,0 → 41,5 na zewnątrz. To dowód zmiany lokalnej. Zawartość pola również się przesuwa, więc pomiar nie izoluje krycia maski.

## Katalog i testy

Identyfikatory są stałe. Pewność dotyczy opisu obrazu. Związek z ruchem dotyczy modelu względem kamery. [Macierz dowodów](05_ZGODNOSC_I_RYZYKA.md) dodaje dla każdego ID źródła, ograniczenia i testy rozstrzygające.

| ID | Zjawisko i klatki | Związek | Pewność i powód |
|---|---|---|---|
| A01 | Fala przed wejściem, 1–33 | zależny | wysoka dla ruchu, niska dla związku z początkiem ADS bez sygnału wejścia |
| A02 | Łuk w lewo, wyprostowanie, powrót w prawo i zmienna skala 33–81 | zależny | wysoka dla toru, średnia dla obrotu z perspektywy |
| A03 | Dryf i zmiana kierunku 95–124, 160–204, 230–300, 419–448 | mieszany | średnia, tło również dryfuje |
| A04 | Krótki skok i kilka nawrotów 126–155, 205–220, 343–365, 385–418 | zależny | wysoka, przemieszczają się też podstawa i górny występ |
| A05 | Wyjście inną drogą 448–480 | zależny | wysoka dla toru, końcówka zawiera ruch kamery |
| B01 | Odsłonięcie w trakcie ruchu i szybkie zniknięcie 43–49, 448–450 | mieszany | wysoka dla kolejności, wyzwalacz nieznany |
| B02 | Inna skala wnętrza przy podobnej obręczy 78–94, 229–254 | nierozstrzygnięty | wysoka dla obrazu, brak informacji o sterowaniu zmianą |
| B03 | Szary element od dołu za kreską 44–46, 68–81 | mieszany | wysoka dla kształtu z wycinków, niska dla źródła |
| B04 | Pole o zmiennym brzegu, częściowe i prawie całkowite zaniki 127–142, 205–220, 265–290, 343–418 | mieszany | wysoka, wielokrotne powroty. Utrata sceny nie daje czystej czerni |
| B05 | Ukośna kreska, jasna góra, ciemne gałęzie i czerwonawy dół 1, 43, 129, 205, 284, 345, 449 | mieszany | wysoka dla powtarzalnego wzoru, średnia dla odbicia |
| B06 | Cienki środek i grubsze odcinki znaku, zmiana kontrastu względem sceny 47, 72, 124, 127–129, 214, 344–345, 409, 448 | mieszany | wysoka dla czytelności, dokładna rejestracja względem szkła nieustalona |
| B07 | Błękitny łuk, odrębne plamki i smugi 44–49, 76–80, 282–285, 311–316 | nierozstrzygnięty | wysoka dla rozdzielenia kształtów, niska dla wspólnego źródła |
| B08 | Miękki brzeg, lokalne rozciągnięcia i spadek kontrastu 78–81, 127–138, 265, 284 | mieszany | średnia, zmieniają się też zawartość sceny i odbicie |
| B09 | Barwne obwódki, przyczyna nierozstrzygnięta, 78–81, 282–285 | nierozstrzygnięty | niska dla aberracji, mocne barwy przy samym ogniu |
| B10 | Faktura betonowej przeszkody, zmiany ruchomych obiektów i jasnego ognia 160–204, 220–254, 280–316, 430–446 | niezależny dla animacji sceny | wysoka, obiekty zmieniają się przy podobnej pozycji koła. Widoczny wycinek zależy od ruchu |

Na 78–81 sprawdzono w skali 1∶1 prawą stronę wnętrza i zewnętrzne krawędzie dachu na tle nieba. Na 282–285 porównano ogień, słupek i łuk z zewnętrzną konstrukcją oraz rantem. Brak powtarzalnego rozdziału kanałów o takim samym przebiegu na neutralnych krawędziach. Łuk ma inną szerokość i drogę niż punkty. Próbki JPG 1, 124, 284 i 480 mają podpróbkowanie koloru 4∶2∶0. Natywny odczyt usuwa skalowanie podglądu, pozostawia wpływ YouTube, możliwego wcześniejszego skalowania, JPG i globalnych filtrów gry. Testy rozdzielające opisano w [planie](06_PLAN_WDROZENIA.md).

## Uzupełnienie po nagraniu #354

[Pomiar, porównanie i plan prób #355](10_PIP_PO_NAGRANIU_354.md) rozwijają A02–A05, B01, B04 oraz B07–B09. Numery poniżej dotyczą filmu z forka i zaczynają się od zera.

- A02, A05, B01 · na 71–73 kontur chwilowo się rozmywa. Na 436–443 obraz gaśnie, po czym zmienia się wygląd szkła. Sprawdzić osobno przesunięcie obudowy i rozmiar widocznego otworu.
- A03, A04, B04 · przy 685–687 wnętrze pozostaje czytelne mimo rozjaśnienia. Przez 668–880 nie odnotowano tak ciemnego środka jak na 437. To nie wyklucza cienia na obrzeżu.
- B07–B09 · na 350, 357 i 359 widać wąskie zagięcie. Rozdzielenie kanałów na obwodzie jest życzeniem gracza dla #355. Ocena przyczyny obwódek we wzorcu Romeo pozostaje bez zmian.

## 16 grudnia 2026 · próba prowadzenia #357

Ocena gracza po #355 dotyczy przede wszystkim A03. W czasie sprawdzenia nie znaleziono nowego nagrania tej wersji, więc liczba dodatkowo ocenionych klatek #355 wynosi 0. Nie przypisujemy jej pomiarów z #354. Przy porównaniu z Romeo wrócić do kadrów 95–124, 160–204, 230–300 i 419–448. Śledzić wzajemny ruch dłoni, obudowy i tła podczas zmiany kierunku oraz zatrzymania. A02 i A05 pozwalają sprawdzić, czy zmiana prowadzenia wpłynęła na granice przejść. [Procedura #357](11_RUCH_RAK_ADS.md) rozdziela kontrolę obrazu, przebiegu ruchu i reakcji gracza na sterowanie. Nie ma jeszcze pomiarów w grze dla #357.

## 16 grudnia 2026 · A03 po ocenie #357

Dodatkowe dopasowanie fragmentów obrazu w 176 klatkach Romeo oraz kontrola automatyczna 10 plików w 3840 × 2160 potwierdzają różnicę ruchu obudowy i tła. W 230 → 255 → 290 poziomy ruch górnego obrysu względem 230 wynosi ok. 0 → +56 → +2 piksele. W tym czasie dwa punkty tła zmieniają położenie o 0 → −9 → −79 oraz 0 → −17 → −111 pikseli. Obserwacja A03 pozostaje mieszana. Sam obraz nie określa punktu obrotu ani opóźnienia sterowania. [Tabela, metoda i ograniczenia](12_SEPARACJA_HUD.md) zawierają również odrzucone dopasowanie i procedurę porównania z #359.

## 16 grudnia 2026 · A03 po dzienniku #359

W #359 dziennik potwierdza, że wychylenie modelu dociera do macierzy przedmiotu w czasie pięciu wejść w ADS. W 2725 oraz 2752 z tej sesji poziome wychylenie końcowej osi ma przeciwne znaki. Są to numery klatek silnika, bez powiązania czasowego z numeracją JPG Romeo. Brak nowego nagrania do pomiaru pozycji obudowy. Porównać w #360 krok przy nieruchomej myszy oraz obrót w miejscu. Weryfikować zmianę względem tła jak dla 230 → 255 → 290. [Dane i warunki porównania](13_RAMIONA_AKTORA.md).

## 17 grudnia 2026 · A03 po dzienniku #360

W 1926 z 1937 wspólnych próbek pełnego ADS długość przesunięcia z barków przekroczyła 6,95 mm przy limicie 7 mm. To mocny dowód na nasycenie tego składnika. Brak danych o środku okularu ogranicza wniosek o ruchu w obrazie. Nadal obowiązuje porównanie 230 → 255 → 290 Romeo. W tej iteracji nie dodano nowych obserwacji JPG. [Próba na przebiegu ruchu z #360](14_PODPARCIE_DLONI.md) izoluje wpływ obrotu przy nieruchomych barkach, a nowy pomiar środka szkła ma sprawdzić wynik w grze.

## 17 grudnia 2026 · A03 po zatrzymaniu widoku

Relacja gracza dotyczy głównie braku widocznego hamowania przy gwałtownym ustaniu ruchu myszy. Log #366 nie zawiera pomiaru środka szkła. Identyfikacja kompilacji jest istotna, bo drugi dziennik z tej serii dotyczy wersji 3.367, która nie przyjmuje poleceń Romeo. [Kontrolowany test #368](16_PED_PO_ZATRZYMANIU.md) wykazał przejście tylnego punktu przez środek po zatrzymaniu przy zachowaniu tego samego wyprzedzenia. Pozostaje porównać chwilę maksimum i powrót w obrazie. Wzorzec 230 → 255 → 290 dokumentuje rozdzielenie ruchów obudowy i tła. Nie znamy dokładnego przebiegu ruchu myszy w tym ujęciu.

## 17 grudnia 2026 · A03 po trzech nagraniach i logach #368

Przy obrocie poziomym powtarza się późniejszy przechył i zmiana pozornej skali obudowy w obu filmach porównawczych. W #368 wcześniejsze duże przesunięcie w bok nie dawało podobnego wrażenia. [Pomiary i granice wnioskowania](17_PROWADZENIE_PIP.md) obejmują 1829 prób co drugą klatkę i trzy krótkie odcinki mierzone klatka po klatce. Wybrane momenty to 4,27–4,50 s w Astra 6.3, 14,60–15,20 s w 12.48 oraz 7,40–7,95 s w 12.50. Pewność wysoka co do kolejności zmian w pierwszym porównaniu, umiarkowana co do ich znaczenia dla sterowania. Zależność od ruchu pozostaje mieszana. Potrzebny zapis tej samej próby z nowym logiem wejścia i środka szkła.

## 20 grudnia 2026 · A03, A04, A05, B04 i B08 po próbie #366

Gracz wskazał #366 jako preferowany wariant prowadzenia. Przy wyjściu chce prostego zejścia do biodra bez końcowej korekty w górę. To świadomy wybór dla A05. Zachowujemy opis 448–480 jako obserwację nagrania. Dla A03 i A04 sprawdzić krótkie wychylenie przy przyspieszaniu i hamowaniu oraz oddzielnie przy strzale. B04 i B08 obejmują teraz próbę dwóch przeciwległych sierpów i niezależnej utraty ostrości. Proporcja 60% jest założeniem gracza. Nie wynika z pomiaru JPG. Nowe pomiary, podglądy i oględziny 1:1 materiału referencyjnego w tej iteracji wynoszą po 0.

[Próby geometryczne, testy czasu i procedura w grze](18_ADS_I_OSTROSC.md) rozdzielają obliczenia od oceny obrazu i sterowania.
