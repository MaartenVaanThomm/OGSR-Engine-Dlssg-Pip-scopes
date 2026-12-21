# Stan prac · pierwszy audyt OGSR i GAMMA Romeo

## 21 grudnia 2026 · #409 ruch obrazu z krokiem i czułość winiety

`g_pip_walk_optics` reguluje podążanie obrazu za szkłem i cień od kroku. `g_pip_blackout` w zakresie 0–32 reguluje reakcję na obrót broni w okularze 3D. Obie wartości domyślne wynoszą 1. [Próby, obliczenia na logu #396 i ograniczenia](26_KROK_I_CZULOSC_LUNETY.md).

[OGSR-a02da20f-409.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50869226921/artifacts/17468108491) · [Actions #409](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50869226921) · `a02da20f1e946d7a0a598c99d6f8e72d0b4d8aab`. Oba warianty x64 gotowe, 121/121 testów, 3/3 shadery ze źródeł i z paczki. Względem #396 zmienił się tylko EXE. Zachowanie podczas chodu i skradania wymaga oceny w grze.

## 20 grudnia 2026 · #396 przechył wokół lufy i sztywność w ADS

Przywrócono przechył z #392 przy zachowaniu obrotu w poziomie i pionie wokół spustu. Częstotliwości sprężyn zwiększono odpowiednio o 40% i 12%. Bez dodatkowego przesunięcia w głąb w tym wariancie. [Ustawienia i porównanie na logu #395](25_PRZECHYL_W_ADS.md).

[OGSR-d67e9352-396.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50679410581/artifacts/17387868035) · [Actions #396](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50679410581) · `d67e9352cbbd11343bec538d52e2bf1034cfda39`. Dwie kompilacje x64, 118/118 testów oraz 3/3 shadery ze źródeł i paczki. Zmiany względem #395 obejmują tylko EXE. Pozostaje ocena reakcji w grze.


## 20 grudnia 2026 · #395 wyłącznik sprężyn i próg rozmycia

`g_pip_springs 0` wyłącza sprężyny obrotu myszy. `g_pip_move_threshold` domyślnie wymaga korekty o 0,5° w ciągu 100 ms. Zmiany dotyczą ADS PiP. [Polecenia i sprawdzenie na logu #394](24_SPREZYNY_I_PROG_RUCHU.md).

[OGSR-18af9958-395.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50675254880/artifacts/17386651790) · [Actions #395](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50675254880) · `18af995815a2e337b96d6f554de715bc6165010b`. Dwie kompilacje x64, 114/114 testów oraz 3/3 shadery ze źródeł i paczki. Zmiany względem #394 obejmują tylko EXE. Pozostaje ocena obrazu w grze.


## 20 grudnia 2026 · #394 powrót po zatrzymaniu i ostrość

Regulacja szybkości powrotu i odbicia obu osi spustu. Stały ruch podtrzymuje utratę ostrości. Strzały mają niezależną siłę i czas powrotu. [Polecenia, wyniki symulacji i testy](23_OSTROSC_I_ODBICIE_ADS.md).

[OGSR-704d6dbc-394.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50671089297/artifacts/17384364319) · [Actions #394](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50671089297) · `704d6dbc10116e76c0bfe9060e33b2afb222f2c1`. Dwie kompilacje x64, 110/110 testów oraz 3/3 shadery ze źródeł i paczki. Zmiany względem #393 obejmują EXE i `pip_romeo.h`. Pozostaje ocena obrazu, kosztu GPU i sterowania w grze.


## 20 grudnia 2026 · #393 obrót wokół spustu

W ADS PiP pozostają dwa kierunki wychylenia od myszy, poziomy i pionowy. Wspólny punkt obrotu pochodzi z kości spustu. `g_pip_trigger_pivot 0` przywraca zachowanie #392. [Mechanizm, ograniczenia i testy](22_PUNKT_OBROTU_ADS.md).

[OGSR-baf2a5fb-393.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50666554082/artifacts/17383097913) · [Actions #393](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50666554082) · `baf2a5fbf78ed81375a546ca91ca7812f23e1b03`. Dwie kompilacje x64, 106/106 testów oraz 3/3 shadery ze źródeł i paczki. Zweryfikowany ZIP zmienia względem #392 tylko EXE. Pozostaje potwierdzenie ruchu w grze.


## 20 grudnia 2026 · #392 mrugnięcie przy wejściu w ADS

Końcowe dosunięcie modelu zamykało już otwarte pole widzenia. W #392 gest jest wspólny dla modelu i pozy odniesienia okularu. Reakcja na mysz pozostaje oddzielna. [Nagranie, przyczyna i testy](21_MRUGANIE_PRZY_WEJSCIU.md).

[OGSR-6453c463-392.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50648521774/artifacts/17374854361) · [Actions #392](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50648521774) · `6453c463c7dcd924d213d25b53b09f3fdb828c2d`. Dwie kompilacje x64, 103/103 testów oraz 3/3 shadery ze źródeł i paczki. Zweryfikowany ZIP zmienia względem #391 wyłącznie EXE. Pozostaje potwierdzenie w grze.


## 20 grudnia 2026 · #391 ruch obrazu pod siatką

Porównanie trzech filmów ujawniło brak reakcji pola widzenia na obrót w #390 mimo aktywnych sprężyn. W #391 PSO i SUSAT w trybie źrenicy 2 korzystają z odchylenia oka i pochylenia lunety. Zachowano tor ruchu modelu. [Klatki porównawcze, diagnoza, testy i cofnięcie](20_RUCH_OBRAZU_W_ADS.md).

[OGSR-d3522a7a-391.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50645392001/artifacts/17374910138) · [Actions #391](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50645392001) · `d3522a7a93cad67a6ec9ecbe6d5bddedee929cce`. Dwie kompilacje x64, 101/101 testów oraz 3/3 shadery ze źródeł i paczki. Zweryfikowany ZIP zmienia względem #390 EXE i trzy pliki shaderów. Pozostaje ocena obrazu i sterowania w grze.


## 20 grudnia 2026 · #390 reakcja na mysz w ADS PiP

Domyślnie działa `g_pip_scope_axis 1`. Zmieniono tylko prowadzenie modelu przy obrocie. Zachowano zaakceptowane wyjście z ADS oraz optykę. [Porównanie sprężyn i test](19_OBROT_SCOPE_AXIS.md).

[OGSR-884f9571-390.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50641654698/artifacts/17373550389) · [Actions #390](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50641654698) · `884f95716f89db5ce28e7f13ae0b0224ad9e7b9a`. Obie kompilacje x64 przeszły, podobnie 98/98 testów i 3/3 shadery ze źródeł oraz z paczki. Zweryfikowany ZIP różni się od #389 tylko EXE. Zachowanie w grze do sprawdzenia.

## 20 grudnia 2026 · #389 ruch #366 z hamowaniem i regulacją optyki

Wersja domyślna używa prowadzenia z #366. Wyjście ma wspólny tor do biodra. Po przeciwnej stronie ostrego sierpa dodano gradient o roboczej głębokości 60%. Osobno można regulować czułość zaciemnienia, reakcję dłoni i dwa rodzaje utraty ostrości. [Ustawienia, porównanie maski i test w grze](18_ADS_I_OSTROSC.md).

[OGSR-009e0e6c-389.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50635232650/artifacts/17369784481) · [Actions #389](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50635232650) · `009e0e6ccefb3dee5cfa7dc157351bcf35a4b3b2`. Przeszły obie kompilacje x64, 97/97 testów i po 3/3 kompilacje shaderów ze źródeł oraz z ZIP-u. Archiwum pobrano i sprawdzono. Względem #366 zmieniły się EXE i pip_romeo.h. W sprawdzonej instalacji różniły się też trzy shadery celowników. Nie wykonano testu w uruchomionej grze.

## 17 grudnia 2026 · #373 prowadzenie PiP według filmów porównawczych

W #368 okular szybko zmieniał stronę, a przechył za wcześnie podążał za ruchem tła. W nagraniach scope-axis przechył i widoczna skala obudowy miały osobne, późniejsze maksima. Przywrócono ruch w głąb i przechył z bazy oraz zachowano część szybkiej reakcji przodu. [Trzy filmy, dwa logi, pomiary, kod i procedura](17_PROWADZENIE_PIP.md) obejmują nowy ciągły zapis zmian myszy w grze, pracy sprężyn, modelu i okularu.

[OGSR-a94ebb1e-373.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50048964390/artifacts/17115472156) · [Actions #373](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50048964390) · `a94ebb1ec441deb05133a45c14203663b5648f51`. Oba zadania x64 zakończyły się powodzeniem. Przeszło 92/92 testów i 3/3 kompilacje shaderów zarówno z repozytorium, jak i z ZIP-u. Archiwum pobrano i sprawdzono. Od #368 różni się tylko EXE. W sprawdzonej instalacji różniło się sześć plików. Ruch szkła oraz sterowanie w uruchomionej grze pozostają niepotwierdzone.

## 17 grudnia 2026 · #368 pęd dłoni po zatrzymaniu widoku

Przyspieszanie i hamowanie w ADS PiP zmieniają położenie środka chwytu oraz przechył. Pozostawiono dotychczasowe wyprzedzenie przodu. [Próba A/B z przebiegiem w czasie](16_PED_PO_ZATRZYMANIU.md) wykazała przejście tylnego punktu przez środek i wygaszenie ruchu. To wynik obliczeń na testowej geometrii. Do potwierdzenia pozostają środek rzeczywistego szkła, powrót modelu w grze i odczucie gracza. Silnik automatycznie zapisuje do trzech krótkich prób hamowania.

[OGSR-4f69a842-368.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50035821639/artifacts/17107803532) · [Actions #368](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50035821639) · `4f69a84233f9b5759e4f1a4227faf97006d5c10b`. Oba zadania x64 zakończyły się powodzeniem. Przeszło 88/88 testów i 3/3 kompilacje shaderów zarówno z repozytorium, jak i z ZIP-u. Archiwum pobrano i sprawdzono. W porównaniu z #366 zmienił się tylko EXE. W sprawdzonej instalacji różniło się sześć plików.

## 17 grudnia 2026 · #366 poprawka paczki po awarii #362

W #362 zabrakło nagłówka zgodnego z shaderem PSO. Dwie próby ładowania zakończyły się X3004 na `pip_eyecup_p`. W #366 dołączono obie zależności nagłówkowe i `3dss.s`. Treść kodu silnika i ruch ADS pozostały bez zmian. [Przyczyna, zakres poprawki i sposób przywrócenia](15_PACZKA_PIP.md).

[OGSR-c689cb3e-366.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49935018184/artifacts/17063172340) · [Actions #366](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49935018184) · `c689cb3eec7fa4f8b715ae187087d1a425bb5228`. Przeszły obie kompilacje x64, 83/83 testów oraz po 3/3 kompilacje shaderów ze źródeł i po rozpakowaniu ZIP-u. Archiwum pobrano i zweryfikowano. Do sprawdzenia w grze pozostało przejście przez ładowanie modeli i próba A03.

## 17 grudnia 2026 · #362 podparcie między dłońmi w ADS PiP

W #360 ruch obu barków prawie stale dochodził do limitu. Usunięto WorldArms, rozdzielono ruch barków i dodano obrót wokół punktu między nadgarstkami. Pozycję okularu można teraz zmierzyć po animacji. [Raport, źródła, ograniczenia i procedura A/B](14_PODPARCIE_DLONI.md) opisują wpływ podparcia i stan instalacji. Wzorzec A03 to m.in. 230 → 255 → 290 Romeo.

[OGSR-1a62e697-362.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49896199277/artifacts/17047630425) · [Actions #362](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49896199277) · `1a62e697ba79cc236d8743148418b527b2755789`. Oba zadania x64 zakończyły się powodzeniem, 83/83 testów i 3/3 shadery. ZIP pobrany i sprawdzony. Nie potwierdzono jeszcze wyniku w grze. Ostatni sprawdzony log z wersji 3.364 dotyczy innego kodu. Względem tej instalacji różnią się EXE i trzy shadery.

## 16 grudnia 2026 · #360 osobna orientacja rąk i barki aktora

**Log #359 potwierdził ruch w HUD, ale poprzedni zawias korzystał z kości modelu rąk obracanego przez kamerę.** W #360 ręce zachowują własną orientację w świecie. Do podparcia służą punkty odczytane ze szkieletu aktora. Przy braku prawidłowej pary działa punkt zastępczy. W grze sprawdzić `[romeo_root]` i ruch przy powolnym obrocie oraz kroku bez ruchu myszy. [Wyniki analizy, zmiany i testy](13_RAMIONA_AKTORA.md) zawierają porównanie z #359. Wzorzec A03 to m.in. 230 → 255 → 290 Romeo.

[OGSR-5d04cd00-360.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49888136276/artifacts/17042087088) · [Actions #360](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49888136276) · `5d04cd00798746f085cb2e9f332a1d4bb750a2c4`. Oba zadania x64 zakończyły się powodzeniem, 90/90 testów, 3/3 shadery, bez nowych ostrzeżeń. Pobrano i sprawdzono ZIP. Względem #359 zmienił się wyłącznie `bin_x64/xrEngine.exe`. Nie uruchomiono tej paczki w grze.

## 16 grudnia 2026 · #359 obrót wokół barku w PiP

**W #357 sam obrót widoku znikał przy przeliczaniu obu dłoni na układ oka.** Aktywna ścieżka PiP omijała też starszy zawias. W #359 zmiana kierunku widoku obraca model wokół punktu na szkielecie ramienia HUD lub punktu zastępczego. W Romeo warto porównać 230 → 255 → 290. W tym czasie górna krawędź obudowy przesuwa się w prawo i wraca, gdy tło nadal idzie w lewo. [Pomiary, przyczyna w kodzie i próba kontrolna](12_SEPARACJA_HUD.md) obejmują 176 klatek odniesienia, 5 podglądów i 10 automatycznych pomiarów w oryginalnej skali. Brak filmu #357 i uruchomienia #359 w grze.

[OGSR-2de2525f-359.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49878013921/artifacts/17036264497) · [Actions #359](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49878013921) · `2de2525f5ecba3a2f96b77e12df6fd6ea7fed477`. Oba zadania x64 zakończyły się powodzeniem. Przeszło 89/89 testów oraz kompilacja 3/3 shaderów. Pobrano i sprawdzono ZIP, względem #357 zmienił się tylko `bin_x64/xrEngine.exe`.

## 16 grudnia 2026 · #357 prowadzenie na animowanych dłoniach

**W #355 droga obliczeń dla PiP kończyła się przed odczytem nadgarstków.** W #357 obroty i kroki boczne wywołują osobne reakcje wzorowane na publicznym X-Ray Monolith. Dodatkowa warstwa OGSR uwzględnia położenia dłoni po animacji i masę modelu. Ręce i przedmiot poruszają się razem. Kod soczewki i ruch przy biodrze pozostały bez zmian. [Źródła, ograniczenia i procedura sprawdzenia](11_RUCH_RAK_ADS.md) obejmują porównanie nawrotu oraz zatrzymania z klatkami 95–124, 160–204, 230–300 i 419–448 Romeo. W grze trzeba jeszcze potwierdzić odczyt obu dłoni i ocenić prowadzenie. Brak nowego filmu #355.

[OGSR-7f4319b0-357.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49866788829/artifacts/17033996250) · [Actions #357](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49866788829) · `7f4319b0f46c393990daa066537d2a5485ff2c49`. Oba zadania x64 zakończyły się powodzeniem. Przeszły 83/83 testy i kompilacja 3/3 shaderów. Zweryfikowano pobrany ZIP. Względem paczki #355 zmienił się wyłącznie `bin_x64/xrEngine.exe`.

## 16 grudnia 2026 · #355 po nagraniu #354

**Na filmie z #354 widać szybkie przełączenie szkła na 436–443, a przy błysku na 685–687 środek pozostaje czytelny.** Nowa próba daje obudowie większy ruch z krótszym powrotem. Dodano płynne zwężanie pola, nakładanie krótkich impulsów i rozdzielenie kolorów na szerszym brzegu. [Pomiary i procedura sprawdzenia](10_PIP_PO_NAGRANIU_354.md) obejmują 1183 zdekodowane klatki, 585 dopasowań obudowy, 40 podglądów całej sceny, 168 wycinków przejść i 17 klatek w skali 1∶1.

[OGSR-7b5d6e42-355.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49842803457/artifacts/17023551336) · [Actions #355](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49842803457) · `7b5d6e420f931e5b5ed4641cc0721fd4bb6bdb05`. Oba zadania kompilacji zakończone powodzeniem, 74/74 testów, 3/3 shadery. Zweryfikowano ZIP. Do sprawdzenia w grze na tym samym zapisie pozostają w szczególności hamowanie po obrocie, kształt obudowy podczas wejścia, widoczność podczas serii i koszt klatki. Odbicia zza kamery nadal poza zakresem.

## 16 grudnia 2026 · osobny ruch ADS i obraz PiP po obejrzeniu #349

**W #349 przy obracaniu widoku obudowa pozostawała bardzo blisko środka.** Nowa próba oddziela ruch modelu i kamery od poprzedniego ADS. Obraz w szkle, znak i zasłanianie mają wspólną projekcję. Pozostawiono ruch przy biodrze i renderer PiP. [Porównanie filmu, etapy ruchu, testy i powrót do #349](09_ROMEO_ODDZIELNY_ADS.md) obejmują 998 zdekodowanych klatek filmu oraz odniesienia do wcześniejszego przeglądu 480 JPEG. Najważniejsze punkty wzorca to 33 → 44 → 53 → 72, 124–142 i 448 → 449 → 466.

[OGSR-4a36c004-354.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49828674757/artifacts/17015167555) · [Actions #354](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49828674757) · `4a36c0046aac1bebebed8f8ee298dede9026ac34`. Oba zadania kompilacji udane, 69/69 testów, 3/3 shadery, zweryfikowano paczkę. Nie ma jeszcze nagrania z #354. W pierwszej kolejności porównać wejście, wolny obrót, zatrzymanie i powrót na tym samym zapisie co #349. Odbicia zza kamery pozostają odłożone.

## 16 grudnia 2026 · druga próba po obejrzeniu filmu z #344

**Największa rozbieżność to tor wejścia i długie zasłonięcie sceny.** W #344 obudowa przesuwa się szybko z prawej strony. W Romeo na 33–53 przez dużą część ruchu wznosi się po lewej. W pozycji spoczynkowej modele już różnią się położeniem. [Porównanie, czasy i plan sprawdzenia](08_POROWNANIE_NAGRANIA.md) obejmują też ruch w ADS i wyjście.

[OGSR-36230fd0-349.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49788645204/artifacts/16994189892) · [Actions #349](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49788645204) · `36230fd0949b8b0400a7340cc82cd20dbbb2232e`. Obie kompilacje udane, 67/67 testów, 3/3 shadery, zweryfikowano ZIP. Do sprawdzenia w grze na osobnym stanowisku pozostają ruch, widoczność i wydajność. Nie ma jeszcze nagrania z #349.

## 16 grudnia 2026 · pierwsza wersja testowa

**Gotowy jest [ZIP do próby PiP](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49777157898/artifacts/16990155544).** Ruch modelu, przejście obrazu i rozciągnięcie światła na obwodzie można porównywać osobno. Sprawdź najpierw 33–53 i 72–91, następnie 124–142, 282–285, 311–316 i 448–480. Odbicia zza postaci zostały odłożone zgodnie z podziałem prac.

[Kod 6e23dbbb](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/commit/6e23dbbb288b3c7040861e9f894abf0dc09f3368) · [Actions #344](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49777157898) · obie kompilacje x64 udane, 65/65 testów, 3/3 shadery FXC, osiem plików w zweryfikowanym ZIP. Ostrzeżenia i ich zakres, lista plików, sposób powrotu oraz procedura porównania są w [07 · Próba PiP](07_PROBA_PIP.md). Brakuje uruchomienia gry na osobnym stanowisku OGSR. Wygląd, rytm, sterowanie i wydajność wymagają sprawdzenia. Wprowadzona wersja nie przesądza o zgodności z nagraniem.

## Pierwszy audyt · zapis historyczny

15 grudnia 2026 · diagnoza i plan · bez zmian zachowania gry

## W skrócie

**Koło i obraz w jego wnętrzu poruszają się w różnym rytmie.** Najpierw warto odtworzyć drogę modelu i sprawdzić, kiedy scena staje się czytelna. Samo ustawienie końcowego powiększenia nie wystarczy.

- **33 → 39 → 53 → 72.** Model biegnie w lewo i do góry, chwilowo zmniejsza się, po czym wraca w prawo i rośnie. Już na 44–49 pojawiają się szczegóły sceny i linia. Na 70–76 pod nią widać dodatkowy szary fragment od dołu. Po jego zniknięciu wnętrze nadal się powiększa.
- **124 → 129 → 135 → 138 → 142.** Widok znika lokalnie. Zostaje jasna góra i ciemny ukośny wzór. Obraz wraca, słabnie drugi raz, później się wyjaśnia. Dach obok zmienia się znacznie mniej. Na 406–409 powrót urywa się przed kolejnym zasłonięciem.
- **229 → 237 oraz 282–285 → 311–314.** Szary pas ma fakturę i narożnik obiektu sceny. Nie należy odtwarzać go jako dodatkowego cienia. Niebieskie plamki potrafią zbliżyć się do osobnego łuku na brzegu i zlać się z nim. Przyczyna pozostaje otwarta. To, podobnie jak dolny fragment i dwustopniowy powrót, wyszło z oględzin sekwencji.
- **448 → 449 → 466.** Ostatnia czytelna scena znika między sąsiadami. Koło jeszcze długo opada i przesuwa się w prawo. Wyjście nie jest prostym odwróceniem wejścia.

Sprawdzono 480 plików, zdekodowano i zmierzono 480, obejrzano wszystkie 480 w ponumerowanych podglądach i powtórnie w wycinkach. Drobne szczegóły na 59 różnych klatkach sprawdzono w skali 1∶1. Wszystkie mają 3840 × 2160. Brak luk i idealnych duplikatów. Niektóre pary są bardzo podobne. Przy około 60 kl./s materiał trwa około 8 sekund. Nie jest to pomiar wydajności gry.

**Pierwszy zalecany eksperyment** to dwukrotna próba identycznej bazy, potem powtórzenie z wyłączeniem wyłącznie dodatkowego odsunięcia modelu przy wejściu. Przywrócić je i powtórzyć próbę. Każdy wariant od tego samego numeru wejścia w nowym procesie. Porównać 33–91 i 448–466, rejestrując także kamerę, średnicę obręczy, widoczność sceny i znaku. Najpierw potwierdzić aktywne PiP i właściwy materiał na osobnej instalacji testowej OGSR. [Szczegóły eksperymentu i odbioru](06_PLAN_WDROZENIA.md).

## Co ustalono

| Pytanie | Wynik |
|---|---|
| Czy są mechanizmy do porównania? | Tak. Romeo łączy animację HUD, kamerę, przełączanie widoczności i obróbkę wnętrza. OGSR ma już odrębne fazy ruchu i cień zależny od pozy. PiP jest domyślnie wyłączone, a zaawansowany wariant wymaga zgodnej geometrii |
| Czy oba silniki pobierają ten sam obraz? | Nie wykazano. Najmocniejszy ślad w Romeo prowadzi do kopii obrazu po wygładzaniu. OGSR potrafi ponownie narysować scenę lub wykorzystać obraz główny. Podobny wygląd nie przesądza o technice |
| Co wiadomo o wersjach? | Fork `scope-axis` na `b7e95abe35dfddf9fdbc063dfe359f3ce39d03c0`, gałąź robocza `feature/romeo-ads-optics` utworzona z tego commita. Profil Romeo w MO2 2.5.2, 725 aktywnych wpisów. Log Anomaly DX11 build 10171, Modded Exes 2026.12.13. Wersja filmu nieznana |
| Czy audyt objął uruchomienie gry? | Nie. Dostępne są wcześniejsze logi Romeo. Brakuje równoległego nagrania z OGSR, danych wejścia i pomiarów GPU. Nie oceniono odczucia sterowania |
| Czy kompilacja się udała? | Tak. [329](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49632772539) z dokładnej bazy i [331](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49633512955) z dodaną kontrolą ZIP. W obu 60 testów, 0 niepowodzeń. Release x64 ma 238 ostrzeżeń i 0 błędów. Pośredni błąd YAML w 330 poprawiony |
| Co dostarczono? | [OGSR-df6a8a48-331.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49633512955/artifacts/16924358704) z czterema plikami binarnymi, bez nowych efektów. SHA-256 i CRC zweryfikowane, jedna lokalna kopia w folderze odbiorczym. Układ zgodny z dystrybucją OGSR, nie testowano z konkretną instalacją |

## Otwarte pytania w kolejności sprawdzania

1. Czy docelowy mod wywołuje dostawcę parametrów 3DSS, wybiera wariant z obsługą geometrii i przekazuje poprawne odniesienie dla cienia? Co zmienia pierwszy eksperyment?
2. Jak zachowują się wejście przerwane w połowie, krótkie zasłonięcia i wyjście przy zachowaniu tego samego ruchu kamery? Czy różnica wynika z widoczności modelu, przełączenia materiału czy z samego krycia?
3. Który bufor zawiera dolny fragment B03, co daje wzór B05 i czy B07 zależy od światła w scenie? Brak podstaw, aby ogłosić wykrytą aberrację. Nie ustalono tożsamości nagrania z instalacją.
4. Czy po porównaniu bezstratnych klatek i czasu GPU potrzebna jest jakakolwiek zmiana renderowania? Jak gracz ocenia sterowanie w osobnym teście?

## Dokumenty i zakres zmian

- [01 · Kompilacja, weryfikacja czterech plików i cofnięcie aktualizacji](01_KOMPILACJA_BAZOWA.md)
- [02 · Droga klatki w OGSR](02_ARCHITEKTURA_OGSR.md)
- [03 · Aktywne pliki, nakładanie się modów i ograniczenia źródeł Romeo](03_MATERIALY_ROMEO.md)
- [04 · Kolejne fazy, pokrycie analizy i identyfikatory A01–A05, B01–B10](04_WZORZEC_WIZUALNY.md)
- [05 · Dowody, sprzeczności i próby rozstrzygające](05_ZGODNOSC_I_RYZYKA.md)
- [06 · Etapy, ryzyka, odbiór i wycofanie](06_PLAN_WDROZENIA.md)

Katalog docs/migracja nie istniał w bazie. Zachowano pierwotne odesłanie z AGENTS.md i dopisano dostarczone zasady. Dla tej serii zastosowano język polski zgodnie ze zleceniem, mimo ogólnej konwencji angielskiej w CLAUDE.md. Zmiany na gałęzi roboczej obejmują tylko instrukcje, siedem dokumentów i kroki weryfikacji paczki w .github/workflows/push.yml. Bez zmian źródeł silnika, shaderów i konfiguracji gry. Bez lokalnego klonu, kompilacji, kopii raportu czy wysyłania materiałów referencyjnych. Nie wykonano implementacji.
