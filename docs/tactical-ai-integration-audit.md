# Tactical AI — system integration audit

**Baseline:** main at `587a243f9e45372e28525c01652cef9cdd7aee4e` (merged PR #246).
**Scope:** source-level review of the tactical decision/action feedback loop,
all 15 order IDs, shared movement, combat and reaction scheduling, aircraft
forms, offensive actions, reconnaissance, casualty handling and snapshots.
**Goal:** coherent playable behavior, not an arbitrary percentage of DOS
instruction parity. This review uses the current Reloaded sources and the
previously documented retail evidence in
[original-tactical-ai-groups.md](original-tactical-ai-groups.md).
It does not claim another complete retail disassembly or successful campaign
replay.

## 1. Ownership and invariants

| Stage | Owner / main entry point | Input | Required output / invariant |
| --- | --- | --- | --- |
| Phase entry | `StartEnemyTurn` | Live companies, previous phase AP/status, persistent groups | Reset own AP only as prescribed; reconcile membership, observe contacts, plan, then freeze an execution roster. |
| Knowledge | `RefreshAIAllianceContacts`, `ObserveAIContactsFrom`, `CheckReactionFire`, `RecordEnemyIncomingAttack` | Valid living observers, terrain/radar sight, real attacks | Short knowledge and remembered location are distinct. Age only once per enemy phase. No player-fog substitution. An incoming shot records a position, not visual contact. |
| Identity | `BuildAllianceClusters`, `ReconcileAllianceTarget` | Current living Alliance components, previous cohort IDs | Preserve assignment across representative loss; select surviving overlap; do not silently substitute an unrelated target. |
| Strength | `EstimateAIGroupStrengthRatio`, `AICompanyPower`, partial-knowledge mean | Group composition and matchup data | Keep estimated group priority distinct from the original full pairwise score. These are planning values, not actual damage. |
| Orders | `PlanEnemyAIGroups`, `SetGroupOrder` | Knowledge, group strength, routes, authored behavior | Set a compatible target type and invalidate old route state. Do not lose scripted hold/ambush constraints in a generic allocator. |
| Action scheduling | `EnemyTurnStep` | Live company, current group order, real AP/status, current target | One action at a time; no reset of an unfinished action. A special action must obey the order's intended movement/engagement context. |
| Movement | `MoveEnemyToward`, `MoveEnemyToSafeRefuge`, `MoveEnemyGroupFollower`, `MoveRange` | Goal, terrain/occupancy, AP, group limits | Distinguish a remembered location from a fire objective; execute the selected affordable path prefix, never invent AP. Recheck occupancy and reaction fire in animation. |
| Weapon and special action | `SelectGroupAttackTarget`, `StartAttack_NoHUD`, `Attack`, `StartKamikazeAttack`, `TryEnemyMagotarStance`, `TryEnemyMoraleSpecialAction` | Legal target, knowledge, actual weapon and AP, reciprocal form | Same action lifecycle for the same attack type regardless of initiator. Retain AP for a planned transformation; distinguish travel from combat. |
| Reaction | `CheckReactionFire`, `ProcessReactionFire`, `Tick` | Live moving company and defending side's sight, initiative, weapon and reserve AP | Revalidate queued shots; pause/resume mover once; preserve Original/Enhanced gates. Feed actual incoming fire into contact state. |
| Feedback | `Tick`, `CleanupDeadUnits`, `InvalidateRuntimeReferencesToUnit`, `RefreshEnemyAIGroupStats` | Damage, removal, morph, movement, scripted changes | Retire references without shifting a running roster; recompute derived stats/knowledge when form or leader changes; do not run the merging planner mid-phase. |
| Snapshot / close | `Saves::Save/Load`, v8 writer/reader, `Close`, `EndEnemyTurn` | Tactical state and pending actions | Keep v8 fields compatible; copy runtime state only where supported, clear phase-only state on restart, never serialize a dead anchor as a valid target. |

## 2. Order contract matrix

All order IDs were traced from the enum through the planner, target resolver,
flight/special-action gate and executor. The table describes the reviewed
Reloaded contract, not guaranteed exact DOS behavior. Ordinary legal weapon
fire precedes movement for active orders. Panic overrides the normal order.
The special-action prepass is blocked for JOIN, RETREAT and WAIT_CONTACT.
Travel aircraft take off but do not land for combat; contextual movement
orders may use the existing observed-contact form comparator.

| ID / order | Objective and normal action | Interaction / acceptance condition |
| --- | --- | --- |
| 0 NONE | No individual movement fallback; may be assigned a group plan; local legal fire remains | No arbitrary solo pursuit from an unassigned group; next phase can allocate an objective. |
| 1 RANDOM_MOVE | Legal neighboring random step | Only actual affordable movement; contact-aware form policy. Repeated movement is bounded by AP. |
| 2 FREE_ATTACK | Persistent Alliance cohort; select compatible member and firing position | Representative loss does not discard surviving cohort. Stale remembered coordinate is navigation, not a fictional weapon envelope. |
| 3 BOUND_ATTACK | Same shared attack executor as 2 | Preserve the distinct planning threshold and order ID; no unsupported new executor distinction. |
| 4 STATIC_DEFENCE | Hold and fire | No landing-site relocation or ordinary movement. In-place form changes remain possible if legal. |
| 5 MOBILE_DEFENCE | Approach a legal firing position | Holding requires a known target at the planned position and real FIRE map; do not stop for an empty memory coordinate. |
| 6 SCOUT | Rotate remembered reachable cohorts, otherwise affordable far frontier | Preserve travel flight policy; stable phase goal, reset after leader/speed change; no synthetic extra AP. |
| 7 JOIN | Friendly group / live leader; merge in planner when eligible | Shared route and slowest-member leader budget; do not land or initiate offensive area action en route. |
| 8 RETREAT | Stronger friendly group; use checked safe approach for normal groups | No JOIN speed clamp, no combat landing, no generic offensive action; strict zero-exposure source rule retained. |
| 9 DEEP_SCOUT | Restored assigned Alliance cohort | Resolve the existing target rather than invent a random unrelated one. No new allocator or exact DOS transition claimed. |
| 10 MOVE_TO | Authored DTA L5 point | Preserve authored objective, arrival/hold and shared route; no automatic new behavior inferred after arrival. |
| 11 MOVE_ATTACK | Assigned cohort / shared approach | Only own cohort contact should transition a valid pending assault in planner; local shots remain possible. |
| 12 SUICIDE_DEFENCE | Fixed mission defender | Holds even in general late-battle allocation; no relocation disguised as a landing maneuver. |
| 13 WAIT_CONTACT | Dormant scripted ambush | Own direct contact or actual incoming attack releases it; side-wide knowledge or final-group threshold alone does not. No normal action while dormant. |
| 14 KAMIKAZE_MOVE_ATTACK | Late-battle assault against an Alliance cohort | Remains distinct from the kamikaze **unit action**. Global strategic fallback retained; special diving units still need exact same-tile target. |

## 3. Concrete defects repaired in this audit

| ID | Source-level defect / interaction | Correction | Regression scenario |
| --- | --- | --- | --- |
| I1 | An attack goal can be a remembered position while the firing-preview and hold decisions refer to a live target elsewhere. Legacy nominal-range fallback can stop before the empty coordinate, and shared attack/mobile defence can hold based on an unobserved live position. | Separate recently known, position-matching fire objectives from navigation. Investigate stale/unknown locations as movement; do not promise a shot there. Hold checks require matching knowledge as well as the actual FIRE map. | Enemy leaves its last observed tile behind a ridge; advance to the remembered area without stopping at an imaginary target envelope. Reacquire and resume normal weapon approach. |
| I2 | Player `Attack` starts the diving kamikaze action, but `StartAttack_NoHUD` used the ordinary projectile setup. The movement fallback also used a nominal firing radius even though the kamikaze FIRE map allows only the tile immediately below. | Share one diving action initializer; validate exact tile for no-HUD attack; use exact movement objective instead of generic weapon radius. Existing impact, casualty and self-destruction code stays authoritative. | Player attack, AI attack and eligible reaction from the same unit type enter the same state machine; adjacent-but-not-overhead cannot dive; impact once, attacker removed, phase resumes. |
| I3 | A requested combat landing searches using all remaining AP before checking transformation AP. A hold order can move to an alternative landing site despite its movement prohibition. | Validate special-action eligibility first; budget movement as remaining AP minus action AP and execute the chosen prefix. Do not relocate for landing under static/fixed defence. | Magotar has 30 AP, landing costs 12: only routes costing at most 18 qualify; if none, retain flight. A defender above an occupied landing tile does not leave its post merely to land. |
| I4 | Incoming contact was recorded only by the player HUD attack path, not by player reaction fire started through the scheduler. | Common contact hook after validated attack initiation. Update positional memory and attacked group only; do not attach/prune during the active enemy execution phase. Record the source even for a newly spawned unassigned victim. | Player reaction attack on an enemy group updates contact just as direct attack does; unrelated valid cohort remains assigned; no mid-phase roster rebuild. |
| I5 | The early generic late-battle branch could overwrite WAIT_CONTACT and fixed SUICIDE_DEFENCE before the ordinary mission-order guards were reached. | Protect fixed defence; release ambush for its own actual local contact, not global knowledge. This is a Reloaded integration safeguard for authored behavior, not a claim about all retail late-battle exceptions. | Isolated scripted ambush and fixed defender at the late-battle threshold remain dormant/holding until the appropriate trigger. |
| I6 | Panic movement requested an asynchronous range then immediately read shared `ap_left`, without waiting for or checking ownership. A previous selected unit's range could determine a fleeing unit's destination. | Use the synchronous AP-bounded reachable set and validate the chosen path for the fleeing company itself. Preserve prior farthest-from-nearest-opponent and occupancy rules. | Two companies with different movement/remaining AP; panic must use its own legal tiles regardless of the previous HUD selection. |
| I7 | A form change can alter movement speed and sight without changing tile. The observation cache and phase scout reference could remain derived from the previous form/leader. | Refresh group stats and observations when enemy air/form/radar animation finishes; invalidate cached scout preparation when derived leader or speed changes. | Magotar/Mobile infantry transforms in place; group speed/leader and sight reflect final form before next action, not the previous coordinate-only cache. |
| I8 | Order 9 was validated as target-dependent but the goal resolver discarded that target and picked a random map coordinate. | A restored order 9 follows its existing cohort's planned position. No new order-9 assignment or speculative combat transition. | Load an assigned DEEP_SCOUT order and confirm it follows that objective; on target loss use the existing lifecycle release. |

These are source-confirmed contradictions or missing guards. Their concrete
gameplay manifestations and full absence of regressions still require runtime
evidence. The fixes deliberately reuse current mechanics, not add new scoring
heuristics or change damage, difficulty, save layout, order numbers or AP
allowances.

## 4. Explicit boundaries and remaining integration risks

The following were reviewed but are **not** represented as completed fixes:

- **Information policy:** original-inspired strategic unknown-target fallback,
  cohort topology built from current living units, full pairwise ratios and
  short-memory firing behavior remain deliberate. This is not a strict
  personal fog-of-war simulation. Once-per-phase decay remains a timing
  approximation; the long memory ledger is retained in in-memory snapshots,
  not encoded in disk v8. A disk reload can therefore forget prior contact.
- **Order transitions:** normal replanning occurs at phase boundaries; local
  target loss, actual incoming fire and ordinary legal fire are handled during
  execution. A general mid-phase merging planner would invalidate the roster.
  An ambush can wake on incoming fire immediately; newly discovered direct
  sight is otherwise normally evaluated by its next planning pass. Exact
  DEEP_SCOUT allocation and some 2/3/9/10 transitions remain unresolved. Do
  not invent transitions purely for completeness.
- **Special actions:** reciprocal takeoff/landing, travel/combat policy,
  status/AP and ordinary special-action eligibility were reviewed. Radar,
  turret/fortress transformations, teleport movement, paralysis, freezing,
  morale/fear, Breorn scream and Predator self-destruct remain on their
  existing paths. Area-action target eligibility is not automatically
  identical to weapon visibility; no speculative blanket restriction was
  added. Confirm each action's target, animation, AP, area effect and cleanup
  in a real scenario. Distinguish a Predator area self-destruct, a kamikaze
  aircraft dive and order 14.
- **Movement:** normal retreat still uses the nominal, strict zero-exposure
  footprint (including origin). A company already under that footprint may
  have no safe retreat under the recovered rule; this is not evidence that
  extra AP or an unsafe route should be granted. Path exposure is refreshed
  before scheduling, not every animated step. Shared followers/anti-loop
  and deferred retry are scoped safeguards, not global multi-agent path
  reservations. Validate slow/fast groups and occupied bridges in gameplay.
- **Reinforcements and removal:** phase roster is a snapshot; newly created
  unassigned companies normally join the next planning phase. Removed slots
  are nulled, and live IDs/status are rechecked. Event-driven side/type
  changes and unusual creation/removal timing remain valuable stress tests.
- **Verification:** previous CI passed native helper tests and many source
  guards, and the Windows menu workflow compiles selected actual tactical
  source translation units. It is not a complete linked game build or a
  campaign replay. The corrected #246 PR workflow had a cancelled fullscreen
  run after the narrowing fix; require a fresh successful Windows job on
  this change rather than assuming it passed. No original/runtime parity
  or measured coverage percentage is claimed.

## 5. Acceptance protocol

Use deterministic starting saves where possible. Record commit hash, language,
mission, difficulty, Original/Enhanced reaction mode, exact pre-turn save and
`debug/debug.log` with `debug_verbose = true`. Compare the expected order,
actions, AP, visibility, outcome and phase termination — not merely win/loss.
Compare with original retail where relevant, without assuming identical RNG.
For each case, mark **PASS / FAIL / BLOCKED / NOT RUN** only after observation.

| Case | Setup / perturbation | Expected observable result |
| --- | --- | --- |
| T01 | Ordinary assault, representative killed while group survives | Same cohort, new valid representative, no unrelated target substitution. |
| T02 | Alliance split/merge and representative movement behind LOS obstruction | Identity reconciles on supported cadence; no false firing hold on stale memory; legitimate reacquisition. |
| T03 | Two scouts, two remembered reachable cohorts, then no contacts | Rotation, valid frontier within AP, stable phase objective; no impossible crossing. |
| T04 | Static/mobile defender with ridge, slope, indirect dead zone | Static holds; mobile uses actual legal firing location; no imaginary target range. |
| T05 | Mixed-speed JOIN and bridge blocked, then opened | Leader and follower limits, one deferred pass where eligible, no extra AP. |
| T06 | Weak group, safe detour versus exposed shortcut; then no safe path | Checked safe prefix only, no unsafe recomputation or arbitrary retreat AP. |
| T07 | Magotar and Mobile infantry on RETREAT/JOIN/SCOUT | Takeoff if eligible, never combat land during pure travel, order remains consistent. |
| T08 | Engaged aircraft, occupied landing tile, too little AP; repeat with affordable alternate site | No unaffordable approach; affordable movement leaves landing AP; no landing/launch oscillation. |
| T09 | Air-capable static/fixed defender and blocked landing tile | No landing relocation; legal in-place action only. |
| T10 | Same unit performs diving attack in player, AI and reaction contexts where legal | Same state sequence, exact tile target, one impact, self-removal, no stuck selection/phase. |
| T11 | Late-battle scripted ambush and tough defence, remote group sees Alliance | Dormant ambush unaffected until own trigger; fixed defender holds. |
| T12 | Player reaction fire on moving enemy, unrelated assigned attack | Contact hook fires; preserve valid cohort; no roster invalidation. |
| T13 | Panic immediately after selection of differently mobile company | Own AP-bounded reachable set; no stale HUD data, no out-of-range path. |
| T14 | Morale/fear/paralysis/freezing/scream and Predator blast | Correct eligibility, no special action on prohibited orders, exact AP/effects, casualty handling and next action. |
| T15 | Radar spotting, shared artillery, radar/form change without relocation | Correct side-wide sight, knowledge refresh and ordinary firing conditions; unchanged player fog. |
| T16 | Scripted death, reinforcement, objective event mid-animation | No dangling unit/selection references; next-phase membership, target lifecycle, mission event completes. |
| T17 | Existing v8 disk save, in-memory rewind, save after representative death or lost contact | Legacy loads, valid anchor restoration, documented memory difference; no cross-mission transient state. |
| T18 | Legacy targeted DEEP_SCOUT order | Assigned cohort objective respected; loss releases safely; no invented order assignment. |
| T19 | Large late-game mixed groups and repeated end-turn sequence | Every phase finishes, no busy-unit deadlock, actual AP only; record three comparable phase timings before/after. |

### Exit criteria

1. Native C++ rule tests and wiring guards pass; Windows tactical compilation
   and menu harness pass. Build/link the actual game separately.
2. Run T01–T19 or record explicitly which scenarios cannot be reproduced.
   Prioritize I1–I8 and previously reported Magotar behavior.
3. No new repeatable deadlock, crash, impossible action, wrong faction,
   unexplained AP gain or broken authored mission objective.
4. Save/restore and original-compatible behavior verified for the exercised
   campaign cases. Performance changes evaluated on the same hardware/save.
5. Remaining discrepancies have a concrete failing scenario and evidence;
   only then decide whether an additional code change is warranted.

This audit intentionally stops chasing the last few theoretical percentages.
A working, coherent end-to-end loop and repeatable gameplay evidence are the
next acceptance standard.
