# #393 · Obrót w ADS wokół spustu

Przy ruchu myszy w ADS PiP broń skręca w lewo i prawo oraz wychyla się w górę i w dół. Oba obroty mają wspólny punkt na spuście. Usunięto przechył wokół lufy i samodzielny ruch w głąb od myszy. Podczas obrotu okular nadal może poruszać się po łuku w trzech wymiarach. Chód, strzał, ruch z biodra i przejścia ADS mają własne źródła ruchu.

## Porównanie z #392

W #392 sprężyny pozioma i pionowa obracały broń wokół punktu pomiędzy nadgarstkiem a wylotem lufy. Domyślne `g_immersion_aim_pivot 0.3` przesuwało punkt o 30% tego odcinka od nadgarstka. Osobna sprężyna przechylała broń wokół osi lufy, kolejna odpowiadała za przesunięcie wzdłuż Z. Samo ustawienie poprzedniego parametru na 0 przenosiło obroty na nadgarstek, pozostawiając obie dodatkowe sprężyny.

- [PipTriggerPoint](../../ogsr_engine/xrGame/ImmersionMotion.cpp#L603) odczytuje początek kości spustu w modelu broni. [item_frame_in_trans](../../ogsr_engine/xrGame/player_hud.cpp#L1604) pozwala przenieść go do układu, w którym nakładamy obrót HUD.
- W lokalnych tabelach kości plików modeli HUD rozpoznano 27 modeli z `spusk`, 6 z `trigger` oraz 1 z `trigger_jnt`. SIG 550 zawiera `spusk` pod `wpn_body`. Obecność kości potwierdzono na dysku. Właściwe położenie w animacji i wybór modelu podczas gry wymagają kontroli w silniku.
- Jeśli kości spustu brakuje lub współrzędne są nieprawidłowe, silnik używa nadgarstka. Przy braku obu stosuje punkt zastępczy z pozy celowania lub wartości domyślne. Wpis `[romeo_pan]` w logu podaje `anchor=spusk`, `trigger`, `trigger_jnt`, `hand`, `aim`, `legacy` lub `off`.
- [PanMotion](../../ogsr_engine/Include/romeo_pan.h#L52) zachowuje dotychczasowe tłumienie, masę i sztywność obu aktywnych sprężyn. Przy włączaniu trybu zeruje poprzednie wychylenie i prędkość przechyłu i głębokości. [AnchorPan](../../ogsr_engine/Include/romeo_pan.h#L37) dodaje do obrotu R przesunięcie p − R·p, więc punkt p pozostaje w miejscu. Dotyczy to ruchu od myszy względem aktualnej pozy rąk.
- Bez zmian w shaderach i w [korekcie mrugnięcia](21_MRUGANIE_PRZY_WEJSCIU.md). Inna droga okularu względem oka może zmienić widoczność cienia. Nie przeskalowano jego czułości.

## Porównanie w grze

Wymagany jest aktywny ADS PiP z `g_pip_scope_axis 1`. Zmieniać tylko `g_pip_trigger_pivot` po ustaniu ruchu. Wartość 1 jest domyślna. Wartość 0 przywraca zachowanie #392. Nie zmieniać czułości myszy ani ustawień cienia między próbami.

1. W miejscu z pionową krawędzią w tle wejść w ADS, odczekać do spoczynku i wykonać osobno obrót poziomy, pionowy i ukośny. Po każdym zatrzymać mysz. Sprawdzić zachowanie wyhamowania i brak dodatkowego skręcania obrazu wokół lufy.
2. Przy aktywnej diagnostyce szukać `[romeo_pan]`. Na SIG 550 oczekiwane jest `anchor=spusk`, trzecia składowa `angles` oraz `z` powinny wynosić zero. Przy wyłączonym wariancie spodziewane jest `anchor=legacy`. Po początkowym oknie logowania można na czas sprawdzenia użyć `g_pip_aim_path_log 1` i następnie przywrócić poprzednie ustawienie.
3. Powtórzyć wejście bez poruszania myszą, przerywane wejście, wyjście oraz obrót z biodra. Sprawdzić osobno, czy cień w trakcie obracania pozostaje czytelny.

[Testy automatyczne](../../tests/test_romeo_ads.cpp#L944) sprawdzają zgodność obu zachowanych kątów z #392 przy 30, 60, 120 i 144 krokach na sekundę, zerowanie pozostałych składowych przy zmianie trybu i zachowanie punktu przy dziewięciu kombinacjach kątów. Nie uruchamiano gry.

## Kompilacja i cofnięcie

[OGSR-baf2a5fb-393.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50666554082/artifacts/17383097913) · [Actions #393](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/50666554082) · `baf2a5fbf78ed81375a546ca91ca7812f23e1b03`

Release x64 i ReleaseTracyProfiler x64 zakończyły się bez błędów. W logach pozostały odpowiednio 238 i 236 ostrzeżeń. Przeszło 106/106 testów, w tym 46 z grupy Romeo. FXC skompilował 3/3 materiały ze źródeł i 3/3 z ZIP-u. SHA-256 archiwum `f55e2e2f4728f3b79c8f41ec8380da3d30c0d0a9801e34b08447f589813d5db0`. Sprawdzono CRC, nazwy, sumy wszystkich 11 plików i zgodność shaderów ze źródłami na GitHubie.

Względem kompletnej instalacji #392 zmienia się wyłącznie `bin_x64/xrEngine.exe`. Przy innej wersji trzeba też porównać shadery. Do cofnięcia przywrócić kopię plików zastąpionych przy instalowaniu paczki. Gry nie uruchamiano i instalacja pozostała bez zmian.
