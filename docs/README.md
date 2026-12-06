# Spellcross Reloaded — developer documentation

This is the entry point for developers and researchers working on the **current source tree**, not a substitute for the retail game manual. The initial survey was on **2026-11-05** at `main` commit `d3f478ca`; the source ownership and current AI specification were updated for the modular PR #260 on 2026-12-06. Paths in these pages are relative to the repository root; for readability, references written as `source/...`, `forms/...` or `tests/...` **inside a game module discussion** abbreviate `spellcross-remaster-main/source/...`, `spellcross-remaster-main/source/forms/...` and `spellcross-remaster-main/tests/...` respectively. For historical/original-game behavior, see [evidence and verification](verification.md) before treating a reconstruction as definitive.

## Recommended reading order

1. [Overview and glossary](overview.md) — what the repository contains and basic vocabulary.
2. [Architecture](architecture.md) — entry point, runtime ownership, modules and strategic/tactical data flow.
3. [Coordinate systems](coordinates.md) — staggered map tiles, render pixels, UI pixels, scaling and picking.
4. [Rendering and composition](rendering.md) — exact tactical draw sequence, strategic native graphics and caches.
5. [Lifecycle, state and input](lifecycle.md) — timers, mission transitions, AI, worker threads and cutscenes.
6. [Files, assets and persistence](data-formats.md) — retail archives, definitions, localization, saves and cache.
7. [Build and run](build-and-run.md) — Windows prerequisites, local development and release packaging.
8. [Extending the codebase](extending.md) — safe feature/asset/mission changes and regression tests.
9. [Debugging and troubleshooting](debugging.md) — diagnostics, test commands and reported failure modes.
10. [Conventions and engineering decisions](conventions.md) — invariants and compatibility.
11. [Research utilities](tools.md) — Consolidated legacy research toolbox, dependencies and usage.
12. [Repository structure and migration audit](repository-layout.md) — current layout, path dependencies and a safe cleanup sequence.
13. [Needs verification](verification.md) — **centralized list of remaining uncertainties**.

## Engineering work in progress

- [Modular engine roadmap](refactoring-roadmap.md) — staged translation-unit migration and build gates.
- [Regression evidence and headless harness](regression-strategy.md) — test evidence levels, deterministic replay and golden fixture policy.

## Focused specifications and evidence

- [Original tactical AI groups](original-tactical-ai-groups.md) — current original/Reloaded contract, intentional differences and linked chronological research.
- [Tactical reaction fire and initiative (issue #188)](issue-188-tactical-reaction-fire.md) — movement-time trigger, initiative probability, candidate priority, and why artillery rarely reacts while Commando often fires first.
- [Commander casualty information](commander-death-notifications.md) — original language tokens, queueing and save behavior.
- [Original tactical healing (#250)](issue-250-tactical-healing.md) — executable evidence, phase lifetime, save compatibility and test boundaries.
- [Health indicators, unit activity icons and slope firing](restoration-health-status-terrain.md) — measured native geometry and original executable evidence.
- [Runtime crash diagnostics](runtime-crash-diagnostics.md) — bounded rotating `debug.log` and incident collection.
- [Historical strategic regression plans](archive/README.md) — issues #51–#54, #57 and hidden enemy movement. Some plans record the status of an **older branch**; they are evidence/checklists, not present-tense main-branch status.
- [Game UI localization guide](../spellcross-remaster-main/locales/README.md).
- [Packaging and release guide](../packaging/README.md), [restoration principles](../packaging/restoration-development-principles.md), and [historical release notes](../packaging/releases/).

## Licensing and contributions

See [licensing scope](legal/LICENSING.md), [authors](legal/AUTHORS.md), [attribution notice](legal/NOTICE.md), [third-party notices](legal/THIRD_PARTY_NOTICES.md), [dated changes](legal/CHANGES.md) and [contributing](../.github/CONTRIBUTING.md).

## Scope and evidence rules

Use [reverse-engineering address conventions](reverse-engineering-addresses.md) for executable offsets, mapped LE addresses and record fields. EN retail and CZ 1.06 are reference editions; CZ 1.07 is historical only.

The **shipping game** is compiled from `spellcross-remaster-main/source/spellcross_map_editor.vcxproj`; despite the historic project filename its x64 output is `Spellcross.exe`. The **standalone editor** is a separate pinned submodule in `external/map-editor`. The [Asset Converter](https://github.com/luboshorak/spellcross-asset-converter) is pinned in `external/asset-converter`. Code under `spellcross-legacy-tools/` is archived research tooling, not part of the game build.

Each guide names source files and functions so it can be updated alongside code. A current implementation, an original-game observation and a proposed improvement are three different kinds of evidence. The pages here are **static source review**, not a Windows build, DOS trace, full campaign replay or proof that every archived note is still accurate.

Start at [overview](overview.md). Report gaps in [verification](verification.md) rather than making undocumented assumptions.
