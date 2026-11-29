<p align="center">
  <img src="./spellcross-remaster-main/data/logo.png" alt="Spellcross Reloaded" width="430">
</p>

[Čeština](README.md) | **English**

# Spellcross Reloaded – the classic turn-based strategy on modern Windows

**The Other Side has returned. So has Spellcross.**

An unofficial, open-source remake and restoration of **Spellcross: The Last Battle (1997)** for modern Windows. Tanks and artillery face orcs, undead and magic in the original campaign, with new control and display options.

Spellcross Reloaded brings the original turn-based strategy game to a native Windows application. Command the Earth Alliance against the Other Side, manage your forces on the strategic map, and lead them through tactical battles. The project uses the original game's campaign data, graphics and sound rather than replacing them with a new game.

**[Releases](https://github.com/luboshorak/spellcross-reloaded/releases)** · **[Report an issue](https://github.com/luboshorak/spellcross-reloaded/issues)** · **[Map editor](https://github.com/luboshorak/spellcross-reloaded-editor)**

## What Reloaded brings

The original Spellcross campaign, more convenient controls, and a battlefield you can tune to your taste:

| Feature | What it brings to the game |
| --- | --- |
| **Native Windows game** | Play the original campaign in a standalone application without DOSBox, using your Czech or English retail data. |
| **Fullscreen and map zoom** | Toggle fullscreen with Alt+Enter, zoom from 50–300% with the mouse wheel, and drag the battlefield with the right mouse button. |
| **Quick unit selection** | An optional compact panel with live counts for infantry, tanks, artillery, AA, radars, aircraft and the Scout selection. Toggle it through the Units menu or Ctrl+U. |
| **Group commands** | Drag-select companies, move groups and issue contextual deploy, takeoff, landing, radar and turret commands. Batch healing and repairs respect each unit's action points and native rules. |
| **Tactical report** | Toggle an overlay showing mission objectives, rounds, casualties, group readiness, unit statistics and terrain information with I. |
| **Original or Enhanced defensive fire** | Choose retail behavior or Enhanced mode, where each defender gets its own reaction opportunity when a spotted moving enemy enters legal firing range. Both sides use the same rules. |
| **Original strategic artwork** | Reconstructed campaign, research, purchasing, unit-management and commander-hierarchy screens, with an alternative wx interface also available. |
| **Native original cinematics** | Play the original movie sequences directly from your selected retail data. No separate video pack is needed. |
| **Saves and updates** | Save strategic and tactical games, continue your campaign, and download newer published releases through the in-game update prompt. |
| **Standalone map editor** | Distribution packages include a separate editor for creating and modifying tactical maps and missions. |

### Original pixels or a richer battlefield?

Open **Options → Screen** to choose original graphics or an effects preset, then adjust individual settings:

- **Lighting and depth:** directional and contact shadows, ambient occlusion and adjustable lighting intensity.
- **Terrain and water:** procedural surface detail and enhanced water rendering.
- **Atmosphere:** optional mist, dust, rain and snow effects.
- **Image processing:** scaling filters, dithering reduction, sharpening, bloom, contrast, vignette and film grain.
- **Your display:** interface scale, brightness, gamma and color temperature. Direct3D 11 acceleration is enabled by default on Windows, with a CPU fallback. Disabling it while graphics effects are enabled may make the game unplayable.

Mix or disable effects to suit your taste, including keeping the original look. Performance depends on your settings and hardware.

**This overview describes the current `main` branch. Newly added features reach downloadable packages with their respective releases — check the notes in [Releases](https://github.com/luboshorak/spellcross-reloaded/releases).**

## Screenshots

Recent gameplay: combined forces on a forest battlefield, quick unit selection, and a desert mission with the tactical report. Click an image for the full-size view.

[![Spellcross Reloaded – tanks, infantry and artillery on a forest battlefield with the tactical report](docs/screenshots/tactical-forest-report.png)](docs/screenshots/tactical-forest-report.png)

| Unit selection and command | Desert mission |
| --- | --- |
| [![Spellcross Reloaded – compact unit-selection panel and a group on the tactical map](docs/screenshots/tactical-unit-selection.png)](docs/screenshots/tactical-unit-selection.png) | [![Spellcross Reloaded – desert battle against the Other Side, temporary units and mission objectives](docs/screenshots/tactical-desert.png)](docs/screenshots/tactical-desert.png) |

## Download and play

1. Download a Windows **x64** package from [Releases](https://github.com/luboshorak/spellcross-reloaded/releases). The ZIP is portable; some releases also provide an EXE installer.
2. Extract the complete ZIP to a writable folder, or use the installer if one is available.
3. Run `Spellcross.exe`. On first launch, follow the setup prompts to locate your **original Spellcross game data** (for example, from a CD, mounted ISO or existing installation).

**The original commercial game data is not included.** The Czech and English editions are the supported sources. Polish and Italian game-data compatibility is still experimental and should not be considered fully supported.

To choose another game-data source later, close the game and run:

```text
Spellcross.exe --select-game-data
```

If Windows reports missing Microsoft Visual C++ runtime DLLs, install the [Microsoft Visual C++ Redistributable (x64)](https://aka.ms/vc14/vc_redist.x64.exe).

## Gameplay

Spellcross combines two layers of turn-based strategy:

- **Strategic campaign:** conquer and defend territories, recruit and replenish units, develop new technologies, purchase upgrades and organize commanders and formations.
- **Tactical battles:** deploy companies, use terrain and visibility to your advantage, and manage movement, attacks, morale and unit experience.

Reloaded also adds modern display scaling, fullscreen support and in-game help while retaining the original game's presentation.

This is an **actively developed fan restoration**, not a finished commercial remaster. Some mechanics and edge cases may differ from the 1997 game, and bugs or regressions are still possible.

## Controls and saved games

Open **Help → Controls** in the game for the current mouse and keyboard shortcuts. **Alt+Enter** toggles fullscreen. Tactical camera movement supports right-button dragging; group selection can be enabled or disabled in Options.

Quick controls: **Ctrl+U** toggles quick unit selection, **I** toggles the tactical report, and **Space** cycles the normal, movement-range and attack-range views. **1–8** activates unit groups. **Ctrl+Shift+S / Ctrl+Shift+L** saves / loads a tactical game.

Use **Continue** to resume saved progress. Let active actions and enemy turns finish before leaving a tactical battle, and **back up your saved games before updating** to another build.

## Map editor

Release packages include a separate editor at:

```text
Editor/spellcross_map_editor.exe
```

It can be used to work with tactical maps, units, terrain, objects and mission data. In Reloaded, **Ctrl+Alt+O** opens a custom tactical map.

The editor is maintained in its [own repository](https://github.com/luboshorak/spellcross-reloaded-editor).

## Bugs, development and building

Found a problem? [Open an issue](https://github.com/luboshorak/spellcross-reloaded/issues) and include the game version, what you were doing and how to reproduce it. For crashes, `debug.log` and `crash-last.txt` can help; see the [crash-reporting guide](./docs/runtime-crash-diagnostics.md). Review diagnostic files for private information before sharing them.

For source code and technical documentation, start with the [developer guide](./docs/README.md). Windows build requirements, packaging and release instructions are in the [build guide](./packaging/README.md). Changes specific to individual versions belong in [release notes](./packaging/releases/), not on this page.

## Credits and legal notice

Spellcross Reloaded is an independent fan project, **not an official Cauldron release**.

The project builds on the work of **Stanislav Mašláň**, author of the original open-source [Spellcross Map Editor](https://github.com/smaslan/spellcross-map-edit), and the contributors to this restoration.

Project creator and restoration maintainer: **Luboš Horák**. The project-owned Covered Code is licensed under the [Common Public Attribution License 1.0](./LICENSE), with required visible attribution in derivative applications. Inherited MIT code and third-party components retain their licenses; prior MIT grants remain valid. See [licensing scope](./docs/legal/LICENSING.md), [authors](./docs/legal/AUTHORS.md) and [third-party notices](./docs/legal/THIRD_PARTY_NOTICES.md). **These licenses do not cover the original Spellcross game data, graphics, music, sound, video or trademarks**, which remain the property of their respective rights holders.
