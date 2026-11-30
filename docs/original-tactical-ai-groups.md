# Original tactical AI groups

First-pass Reloaded baseline: `025f18aeb5da31318c223f21b20e0486caa7c989`.
The reachability follow-up starts from the merged first pass at `1e833d3`.
DOS evidence: supplied English retail `SPELL/SPELCROS.EXE`, 1,632,112 bytes,
SHA-256 `ff6b6554a2a8c532a2a2ed2c6d437ce63b7fc6b480efb29e9f7e14f441837623`.
The executable is DOS LE (LE header at file offset `0x2c80`), not plain MZ.
The findings below come from static 32-bit x86 disassembly of the original bytes
and the LE page mapping, not from a campaign replay. All hex locations below
are **file offsets**, unless identified as object-relative operands. In the
observed ranges, code object offsets map from `0x3ec00`, data object offsets
from `0x116c00`. Neither the binary nor its resources are in this change.

## What the executable confirms

- **Numbers do matter, asymmetrically.** The roster updates at `0xc6f22`
  and `0xc723f` count companies in the two group tables. The evaluator
  starting at `0xcb6ea` reads those word fields at `0xcb706` and
  `0xcb716`. It uses a multiplier of 1 unless Other Side outnumbers its
  opponent and the opponent has a nonzero count, in which case it divides
  the Other Side count by the opponent's count (`0xcb720–0xcb744`).
  It multiplies the normal nonzero-denominator combat quotient by this
  value at `0xcb979–0xcb984`. The full per-matchup DOS scoring is **not**
  reproduced here.
- **Group speed is in tiles per round.** The diagnostic label at
  `0x11ae1c` names that unit. `0xc7452–0xc7489` divides two per-company
  bytes, or yields zero for a zero movement divisor. `0xc7490–0xc749e`
  takes the minimum and `0xc74c8` stores it. The diagnostic also reports
  group strength, strongest company and leader separately.
- **Static vs. mobile defence has an RNG call, but this branch is not
  effectively random in this executable.** `0xc8ac9–0xc8b18` tests the
  range 0.5 through 0.8. `0xc8b29` calls the bounded RNG at `0x861dc`
  with 29; the RNG returns a remainder (0–28). The signed integer division
  by 100 at `0xc8b3d` therefore produces zero, before adding 0.5
  (constant at `0x11b144`). Over that positive range, the subsequent
  comparison sends `0.5 / ratio <= 1` to order 4 at `0xc8b76`;
  the other successor writes order 5 at `0xc8b67`. This is a property
  of this branch and build, not proof that order 5 is dead everywhere
  or that the Czech executable behaves identically. Reloaded retains
  its existing anti-stall behaviour instead of adding a random coin flip
  or forcing short-range troops to sit out of range.
- **Attacks and scouting are distinct order IDs.** Both free and bound
  attack diagnostics read a target group. `0xc9625–0xc9655` uses the
  evaluator and writes 2 if its value exceeds a stored double 1.2
  (at `0x11b168`), otherwise 3. Ordinary scouting's diagnostic has
  no numbered target argument, while deep scouting's prints a group
  number (`0xc7849` versus `0xc78b8–0xc78e8`). These observations
  do not establish the full movement, firing or retargeting rules.
  The separate execution dispatches confirm that 2 and 3 both enter
  `0xbe0af` and `0xc0fea`, respectively (branches at `0xbcb6d–0xbcb7f`
  and `0xbee48–0xbee5a`). A difference inside a downstream helper is not
  ruled out. Order 6 enters dedicated paths at `0xbcbad` and `0xbee78`;
  order 9 instead takes the shared defaults at `0xbecba` and `0xc3c0e`.
  That second default can update a group target and assign order 3
  (`0xc3ccc–0xc3cda`). Order 9 also shares the target-loss checks with
  2/3 (`0xc7ce3–0xc7d43`, `0xc952d–0xc958d`). Reloaded does not assign
  9 in its current planner; its legacy handling remains for restored orders
  until the original fallback is understood well enough to change it.
- **Grouping can require a route, not just proximity.** The startup code
  rejects geometric distance 6 or greater at `0xc67e7–0xc67f6`, then
  takes a mode-dependent branch. Several modes call `0xa477a`, which
  passes the two companies' tile coordinates into a path search and
  counts predecessor links on success, returning `-1` on failure
  (`0xa482b–0xa4867`). `0xc68f8–0xc6904` rejects `-1` or a
  resulting length of at least 6. The movement bits are masked with
  `0x0e` at `0xc67af–0xc67b5`; mode `0x04` uses the geometric
  result instead (`0xc682f–0xc6862`). These are startup observations, not evidence that
  the later JOIN planner uses the same tests.
