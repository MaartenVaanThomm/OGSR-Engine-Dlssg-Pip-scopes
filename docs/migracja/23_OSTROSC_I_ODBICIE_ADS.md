# #394 · Powrót broni i utrata ostrości w ADS

Po zatrzymaniu myszy broń szybciej wraca do pozycji, mija ją i osiada po lekkim kołysaniu. Prędkość powrotu i odbicie można ustawić niezależnie od siły i czasu rozmycia. Rozmywa się scena w okularze. Siatka i otoczenie pozostają ostre.

## Ustawienia konsoli

| Polecenie | Zakres | Domyślnie | Działanie |
| --- | --- | --- | --- |
| `g_pip_return_speed` | 0 lub 0.5–2.5 | 1.35 | Szybkość powrotu po zatrzymaniu myszy. 0 przywraca odpowiedź #393. Dodatnie wartości poniżej 0.5 działają jak 0.5. |
| `g_pip_rebound` | 0–0.25 | 0.12 | Odbicie przy powrocie. 0 oznacza tłumienie krytyczne. Działa przy włączonym powrocie wokół spustu. |
| `g_pip_move_blur` | 0–1 | 0.55 | Utrata ostrości przy ruchu myszy lub chodzeniu w ADS. 0 wyłącza składnik ruchu. |
| `g_pip_move_time` | 0.03–1.5 | 0.16 | Sekundy do 10% siły po ustaniu ruchu. Mniej oznacza szybszy powrót. |
| `g_pip_shot_blur` | 0–1 | 0.8 | Utrata ostrości po każdym strzale, również przy wyłączonym kopnięciu modelu. 0 wyłącza składnik strzału. |
| `g_pip_shot_time` | 0.03–1.5 | 0.22 | Sekundy do 10% siły po ostatnim strzale. Mniej oznacza szybszy powrót. |

