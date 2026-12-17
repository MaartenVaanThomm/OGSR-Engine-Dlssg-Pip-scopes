# Błąd ładowania modeli w #362 i poprawka paczki

## Co się stało

Obie próby uruchomienia wersji 3.362 z 17 grudnia (00:43:04 i 00:44:37) kończą się przy ładowaniu modeli. W drugim zapisie wiersz 365 zawiera `error X3004: undeclared identifier 'pip_eyecup_p'`. Wiersze 371–374 wskazują `CResourceManager::_CreatePS` i shader `3dss_reticle_pso`. Ten błąd blokuje test ruchu A03. Z tych uruchomień nie da się ocenić ADS.

W chwili sprawdzenia osiem plików instalacji odpowiadało bajt w bajt ośmiu plikom paczki #362. W poprzednim raporcie kontrola instalacji obejmowała tylko pliki z listy ZIP. To było niewystarczające. [Shader PSO](../../Game/Resources_SoC_1.0006/gamedata/shaders/r3/3dss_reticle_pso.ps#L666) odczytuje `pip_eyecup_p.w` i dołącza [pip_eyecup.h](../../Game/Resources_SoC_1.0006/gamedata/shaders/r3/pip_eyecup.h). Tego nagłówka zabrakło w archiwum. Istniejący plik w instalacji nie deklarował potrzebnej zmiennej. W CI kompilator miał kompletny katalog z repozytorium i dlatego nie wykrył braku. To błąd pakowania.

## Zakres kontroli

Sprawdzono 541 plików bezpośrednio w katalogu shaderów r3 względem identyfikatorów Git, z uwzględnieniem zakończeń linii. Trzy różnice poza paczką #362 obejmowały następujące pliki.

| Plik w `gamedata/shaders/r3/` | Ustalenie |
| --- | --- |
| `pip_eyecup.h` | Potwierdzona przyczyna X3004. W lokalnym wariancie brakuje m.in. `pip_eyecup_p`, `pip_eyecup_f` i funkcji obsługi widoczności. Z tych samych symboli korzysta [SUSAT](../../Game/Resources_SoC_1.0006/gamedata/shaders/r3/3dss_reticle_susat.ps#L695). |
| `pip_optics_config.h` | Inne wartości parametrów obrazu oraz brak definicji `PIP_PUPIL_WALL_LIGHT`. PSO i SUSAT mają wartość zapasową. To różnica wyglądu, bez dowodu na drugi błąd kompilacji. |
| `3dss.s` | W instalacji dodatkowe powiązanie tekstury odbicia. Dołączono wersję zgodną z naszą gałęzią. Brak dowodu na udział w X3004. |

Kontrola statyczna w pamięci objęła 22 pliki dla podstawowego wariantu i po 23 dla PSO i SUSAT, licząc każdy główny shader. Po uwzględnieniu obu nagłówków z gałęzi nie ma braków w sprawdzanych deklaracjach. Ostrzeżenia X3206 i X3081 oraz nierozpoznane polecenia z wcześniejszego etapu ładowania nie są komunikatem kończącym tę kompilację.

## Zmiana kontroli w Actions

[Workflow](../../.github/workflows/push.yml) oddziela listę zasobów zmienionych względem bazy od zależności wymaganych do instalacji. Sprawdza SHA, zawartość ZIP i sumy poszczególnych plików. Przygotowuje na runnerze osobny katalog ze wspólnymi plikami r3, pomijając `pip_*`, `3dss_reticle*.ps` i `3dss.s`. Rozpakowuje paczkę do tego katalogu, wymaga obecności plików PiP i ponownie kompiluje trzy shadery przez FXC z profilem `ps_5_0` i funkcją `main`. Błąd blokuje publikację ZIP-u. Zmiana dotyczy wyłącznie procesu pakowania i sprawdzania. Kod silnika, ruch ADS i treść shaderów w repozytorium pozostały takie jak w #362.

## Wynik #366

[OGSR-c689cb3e-366.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49935018184/artifacts/17063172340) · [Actions #366](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49935018184) · `c689cb3eec7fa4f8b715ae187087d1a425bb5228`

- Obie kompilacje x64 zakończyły się bez błędów. Release zgłosił 238 ostrzeżeń, ReleaseTracyProfiler 236. Przeszły wszystkie 83 testy, w tym 23 Romeo. FXC skompilował wszystkie trzy shadery ze źródeł oraz wszystkie trzy ponownie po rozpakowaniu archiwum. W obu przebiegach pozostało po 56 ostrzeżeń FXC.
- ZIP ma 43 989 841 bajtów. SHA-256 `2f43b3687470378d8d6ad4f3757217dfc667cffdcea95e919866c3f405e8ab9c`. Sprawdzono gałąź, SHA, 11 ścieżek, sumy SHA-256 poszczególnych plików, CRC oraz zgodność siedmiu zasobów z Git. Względem #362 doszły trzy pliki i zmienił się skompilowany EXE. Pozostałe siedem plików jest identycznych bajtowo.
- Po pobraniu ponowiono kontrolę statyczną z plikami ZIP nałożonymi w pamięci na instalację. PSO i SUSAT otrzymują wymagane deklaracje. Gra nie była uruchamiana przez asystenta. Nie zmieniano instalacji, ustawień ani pamięci podręcznej.

## Próba i wycofanie

W chwili sprawdzenia przy przejściu z zainstalowanego #362 do #366 różniły się dokładnie cztery pliki. Przed podmianą zachować kopię każdego z nich poza katalogiem gry. Z ZIP-u przenieść odpowiadające pliki z zachowaniem ścieżek.

- `bin_x64/xrEngine.exe`
- `gamedata/shaders/r3/pip_eyecup.h`
- `gamedata/shaders/r3/pip_optics_config.h`
- `gamedata/shaders/r3/3dss.s`

Sprawdzić oznaczenie 3.366 i przejście przez ładowanie modeli w tej samej sesji gry, w której występował błąd. W przypadku powodzenia wrócić do [próby A03](14_PODPARCIE_DLONI.md). Aby wycofać podmianę, przywrócić cztery zachowane pliki razem. Przywrócenie dokładnego stanu sprzed #366 przywróci również znaną niezgodność #362. Do powrotu do działającej gry użyć ostatniej działającej, kompletnej kopii.