- **RETREAT selects a route, not a straight-line destination.** In the
  weak-group branch `0xc8bdc–0xc8c33`, DOS skips the source group and
  groups on order 6, calls the route routine at `0xa4874` and rejects
  nonpositive results. It sums a per-tile bit count along the route
  (`0xc8c43–0xc8c75`, helper `0xc9efa–0xc9f82`); the lowest sum wins,
  with route length breaking ties (`0xc8c92–0xc8ca8`). Only a selected
  route with a zero sum leads to order 8 (`0xc8cc4–0xc8cef`); the alternative
  writes order 4 at `0xc8d13`. The bit count is evidence of a route scoring
  term, not a verified full model of threats along the route.
- **One idle consolidation branch also ranks routes.** It calls
  `0xa4874` at `0xc9ab3`, stores the result in the pair at `0xc9ac4`,
  sorts the pairs and can write reciprocal JOIN orders at `0xc9bb4` and
  `0xc9bd8`. The separate branch starting at `0xc98de` handles a different
  grouping case; this evidence does not establish one JOIN policy for all
  states. This evidence is the basis for the scoped dynamic JOIN follow-up below.

The original diagnostic dispatch at `0xc7760–0xc7783` reads a 16-bit
order and uses the table at `0xc7673` for IDs 1–14; 0 falls through to the
default reporter. The labels and their Reloaded handling are:

| ID | Reloaded order | Current handling |
|---:|---|---|
| 0 | `NONE` | No movement until planned; legal in-range fire remains possible. |
| 1 | `RANDOM_MOVE` | Tries a random adjacent move. |
| 2 | `FREE_ATTACK` | Aggressive ratio band; shares execution with 3, 11, 14. |
| 3 | `BOUND_ATTACK` | Lower aggressive ratio band; same executor as 2. |
| 4 | `STATIC_DEFENCE` | Holds position and may fire. |
| 5 | `MOBILE_DEFENCE` | Approaches to weapon range. |
| 6 | `SCOUT` | Exploratory destination; patrol start order, replans on contact. |
| 7 | `JOIN` | Moves toward another group; merges when close and eligible. |
| 8 | `RETREAT` | Moves toward a stronger group; does not merge. |
| 9 | `DEEP_SCOUT` | Shares the exploratory destination rule with 6, but is a committed movement order in the planner. |
| 10 | `MOVE_TO` | Moves toward a map-authored DTA L5 tactical point. |
| 11 | `MOVE_ATTACK` | Approaches and attacks; an idle planning pass can assign it. |
| 12 | `SUICIDE_DEFENCE` | Fixed DEF defender; holds and fires. |
| 13 | `WAIT_CONTACT` | Dormant until sight or being attacked. |
| 14 | `KAMIKAZE_MOVE_ATTACK` | Late-battle attack assigned by the existing small-group override. |

## What changes in Reloaded

- `EstimateAIGroupStrengthRatio` keeps the existing target-specific attack,
  defence and damage floor, then applies the verified one-sided count multiplier
  when both sides have an effect. Identical companies now give 10:1 in the
  10-against-1 case, not 1:1. The inverse case does not gain a new artificial
  penalty. The total score, zero-effect fallbacks and planner thresholds remain
  Reloaded's; they are not asserted to match DOS.
- `RefreshEnemyAIGroupStats` reports the slowest company's nominal
  `GetMaxAP() / GetWalkAP()` base tiles per turn, including zero for an
  immobile company. Actual movement still uses remaining AP and real terrain
  cost. The derived speed is for diagnostics, not a new movement limit.
- **Reachability approximation:** for normal groups already within the
  existing six-tile centre distance, new and pending JOIN orders require a
  member of either group to be within, or able to path within, the occupied-tile
  stopping radius of the other group's leader on one nominal turn of AP.
  The check uses the existing pathfinder, including map boundaries, terrain
  and live blockers, without altering AP. It does not establish that all
  members can meet, and temporary congestion can block a join. This is a
  local safety check, not an identified DOS algorithm. Reinforcement
  assignment, distant JOIN selection and RETREAT keep their old rules.
