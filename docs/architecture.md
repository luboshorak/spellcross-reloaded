# Architecture

## Application-level ownership

The application is a **wxWidgets event-driven Windows C++23 program**, not an OpenGL game loop. The principal entry is `wxIMPLEMENT_APP(MyApp)` and `MyApp::OnInit` in [`spellcross-remaster-main/source/main.cpp`](../spellcross-remaster-main/source/main.cpp). `MyApp` loads configuration, resolves original game data, starts `FormLoader` and creates `SpellMap` and `MainFrame`. `SpellData` owns archive-backed assets and decoded resources. `MainFrame` handles tactical interaction, global transitions and ownership of the active strategic frame; `StrategicLevelFrame` owns campaign models and strategic UI.

`MainFrame::OnTimer` advances tactical state through `SpellMap::Tick` **only while the tactical frame is visible**; `StrategicLevelFrame::OnEndTurn` commits campaign-wide strategic turns. These are distinct time domains.

```mermaid
flowchart TD
    A["MyApp::OnInit (main.cpp)"] --> B["config.ini / original-data wizard"]
    B --> C["FormLoader → SpellData (archives and assets)"]
    C --> D["SpellMap (tactical model + renderer)"]
    D --> E["MainFrame (wx UI / event handlers)"]
    E --> F["StrategicLevelFrame (campaign state)"]
    F --> G["LevelLoader / LEVEL_XX.DEF"]
    F --> H["StrategicOriginalRenderer (640x480 RGB)"]
    E --> I["FormMainMenu / FormVideoBox / message dialogs"]
    E --> J["Standalone editor process (external/map-editor)"]
    D --> K["MapUnit, map events, AI and range/view workers"]
    C --> L["FSarchive, FSUarchive, sprites, sound, MIDI, video"]
```

## Modules and exact source responsibilities

| Source (under `spellcross-remaster-main/source/`) | Responsibility / important interfaces |
| --- | --- |
| `main.cpp`, `main.h` | MainFrame construction, menu/window navigation, tactical/strategic save dialogs, map loading and shared class contract. |
| `application/main_startup.cpp` | MyApp initialization/run/exit, original data import, configuration. |
| `application/main_deployment.cpp`, `main_tutorial.cpp` | Deployment placement/autodeploy/camera; tutorial staging and guide. |
| `application/main_tactical_input.cpp`, `main_tactical_canvas.cpp`, `main_tactical_panels.cpp` | Pointer/keyboard/edge-pan, canvas/HUD painting and tactical overlays. |
| `application/main_mission_flow.cpp`, `main_save_context.cpp` | Tactical timer, mission result/cutscene/campaign transition; Continue and tactical campaign context serialization. |
| `spellcross.cpp`, `spellcross.h` | `SpellData::SpellData` imports and composes resources, `SpellDEF` parses tactical commands, edition-dependent text. |
| `map.cpp`, `map.h` | SpellMap core, unit roster and lifetime, map locking, shared helpers, movement commands and event editing; public class contract. |
| `tactical/map_io.cpp`, `map_save.cpp` (same directory) | DTA/DEF load/create/close/export; separately, versioned tactical saves and snapshots. |
| `tactical/map_tick.cpp`, `map_combat.cpp`, `map_reaction_fire.cpp`, `map_mission.cpp` | Tick and action animation, attack commands and morale, reaction scheduling, mission objectives/events/results. |
| `tactical/map_ai_groups.cpp`, `map_ai_turn.cpp` | Group planning, contact, route and target choices; enemy/panic phase execution. |
| `tactical/map_move_range.cpp`, `map_view_range.cpp` | AP-aware pathfinding, worker/cache ownership, LOS and weapon maps. |
| `tactical/map_render.cpp`, `map_hud.cpp`, `map_selection.cpp` | Indexed composition, HUD, group selection and group commands. |
| `tactical/map_editor.cpp`, `map_terrain_edit.cpp` | Inherited game-side editing and terrain helpers; not the external editor process. |
| `spell_units.cpp`, `spell_units.h` | `SpellUnits::SpellUnits` parses type definitions; `MapUnit::DamageTarget`, `Heal`, `AddExperience`, `Render` and combat/animation state. |
| `spell_map_event.cpp`, `spell_map_event.h` | `SpellMapEvents::AddMissionObjective`, `AddSpecialEvent`, `CheckEvent` and mission-trigger serialization. |
| `level.cpp`, `level.h` | `LevelLoader::LoadLevelDef`, `LevelData`, `LevelMission`, `LevelEvent`; strategic DEF parsing, not tactical drawing. |
| `forms/form_level.cpp`, `forms/form_level.h` | StrategicLevelFrame construction, menu, common UI, roster selection, briefing and shared helpers; public class contract. |
| `forms/strategic/level_campaign.cpp`, `level_battle.cpp` | Strategic turn, territory/event/counterattack/chapter progression; mission preparation, launch and aftermath. |
| `forms/strategic/level_save.cpp`, `level_original_save.cpp`, `level_stats.cpp` | Strategic JSON persistence; original BIG_MAP.SAV import; statistics and rank progression. |
| `forms/strategic/level_resources.cpp`, `level_research.cpp`, `level_units.cpp`, `level_buy.cpp`, `level_hierarchy.cpp` | Economy, research, unit management, procurement and commander hierarchy. |
| `forms/strategic/level_original_render.cpp`, `level_original_input.cpp`, `level_original_graphics.cpp`, `level_background.cpp`, `level_legacy_map.cpp` | Original strategic screen composition and input; shared graphics/background decoding; alternate wx map presentation. |
| `strategic_original_renderer.cpp`, `strategic_original_renderer.h` | Stateless-ish 640×480 original-screen static composition; assets/state in, RGB pixels out. Live labels and click mapping live in `forms/strategic/level_original_render.cpp` and `level_original_input.cpp`. |
| `sprites.cpp`, `sprites.h` | `Sprite::Decode/Render`, `Terrain::Load`, tile contexts, scenery objects and animation decoding. |
| `spell_graphics.cpp`, `spell_graphics.h` | `SpellGraphics::AddICO/AddCUR/AddPNM`, generic indexed glyphs and projectiles. |
| `fs_archive.cpp`, `fsu_archive.cpp`, `LZ_spell.cpp` | Archive reading, unit-sprite resources, LZ decompression. |
| `spell_sound.cpp`, `spell_midi.cpp`, `spell_video.cpp`, `forms/form_video_box.cpp` | Audio pooling, MIDI, native CAN/DPK/DP2/SMK cinematics and scoped muting. |
| `spell_font.cpp`, `spell_texts.cpp`, `spell_ui_locale.h` | Retail font/text, text wrap and independent authored UI translations. |
| `display_settings.h`, `tactical_zoom.h`, `strategic_ui_theme.h`, `game_menu_bar.h` | Pixel scale, zoom/picking, wx theme and shared menu. |
| `runtime_diagnostics.h`, `startup_log.h` | Session log and startup instrumentation; see [debugging](debugging.md). |

