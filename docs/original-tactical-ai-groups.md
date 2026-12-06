# Tactical AI groups — current specification

**Scope:** Reloaded tactical AI after the modular extraction (PR #260).
This is a description of the current contract, not a change to the AI or a
claim of complete DOS parity. For the full chronological disassembly notes,
addresses, earlier implementation states and acceptance cases, see
[archived research and changelog](archive/original-tactical-ai-groups-history.md).
For the integration defects and end-to-end acceptance matrix T01–T19, see
[the integration audit](tactical-ai-integration-audit.md).

## Reference and evidence

English retail `SPELL/SPELCROS.EXE`, 1,632,112 bytes, SHA-256
`ff6b6554a2a8c532a2a2ed2c6d437ce63b7fc6b480efb29e9f7e14f441837623`.
DOS LE, header at file offset `0x2c80`. **All executable code locations
in this specification are physical file offsets (FO)**, not LE virtual
addresses; record-field offsets and constants are identified separately.
See [address conventions](reverse-engineering-addresses.md).
The recorded observations are static x86 disassembly evidence, not a
fresh DOS trace. EN retail is the reference for these findings; do not
assume CZ 1.06 uses identical addresses or logic. CZ 1.07 is historical only.

## Original engine: recovered rules

| Topic | EN executable evidence (FO) | Recovered rule |
| --- | --- | --- |
| Initial grouping | `0xc67e7–0xc6904`, `0xa477a` | Distance under six; certain movement modes additionally require a successful path shorter than six. Flight uses a geometric branch. |
| Group statistics | `0xc73a5–0xc7542` | Power = light + 2×armour + 2×air weapon score. Strongest company is distinct from the movement-priority leader; ties retain roster order. Speed is the minimum nominal tiles/round, including zero. |
| Strength ratio | `0xcb6ea–0xcb99f`, `0xab5b8` | Full live-company pairwise score; ordinary quadratic hit curve, fire bonus, valid score 4–100. Scale/truncate Alliance contributions by active fraction (floor 0.5); do not apply that multiplier to Other Side scores. Multiply by Other Side/Alliance count only when Other Side outnumbers Alliance. Both zero → 0; only Alliance score zero → 2. Alternate aircraft form can contribute if current form has no effect. |
| Contact memory | `0x5458f–0x54631`, `0xc6ea4–0xc6f29` | Short counter 2 and longer positional counter 10. Short-known and marked/remembered are distinct. Housekeeping is within an Alliance round-level routine. |
| Estimated Alliance power | `0xc6f39–0xc6fb3`, `0xc7063–0xc71c9` | Marked power plus unmarked count × integer mean of unmarked company power across groups. Representative is strongest marked company. This estimate does not replace the full pairwise combat ratio. |
| Attack assignment | `0xc7ccf–0xc7d6c`, `0xc83f8–0xc840c`, `0xc8982–0xc899c`, `0xc9625–0xc9655` | Validate existing target-dependent orders. Ordinary allocation skips nonzero orders; fresh attack ratio >0.8, order 2 strictly >1.2, otherwise 3. |
| Defence | `0xc8ac9–0xc8b76` | 0.5–0.8 branch contains integer RNG division that yields zero, selecting order 4 in that range. This does not prove order 5 is unused elsewhere. |
| Retreat | `0xc8bdc–0xc8d13`, `0xbc238–0xbc371` | Rank route by number of Alliance firing footprints, then length. Order 8 only for zero exposure; otherwise order 4. |
| Idle orders | `0xc8dd1–0xc910f`, `0xc9327–0xc93c4` | Route-based tactical point allocation; choose strongest known unclaimed Alliance group for order 11 subject to ratio >0.8. |
| Late battle | `0xc7dc4–0xc8316` | Multi-group override is based on largest group size ≤2, not total companies. Sole known-contact group has a separate order-14 branch independent of size; known route ranking has fallback targeting. |
| Coordinated movement | `0xbde77–0xbdf1d`, `0xbea8d–0xbebae`, `0xbf7bb–0xbf887`, `0xc35f8–0xc39b9` | Leader first; two route references at speed and floor(speed/2)+5 or +6. JOIN leader allowance is scoped; RETREAT bypasses it. Followers choose affordable routes near live leader (<5 assault, <6 JOIN/RETREAT) or second reference. |
| Reconnaissance | `0xbcbad–0xbccfd`, `0xbf022–0xbf277`, `0xcafa4–0xcb0e6` | Cycle marked groups; without a usable group, choose randomly among reachable candidates within one of maximum staggered distance, capped at 50. |
| Forms and special actions | `0x5af23`, `0xc3202`, `0xcb467`, `0xcb9ae` | Travel branches use takeoff-only predicate; combat branches use form comparison and landing-site logic. |

Unresolved original details include exact special/difficulty-dependent
matchup branches, some route-mode failure conventions, the larger sole
group's no-contact word test, follower scheduling/sort keys, full contact
update order, and assignment/execution of order 9. The absence of an
immediate order-9 store in the scanned code is negative evidence only.
See the archived evidence for exact instruction ranges and operands.

## Reloaded: current execution contract

### Phase and module ownership

The phase begins in `tactical/map_ai_turn.cpp` (`StartEnemyTurn`):
prepare AP and persistent groups, refresh contacts, plan, then schedule
a live company roster. `EnemyTurnStep` dispatches actions and
`EndEnemyTurn` completes the phase. Group planning and route selection live
in `tactical/map_ai_groups.cpp`; range search in
`tactical/map_move_range.cpp`; sight and FIRE maps in
`tactical/map_view_range.cpp`. Combat commands and morale specials are in
`tactical/map_combat.cpp`, reaction scheduling in
`tactical/map_reaction_fire.cpp`, timed movement and impact in
`tactical/map_tick.cpp`. All are member implementations of the existing
`SpellMap`, not separate simulation engines.

### Group identity, statistics and knowledge

- Normal mobile ground companies initially group only when nearby and
  connected by at most five mutually traversable neighbor steps. Use the
  same criterion for new reinforcement attachments; ignore temporary
  occupancy for this static grouping test. Air, teleport, immobile and
  special authored behavior retain the distance-based policy. Existing
  initialized groups are not rebuilt on load.
- Use the weighted weapon statistic, movement-priority leader and slowest
  nominal speed described above. The deterministic ordinary DOS matchup
  curve uses current effective attack and unentrenched defence, asymmetric
  health weighting and alternate-form contribution. The partial-knowledge
  mean is for known-group ranking, not the detailed combat quotient.
- `RefreshAIAllianceContacts` ages short (2) and long (10) memory once per
  enemy phase; real terrain-aware side-wide sight/radar refresh both.
  Incoming fire records positional information without inventing visual
  knowledge. Handoffs, completed movement and form/radar changes refresh
  observations where applicable. Conventional fire needs short knowledge or
  fresh sight and legal weapon/AP checks.
- Track Alliance cohort by runtime member IDs; reconcile greatest surviving
  overlap after split/death. A lost representative need not release a live
  cohort; a wholly lost or impossible assignment can be released.
  Remembered coordinates are navigation objectives, not fictional firing
  positions. Known allocation uses recent contact and can select a
  stronger long-memory-only marked representative.
- Preserve authored fixed defence and dormant ambush. Validate persistent
  target-dependent orders before allocating new ones. Ordinary attack
  thresholds are strict >0.8 and >1.2. The sole-group and small-group
  late-battle policies retain global fallback targeting.

### Order contract (all serialized IDs)

| ID | Name | Reloaded current behavior |
| ---: | --- | --- |
| 0 | NONE | No arbitrary solo movement; legal local fire, future planning. |
| 1 | RANDOM_MOVE | Legal affordable adjacent movement; contextual flight. |
| 2 | FREE_ATTACK | Persistent Alliance cohort; compatible target and firing position. |
| 3 | BOUND_ATTACK | Shared executor with 2; retain distinct threshold and ID. |
| 4 | STATIC_DEFENCE | Hold and fire; no relocation for landing. |
| 5 | MOBILE_DEFENCE | Approach a legal firing position; do not hold for an empty memory coordinate. |
| 6 | SCOUT | Rotate reachable marked cohorts; otherwise affordable far frontier, stable phase goal. |
| 7 | JOIN | Friendly group, actual leader arrival required to merge; scoped leader speed limit. |
| 8 | RETREAT | Stronger friendly group, safe checked path; no merge or JOIN speed cap. |
| 9 | DEEP_SCOUT | Restored assigned cohort; follow its objective, release on loss. No new allocator. |
| 10 | MOVE_TO | Authored DTA L5 point; preserve arrival/hold and shared route. |
| 11 | MOVE_ATTACK | Approach assigned cohort; transition on own cohort contact, local shots remain legal. |
| 12 | SUICIDE_DEFENCE | Fixed DEF defender; holds, even at late-battle threshold. |
| 13 | WAIT_CONTACT | Dormant until own direct contact or actual incoming attack. |
| 14 | KAMIKAZE_MOVE_ATTACK | Late-battle assault; not the diving kamikaze unit action. |

### Movement, attacks and special actions

- For normal ground JOIN, use terrain route distances and live leader
  approach; merge only within the shared 1.5-tile radius and existing
  company cap (20). Live path execution still pays real AP and respects
  occupancy. Use leader-first and sorted ordinary followers, shared
  references for JOIN and 10/11/14, and a scoped movement-only JOIN
  allowance. An eligible blocked company gets at most one deferred pass.
- Normal RETREAT uses a nominal AP-independent Alliance fire-footprint
  count (including origin) and threat-filtered A*. Select a stronger
  reachable refuge, exclude ordinary scouts; reject exposure, revalidate
  active retreats, and execute the checked affordable prefix rather than
  recomputing an unrestricted route. Hold on arrival; if no safe path,
  use the defensive fallback.
- Static defence is preferred when a legal nominal firing position exists
  or no applicable weapon can advance; retain mobile defence to avoid
  stalling short-range units. For assault and mobile defence, actual FIRE
  map/weapon eligibility is authoritative, with terrain-aware preview,
  bounded alternate advances and endpoint history to reduce loops.
- SCOUT claims are phase-local. Rotate usable marked cohorts and reset
  claims after all eligible groups are chosen; unreachable or arrived
  groups do not consume claims. With no usable marked group enumerate
  reachable tiles using actual remaining AP and the recovered staggered
  distance frontier (maximum-minus-one, at most 50 candidates).
- Legal ordinary attacks precede movement. Panic has its own synchronous
  reachable-set calculation. Travel orders 6/7/8 use takeoff-only policy;
  contextual orders 1/10/11/14 may use combat policy on local contact.
  Validate reciprocal aircraft forms (Mobile infantry and Magotar),
  reserve landing AP, and forbid landing relocation for hold orders.
  JOIN/RETREAT/WAIT_CONTACT block the offensive special-action prepass.
  Diving attacks share initialization for player/AI/reaction and require
  an exact same-tile target. Do not equate this action with order 14 or
  Predator area self-destruction.

## Deliberate departures and remaining uncertainty

| Area | Reloaded translation / limit |
| --- | --- |
| Routing and membership | Static hop tests, live AP pathfinding, 1.5-tile leader arrival, follower ordering and deferred retries are consistency safeguards, not literal DOS route modes or global cooperative path reservations. |
| Intelligence | Per-phase aging, runtime cohorts and remembered positions approximate DOS group tables. Actual unknown aggregate power and documented global fallback remain; not strict information isolation. |
| Retreat/defence | Stronger refuge guard and mobile anti-stall exception retained. Nominal threat map is refreshed before scheduling, not at every animation step. |
| Form and action policy | Order-aware gating and AP safety preserve authored behavior; no claim of exact original mid-phase order rewriting. |
| Combat evaluation | Special and difficulty-dependent random scoring branches not fully reconstructed. No change to real damage or difficulty as part of modularization. |
| Order 9 | No speculative activation rule; existing saved targets retain meaning. |

## Persistence, diagnostics and verification

`tactical/map_save.cpp` owns the tactical serializer. Current SSCV v9 adds
the unit healing-state byte; the group payload layout remains v8-compatible.
v5+ group fields and order IDs are preserved; v1–4 rebuild groups. Derived
speed is recomputed. In-memory snapshots preserve contact memory; disk loads
rebuild observations from actual sight, without the historic ledger. Runtime
cohorts, claims and phase waypoints are not new serialized fields.

With `debug_verbose = true`, retain `debug/debug.log`, the exact pre-turn
save, commit, edition, difficulty and reaction-fire mode. Rule tests
(`test_tactical_ai_group_rules.cpp`) and source guards
(`test_tactical_ai_group_wiring.py`) cover the core formulas, eligibility,
routing, contact, order IDs and persistence wiring. They do not prove full
campaign parity or performance. Native build evidence is tracked in
[regression strategy](regression-strategy.md); use the integration audit's
T01–T19 matrix and the archived A1–A11 checklist for runtime acceptance.
No new CZ/EN replay or binary analysis is claimed by this documentation rewrite.

## Changelog

- Initial reconstruction: asymmetric matchup score, group statistics, orders,
  route-based group formation and retreat, shared leader/follower references.
- PRs #237–#240 and #242: terrain-aware attack positioning, safe-route A*,
  follower retries, leader refresh and cohort identity.
- Reconnaissance follow-ups: decaying short/long contact memory, partial
  knowledge power and scout allocation.
- PR #246 integration audit: stale memory/fire objective distinction,
  shared diving attack, landing AP, fixed orders, incoming contact, panic,
  form/radar refresh and restored order 9.
- PR #260: physical source modularization and current-state documentation;
  no intended change in AI mechanics.

Full chronological research remains [archived without deletion](archive/original-tactical-ai-groups-history.md).
