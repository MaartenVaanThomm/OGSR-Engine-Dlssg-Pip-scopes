# Kompilacja porównawcza · Windows x64

**Silnik bazowy zbudowano na zdalnym runnerze.** Bez nowych efektów. Testy jednostkowe nie uruchamiają renderera. Nie wykonywano instalacji ani testu rozgrywki.

## Pochodzenie

- Repozytorium [OGSR-Engine-Dlssg-Pip-scopes](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes). Baza `scope-axis` i pierwszy HEAD `feature/romeo-ads-optics` były równe `b7e95abe35dfddf9fdbc063dfe359f3ce39d03c0`. Utworzenie referencji uruchomiło [Main Workflow 329](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49632772539) przez push. W logu Release wiersze 113 i 125 wskazują ten sam SHA.
- [Uruchomienie 330](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49633409842) na eca89a90 nie przeszło walidacji. Przy generowaniu konfiguracji do wyrażenia sprawdzającego nazwy plików trafiła powtórzona końcówka YAML. Zero uruchomionych zadań, bez błędu kompilatora. Poprawiono osobnym commitem.
- [Uruchomienie 331](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49633512955) na `df6a8a481d0a7783c8ef725ada8074db6cf4d34b` powtarza kompilację i weryfikuje ZIP. [Różnica wobec bazy](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/compare/b7e95abe35dfddf9fdbc063dfe359f3ce39d03c0...df6a8a481d0a7783c8ef725ada8074db6cf4d34b) to tylko AGENTS.md i .github/workflows/push.yml. Drzewo źródeł i zasobów silnika identyczne. Nie oznacza to identyczności binarnej kolejnych kompilacji.

## Procedura odtworzenia w Actions

1. Użyć `.github/workflows/push.yml` z commita df6a8a48 na runnerze windows-2022. W celu powtórzenia tej samej wersji można ponownie uruchomić istniejące zadanie z tego uruchomienia. Nie wybierać ręcznego workflow_dispatch w tym pliku. Jest przeznaczony do obsługi wydań. W tej sesji nie wywoływano publikacji.
2. Zwykły push uruchamia testy i macierz kompilacji. Dodatkowe kroki 74–116 działają wyłącznie dla push na gałąź audytu, wariantu Release i znacznika `[romeo-base]` w komunikacie. Porównują drzewo z bazą z wyłączeniem instrukcji, docs/migracja i tego workflow. To kontrola wersji porównawczej. Przy przyszłych zmianach silnika trzeba przygotować osobną weryfikację SHA. Dla samych dokumentów użyto `[skip ci]`. Uprawnienie testów i kompilacji to contents: read. Odrębny istniejący publish nie jest wykonywany przy push.
3. Na świeżym runnerze checkout@v7.0.1 z pełną historią dla build, `Update_Components.cmd` z katalogu repozytorium, microsoft/setup-msbuild@v3. Równolegle osobny job `tests\run_tests.cmd` z MSVC. Projekt wymaga Desktop development with C++, VS 2022 i Windows SDK. `OgsrBuildProps.props:7–17` preferuje v143 dla tej wersji, wybiera najnowszy dostępny Windows SDK 10. W logu Release 329 Windows Server 2022, MSBuild 17.14.60+43b635718, MSVC 14.44.35207, fxc z SDK 10.0.26100.0.
4. Polecenia powłoki cmd w wariancie porównawczym nr 329 po konfiguracji runnera

```bat
subst W: "%GITHUB_WORKSPACE%"
cd /d W:\
set APPVEYOR_BUILD_VERSION=3.329
set APPVEYOR_REPO_NAME=MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes
set CONFIGURATION_GA=Release
msbuild Engine.sln /t:Rebuild /p:Configuration=Release /p:Platform=x64
```

Dla 331 numer to 3.331. Druga pozycja macierzy zmienia CONFIGURATION_GA na ReleaseTracyProfiler przy zachowaniu ConfigurationReal=Release. Krótka ścieżka W chroni długie nazwy nagłówków FidelityFX. `Engine.sln:24–74` obejmuje m.in. xrCore, XR_3DA, xrGame i xrRender_R4. Wynik w `bin_x64`. W `ogsr_engine/xr_3da/XR_3DA.vcxproj:48–51,110–111,404` widać nazwę xrEngine i kopiowanie DLL.

**Zależności.** `Update_Components.cmd:1–36` pobiera DirectXTex mar2025, DirectXMesh, DirectXMath, concurrentqueue, squashfs-tools-ng, lz4, zstd, mimalloc v3.5.1, NVIDIA DLSS v310.7.0, cpputils, discord-rpc, rapidjson v1.1.0 i FidelityFX-SDK release-FSR3-3.1.2-DX11-Native-API. Wbrew skrótowi w CLAUDE.md część pochodzi z ruchomych gałęzi main, master i dev. Przy kolejnym porównaniu zachować także SHA zależności i wersję obrazu runnera. Bez tego powtarzalność dotyczy procedury, nie identyczności bajtów.