## Strategic-to-tactical round trip

Source of campaign state: `StrategicLevelFrame`. Source of a live battle: `SpellMap`. Data transfer deliberately preserves *persistent* company identities and hierarchy attributes via `LevelData::PlayerUnitAdd`; the battle's transient local identifiers are not strategic identities. Key implementation hooks:

1. `StrategicLevelFrame::ResolveMissionTokenForTerritory` and `OnLaunch` select a mission.
2. `MainFrame::LoadMapFromDefPath` loads scripted `.DEF`, or `LoadGeneratedStrategicBattleFromDtaPath` builds a defensive/recapture mission from original `.DTA`.
3. `MainFrame::PlaceDeploymentUnit` / `FinishDeployment` place selected companies onto START squares.
4. `SpellMap::Tick`, `SpellMap::CheckAndTriggerMissionEnd` request a terminal result.
5. `MainFrame::OnTimer` consumes the result and snapshots earned companies before debrief/videos.
6. `StrategicLevelFrame::HandleMissionResult`, `CollectAndApplyBattleResults`, `ConquestTerritory` persist the campaign outcome; `MainFrame::OpenStrategicAndLoadNext` handles next chapter transitions.

```mermaid
sequenceDiagram
    participant S as StrategicLevelFrame
    participant M as MainFrame
    participant T as SpellMap
    participant L as LevelLoader
    S->>L: Parse LEVEL_XX.DEF
    S->>M: OnLaunch → selected companies + mission
    M->>T: Load DEF or generate battle from DTA
    M->>T: Place companies / FinishDeployment
    loop Visible tactical ticks
        M->>T: Tick()
        T->>T: AI, movement, events, reactions, objective checks
    end
    T-->>M: ConsumeMissionEndRequest()
    M->>M: Freeze mission + snapshot earned companies
    M->>S: HandleMissionResult()
    S->>S: Update territory/roster/stats; save JSON
    M->>M: Debrief → cutscenes → strategy
```

## Runtime boundaries and coupling

The native game and pinned editor are **separate processes and build projects**, even though the game source directory and MSVC project still carry the old editor name. `packaging/Build-CombinedRelease.ps1` builds both. The main game can launch the editor (`MainFrame::LaunchStandaloneMapEditor`), but the editor's implementation is a submodule and should be examined at its pinned revision for internal editor changes.

The existing classes retain their ownership and private member access across separately compiled translation units. At the end of PR #260's structural extraction, map.cpp is 2,884 lines and form_level.cpp 2,995 (split-line counts). This is physical modularization, not a fully decoupled model or a new engine. The MSVC project and filters are authoritative for registered source files. Shared internal headers declare existing single-owner helpers; do not duplicate state or include .cpp files. See [refactoring roadmap](refactoring-roadmap.md) and [repository layout](repository-layout.md).
