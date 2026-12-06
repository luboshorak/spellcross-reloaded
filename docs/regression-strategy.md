# Regression evidence and headless tactical harness

Status: design and fixture discovery; no headless engine replay has been executed.

## Evidence levels

| Level | What it proves | Examples at baseline |
| --- | --- | --- |
| L0 — source structure | Presence/order of text, source wiring or required paths; not executable behavior | test_tactical_ai_group_wiring.py, test_worker_thread_safety.py, test_tactical_reaction_fire_integration.py |
| L1 — executable rule test | Outcomes for compiled functions on controlled inputs; not the production caller or full tick | test_tactical_reaction_fire_rules.cpp, test_tactical_ai_group_rules.cpp |
| L2 — native compile/link | Shipping game project compiles and resolves symbols with actual MSVC/wxWidgets dependencies | new windows-game-build.yml; first successful run still pending |
| L3 — engine integration | Real SpellMap/MapUnit code loads or constructs state, applies actions, runs ticks and checks actual resulting state | planned headless harness |
| L4 — retail/runtime acceptance | Game, assets, UI, audio, saves and real user workflow together | manual or automated Windows replay using licensed CZ 1.06 / EN retail data |

Retain L0 as a guardrail, especially during source moves. Promote high-value incidents to L3 instead of deleting checks. Never count multiple assertions over one source snippet as multiple successful gameplay scenarios.

## First golden incidents

[Issue #197 — Divac1](https://github.com/luboshorak/spellcross-reloaded/issues/197), version 0.9.7.1, English ISO. The issue includes strategic [slot_08.json](https://github.com/user-attachments/files/35266291/slot_08.json); the comments additionally contain tactical [test.zip](https://github.com/user-attachments/files/35276490/test.zip) (already occupied territory) and [mapa 03_05B.zip](https://github.com/user-attachments/files/35276749/mapa.03_05B.zip) (unoccupied territory). The report describes enemies approaching with no reaction fire despite available attacks. Attachments have not been downloaded, inspected or replayed in this preparation.

| Scenario | Fixture / action | Behavioral oracle |
| --- | --- | --- |
| RF197-A | Occupied territory tactical save; run the opposing turn | Eligible first contact, initiative and candidate handling agree with the approved rule; actual attack queue/execution, AP and casualties match expected outcome for a validated seed. |
| RF197-B | M03_05B tactical save; run opposing turn | Same oracle; no false guarantee that every defender must fire. Test original and enhanced modes independently. |
| RF-negative | Synthetic minimal tactical scenario | No shots for no AP, invalid target, blocked firing line or already-visible contact under the applicable mode. |
| Save round trip | Sanitized RF197 or synthetic state | Semantic snapshot survives load/save/reload, including objectives, unit IDs, positions, AP and reaction mode; no version bump. |
| Move/heal | Minimal controlled scenarios for #250/#251 | Actual movement AP, position, health and phase transitions; assert negative paths. |
| Worker lifecycle | Repeated load, step, drain, unload | Bounded completion, no stale references or hangs; exercise actual workers separately from synchronous deterministic replay. |

Goldens must be checked against approved behavior and relevant original evidence; do not bless a current buggy output. For probabilistic rules use explicit deterministic rolls, meaningful positive/negative seeds and later a separate distribution test.

## Harness implementation contract

1. Start on Windows using the shipping compiler and shared production objects. No MainFrame rendering, audio device, dialogs, game timer or user config side effects. Provide explicit resource/session initialization and controlled no-op presentation adapters only; do not reimplement tactical rules in a test mock. If wx initialization is required initially, keep it without visible windows and document the limitation.
2. Load an actual tactical save through SpellMap::LoadGameStateFromFile (and necessary resource/map setup) or build minimal synthetic state using production constructors. Use temporary isolated save paths and read-only retail assets.
3. Introduce injectable RNG at the existing tactical call sites. Baseline map.cpp uses rand for reaction initiative (two rolls around L13168), AI/scouting and cosmetic animation/sound, spell_units.cpp also consumes rand and StrategicLevelFrame seeds global rand from time. First preserve production legacy RNG and exact consumption order via a default adapter; use explicitly seeded or scripted implementation only in harness. Avoid silently switching production PRNG or sharing uncontrolled presentation draws. Audit all transitive RNG sources, save/load behavior, timers, unordered iteration and worker ordering before claiming deterministic replay.
4. Drive real commands and SpellMap::Tick/EnemyTurnStep; use explicit bounded tick/turn budgets, deterministic worker completion and a separate real-thread integration test. Timeout, deadlock, unexpected event or load failure is a failure, never a pass or silent skip.
5. Produce stable semantic snapshots (sorted by persistent/tactical ID as appropriate): turn/phase, unit positions, AP, HP, alive, contact, objectives, reaction candidates/rolls, queued/executed attacks and relevant AI state. Compare structured fields and print first divergence; do not hash memory, pointers, timestamps or unordered container traversal.
6. Replay same input/seed twice and assert identical snapshots/traces. Validate at least one failing mutation (e.g. suppress reaction queue) to demonstrate that RF197 catches the reported fault.
7. Eventually expose portable engine targets if dependency boundaries support it. Do not create a parallel simulator that tests itself rather than Reloaded.

## Fixture policy

Keep small synthetic fixtures in the repository after review. User-provided saves require inspection for paths, names and embedded assets, permission/provenance and a SHA-256 manifest. Do not commit commercial retail archives or raw incident attachments until rights and contents are checked. Store fixture version, edition, map token, origin, required asset fingerprints, sanitization, seed, action script and validated oracle together. Missing retail data must report NOT RUN explicitly in an optional local integration lane; required synthetic scenarios must never skip. A skipped fixture does not establish parity or close an issue.

The native build job does not run the game, build the standalone editor, validate packaging or prove these harness scenarios. Update [verification](verification.md) with actual run evidence rather than changing status based on plans.

## Incremental implementation

The production `tactical_rng.cpp` adapter now owns the two reaction-initiative rolls, preserving default CRT rand/modulo order. Its thread-local `ScopedSeed` is a test-only seam; the C++ test compares the legacy sequence, a standardized seeded sequence and nested scope restoration. This is L1, not a headless replay. Other tactical draws, clocks and worker sequencing remain uncontrolled.

`tests/source_scope.py` resolves a single definition from registered map.cpp / tactical/map_*.cpp units. The first reaction-fire wiring guards use it; remaining guards are not yet module-aware. The helper is deliberately limited to the existing top-level brace convention, fails on missing/duplicate definitions and does not search arbitrary unregistered files. These checks remain L0.