- **Fresh initial grouping:** nearby normal mobile ground companies now need
  a route of at most five neighbor steps through terrain both can cross.
  The search is local, observes the existing playable map boundary and shares
  the terrain eligibility rules used by regular movement. It ignores live
  occupancy and AP: a temporarily occupied bridge is not a permanent
  barrier. This is an approximation of the DOS path check, not a port of its
  per-mode route selector. Air/flight, teleport, immobile and DEF-authored
  non-normal behavior keep the old distance-only rule. Existing initialized
  groups are not rebuilt on load. Different initial group sizes can affect
  when the pre-existing small-group kamikaze rule applies.
- AI movement can ask the pathfinder for a route beyond the current turn's
  budget without temporarily overwriting the company's AP. Execution still
  stops at the last step the company can afford.
- **RETREAT routing for normal groups:** the weak group's leader must have a
  legal route to the destination leader's tile or its neighborhood, not just
  be able to move partway toward it. The planner keeps the existing rule
  requiring a stronger group, excludes ordinary scouts and ranks the other
  candidates by movement AP cost, preserving roster order on ties. AP cost
  is a Reloaded approximation, not the DOS exposure score. The move follows
  the same destination rule and spends only actual AP. If no route qualifies,
  the existing static/mobile defence fallback applies. Non-normal groups
  retain their old policy. An active normal retreat stays committed while
  the leader has a route to the current refuge leader. If the destination
  disappears or the route is blocked, the group can replan. Actual arrival
  is measured between the leaders using the same 1.5-tile approach radius:
  the group holds for that phase and contact does not immediately overwrite
  the order. Replanning to a refuge already in reach also selects defence
  instead of reissuing a zero-length retreat. These are Reloaded consistency
  safeguards, not reconstructed DOS order-lifetime rules.
- **Dynamic JOIN for normal mobile ground groups:** the EN idle route result at
  `0xc9ab3` supports route-based pair selection. Reloaded computes shortest
  terrain-only neighbor-hop distances once per idle leader, scoring approach
  to the other leader rather than group-centre geometry. Either direction
  being feasible is sufficient; the shorter reachable approach wins. Live
  occupancy is ignored at planning time, but the normal AP-cost pathfinder
  with live blockers executes movement to the same leader neighborhood.
  Groups merge only when their leaders are actually within the shared
  1.5-tile approach radius, not merely when a route exists or centres are
  close. Invalid destinations, a lost static route or exceeding the
  existing 20-company cap allow replanning. Reciprocal orders are cleared
  on arrival; other group target IDs are remapped as before. Special, air,
  flight, teleport and immobile groups retain the legacy JOIN policy.
  Hop counts, the approach radius and either-direction criterion are
  Reloaded approximations, not a reconstruction of every DOS JOIN branch.
  Contact-driven replanning, reinforcement attachment and save layout remain
  unchanged.
- With `debug_verbose = true`, `debug/debug.log` reports contacted groups'
  ratios plus each planned group's ID, order, membership count, leader,
  strongest member, nominal speed, strength and target IDs.

## Saves and verification

No order IDs or encoded widths change. `.scsave` remains payload version 8:
v5+ reads/writes the same group fields, invalid order IDs still become NONE,
and v1–4 rebuild groups as before. The serialized speed stays a signed 32-bit
field and is recomputed after restoring initialized groups, so an old value
expressed in AP is not used as tiles. DEF startup mappings, mission events
and DTA L5 assignment remain unchanged. Dynamic planning after contact can
still change battle outcomes; source checks alone do not certify every mission.

`test_tactical_ai_group_rules.cpp` covers count imbalance in both directions,
mixed matchups, damage and zero-effect cases, and base movement budgets.
It also covers an impassable barrier, a reachable detour, five/six-step
boundaries, infantry/vehicle/hover/air terrain and blocked, tied, and
already-reached retreat destinations.
It covers the retreat lifecycle as well: a gap within the old six-tile
band is not an arrival, an open detour keeps the order active, and a
blocked route or missing refuge allows replanning.
`test_tactical_ai_group_wiring.py` protects the 15 IDs, the v5+ payload field
order, post-load refresh, fixed orders, grouping scope and that route
planning does not write a temporary AP value.
The next runtime checks should load a pre-change tactical save, run a
scripted patrol/ambush and compare nearby group pairs with and without a
passable route. For RETREAT, check a weak group with a nearby stronger
refuge across a barrier and a farther stronger refuge connected by a route.
For JOIN, compare a nearby blocked pair with a more distant reachable pair,
a long bridge detour, a destroyed bridge during an active order, and actual
leader arrival. The helper tests cover blocked/longer routes, directed
reachability, invalid goals and the distinction between route and arrival.
The scoped DOS dispatch observations do not establish full
execution parity for any of the four attack and scouting orders.