[Rejestracja poleceń](../../ogsr_engine/xrGame/console_commands.cpp#L1849) i [wartości początkowe](../../ogsr_engine/xrGame/ImmersionMotion.cpp#L55). Zapisane ustawienia nadal obowiązują. Dla prowadzenia wokół spustu wymagane są `g_pip_scope_axis 1` i `g_pip_trigger_pivot 1`. Rozmycie dotyczy zwykłego obrazu PiP z aktywnym polem i szkłem Romeo (`g_pip_romeo_field 1`, `g_pip_romeo_glass 1`).

## Ruch

[PanSpring::Aim](../../ogsr_engine/Include/romeo_pan.h#L39) zachowuje bieżący kąt i prędkość. Każda oś reaguje na koniec własnego ruchu. Podczas prowadzenia myszą pozostaje odpowiedź #393. Po puszczeniu mnożnik zwiększa częstotliwość tej samej sprężyny, a parametr odbicia ustala tłumienie. Nie dodano drugiego przesunięcia kamery ani przechyłu. Dla swobodnego powrotu ze spoczynku 0,12 daje około 12% pierwszego odbicia i 1,44% kolejnego. Przy ruchu z prędkością początkową, zmianie kierunku i aktywnym filtrze widoku rzeczywiste wartości będą inne.

W logu #393 było 1747 próbek wejścia, każda z `anchor=spusk`. Dla 1694 próbek w pełnym ADS odtworzono oś poziomą z czasu klatki i filtrowanej prędkości. Współczynnik masy 1,091 dobrano do śladu #393. Średni błąd bezwzględny odtworzenia starego kąta wyniósł około 0,0000009 rad. Znaleziono 22 zatrzymania z co najmniej pięcioma kolejnymi niezerowymi próbkami X i dwunastoma zerowymi. W symulacji mediana czasu od pierwszej zerowej próbki do zejścia do 20% bezwzględnego wychylenia sprzed zatrzymania spadła ze 137 do 86 ms. Mediana największego przeciwnego wychylenia w badanym oknie to około 11%. To porównanie obliczeń na tym samym wejściu. Czas nie mierzy opóźnienia sterowania.

## Ostrość

W #393 sygnał pochodził z wychylenia sprężyny hamowania. Przy stałej prędkości wygasał. Maksymalny promień starego filtra wynosił 6 pikseli niezależnie od rozmiaru lunety. Log z #393 nie zawierał wartości `[romeo_fx]`, więc nie pozwala ustalić siły efektu w grze po konkretnym strzale.

- [AimInput](../../ogsr_engine/Include/romeo_ads.h#L77) zapamiętuje ruch przed sumowaniem zdarzeń. Także dwie przeciwne korekty w jednej klatce uruchamiają rozmycie. Ruch aktora po ziemi podtrzymuje efekt. W spoczynku amplituda maleje wykładniczo.
- [Controller::Pulse](../../ogsr_engine/Include/romeo_ads.h#L121) odnawia niezależny sygnał przy każdym strzale. Nie zależy on od ustawienia kopnięcia ani od wielkości rozrzutu. Strzał w serii przywraca pełną nastawioną siłę. W czasie całkowitego zaciemnienia rozmycie pozostaje niewidoczne.
- [Shader](../../Game/Resources_SoC_1.0006/gamedata/shaders/r3/pip_romeo.h#L80) łączy siły m i s według 1 − (1 − m)(1 − s). Promień filtra wynosi do 5,5% promienia soczewki, z ograniczeniem do 1,5% wysokości ekranu przed uwzględnieniem skali PiP. Symetryczne próbki zachowują środek obrazu. Koszt w trakcie rozmycia wzrasta z 8 do 20 dodatkowych odczytów na piksel szkła. Nie mierzono czasu GPU.
- W numerycznej próbie na czarno-białej pionowej krawędzi przy promieniu 380 px i skali PiP 1 szerokość przejścia 10–90% przy sile 0,55 wzrosła z około 4,5 do 15 px, a przy 0,8 z około 6,6 do 22 px. To uproszczona próba filtra na CPU.

## Próba porównawcza

1. Patrząc na kontrastową krawędź, porównać wolne prowadzenie, drobną korektę i chód przy `g_pip_move_blur 0` i 0.55. Po zatrzymaniu sprawdzić, czy skrócenie `g_pip_move_time` przyspiesza wyostrzenie.
2. Przy wyłączonym rozmyciu od ruchu sprawdzić pojedyncze strzały i serię przy `g_pip_shot_blur 0` oraz 0.8. Zmienić wyłącznie `g_pip_shot_time`. Włączyć ponownie składnik ruchu i powtórzyć w obrocie. Diagnostyka `[romeo_fx]` zawiera sygnały `move` i `shot` w początkowym oknie logowania i przy `g_pip_aim_path_log 1`.
3. Dla ruchu porównać `g_pip_return_speed 0` z 1.35. Następnie przy 1.35 porównać odbicie 0 z 0.12. Sprawdzić także ukośny obrót, ponowienie ruchu w trakcie powrotu, nieruchome wejście i wyjście z ADS. Po próbie przywrócić wybrane ustawienia.

## Kompilacja i cofnięcie

[OGSR-704d6dbc-394.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50671089297/artifacts/17384364319) · [Actions #394](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50671089297) · `704d6dbc10116e76c0bfe9060e33b2afb222f2c1`

Release x64 i ReleaseTracyProfiler x64 zakończyły się bez błędów. W logach pozostały odpowiednio 238 i 236 ostrzeżeń. Przeszło 110/110 testów, w tym 50 z grupy Romeo. [Nowe testy](../../tests/test_romeo_ads.cpp#L1026) obejmują ciągły ruch, korekty i chód, serię, odbicie przy 30–144 krokach na sekundę oraz regulację prędkości i tłumienia. FXC skompilował 3/3 materiały ze źródeł i 3/3 z ZIP-u. SHA-256 archiwum `8f2bef8bd5899ec7bca68526861002c400b8e383a5802f17d76220ab4354482b`. Sprawdzono CRC, nazwy, sumy wszystkich 11 plików i zgodność shaderów ze źródłami na GitHubie.

Względem kompletnej instalacji #393 zmieniają się `bin_x64/xrEngine.exe` i `gamedata/shaders/r3/pip_romeo.h`. Przy innej wersji trzeba też porównać pozostałe shadery. Do cofnięcia przywrócić kopię plików zastąpionych przy instalowaniu paczki. Gry nie uruchamiano i instalacja pozostała bez zmian.
