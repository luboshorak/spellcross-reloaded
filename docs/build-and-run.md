# Configuration, dependencies, build and running

## Real build targets

Despite its historic filename, [`spellcross-remaster-main/source/spellcross_map_editor.vcxproj`](../spellcross-remaster-main/source/spellcross_map_editor.vcxproj) compiles the **game** as `Spellcross.exe` for x64. Its `ClCompile` list includes `main.cpp`, `map.cpp`, `spellcross.cpp`, `forms/form_level.cpp` and the other C++ engine modules. The **standalone editor** is a separate pinned Git submodule in `external/map-editor` (`.gitmodules`), compiled using that submodule's project. Its language standard is managed separately and is not upgraded by this game-only change. Both are packaged by `packaging/Build-CombinedRelease.ps1`.

The game project specifies MSVC `PlatformToolset=v145` and x64 `LanguageStandard=stdcpp23`, uses wxWidgets headers and libraries under the `wxwin` property, links Windows `dsound.lib` / `winmm.lib` and includes the vendored `RtAudio`, `cxxmidi` and LGPL-2.1-or-later `libsmacker` sources. The native cinematic player decodes CAN, DPK and DP2; original SMK2 movies are decoded by libsmacker. No CMake build was found for the native game.

## Requirements

- Windows x64 with Visual Studio 2026 version 18.12 or newer and MSVC 14.52+ (`v145` toolset), required for stable `/std:c++23` support.
- Compatible wxWidgets MSVC x64 dependencies (for example from a vcpkg `installed/x64-windows` location), passed as `-WxRoot` in the release script or `/p:wxwin=...`.
- Git submodules initialized, including `external/map-editor` and its `data/COMMON.fs`.
- A legally owned original Spellcross CZ/EN game-data set to play. The source does not distribute original commercial archives.
- Optional WinRAR and its `Default.SFX` for an installer.

## Developer build

From the root in Windows Developer PowerShell:

```powershell
git clone --recurse-submodules https://github.com/luboshorak/spellcross-reloaded.git
cd spellcross-reloaded
msbuild .\spellcross-remaster-main\source\spellcross_map_editor.vcxproj /m /t:Build /p:Configuration=Release /p:Platform=x64 "/p:wxwin=$HOME\vcpkg\installed\x64-windows\"
```

The project sets its x64 output directory to `spellcross-remaster-main/builds/x64/Release/`, with intermediate compiler/linker files in `spellcross-remaster-main/builds/obj/x64/Release/`. MSBuild copies the six original OGG tracks from `packaging/music` to `data/music` under its output directory when the music source directory is available. The two release packagers also stage all six tracks. A source-only checkout without the recordings can build, but cannot package the soundtrack until they are restored. Debug and Release configurations differ; check the `.vcxproj` rather than assuming a toolchain-specific generated path. The initial documentation review did not run an MSVC build; subsequent native CI passed on earlier refactoring commits (see the regression strategy).

## Packaging game plus editor

```powershell
git submodule sync --recursive
git submodule update --init --recursive
.\packaging\Build-CombinedRelease.ps1 -Rebuild -WxRoot "$HOME\vcpkg\installed\x64-windows"
```

The actual script parameters are `-SkipBuild`, `-Rebuild`, `-WxRoot`, `-OutputDirectory`, `-NoZip`, `-NoSfx`, `-WinRARPath` and `-PruneOldBuilds`. Use `-NoSfx` to skip optional WinRAR. The packager reads `source/app_version.h`, validates compiled FileVersion/ProductVersion (including with `-SkipBuild`), bundles runtime DLL dependencies discovered using `dumpbin` and stages the two executables with their data/licenses. See [packaging/README.md](../packaging/README.md) for complete release, tagging and smoke-test instructions.

## Runtime settings and paths

`MyApp::OnInit` calls `FindRuntimeRoot`, `FindConfigPath` and `EnsureSpellcrossSourceConfiguration` (`source/main.cpp`). Empty/missing `config.ini` is allowed; `source/config.example.ini` provides a template, and the original-data wizard stores actual paths. Selected keys:

```ini
[STATE]
last_map =
default_midi = M_MUS04
sound_volume = 70
music_volume = 30
original_cd_music = true
debug_verbose = false
display_scale = 125
display_smoothing = false
display_brightness = 100
display_gamma = 1.3
display_temperature = 6500

[SPELCROS]
spell_path =
spellcd_path =

[DATA]
spec_data_path = data\
units_aux_data_path = data\units.fsa
```

Run `Spellcross.exe --select-game-data` to reselect retail CZ/EN sources. Display scaling is independent of Windows DPI: see `source/display_settings.h` and [coordinates.md](coordinates.md). Do not commit a machine-specific `config.ini` or personal saves.

## Automated checks

Run dependency-free Python source checks from the repository root:

```bash
python -m unittest discover -s spellcross-remaster-main/tests -p 'test_*.py' -v
```

`.github/workflows/strategy-regression.yml` compiles additional C++ gameplay tests; `.github/workflows/fullscreen-menu.yml` uses wxWidgets and Windows-specific GUI checks. `.github/workflows/windows-game-build.yml` compiles and links the shipping Release x64 game on Windows using vcpkg wxWidgets and exercises the missing-fixture replay rejection. The full native link runs automatically on pushes to main, on demand via Actions, or on PRs carrying the `native-build` label (label changes trigger reevaluation). Ordinary PRs retain the automatic source/rule, Windows translation-unit/fullscreen and repository checks; the full native job is explicitly skipped, not reported as a successful compile. Binary packages are cached by runner, architecture and vcpkg revision and saved immediately after successful dependency installation, before linking. Obsolete runs of the same PR are cancelled. A cold cache still compiles dependencies. A full linked build remains required for release validation. The final PR #260 main build passed ([run 47654251458](https://github.com/luboshorak/spellcross-reloaded/actions/runs/47654251458)); new PRs must validate their own code. Retail-media integration, packaging and complete campaign acceptance still require separate testing. See [regression strategy](regression-strategy.md). Source/test path filters cover newly added modules; compiler commands and project entries still require review.

The output ZIP/optional SFX installer has `Spellcross.exe`, `data/`, `locales/`, `Editor/spellcross_map_editor.exe` and editor `data/`. Release packages exclude personal configurations, saves and imported retail archives. Detailed verification is in [debugging.md](debugging.md) and [verification.md](verification.md).