Log Release 329 potwierdza konkretne rewizje dla DirectXTex `92682bfa8a0d0cae18c0f4b89b7dfe68c4d085e2`, mimalloc `34fbd7e7cd4627424490afe19b20f8066bfc537d`, DLSS `a291cc7d2cc642a51566f3dfd5376f635cd1b284` i rapidjson `f54b0e47a08782a6131cc3d60f94d038fa6e0a51`.

## Wynik

| Uruchomienie | Testy jednostkowe | Release x64 | ReleaseTracyProfiler x64 |
|---|---|---|---|
| 329 | 60, zero niepowodzeń | sukces, 238 ostrzeżeń, 0 błędów | sukces, 236 ostrzeżeń, 0 błędów |
| 330 | nie wykonano | nie rozpoczęto | nie rozpoczęto |
| 331 | 60, zero niepowodzeń | sukces, 238 ostrzeżeń, 0 błędów | sukces, 236 ostrzeżeń, 0 błędów |

Ostrzeżenia występują już w bazie, m.in. C4244 w ogsr_engine/xrCore/arc_sqfs.cpp:293 i C4389 w tym samym pliku:330. Nie usuwano ich. Oba udane uruchomienia pominęły publish. [Log 329 Release](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49632772539/job/152858104954) i [log 331 Release](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49633512955/job/152860776967).

## Paczka porównawcza

[OGSR-df6a8a48-331.zip](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/actions/runs/49633512955/artifacts/16924358704) · artefakt 16924358704 · 43 922 631 bajtów · SHA-256 `c546a2700e3bbc79022c79ecda369323004201de064c9d0d57351fed668be281`.

Układ względem katalogu gry potwierdzony przez standardową dystrybucję repozytorium i [opis CI](../TESTING_CI_BUILDS.md). To aktualizacja binariów dla zgodnego środowiska OGSR z zasobami tej bazy. Nie jest samodzielną grą ani pakietem do instalacji w GAMMA. Standardowy krok 7z kopiuje także xrEngine.pdb i zasoby. Nie używano tych archiwów jako paczki testowej.

| Jedyny zestaw plików do ewentualnej wymiany | Bajty | SHA-256 |
|---|---:|---|
| bin_x64/dbghelp.dll | 2 308 520 | `3CE12537291B46AF6914EA6865F176D9528CD7707C752FCA8BE96AD2A7562220` |
| bin_x64/nvngx_dlss.dll | 58 977 904 | `BE6E434A94CA32499515EB62CA0E6C274526055D568D0426E4C652DCDFB6EE6E` |
| bin_x64/OpenAL32.dll | 3 785 728 | `C5B7AA0C5237C4D202F798FE7825F59AF5BB4B9A1AC1E654E7011908843FBB83` |
| bin_x64/xrEngine.exe | 32 168 960 | `23A3D418DE858FA1F8FF15A288EEDCBD18423235C8B4D44F32E8FD857175DE3C` |

**Weryfikacja.** Sprawdzono gałąź i pełny SHA runu, wynik porównania Git, ścieżki, niezerowe rozmiary i zgodność z plikami wyjściowymi. Upload z archive=false. Po pobraniu przez integrację ponownie sprawdzono w pamięci cztery ścieżki, skróty plików oraz rozmiar i skrót archiwum. Po zapisie jednej kopii w folderze odbiorczym ponowny SHA-256 i test CRC wszystkich wpisów zakończyły się powodzeniem. Brak podwójnego ZIP-u, PDB, logów, źródeł, ustawień i zmian gamedata. Nie dołączono opcjonalnego nvngx_dlssg.dll. Ta paczka sama nie zapewnia testu generowania klatek.

**Powrót do poprzedniej wersji.** Przed przyszłą próbą zamknąć grę i zachować cztery pliki z tabeli wraz ze ścieżkami w osobnej kopii, odnotowując te, których wcześniej nie było. Próbę wykonywać wyłącznie w zgodnym środowisku testowym OGSR. W celu wycofania po zamknięciu gry odłożyć nowy komplet poza instalację, odtworzyć poprzednie pliki i pozostawić pierwotnie nieobecne ścieżki puste. Zweryfikować skróty kopii i start poprzedniej wersji. W audycie niczego nie instalowano ani nie zastępowano.

Przed dalszą dystrybucją sprawdzić `LICENSE.md` oraz warunki zależności. W pliku projektu wymieniono m.in. zachowanie informacji licencyjnej w materiałach towarzyszących dystrybucji binarnej i ograniczenie użycia komercyjnego. Nie opublikowano wydania.
