# Regression evidence and headless tactical harness

Status: design and fixture discovery; no headless engine replay has been executed.

## Evidence levels

| Level | What it proves | Examples at baseline |
| --- | --- | --- |
| L0 — source structure | Presence/order of text, source wiring or required paths; not executable behavior | test_tactical_ai_group_wiring.py, test_worker_thread_safety.py, test_tactical_reaction_fire_integration.py |
| L1 — executable rule test | Outcomes for compiled functions on controlled inputs; not the production caller or full tick | test_tactical_reaction_fire_rules.cpp, test_tactical_ai_group_rules.cpp |
| L2 — native compile/link | Shipping game project compiles and resolves symbols with actual MSVC/wxWidgets dependencies | windows-game-build.yml; [baseline native link/smoke passed](https://github.com/luboshorak/spellcross-reloaded/actions/runs/47634049379); final code still requires full linked CI evidence before release |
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

`tests/source_scope.py` resolves a single definition from registered map.cpp / tactical/map_*.cpp units. Tactical and strategic guards use registered module paths. The helper counts nested structural braces while ignoring comments and literals, fails on missing/duplicate definitions and does not search arbitrary unregistered files. It is not a full C++ parser. These checks remain L0.

### Experimental native replay entry point

A first production-engine runner is now registered in the shipping project (`tactical_replay.cpp`). It is opt-in via `Spellcross.exe --tactical-replay SAVE DATA CD AUX NEW_SCRATCH SEED MAX_TICKS original|enhanced`. It bypasses normal configuration, update checks, MainFrame, and game timers. It initializes real SpellData with silent samples/music, loads the real tactical save, issues the same end-turn command as the HUD and advances SpellMap::Tick until the round returns to idle, the mission ends, or the tick budget fails. Non-interactive messages are acknowledged without a window; interactive callbacks fail instead of guessing player input. Random ambient sound scheduling is disabled only for replay. The report contains sorted live company state, objective flags, reaction queue and actual reaction attacks started, not source-code text.

On Windows, with legal extracted retail DATA/CD directories and the Reloaded auxiliary data folder, invoke the launcher (from repository root):

```powershell
python spellcross-remaster-main/tests/run_tactical_replay.py `
  spellcross-remaster-main/builds/x64/Release/Spellcross.exe `
  C:/fixtures/RF197.scsave C:/retail/DATA C:/retail/CD `
  spellcross-remaster-main/data C:/fixtures/run-197-a --seed 197 --mode enhanced
```

The scratch directory must not exist; its parent must exist. Each invocation launches a fresh process with a wall-clock timeout. Keep the report and diagnostics in scratch; no oracle is written automatically. Repeat with a different scratch path and use `--expected` only with a reviewed trace. A capture without an expected trace is explicitly NOT a golden pass.

**Limitations:** earlier native build and missing-fixture rejection passed; the first live replay of this runner is pending. It is a Windows/wx-initialized diagnostic mode, not a fully platform-independent engine target. The fresh process resets function-static tick dividers, and the runner seeds the CRT stream plus the reaction seam, but independent time-seeded random distributions in other.cpp, real range workers and any remaining presentation-dependent state are not yet controlled. No deterministic replay claim, golden approval, or RF197 pass is made. The counter measures attacks STARTED, not completed; later oracles must establish actual damage/AP and completion, including non-vacuous positive and negative scenarios.

### Native build findings

[Run 47632491537](https://github.com/luboshorak/spellcross-reloaded/actions/runs/47632491537), commit `5c00be68`, successfully installed wxWidgets 3.3.3 through vcpkg and compiled the game, but the linker reported 2,006 unresolved wxWidgets imports (LNK2001/LNK1120). The initial workflow supplied wx headers and library search paths without explicitly enabling vcpkg's MSBuild integration. The workflow now installs the integration, enables autolink for x64-windows and checks that import libraries exist. This was the initial failed-link investigation; the fix was subsequently verified by the successful build below.

After linking, a new asset-free smoke check launches the real executable with a deliberately missing tactical fixture, requires exit code 1 and the expected diagnostic report, and rejects a timeout or false successful result. This checks the native replay entry and failure path only; it is not a successful tactical simulation.

The first extraction also makes strategic source guards module-aware. Rank-promotion assertions and tactical cursor assertions resolve individual project-registered definitions rather than widening their scope when neighboring methods move. New checks require unique definitions in registered modules. These are L0 safeguards, not replacement runtime evidence.

The second extraction scopes movement worker/cache/navigation and AI path-search guards to their registered definitions; the resource module also has unique-definition checks. Native build and missing-fixture startup smoke passed at 0fdc431 before extraction. No successful retail replay is implied.

Visibility-worker and research-unlock guards now check specific project-registered definitions, including contact discovery count and firing-line preview. These remain source guards, not gameplay execution evidence.

The Windows fullscreen regression compile-only gate now discovers extracted tactical/strategic translation units and the RNG/replay modules from the native MSBuild project. Each is compiled independently; this is additional compilation evidence, not a substitute for the complete native link or a gameplay replay.

Stage 4 scopes reaction and enemy-turn guards, hierarchy restoration, labels, and formation bonus checks to individual registered definitions. The hierarchy source extraction does not establish a successful behavioral replay. Stages 1 and 2 have successful full native build/link and negative replay startup smoke evidence.

### Full native CI scheduling

Ordinary PRs retain automatic source/rule and Windows translation-unit/fullscreen checks. The full game link is opt-in with the `native-build` PR label; it runs automatically on main pushes and can be dispatched manually. A skipped job is not L2 evidence. The owner-reported local gameplay of PR #260 is recorded separately from repeatable CI and retail replay. The full native workflow remains the release-validation gate.

### Post-refactor comparison protocol

Use a pre-extraction executable with the same replay entry point (the documented successful pre-extraction native run at `0fdc431` is a candidate; verify the exact executable and harness version), and the merged `ebfcaaf` executable. Build both with the same toolchain and resource settings. Preserve the exact tactical save and hashes of executable, save and retail/auxiliary inputs privately; do not publish licensed files or incident saves without review. Run each executable twice with the same seed/mode, always in a new scratch directory. First compare baseline A to baseline B via `--expected A/replay.txt`; then compare candidate A and candidate B to the reviewed baseline A trace using the same argument. A successful self-repeat is repeatability, not an independent golden oracle. A trace mismatch must be investigated (tick scheduling, RNG, state or behavior), not normalized away or automatically accepted. Choose a scenario with actual relevant actions, e.g. RF197 with a confirmed positive reaction and observed AP/damage/phase completion. Check the original rules and approve the baseline trace before calling it a golden. Record both hashes, seed, mode, trace comparison and outcome. Missing fixture, timeout, nondeterminism, or no relevant action means NOT RUN/BLOCKED/FAIL, never PASS. The Windows build's missing-fixture rejection is not this comparison.

### Native main acceptance and private replay comparison

Full native Windows Release x64 compile/link and missing-fixture rejection passed on main `42a747dc2bc0574bdd19240e4264f6c0617f3044` ([run 47654251458](https://github.com/luboshorak/spellcross-reloaded/actions/runs/47654251458)); all other main checks passed. The pre-extraction baseline `0fdc4311c08695789ecd7ac237dfa92da606b81e` has byte-identical tracked tactical_replay.cpp, tactical_replay.h and run_tactical_replay.py to that main commit. Build both with the same MSVC/wxWidgets toolchain and retain the app-local DLLs. A newer candidate can be tested after its native link passes.

From a Windows checkout, supply the two built executables and a real idle tactical save, with licensed resources and a new scratch directory outside input directories:

```powershell
python spellcross-remaster-main/tests/compare_tactical_replays.py `
  C:/baseline/Spellcross.exe C:/candidate/Spellcross.exe `
  C:/fixtures/RF197.scsave C:/retail/DATA C:/retail/CD `
  C:/retail/aux C:/fixtures/comparison-197 `
  --baseline-commit 0fdc4311c08695789ecd7ac237dfa92da606b81e `
  --candidate-commit 42a747dc2bc0574bdd19240e4264f6c0617f3044 `
  --seed 197 --mode enhanced --require-reaction
```

The comparison invokes the existing runner in four fresh processes, requires completed nonempty traces, exact line equality (no tick normalization), and a positive reaction-start delta when requested. It records SHA-256 of both binaries, app-local DLLs, save and resource inputs, seed, mode and reports in private comparison.json. Without an independently reviewed --expected trace it reports EQUIVALENCE_MATCH_NOT_GOLDEN, even if all four runs agree. After reviewing behavior against approved original rules, pass the approved trace via --expected in a new scratch directory to require GOLDEN_MATCH. The reaction-start counter alone is not proof of completed damage; review actual AP/health/phase results. Unit tests cover acceptance guards with synthetic report lines only. No live replay has been executed by this change; do not commit licensed assets or personal saves.

## Reviewed scenario GR-001 (2026-12-06)

[Enhanced Reaction Fire & Unit Death Transformation](../spellcross-remaster-main/tests/fixtures/golden/GR-001/README.md): the maintainer reviewed the scenario and requested retaining the trace. Four matching Enhanced traces on `0fdc431` and `28f6b75`, seed 197, six reaction attacks started, round completed at tick 565. The reference and original comparison fingerprints are checked in; the exact raw save remains a private local input pending redistribution review. The captured status remains `EQUIVALENCE_MATCH_NOT_GOLDEN`; a fresh run with the reviewed oracle is still required. This does not establish exact original damage parity or Original-mode behavior.
