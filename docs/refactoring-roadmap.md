# Modular engine and executable regression roadmap

Status (2026-12-06): physical extraction of all four targeted implementation files completed in merged PRs #260 and #262; the batch replay tool merged in PR #263. At main `e51cf9a2706645300aea6149e210d41d6a01e013`, measured physical line counts (excluding a trailing empty split element) are map.cpp 2,883; forms/form_level.cpp 2,994; main.cpp 2,935; forms/strategic/level_save.cpp 2,380. Full native link passed on the earlier main commit `42a747d`; the owner subsequently reported a successful live Original-mode equivalence comparison, not an independently approved golden. Historical stage notes below retain status at the time of each extraction. Initial refactoring baseline main: `a4b24ef338181b1d092a4bb539704a8728e94bd1`.
The current game remains the reference for behavior-preserving refactoring. EN retail and CZ 1.06 remain evidence for deliberate mechanical corrections; CZ 1.07 is historical only. Do not mix balance, RNG probability, save-format or UI changes with structural moves.

## Phase 0 — establish trustworthy gates

- [x] Inventory major translation units: map.cpp 21,648 lines, forms/form_level.cpp 22,600, main.cpp 9,313 (split-line counts at baseline).
- [x] Define regression evidence levels and initial incident scenarios in [regression strategy](regression-strategy.md).
- [x] Add full native game build workflow and broaden regression path filters to cover new source/test files.
- [x] Obtain successful baseline native Windows Release x64 compile/link ([run 47634049379](https://github.com/luboshorak/spellcross-reloaded/actions/runs/47634049379)); earlier extraction stages also passed.
- [x] Obtain successful full native CI compile/link of the PR #260 final code on main (see post-merge evidence below). All four other PR checks passed on `cbe6264`; the project owner reports successful local gameplay and authorizes merging without waiting for the slow dependency install. This is a documented acceptance decision, not a passed full CI link or retail replay.
- [ ] Recover and sanitize incident fixtures, record provenance and hashes, obtain legally usable retail assets for local integration runs.
- [x] Add module-aware source lookup and migrate affected tactical and strategic wiring tests; include nested-brace regression coverage. Keep each assertion and its intended scope; never concatenate arbitrary files to make a check pass.
- [x] Add an experimental native tactical replay entry point using production code; compile/link and missing-fixture rejection verified, and the owner reports a successful four-run live equivalence scenario.
- [ ] Establish broader deterministic coverage and independently reviewed golden fixtures, including non-vacuous positive and negative reaction scenarios. See regression strategy.

## Migration order

Each numbered change is separately reviewable, builds the real game and runs applicable regressions. First move whole member definitions with their private access intact, then improve dependencies. No changes to class layout or save wire format are needed for the initial moves.

| Step | Historical candidate modules (actual owners in architecture.md) | Boundaries / checks |
| --- | --- | --- |
| 1 | forms/strategic/level_stats.cpp; tactical/map_selection.cpp | Move cohesive methods plus required TU-local helpers; retain identical bodies. Check statistics and selection behavior. |
| 2 | forms/strategic/level_buy.cpp, level_units.cpp, level_research.cpp, level_hierarchy.cpp, level_resources.cpp | Separate presentation from state gradually; preserve UID, cooldown and campaign economy semantics. |
| 3 | tactical/map_ai_groups.cpp, map_ai.cpp, map_combat.cpp, map_movement.cpp | Preserve execution order, RNG call order and target selection; require incident replay for combat. |
| 4 | tactical/map_move_range.cpp, map_view_range.cpp, map_render.cpp, map_hud.cpp, map_tick.cpp | Worker ownership, locking, visibility, pixel geometry and timer contracts; no new shared globals. |
| 5 | tactical/map_save.cpp, map_io.cpp; forms/strategic/level_save.cpp, level_mission.cpp, level_events.cpp | Keep tactical SSCV v9, strategic JSON and legacy migrations compatible. Require round-trip and prior-save fixtures. |
| 6 | main.cpp application/mission/UI responsibilities and large header implementations | Out-of-line non-template code, smaller include dependencies. Measure incremental and clean build time. |

Use the existing project and filters files, not a second production build system. A new compilation unit must be registered in both. Preserve inherited notices and comply with [licensing](legal/LICENSING.md); do not relabel inherited code.

## Guardrails and acceptance

- Prefer 300–1,500 lines for ordinary implementation files, investigate above 3,000; cohesion takes priority over numeric quotas.
- Keep short constexpr functions, templates and declarations in headers. Large non-template bodies belong in separately compiled units.
- Shared helpers must have a defined owner; do not duplicate anonymous-namespace mutable state across TUs or include .cpp files.
- Track moved definitions, header dependencies, module-level test commands and CI evidence in each PR. Preserve exact existing function bodies during initial moves, except necessary includes/linkage adaptations explicitly documented.
- Maintain save compatibility, deployment, mission results, commander/roster identity, fog, AP, reaction fire, audio and worker shutdown. No gameplay change without project-owner approval.
- A green source-text test is not runtime proof; a green native compile/link is not a successful playthrough. Record remaining gaps in [verification](verification.md).

## First physical extraction

Three production translation units were extracted without changing member function bodies: `tactical/map_selection.cpp` (group selection, quick actions and group movement), `tactical/map_mission.cpp` (mission loss accounting and result requests), and `forms/strategic/level_stats.cpp` (statistics UI, rank progression and statistics persistence). The range invalidation pointers retain one process-wide storage owner in map.cpp; the existing strategic integer JSON parser is moved to one out-of-line definition with a private declaration and the shared UI margin remains a constant. Both Visual Studio project and filters register the modules. Original map provenance is retained in the extracted tactical files.

Split-line counts in this commit: map.cpp 21648 -> 20973; form_level.cpp 22600 -> 22142. No save format, difficulty or intended gameplay change. This starts phase 1 before the native build gate is green, on the draft branch only: do not merge until native compile/link and applicable regression checks pass.

## Second extraction

`tactical/map_move_range.cpp` owns the entire MoveRange worker, cache and A* search, including the tactical navigation envelope and AStarNode constructor. `forms/strategic/level_resources.cpp` owns the resource page, finite territory income and research allocation. Shared territory metadata constant and the existing list-grid helper are declared in level_internal.h, with one implementation. Member bodies and thread/lock order unchanged. Counts: map.cpp 20973 -> 20298; form_level.cpp 22142 -> 21834. The pre-extraction Windows build and missing-fixture smoke [passed](https://github.com/luboshorak/spellcross-reloaded/actions/runs/47634049379); current extracted modules require fresh native verification.

## Third extraction

`tactical/map_view_range.cpp` owns the complete view/attack range worker and LOS calculation. One shared MarkObservedUnit definition serves both visibility calculation and phase reconciliation. `forms/strategic/level_research.cpp` owns research loading, campaign unlocks, research progression, encyclopedia and their presentation; two shared path helpers retain one out-of-line implementation. Counts: map.cpp 20298 -> 18943; form_level.cpp 21834 -> 20775. No member bodies, save format, worker lock ordering or intended game mechanics changed. Native verification remains pending for the extracted modules.

## Fourth extraction

`tactical/map_reaction_fire.cpp` owns side-wide contact, initiative and reaction volleys; pointer membership remains a single shared implementation. `forms/strategic/level_hierarchy.cpp` owns hierarchy layout, drag/drop, persistence assignments, formation bonuses and commander host queries. Shared geometry constants remain identical, and a private factory creates the existing pool drop target. Counts: map.cpp 18943 -> 18748; form_level.cpp 20775 -> 18593. No intended gameplay or serialized-state changes. Full native builds passed for stages 1 and 2, and the stage 3 compile-only gate passed; full native verification for later stages is still pending.

## Fifth extraction (AI planning)

`tactical/map_ai_groups.cpp` owns group creation, membership, contact memory, strength estimates, order planning, group goals, target selection and AI movement/waypoint decisions (44 SpellMap member definitions and one private helper). Existing bodies, RNG calls and ordering preserved verbatim; StartEnemyTurn, EndEnemyTurn, EnemyTurnStep, panic execution and attack execution remain in map.cpp. Source guards follow the moved implementation; the negative legacy target-weight guard checks both files. Both native project manifests register the module. Counts: map.cpp 18748 -> 16408; form_level.cpp remains 18593. Stage 3 native Windows build passed; stage 4 corrected regression workflows passed, full Windows build was running when checked. Stage 5 native compile/link and regression execution are pending; no runtime replay or original-binary behavior changes claimed.

## Sixth extraction (strategic unit management)

`forms/strategic/level_units.cpp` owns the unit management page, recruitment, disbanding, upgrades, queued operations and cooldowns, stable unit/commander identity normalization and upgrade eligibility (33 member definitions, two local helpers/constants). Existing member bodies remain verbatim. Three existing UI helper implementations remain in form_level.cpp with shared private declarations; three geometry constants retain the same values. Source tests follow the moved definitions and localization coverage scans registered strategic translation units. Both native project manifests register the module. Counts: form_level.cpp 18593 -> 16798; map.cpp remains 16408. Stage 4 full native build and stage 5 regression workflows passed; stage 5 full native build was still running when checked. Stage 6 requires fresh regressions and full compile/link; no intended game or save changes.

## Seventh extraction (tactical rendering and strategic purchase)

- `4ff2fa5`: `tactical/map_render.cpp` — 16 member definitions (render preparation, frame rendering, gamma, camera, filters, visible tiles), 2064 lines; map.cpp 16408 -> 14438. Existing rendering bodies, buffers, locks, GPU/CPU paths and thread-local state remain verbatim. Source guards follow rendering functions and the inherited attribution notice remains registered.
- `bce6ce0`: `forms/strategic/level_buy.cpp` — 20 member definitions (unit costs, original buy rows, legacy buy/sell UI, commander offer generation and purchase/sale), 1485 lines; form_level.cpp 16798 -> 15379. Existing member bodies and random draw order remain verbatim. Five private shared helpers keep their existing implementations, with declarations in level_internal.h. Cost data loading and commander name file lookup are private to the new module. Both project manifests register both modules; localization and purchase rules retain their checks across the actual owning sources.

Stage 6 all non-native workflows passed; full native build still running at last check. Stage 7 requires fresh regression and native compile/link confirmation; no changes to intended gameplay or save layout. Combined original-file reduction since baseline: 14431 lines; 13 extracted modules.

## Eighth extraction (editor, HUD and strategic background assets)

- `f78e309`: `tactical/map_editor.cpp` (55 definitions, 1306 lines), `tactical/map_terrain_edit.cpp` (24 definitions, 2320 lines), `tactical/map_hud.cpp` (26 definitions, 915 lines). Bodies preserved; shared neighbor queries remain in map.cpp. Original provenance notices and project registrations retained; HUD guards updated. map.cpp 14438 -> 10021. Original strategy regression passed on first run.
- `forms/strategic/level_background.cpp`: composite background decoding, LZ/PAL/CLK/SSD loading, fallback screen assets and territory centroids; existing member/helper bodies preserved. One shared string helper and unchanged chrome height available in level_internal.h. The existing private border flag follows its sole writer. form_level.cpp 15379 -> 14532.

Stage 6 all workflows including native build passed. Stage 7 all non-native workflows passed; full native build still pending at last verification. Stage 8 combined regression and full compile/link pending. No intended gameplay or save-format change. Keep PR draft; no merge or approved live replay yet.

## Ninth extraction (tactical and strategic save persistence)

- `ae9e369`: tactical `map_save.cpp` (1403 lines, disk serialization v9 and backward readers, saved state snapshots, file and memory load/save). Existing serialization bodies and field ordering retained. `70d28dc` updates contact/AI persistence source guards; corrected original-strategy regression passed.
- `7fee655`: strategic `level_save.cpp` (3111 lines, 17 member definitions, original BIG_MAP.SAV import, JSON load/save and campaign transitions). All 17 member definitions verified text-identical against stage VIII. Private persistence views and their thread-local state remain together with their readers/writers. Four shared path/summary helpers and start-territory selection keep one implementation. Source guards follow the real owning files, including original campaign territory and counterattack cooldown tests. The strategic save module slightly exceeds the 3000-line guideline because persistence was moved as one reviewable, cohesive unit; separate retail import may be considered later.

Counts: map.cpp 10021 -> 8713; form_level.cpp 14532 -> 11495. Combined reduction since baseline: 24040 lines; 19 extracted modules. Stages I–VIII complete all CI, including native Windows. Stage IX requires corrected regressions and full compile/link; no intended change in format or mechanics; no actual saved-game replay verified yet.

## Tenth extraction (enemy turn execution and original strategic UI)

- `005e8dc`: `tactical/map_ai_turn.cpp` (1291 lines, ten member definitions). Enemy/panic phase transitions, action execution, Magotar stance and attacked-group contact; bodies unchanged. Existing contact reconciliation remains one shared function with internal declaration. Original strategy regression passed.
- `b96cc63`: original strategic rendering (2487 lines), input (1962 lines) and graphics helpers (802 lines); two rendering members and six input members moved as original text. One internal header holds original geometry, shared types and helper declarations; values and helper bodies retained. Legacy wx map/UI remains in form_level.cpp. Registered all sources and private header in native manifests. Six source guards required updates, preserving existing assertions.
- Stage IX compile-only checks revealed a stale global save-path forward declaration (fixed in `e53b400`) and private cumulative research flag helper missing from new persistence translation unit; shared declaration and single existing implementation restored without altering rules. Stage IX corrected Python regressions passed, full native builds still need confirmation. Stage X combined checks pending.

Counts: map.cpp 8713 -> 7515; form_level.cpp 11495 -> 6361 (split-line counts). Combined reduction since baseline: 30372 lines; 23 extracted modules. Corrected original-strategy regression passed ([run 47644877343](https://github.com/luboshorak/spellcross-reloaded/actions/runs/47644877343)). No intended gameplay or save-format change, no approved live replay. Keep draft until compile/link and applicable regression checks pass.


## Eleventh extraction (tactical tick, first batch)

Stage IX/X native compilation found unqualified shared attack-range invalidation references in two modules; fixed in `36505d6` without changing storage or behavior. `tactical/map_tick.cpp` now owns the complete `SpellMap::Tick()` definition (1741 lines, text-identical), including timing, palette/animation updates, movement, projectile/action processing, cleanup and events. Shared visibility helpers keep their existing bodies in map.cpp; the two cross-module functions use the existing private visibility header. Function-local statics, RNG, synchronization and call order are unchanged. Both native manifests and the inherited provenance allowlist register the new module. Four affected test files follow the exact Tick definition. Counts: map.cpp 7515 -> 5774; map_tick.cpp 1840; form_level.cpp remains 6361. Regression, compile/link and real replay verification pending. No intended gameplay or save-format change. Keep PR draft.


### XI.B — tactical combat commands and morale

`tactical/map_combat.cpp` owns 14 unchanged SpellMap definitions and four private morale helpers: terrain/range checks, player/AI attack initiation, morale specials, target eligibility, end-turn morale/dig effects, commander death morale and missing-target abort. All moved definitions and helpers retained verbatim; existing RNG calls and call ordering unchanged. The time-driven action state machine remains in map_tick.cpp. Both native manifests and the attribution allowlist register the new module. Four affected test files use function-scoped guards. Counts: map.cpp 5774 -> 5121; map_combat.cpp 750. Native compile/link and regression verification pending; no approved replay.


### XI.C — strategic campaign progression

`forms/strategic/level_campaign.cpp` owns 15 text-identical definitions: end-turn order, territory conquest and eligibility, mission event activation, deadlines, scripted/random counterattacks, event presentation, and chapter completion/transition. RNG, event order, persistence calls and conditions unchanged. Both native manifests register the module; seven source test files follow the owning definitions. Counts: form_level.cpp 6361 -> 5061; level_campaign.cpp 1385. Regression and native compile/link pending; no approved replay.


### XI.D — strategic battle lifecycle

`forms/strategic/level_battle.cpp` owns 11 text-identical definitions: mission-token and map-path resolution, tactical unit availability and identities, deployment roster, launch, outcome handling and survivor/loss reconciliation. No changes to mission selection, save payload, tactical launch sequence, commander progress or recovery formulas. Both native manifests register the module; six source test files follow the owning implementation. Counts: form_level.cpp 5061 -> 3875; level_battle.cpp 1273. Stage XI.A, XI.B and XI.C source regressions passed before this commit; full native builds pending at last check. Stage XI.D regression and compile/link pending; no approved replay.


## Twelfth extraction (map file lifecycle)

`tactical/map_io.cpp` owns 7 text-identical definitions: load/create/close, map validity/path, DTA and DEF export. Worker locking and file format untouched. Both native manifests and the attribution allowlist register the new module. Four affected test files follow the original definitions. Counts: map.cpp 5121 -> 3445; map_io.cpp 1773. Stage XI.D guard correction `7220e35` restores the original final-territory message assertion to its actual owner. Native compilation and regression checks pending.


### XII.B — mission objectives and event execution

Seven unchanged definitions for objectives, mission completion and scripted event execution join the existing `tactical/map_mission.cpp`. Source guards resolve the owning definitions; no changes to event ordering, spawn rules or mission accounting. Counts: map.cpp 3445 -> 2884; map_mission.cpp 768. The tactical core is now below 3000 lines. Native compilation and regression checks pending.


### XII.C — legacy strategic map

Seven existing member definitions moved unchanged to `forms/strategic/level_legacy_map.cpp` (territory selection, map mouse input, paint, activation and icons). Both native manifests register the module. form_level.cpp 3875 -> 2995; module 966. Both original monoliths now meet the 3000-line target (map.cpp 2884, form_level.cpp 2995). No intentional gameplay change. Native compile/link and actual retail replay remain gates.

## Structural outcome at stage XII.C (historical)

The two original targeted monoliths total 5,879 lines in the historical split-line convention, down from 44,248 (38,369 fewer lines, 86.7%). Counts measure relocation, not removed functionality. Stage XII.C completed their size target. The final source-regression run on b06a6a9 passed; full native link and retail replay were still acceptance gates at that stage. Subsequent application and persistence work is recorded below. See [architecture](architecture.md) for actual module ownership.

### Merge acceptance and ongoing CI policy (2026-12-06)

The project owner reports that the refactored PR works in local gameplay. The four ordinary PR workflows passed on `cbe6264`; the full Windows CI job remained in wxWidgets dependency installation. With owner approval, ordinary PRs now skip the full native link unless labeled `native-build`. Main pushes and manual runs retain the full link and negative replay smoke. Cache packages as soon as installation succeeds. The final linked CI build and formal retail replay remain open evidence, and release validation must include the linked build. No change to game code in this CI-policy commit.

## Post-merge verification (PR #260)

Merged as `ebfcaaf0003216cd4afafbd4ffb676a2f022abad`. All four ordinary main workflows passed on that exact commit, including Windows translation-unit compilation. [Full Windows build #49](https://github.com/luboshorak/spellcross-reloaded/actions/runs/47652623435) started automatically on main; last observed at wxWidgets installation, not at link. Do not mark the native gate passed until the run actually succeeds. A duplicate manual dispatch on main would supersede that run because of concurrency.

The next PR is restricted to tests/documentation: audit relocated negative source assertions, include future project-registered strategic modules, demonstrate detection of a relocated forbidden call. No production changes. Keep this verification branch separate from further extraction so the merged production source remains a stable replay candidate.

At this historical checkpoint, application and strategic persistence extraction and header dependency/interface decomposition were still outstanding. See the follow-up below for the current remaining architecture work and acceptance gates.

## Follow-up native verification and application modularization (PR #262)

- **PASS, full native link and negative replay smoke on main `42a747dc2bc0574bdd19240e4264f6c0617f3044`:** [run 47654251458](https://github.com/luboshorak/spellcross-reloaded/actions/runs/47654251458). Executable SHA-256 `99354F55DC1F4E2428CD9026554B2C33F5DE1193B7BC17123267C5173F627ACA`. Other three main workflows passed. Prior cold install took 13 min and saved binary cache; this run restored 15 packages in 3.6 s and reported total install time 1.1 s. The rejection smoke is not a successful live replay.
- `8cd87a6`: deployment and tactical overlay modules. main.cpp 9,331 -> 8,106.
- `239e2b8`: extract original BIG_MAP.SAV import and its private decoder; level_save.cpp 3,111 -> 2,380. JSON reader/writer and thread-local persistence views stay together. No schema change.
- `7163228`: application startup, resource import and settings lifecycle; main.cpp 8,106 -> 6,335. Two existing path helpers get shared private declarations with one implementation.
- `903a54c`: tactical input, canvas/HUD presentation; main.cpp 6,335 -> 4,853.
- `a4c5e0e`: mission flow, timer, debrief and cutscenes; main.cpp 4,853 -> 3,606. Three existing mission-identity helpers share declarations; cutscene flag has one storage owner.
- `7aff815`: tactical campaign save context/Continue, tutorial, deployment camera; main.cpp 3,606 -> 2,935. Existing context marker and version are preserved. Four targeted files now under 3,000 physical lines (excluding trailing empty split element). Existing definition bodies moved intact except linkage/qualification and include adaptations. No gameplay intent.

New application translation units are registered in both MSVC manifests, inherited attribution allowlist and Windows compile-only discovery. Source guards follow registered modules. PR #262 was merged as `e68042a898ca04c1f05298d8becb55995f0cd7aa`. No model/UI decoupling or header split claimed.

## Remaining architecture work (current)

Measured at `e51cf9a2706645300aea6149e210d41d6a01e013` using physical lines (no trailing empty split element):

| Implementation file | Lines | 3,000-line target |
| --- | ---: | --- |
| `map.cpp` | 2,883 | Met |
| `forms/form_level.cpp` | 2,994 | Met |
| `main.cpp` | 2,935 | Met |
| `forms/strategic/level_save.cpp` | 2,380 | Met |

- Dependency/interface decomposition of `map.h` (1,413 lines) and `forms/form_level.h` (1,099 lines): reduce coupling, move non-template implementations out of headers where useful, and measure build impact. Header line count alone is not a reason to split.
- Gradually separate model/state ownership from wxWidgets presentation and clarify application, tactical and strategic boundaries. Review source guards before further moves; preserve save contracts, ordering, RNG and gameplay. Do not split cohesive persistence solely for a numeric limit.
- Continue executable verification and fixture coverage. The owner reported four matching Original-mode replay traces (`EQUIVALENCE_MATCH_NOT_GOLDEN`) for the pre-extraction baseline `0fdc431` and candidate `e68042a`. The earlier Enhanced attempt requiring reaction fire stopped because no reaction attack started. These are owner-reported results; the full manifests have not been independently reviewed. A reviewed, non-vacuous golden oracle, broader scenario coverage and control of residual nondeterminism remain open.
- The batch tool merged in PR #263 (`e51cf9a`) supports multiple saves, persistent reports and isolated builds; validate the batch workflow on Windows and retain exact input/trace hashes. Full native link evidence on the earlier `42a747d` does not automatically certify every later commit.
