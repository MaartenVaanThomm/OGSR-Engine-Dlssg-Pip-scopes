> **Moved on 1 January 2027.** The R5 renderers are now developed in [Murzinio/OGSR-R5](https://github.com/Murzinio/OGSR-R5), branch [`vulkan-native`](https://github.com/Murzinio/OGSR-R5/tree/vulkan-native). New builds are on its [releases page](https://github.com/Murzinio/OGSR-R5/releases). This branch is kept as a record and gets no more work.

> ## This fork: OGSR + true 3D PiP scopes + DLSS Frame Generation
>
> Based on OGSR main at commit `034e05a` (14.11.2026), Shadow of Chernobyl branch. Everything below this box is the original OGSR README.
>
> **R5 Vulkan research** · [Build, launch and handoff](../docs/VULKAN_HANDOFF.md) · [Vulkan dashboard](https://murzinio.github.io/ogsr-vulkan-research/) · [DX12 dashboard](https://murzinio.github.io/ogsr-dx12-research/)
>
> Phase 5 closed with a native two-camera yard demo. Gameplay still uses R4. Comparative speed remains unknown. Vulkan note by GPT-6.3 Astra (Codex).
>
> **What it adds**
> * **True picture-in-picture 3D scopes** for weapons that use Shader 3D Scopes: the lens shows a real second render of the scene at the scope's magnification, while the rest of the screen stays at normal FOV. The scope body and weapon around the lens stay real 3D geometry.
> * **3D eyecup and exit pupil**: the scope's own rubber eyecup and body grow together with the enlarged glass (SUSAT and PSO lenses), and a dynamic exit pupil shadow reacts to turning and moving.
> * **NVIDIA DLSS Frame Generation (DLSS-G)** in the DX11 renderer, through a D3D11 to D3D12 bridge with its own frame pacer. It is tuned and tested in 2x mode.
> * **ImmersionMotion**: camera and HUD weapon spring motion with a clean unswayed hip-fire shot ray, a still camera while aiming, and reduced weapon sway inside PiP scopes. See [ImmersionMotion](PIP_DLSSG.md#immersionmotion).
>
> **What you need**
> * DLSS-G: an NVIDIA GPU that supports DLSS Frame Generation, and `nvngx_dlssg.dll` next to the exe. The DLSS SDK is fetched by `Update_Components.cmd`, as in upstream OGSR.
> * PiP scopes: weapons with 3D scope lenses (a lens mesh in the HUD model, `3dss_enabled = true` and the `3d_*` parameters in the weapon config), and `s3dss.script` called every frame from `bind_stalker.script`. **On vanilla weapons, scopes stay 2D.**
>
> Console commands, config keys and modding notes: [PIP_DLSSG.md](PIP_DLSSG.md).
>
> Documentation: [docs/ARCHITECTURE.md](../docs/ARCHITECTURE.md) (how the fork works, developer guide), [docs/MODDING.md](../docs/MODDING.md) (adding PiP to a weapon), [docs/BUILDING_AND_TESTING.md](../docs/BUILDING_AND_TESTING.md) (build and test install).
>
> Testing: unit tests via `tests\run_tests.cmd`; human scope tests on an OGSR GA install (`tools\prepare_scope_test.ps1`) or an SWR 1.5 install (`tools\setup_swr_test.ps1`), checked with `tools\check_scope_test_log.ps1` — see [docs/SCOPE_TEST_PLAN.md](../docs/SCOPE_TEST_PLAN.md) and [docs/BUILDING_AND_TESTING.md](../docs/BUILDING_AND_TESTING.md); CI builds per branch, commit or PR: [docs/TESTING_CI_BUILDS.md](../docs/TESTING_CI_BUILDS.md); in-game replay autotests with A/B motion and video comparison in `tools\immersion_test`. Pull requests that change in-game behaviour follow [docs/PR_TESTING.md](../docs/PR_TESTING.md).
>
> Sample 3D-scope pack for SWR 1.5 in the [`scopes` release](https://github.com/MaartenVaanThomm/OGSR-Engine-Dlssg-Pip-scopes/releases/tag/scopes): `scopes_swr.zip` needs only SWR 1.5 + this fork; `scopes_swr_zrp.zip` is the older variant that needs ZRP 1.09.
>

> ogsr_user.ltx with preconfigured settings: https://mega.nz/file/fcI0QBZQ#u0EVQXxBaoyqUkSys0s2K-NXP4P8oAzZ2UCIw4lbOGU

> **Credits**: OGSR team (engine); LVutner and party_50 ([Shader 3D Scopes](https://www.moddb.com/mods/stalker-anomaly/addons/shader-3d-scopes)), whose shaders the PiP shaders are based on; xrSimpodin (original `ogsr_3dss.script`). This software contains source code provided by NVIDIA Corporation.
> License: see [LICENSE.md](../LICENSE.md) (GSC Game World code; non-commercial use only).


![logo](https://github.com/OGSR/OGSR-Engine/assets/16670637/980c7b2c-03cb-4c89-b132-424254faa398)

<p align="center">
  <a href="https://discord.com/servers/ogsr-508530704674455562"><img src="https://img.shields.io/discord/508530704674455562.svg?style=for-the-badge&label=Official%20OGSR%20community%20in%20Discord&logo=discord&logoColor=ffffff&color=7389D8&labelColor=6A7EC2)" alt="Discord"></a>

## Supported games: / Поддерживаемые игры: ##
| _**Игра / Game**_ | Source code branch | Latest Release / Свежий релиз |
| :---         |     :---:      |          ---: |
| **_S.T.A.L.K.E.R.: Shadow of Chernobyl_** | [**main**](https://github.com/OGSR/OGSR-Engine/tree/main) | [**>>RELEASES<<**](https://github.com/OGSR/OGSR-Engine/releases) |
| **_S.T.A.L.K.E.R.: Call of Pripyat_** | [**main_cop_cs**](https://github.com/OGSR/OGSR-Engine/tree/main_cop_cs) | [**>>RELEASES<<**](https://github.com/OGSR/OGSR-Engine/releases) |
| **_S.T.A.L.K.E.R.: Clear Sky_** | [**main_cop_cs**](https://github.com/OGSR/OGSR-Engine/tree/main_cop_cs) | _...TBD..._ |

<h3 align="center"> <a href="#english"><b>English</b></a>/<a href="#русский"><b>Русский</b></a></h3>

## English ##

### Aim of the project: ###
* Fix original engine errors
* Improve and optimize graphics
* Update engine components
* Implement new features for developers

### [>>Wiki, changelog and more<<](https://github.com/OGSR/OGSR-Engine/wiki) ###
### [Write here](https://github.com/OGSR/OGSR-Engine/issues) to report bugs ###
### [Write here](https://github.com/OGSR/OGSR-Engine/discussions) your suggestions, questions and everything else ###

### Build requirements:
* Latest version of Visual Studio 2022 or 2026 with Desktop C++ workload setup
* [Git](https://git-scm.com/)
### Build instructions: ###
* Clone repository locally
* Run `Update_Components.cmd` to get pinned versions of engine dependencies
* Open `Engine.sln` in Visual Studio
* Set the platform to `x64` and the configuration to `Release`, then select `Build` -> `Build solution`

## Русский ##

### Цели проекта: ###
* Исправление ошибок оригинального движка
* Улучшение графики и оптимизация
* Обновление компонентов движка
* Внедрение новых возможностей для разработчиков

### [>>Wiki, cписок изменений и прочая информация<<](https://github.com/OGSR/OGSR-Engine/wiki) ###
### Баги можно присылать [сюда](https://github.com/OGSR/OGSR-Engine/issues) ###
### Предложения, вопросы и прочее можно писать [сюда](https://github.com/OGSR/OGSR-Engine/discussions) ###

### Требования для сборки:
* Актуальная версия Visual Studio 2022 или 2026 с рабочей нагрузкой "Разработка классических приложений на C++"
* [**Git**](https://git-scm.com/)

### Инструкции по сборке: ###
* Склонировать репозиторий локально
* Запустить `Update_Components.cmd`
* Открыть `Engine.sln` в Visual Studio
* Выбрать пункт `Сборка` -> `Собрать решение`, предварительно выставив платформу `x64` и конфигурацию `Release`


## Thanks to: / Благодарим: ##
* [Im-dex](https://github.com/Im-dex)
* [SkyLoader](https://github.com/SkyLoaderr)
* [Shoker](https://github.com/ShokerStlk)
* [OpenXRay](https://github.com/OpenXRay/xray-16)
* [vTurbine](https://github.com/vTurbine)
* [solbjorn](https://github.com/solbjorn)
* [abramcumner](https://github.com/abramcumner)
* [ForserX](https://github.com/ForserX)
* [Xottab-DUTY](https://github.com/Xottab-DUTY)
* [morrey](https://github.com/morrey)
* [S.T.A.L.K.E.R. Anomaly Engine](https://bitbucket.org/anomalymod/xray-monolith)
* [X-Ray Engine by Alpet & KD](https://github.com/joye-ramone/xray_xp_dev)
* [CoC-Xray](https://github.com/revolucas/CoC-Xray)
* [SCREEN SPACE SHADERS](https://www.moddb.com/mods/stalker-anomaly/addons/screen-space-shaders)
* [ENHANCED SHADERS AND COLOR GRADING](https://www.moddb.com/mods/stalker-anomaly/addons/enhanced-shaders-and-color-grading-for-151)
* [Shader 3D Scopes](https://www.moddb.com/mods/stalker-anomaly/addons/shader-3d-scopes)
