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
  value at `0xcb979–0xcb984`. A later direct disassembly pass over the
  same SHA-256 identified the normal per-matchup scoring below.
- **The group evaluator is asymmetric and uses integer hit scores, not
  attack divided by defence.** In `0xcb799–0xcb802`, the Alliance
  company's active fraction is active/nominal, or its remaining
  thousandths divided by the float constant 1000.0 at file offset
  `0x11b1b4` (single-man company), with a 0.5 floor.
  `0xcb843–0xcb879` calls `0xca2c1` for the Alliance attacker and
  scales/truncates each positive result; helper `0xd72ee` sets x87
  truncation before converting. `0xcb87c–0xcb898` reverses the pair
  and sums a positive Other Side score without that health multiplier.
  `0xca3ee–0xca404` calls `0xab5b8` with attack selection -1,
  random attack/defence flag 0 and unentrenched defence flag 1.
  `0xab6f1–0xab777` uses the quadratic 16/84 and 16/16 curve;
  `0xab777–0xab7bd` adds 10 for the 0x40/0x80 fire flags and
  `0xab857–0xab876` clamps a valid score to 4..100. No applicable
  attack returns zero (`0xab63c–0xab649`). The special branch
  `0xca38f–0xca3ec` and difficulty-dependent random adjustments at
  `0xab7c1–0xab857` still need separate runtime validation.
  `0xcb8a0–0xcb966` additionally recognizes actions 7/8 and can
  contribute the positive alternate definition's raw attack minus
  target defence when the Other Side's current form scores no effect.
  `0xcb973–0xcb99f` returns 0 if both sums are zero and 2 if only
  the Alliance sum is zero.
- **Order 14 is gated by largest-group size in the multi-group branch.**
  `0xc723f` counts Other Side companies into the same group field read at
  `0xc8182–0xc81a3`; `0xc81a8` skips the override only when the maximum
  exceeds two. `0xc824d–0xc8271` evaluates positive route results to
  candidate Alliance groups and keeps the shortest; `0xc827d` writes
  order 14. A separate branch for exactly one Other Side group starts at
  `0xc7dc4`; it can also assign 14 for other reasons. Thus replacing the
  maximum with a total-company cap would contradict this EN evidence.
  The follow-up verified the single-group branch in detail: if the
  known-group list is nonempty, it starts with the first known Alliance
  group, replacing it only if another has lower group power and ratio
  greater than 0.8 (`0xc7e24–0xc7e8a`; double at file `0x11b0f0`).
  Both subsequent ratio-test outcomes write order 14
  (`0xc7f03` and `0xc7f81`), independent of own group size.
  With no known group, the at-most-two case still writes 14
  (`0xc7fac–0xc803a`); the larger no-contact case uses a separate
  per-unit word test and can write order 1 (`0xc803f–0xc80c7`).
  The meaning of that word has not yet been established.
  The multi-group route loop only ranks groups in the known list
  (`0xc7d73–0xc7dc2`, `0xc821e–0xc8274`), but its default group
  and subsequent first-live-unit fallback can still target without
  direct group sight (`0xc81e6`, `0xc829a–0xc8316`).
- **Contact has decaying memory in the original.** `0x5458f–0x545e5`
  tests a per-tile flag and writes unit byte 2 plus a stored position
  and counter 10. `0x545eb–0x5462f` decrements both nonzero counters
  when the tile flag is absent. `0xc6df0` clears the group bit and
  `0xc6eb8` sets it if a live Alliance company has nonzero unit byte
  `+0x3b` (absolute operand `0x43e541`). `0xc7d1e–0xc7d43` and
  `0xc9568–0xc958d` clear orders 2/3/9 when the target group is invalid.
  This supports time-limited knowledge, not an unrestricted nearest-unit
  substitution. Reloaded does not yet have the original per-unit memory
  counters; the update cadence and tactical save representation need a
  dedicated follow-up. This pass does not alter contact or visibility.
- **Group speed is in tiles per round.** The diagnostic label at
  `0x11ae1c` names that unit. `0xc7452–0xc7489` divides two per-company
  bytes, or yields zero for a zero movement divisor. `0xc7490–0xc749e`
  takes the minimum and `0xc74c8` stores it. The diagnostic also reports
  group strength, strongest company and leader separately.
- **The group-speed field has a concrete execution role.** In the EN
  file, the dispatch at `0xbcb04–0xbcba8` sends order 1 to `0xbcd72`,
  10/11/14 to `0xbd9e0`, and 7/8 to `0xbe837`. Their preparation
  paths append the movement-priority leader before the rest of the
  roster (`0xbcf05–0xbcf40`, `0xbdccd–0xbdd08`,
  `0xbe9d9–0xbea14`). They also read the speed byte stored at
  `0xc74c8` to select intermediate route tiles
  (`0xbcf94–0xbd03a`, `0xbde77–0xbdf1d`,
  `0xbea8d–0xbeb33`).
  In the 7/8 shared branch, `0xbeb39–0xbeb41` explicitly bypasses
  an AP-related clamp for order 8. For order 7,
  `0xbeb43–0xbebae` multiplies the leader's movement AP divisor by
  group speed and clamps the leader's byte at +0x19
  (absolute operand `0x43e51f`). The earlier `0xbc116–0xbc169`
  subtracts the adjacent byte +0x1a before dividing by movement cost,
  supporting the allowance/spent interpretation. The later leader
  path fallback at `0xc3661–0xc36a4` also limits the candidate
  prefix by group speed. This establishes leader-specific coordination,
  not a blanket cap on every unit or every movement order. The
  remaining shared waypoint/follower selection and sort key need
  additional analysis.
  The next pass identified the two route references in the 10/11/14
  preparation (`0xbde77–0xbdf1d`) and 7/8 preparation
  (`0xbea8d–0xbeb33`): one at group speed, the other at
  floor(speed/2)+5 or +6 respectively, clamped to the last available
  route entry on shorter paths. The original mode-3 route array includes
  its source and omits the exact destination (`0xa4ef6–0xa4f30`).
  In order 10/11/14 execution, the leader first uses the nearer
  reference (`0xbf5ed–0xbf603`), then updates the current leader
  tile (`0xbf7a3–0xbf7a9`). A follower walks its own route and retains
  the last qualifying tile less than 5 from that live leader
  (`0xbf7bb–0xbf862`); failing that, it tries the second reference
  (`0xbf864–0xbf887`). The corresponding JOIN/RETREAT code
  (`0xc35f8–0xc360e`, `0xc38d8`, `0xc38ea–0xc39b9`)
  uses a distance less than 6. The original distance routine
  `0xa4250–0xa435e` is a parity-sensitive integer staggered distance:
  same parity uses abs(dx)+abs(dy)/2; for opposite parity orient the
  odd-row position first, adding one when its x is at or left of the
  even-row position. The tile-eligibility flags and the exact behavior
  of fallback helper `0xa32ff` remain only partially understood.
- **The separate power and leader statistics are also reconstructed.**
  `0xc74ee–0xc7542` calls `0xaa7e0` for weapon indices 0/1/2,
  returning their weighted sum 1:2:2. The weapon indices correspond
  to light, armour and air (`0xab5e6–0xab634`). Other Side sums the
  score and retains the highest-scoring company
  (`0xc73a5–0xc73ce`, `0xc74a7–0xc74db`); defence and health are
  not part of this separate statistic. It selects a leader by the
  lowest movement-mode priority, not experience
  (`0xc73d2–0xc7447`): mask 0x0e; ordinary/default 0, walking or
  hover 2, combined 0x0a 3, flight 4. Equal priorities retain the
  first encountered company. The Alliance group uses the strongest
  marked company as the representative (`0xc7063–0xc7098`,
  `0xc716b–0xc7175`); unmarked companies contribute a separate
  average-strength estimate (`0xc6f39–0xc6fb3`, `0xc7192–0xc71c9`).
  The exact Alliance unknown-company estimate is not yet ported.
- **Static vs. mobile defence has an RNG call, but this branch is not
  effectively random in this executable.** `0xc8ac9–0xc8b18` tests the
  range 0.5 through 0.8. `0xc8b29` calls the bounded RNG at `0x861dc`
  with 29; the RNG returns a remainder (0–28). The signed integer division
  by 100 at `0xc8b3d` therefore produces zero, before adding 0.5
  (constant at `0x11b144`). Over that positive range, the subsequent
  comparison sends `0.5 / ratio <= 1` to order 4 at `0xc8b76`;
  the other successor writes order 5 at `0xc8b67`. This is a property
  of this branch and build, not proof that order 5 is dead everywhere
  or that the Czech executable behaves identically. The final pass
  rechecked this branch directly. The later defensive preparation shares
  orders 4/5/12 (dispatch at `0xbcb85–0xbcb8d`, `0xbcb26–0xbcb2e`);
  `0xbd1f9–0xbd201` exempts order 12 from part of the decision.
  One subsequent test at `0xbd35a–0xbd3ac` compares the group ratio
  with double 0.8 (data +0x406c) and can select a bound-attack
  working order. Thus static defence is not necessarily perpetual.
  Reloaded now prefers static when a nominal legal firing position
  exists, while preserving its anti-stall mobile exception.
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
  A follow-up scan of the same EN executable found no immediate
  16-bit write of order 9 to the Other Side group order field in
  the planner or an immediate word-9 store in the tactical AI code
  range 0xb0000..0xcc000. This is negative evidence only: indirect
  stores, other code paths and other language builds remain possible.
  The default execution branch calls `0xc9680` at `0xc3c36`;
  that helper builds the source roster and the marked target roster
  (`0xc96a4–0xc9761`), tests `0xcacf5` and pair eligibility
  (`0xc97ef`, `0xc9821`), then the caller writes order 3 and the
  representative (`0xc3ccc–0xc3cda`). This does not establish a
  new order-9 assignment rule. No speculative scout activation is added.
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
  writes order 4 at `0xc8d13`. The follow-up traced the mask writer:
  `0xbc238–0xbc253` zeros seven bytes per tile, then
  `0xbc255–0xbc2b7` enumerates live Alliance slots 0..49 (excluding
  a flag-0x20 case) and assigns bit `1 << (slot % 8)`, byte
  `slot / 8`. `0xbc2c3–0xbc2e0` saves the current AP allowance and
  temporarily copies its adjacent full-allowance byte; `0xbc31c`
  calls the range helper `0x885f3` in mode 2, and
  `0xbc340–0xbc35f` ORs that company's bit into every returned tile
  at tile record +0x15. `0xbc361–0xbc371` restores the allowance.
  Mode 2 initializes the attack tile list at `0x88825–0x88865`;
  the same per-tile bits are consumed as Alliance company indices for
  combat-effect scoring at `0xc4084–0xc40f7` (call `0xca2c1`).
  Thus the popcount at `0xc9efa` is the number of Alliance firing
  footprints on a tile, not a generic terrain risk flag. Mode-3
  route reconstruction at `0xa4ef6–0xa4f30` includes the source
  and excludes the exact destination. The precise semantics of the
  excluded unit flag, DOS mode-2 eligibility and every range edge
  case remain unverified.
- **Idle tactical orders 10/11 use route-based selection and target claims.**
  In the EN planner, `0xc8dd1–0xc8e39` builds an idle nonempty group list.
  `0xc8edc–0xc8f03` and `0xc9327–0xc934e` call `0xa4874` mode 4
  for tactical points and compare positive route lengths. The helper
  `0xa48db–0xa48fc` treats the second argument as a tile in this mode.
  The selected group is removed from the idle list and receives order 10
  (`0xc8f0f–0xc8f79`, `0xc935a–0xc93c4`).
  `0xc833e–0xc83c3` clears the Alliance claim flag 0x04 and sets it for
  existing Other Side orders 2/3. `0xc8fbb–0xc9005` selects the strongest
  Alliance group with known bit 0x01 and without claim bit 0x04.
  `0xc9073–0xc9087` requires a ratio greater than 0.8, then
  `0xc90a3–0xc90bf` ranks route results (mode 1); `0xc90d8–0xc910f`
  writes order 11 with the selected representative and group reference.
  `0xc9591–0xc95b6` clears order 11 when its target group ID is -1.
  The mode-1 caller does not itself test for a positive path result;
  its precise failure convention and mode-specific distances are not
  asserted here. Orders 9/10/11 and the final idle-to-defence pass require
  further lifecycle analysis; this is a scoped change to assignment.
- **Existing orders are validated before assigning new ones.** The EN
  executable's planning routine at `0xc7c11` validates orders 2/3/9
  and 11 before its late-battle logic (`0xc7ccf–0xc7d6c`) and again
  near its end (`0xc9519–0xc95b6`). The 2/3/9 check reads the target
  byte at group +0x0e (absolute operand `0x6ad612`); order 11 checks
  the separate +0x10 byte (`0x6ad614`). A value of -1 writes order 0.
  The subsequent main contact allocation pass skips every group with
  a nonzero order at `0xc83f8–0xc840c`; it additionally requires at
  least two companies and calls `0xc9680` for known unclaimed targets.
  Thus it is not a blanket reevaluation of every previously contacted
  group. In its ordinary ratio branch, `0xc8982–0xc899c` calls the
  attack assignment helper only above 0.8; `0xc9625–0xc9655` chooses
  2 strictly above 1.2, otherwise 3. Constants at data-object offsets
  `0x4534` and `0x4568` decode to double 0.8 and 1.2 respectively;
  the ratio is loaded from a single-precision result. The terminal
  loop `0xc95bd–0xc95fa` writes 4 for remaining order-0 groups.
  The latter fallback and all execution-driven changes to nonzero
  orders require additional analysis; the planning check alone is not
  proof that an existing order should be immutable throughout combat.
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
| 14 | `KAMIKAZE_MOVE_ATTACK` | Late-battle attack for small groups or one remaining group with contact. |

## What changes in Reloaded

- `EstimateAIGroupStrengthRatio` now uses the deterministic ordinary DOS
  quadratic matchup score on Reloaded's current effective attack and
  unentrenched defence, including the fire matchup bonus. Only Alliance
  pair scores are scaled by health; single-man health uses the existing
  accumulated thousandths and positive pair contributions are truncated.
  Other Side pairs can use the recovered alternate aircraft-form fallback
  if their current weapon scores zero. The one-sided count multiplier
  remains, now with the original float result and both-zero handling.
  Missing-group guards stay neutral. Special AP attack/status rules and
  difficulty RNG are not reproduced here; planner thresholds, real damage,
  movement, visibility, kamikaze targeting, and saves are unchanged.
  This is a scoped reconstruction of the normal evaluator, not complete
  parity with every DOS combat matchup.
- `RefreshEnemyAIGroupStats` reports the slowest company's nominal
  `GetMaxAP() / GetWalkAP()` base tiles per turn, including zero for an
  immobile company. Actual movement still uses remaining AP and real terrain
  cost. The initial implementation only used the derived speed for
  diagnostics; the JOIN leader now also uses it for the scoped movement
  allowance described below.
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
  candidates by the number of steps in their returned path, preserving
  roster order on ties, but now rejects any newly considered route crossing
  a projected Alliance firing footprint. A lazy per-phase tile-count map
  uses the existing AP-independent fire-map worker for living Alliance
  companies with a usable weapon and nominal fire allowance; overlapping
  shooters each count once. No direct-visibility filter or current-AP
  restriction is imposed. The source and attainable approach tile are
  included (the actual occupied refuge tile is not in the approach path).
  This is a conservative approximation of the DOS mask and mode-3 route;
  the selected candidate's existing pathfinder still minimizes AP, and
  we do not search alternate paths solely to avoid exposure. The existing
  stronger-refuge guard remains even though this DOS branch itself does
  not compare power. The move follows the same destination rule and
  spends only actual AP. Existing active retreats are not revalidated for
  exposure. If no route qualifies,
  the existing static/mobile defence fallback applies (DOS writes order 4;
  Reloaded retains its prior anti-stall exception for short-range troops).
  Non-normal groups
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
  Contact-driven replanning and save layout remain unchanged. The final
  pass also applies the startup short-route rule to new normal-ground
  reinforcement attachments (see below).
- **Group power/leader and late-battle targeting:** the separate power
  statistic and principal Alliance cluster ranking now use the weighted
  weapon values through existing GetAttack modifiers. Group leaders use
  movement priority with roster-order ties. This affects all consumers
  of the existing group fields; no extra fields are saved. A sole Other
  Side group with direct contact now switches to 14 even when larger than
  two. The known-cluster selection uses the first cluster then the weaker
  qualifying replacement as above; multiple small groups rank known
  representatives by the shortest static leader approach. The known
  representative is the strongest directly seen company; the actual
  DOS two/ten-counter memory and its partial-knowledge strength estimate
  are not yet implemented. Static hop lengths and full cluster power
  are Reloaded approximations. The previous nearest-unit fallback remains
  for no known route or unsupported movement types; this preserves global
  late-battle pursuit rather than imposing a new fog-of-war restriction.
  The larger sole-group no-contact special branch is not changed.
- **Idle assignment follow-up:** ordinary mobile ground leaders use cached
  static terrain hop distances for authored order-10 positions and order-11
  approach to the selected representative. A blocked route cannot win;
  zero is allowed for already-reached targets. Special movement groups
  retain geometric ordering. The strongest known unclaimed Alliance cluster
  is preferred, with direct side-wide sight standing in for the DOS memory
  flag. An already assigned order 11 is also considered a claim so it is
  not duplicated next round. With no currently known groups, the established
  global pursuit fallback remains; the real DOS unknown-group estimates
  and memory are not ported. For a known cluster, the representative is
  its strongest currently seen company; otherwise use the strongest live
  member. Loss of the representative releases an inactive order-11
  assignment (Reloaded stores a unit ID, not persistent Alliance groups).
  The remaining execution behavior, campaign scripts, saved data and all
  order IDs are unchanged.
- **Group movement follow-up:** orders 1, 7/8 and 10/11/14 put their
  live leader first in the per-phase execution list without changing
  persistent group membership order. The other members retain roster
  order; their DOS-specific sorting remains unported. Shared waypoints
  are now partially reconstructed in the follow-up below. For routed normal ground JOIN, the leader's movement
  preview is limited to the remaining portion of group speed times
  its ordinary movement AP. Already spent AP is subtracted so repeated
  callbacks cannot reset the allowance; actual AP is not modified
  and legal fire keeps the existing rules. The same path still pays
  actual terrain costs. This movement-only translation avoids
  rewriting Reloaded's combined AP state and is not a literal port
  of the DOS allowance byte. Followers, RETREAT and all other orders
  retain their previous movement budgets. Special and mixed movement
  groups retain their previous JOIN movement policy. No save changes.
- **Shared route reference follow-up:** a normal mobile ground group
  with at least two members and a valid JOIN or MOVE_TO objective
  lazily prepares the two reference tiles from the leader's actual
  multi-turn path on its first movement attempt. The cache is reset
  on a new order and enemy phase, and not serialized. MOVE_TO's leader
  uses the near reference; JOIN keeps its existing AP-limited approach
  to avoid prematurely treating an intermediate tile as a rendezvous.
  Followers choose the last affordable tile on their own objective
  route within the recovered staggered distance of the live leader
  (<6 for JOIN, <5 for MOVE_TO); if no tile qualifies they try the
  second shared reference. An affordable current tile is allowed to
  mean hold, while an invalid leader or unavailable prepared route
  falls back to the existing policy. Reloaded paths include their
  attainable endpoint, so index clamping is a translation, not a
  literal DOS route-array copy. Live AP, collision rules, attack-first
  execution and reaction fire remain unchanged. RETREAT, attack
  orders 11/14 and exceptional movement types retain their previous
  execution in that pass. The final pass extends the shared 10/11/14
  preparation to the two attack-movement orders, as described below.
  The DOS follower sort key and retry/requeue sequence are not yet
  reconstructed.
- **Targeted order lifecycle follow-up:** before copying current sight
  into the target field, keep existing free/bound attacks with a
  living Alliance representative. This also prevents an unrelated
  incoming shot from replacing their valid target. If a representative
  of 2/3/9/11 is missing, dead, friendly or invalid, release the order
  and use fresh contact or the existing idle allocator rather than a
  stale contact flag. Incoming fire on an invalid assignment releases
  it and records the actual shooter as new contact. Use the original
  strict attack ratio comparisons for fresh orders. This is a scoped
  phase-planner translation, not a reconstruction of persistent
  Alliance group IDs or all original mid-phase retargeting. The
  individual executor can still attack legal local targets; a living
  representative whose group has changed or whose route is blocked
  may remain assigned. The late-battle override, scripted behavior,
  global idle pursuit, active retreat safeguards, other valid orders
  and v8 saves are intentionally unchanged. No order-9 activation or
  terminal idle-to-static fallback is introduced here.
- **Final defence, attack movement and reinforcement pass:** ordinary
  contact ratios 0.5..0.8 and no-safe-refuge cases now select order 4
  whenever at least one group member has a nominal legal firing
  position, or no member with an applicable weapon can advance.
  Otherwise retain order 5 as a deliberate anti-stall exception.
  The fire-map worker includes terrain, slopes and indirect-fire
  constraints; the same check in the mobile executor avoids stopping
  merely because geometric distance is within nominal range. No AP
  is consumed by this projection. This is not a full port of DOS
  defensive positioning or its mid-phase transitions.
  For normal mobile ground groups, order 11 and 14 now use the same
  shared route references as 10, with an occupied-target approach
  rather than pathing onto the enemy. Their leader moves to the near
  reference and followers apply the recovered distance less than 5.
  Existing useful firing positions are preserved and normal firing
  still precedes movement. Without a prepared route or live leader,
  the legacy individual attack movement remains available. Orders
  2/3, retreat, scripted defence and exceptional movement retain
  their previous movement policies.
  Finally, unassigned normal ground companies now reuse the initial
  proximity + traversable route rule (EN `0xc67e7–0xc6904`) before
  joining the nearest compatible existing group. A blocked candidate
  is skipped; if none qualifies, a new group is created as before.
  The original EN grouping routine initializes orders and group IDs
  (`0xc6a63–0xc6bf4`), but an independent reinforcement attachment
  algorithm was not identified. This last change is explicitly a
  Reloaded consistency safeguard, not proven DOS reinforcement parity.
  Special behavior, already-assigned companies and the save format
  are not changed. The final source-level tests cover all three areas;
  full campaign parity is not asserted.
- **Stabilization: aircraft morphs and special actions respect order
  context.** The EN file dispatch at `0xbee30–0xbee38` enters
  JOIN/RETREAT execution at `0xc2fa6`; `0xc3202` calls the
  takeoff-only predicate `0x5af23`. It reads action ID 7, checks
  the air occupancy byte and available AP (`0x5af5f–0x5afbb`).
  Scout and random/10/11/14 call the same predicate at `0xbef01`
  and `0xbf551`. Attack/defence instead call the form comparator
  `0xcb467` (`0xc04b6`, `0xc0554`, `0xc197d`, `0xc19fc`)
  and the landing-site helper `0xcb9ae`. The travel dispatch can
  first replace the group order with 3 (`0xbf47e–0xbf528`,
  `0xc312f–0xc31d9`); the contact predicate includes a geometric
  distance less than 12 (`0xc9821–0xc983b`, `0xc5f78–0xc6092`).
  The previous universal Reloaded combat-form call could land an
  aircraft while a retreat was still assigned. Pure travel orders
  6/7/8 now use takeoff-only policy without requiring contact.
  Orders 1/10/11/14 share the DOS movement branch and use combat
  policy when a directly observed target lies
  within the recovered local distance, otherwise travel. This is a
  scoped proxy for DOS's group-level transition, not an exact port:
  the persistent order is not rewritten mid-turn. The 0/9 behavior
  remains unchanged because their form rules are not established.
  Both retail aircraft pairs were verified in original COMMON.FS
  JEDNOTKY.DEF (87 EN records, action byte at raw +0xa3): Mobile
  infantry 7/8 and Magotar 47/48. Both action IDs 7/8 now use the
  order-aware scheduler with reciprocal type and opposite-air-form
  validation, rather than a Magotar-only ID check. Keep existing
  AP/status/occupancy checks and the anti-oscillation combat safeguard.
  Invalidate cached ground waypoints on a successful morph.
  For other units, JOIN/RETREAT no longer invoke the generic
  offensive special-action prepass (morale, paralysis, freeze, fear,
  Predator autodestruct, Breorn scream) before moving. This is a
  deliberate narrowly scoped anti-conflict scheduler safeguard, not a
  verified reconstruction of each DOS special action. Ordinary legal
  attacks, panic, WAIT_CONTACT, and other orders remain unchanged.
  Radar/turret/fortress transformations and teleport movement are
  not routed through the aircraft helper. No save changes.
- With `debug_verbose = true`, `debug/debug.log` reports contacted groups'
  ratios plus each planned group's ID, order, membership count, leader,
  strongest member, nominal speed, strength and target IDs.

## Saves and verification

No AI order IDs or group-field widths change. Current `.scsave` payload v9 adds only the unit healing-state byte; the version-8 group layout remains compatible:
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
The evaluator tests now also cover the quadratic score, the minimum and
maximum, fire bonus, single-man damage, per-pair truncation, asymmetric
health weighting, both-zero ratio and alternate-form contribution. A real
campaign comparison is especially important because every contact/assault
decision now uses this revised ratio.
The late-battle tests cover the original movement priorities, weapon
weights, sole-group contact override, unchanged multi-group threshold,
weaker qualifying target selection, blocked/shortest route ordering and
preserved no-contact fallback. A runtime test should compare a large final
group and multiple small groups separated from targets by rivers.
Idle assignment tests cover blocked and reachable tactical post routes,
long detours and known/claimed candidate filtering; source checks guard
one cached flood per leader, the existing ratio gate, and release of an
invalid order 11. Live comparison should include two disconnected
groups competing for a tactical post and two separate Alliance clusters
where one is already attacked.
Movement tests cover leader-first and unchanged-order rosters, missing
leaders, repeated allowance consumption, exhausted AP, and the scoped
JOIN path budget without a RETREAT or shooting restriction.
A runtime comparison should use a fast leader and slower mobile
companies crossing both ordinary and high-cost terrain.
The retreat footprint tests cover overlapping shooters, exposed source
and path tiles, invalid/unreachable paths, a longer safe detour winning
over a short exposed path and stable tie-breaking. Verify in gameplay
with Alliance artillery/direct-fire weapons and weak OS groups, comparing
a safe refuge with a closer refuge under fire. The test should also include
Alliance units that spent all current AP, because the footprint is a
nominal projection, not a check of the actual reaction-fire reserve.
Lifecycle tests cover target-required orders, valid 2/3 preservation,
invalid target release, unrelated incoming fire and strict threshold
boundaries (including the original float-to-double promotion). A
live regression should compare a persistent attack with two Alliance
clusters in sight, then destroy its assigned representative and verify
new assignment with and without fresh contact.
Shared waypoint tests cover both reference offsets, short/empty paths,
the original parity-sensitive distance, affordable last follower tile,
the two radii, holding position and missing/lagging followers. A live
test should compare mixed-speed ordinary ground groups on a long route,
including an obstructed bridge, a leader lost to reaction fire, and
an older tactical save. No save-layout changes were made.
Final-pass checks cover the four defence-policy outcomes, shared
waypoint order eligibility, the existing shot-first path and
reinforcement short-route wiring. Runtime comparisons should cover
ranged defence behind cover, melee under long-range fire, multiple
mobile assault companies, and event-spawned groups across a bridge.
Stabilization tests cover order context with/without contact,
travel takeoff without a target, a landing veto even when the combat
comparator prefers ground, legitimate combat landing and non-aircraft
special action exclusion. Runtime regression should compare a retreating
Magotar with an engaged assault Magotar, an AI-controlled Mobile infantry,
and a retreating Predator or Harpya. These are source/unit checks, not a
claim that all interactions are already campaign-tested.
The scoped DOS dispatch observations do not establish full
execution parity for any of the four attack and scouting orders.


## Tactical AI stabilization round — PRs #237–#240 and #242

These follow-up changes address observed implementation weaknesses, not newly
verified DOS disassembly. The five PRs are merged in main as of 2026-12-01;
all three PR workflow checks passed on their respective heads, including
the native tactical AI rules tests and source wiring checks. The Windows
fullscreen CI exercises its own GUI harness, not a full build/playthrough
of the game.

| PR | Stabilization | Boundary |
| --- | --- | --- |
| [#237](https://github.com/luboshorak/spellcross-reloaded/pull/237) | Revalidate attack orders and terrain-separated representatives; try another eligible idle assault target. | Terrain-only reachability is an optimistic envelope; not weapon LOS. |
| [#238](https://github.com/luboshorak/spellcross-reloaded/pull/238) | Preview weapon range, elevation, terrain firing restrictions, direct rays and indirect minimum range; rank a shot-capable advance ahead of mere proximity. | Bounded local alternate-position search; actual FIRE map is authoritative. |
| [#239](https://github.com/luboshorak/spellcross-reloaded/pull/239) | Filter exposed tiles inside retreat A*, revalidate active retreat, execute the checked route prefix; bounded best-effort advance and endpoint history. | Nominal Alliance fire footprint; includes origin; refreshed before scheduling, not every step. |
| [#240](https://github.com/luboshorak/spellcross-reloaded/pull/240) | Preserve leader-first, sort ordinary routed followers, refresh leader/speed after casualties, retry blocked movement once after later group activity. | No new AP, no global cooperative path reservations; not proven DOS scheduling parity. |
| [#242](https://github.com/luboshorak/spellcross-reloaded/pull/242) | Track Alliance cohort IDs per assignment, reconcile largest overlap after split/death, choose legal member targets, preserve v8 anchor. | Runtime cohort, not a globally numbered or serialized Alliance group table. |

### Campaign acceptance checklist (not yet executed)

Build the normal Windows game from main. Set `debug_verbose = true` and
retain `debug/debug.log`, the exact pre-turn save, mission, difficulty, and
commit hash for each failure. Disable cheats for comparisons. Use the same
mission, difficulty, initial deployment and comparable player moves in the
original English build; do not assume identical RNG streams. Check CZ
separately where available. Record observed orders, movement and shots,
not just victory/defeat.

| Scenario | Expected Reloaded invariant | Evidence |
| --- | --- | --- |
| A1: assigned target separated by destroyed bridge | Find a feasible same-cohort representative or release impossible attack; no permanent pursuit of isolated anchor. | Group order/target before and after, bridge state |
| A2: direct-fire unit behind ridge; artillery inside minimum range | Do not stop solely on nominal distance; seek legal position if reachable, retain AP for a shot where possible. | Before/after tiles, AP, attack and movement logs |
| A3: safe longer retreat versus exposed shortcut | If source and safe route have zero nominal exposure, search the detour and execute checked prefix; if no safe path, do not invent extra AP or an exposed retreat. | Refuge, actual path, Alliance fire coverage |
| A4: narrow bridge with mixed-speed ground column | Leader-first, front followers clear space, eligible stalled companies get at most one deferred pass after group movement. | Unit positions and deferred retry log |
| A5: leader killed by reaction fire | Recompute surviving leader/speed without replacing the active group order or losing the enemy phase. | Casualty, group log, subsequent actions |
| A6: target representative destroyed but cohort survives | Keep valid 2/3 assignment and select surviving representative; no unrelated target takeover. | Cohort replacement log, target IDs |
| A7: Alliance cluster split or merge | Follow greatest surviving membership overlap at next reconciliation; complete cohort loss releases assignment. | Before/after unit IDs, order/target logs |
| A8: two unrelated Alliance clusters | Pending 11 transitions on own cohort contact; local legal opportunistic fire remains possible. | Contact, assignment and shot logs |
| A9: pre-change v8 save and new save after representative casualty | Load without layout/version change; restore a live cohort anchor if available. A lost cohort does not silently rebind. | Old/new save, restored orders |
| A10: Magotar retreat, patrol/ambush, mixed air/ground groups | Preserve order-aware takeoff, WAIT_CONTACT, and original special-order boundaries. | Special-action log, order IDs |
| A11: large late-game enemy phase | Finish turn, respect AP and reaction fire; measure wall-clock enemy phase time on same hardware and save. | At least three timings per build, logs |

Treat these as acceptance scenarios, not claims of successful gameplay
verification. The complete Windows build, campaign behavior, original
parity and performance still need real runtime evidence. Keep remaining
unverified DOS details (contact memory, deep scout, exact target-group
internals) separate from stabilization defects; do not invent mechanics
just to satisfy a checklist.


## Reconnaissance and knowledge follow-up — decaying contact memory

A new static disassembly of the supplied EN retail executable confirmed its
SHA-256 matches the baseline above. In addition to the earlier observations:

- `0x545a9–0x545af` writes 2 to the short unit knowledge byte; the
  store at `0x545d0–0x545e8` records the position and writes 10 to the
  separate word timer. Both decrement when the tile flag is absent
  (`0x545eb–0x54631`).
- `0xc6ea4–0xc6ebf` sets Alliance group known bit 0x01 for a living
  company's nonzero short byte. The alternative at `0xc6eda–0xc6f03`
  checks the longer timer and marks the company/group without setting
  the short known bit. `0xc6f03–0xc6f22` counts marked and total members
  separately. Do not equate long-term positional memory with current
  short-term firing knowledge.
- `0xc0cd2–0xc0ce0` skips an Alliance candidate with zero short byte
  before the combat score call; `0xcab65–0xcab82` tests the same short
  byte on the Other Side shooter branch (unit index >= 50). This is
  evidence for a knowledge gate in ordinary target selection, not a
  prohibition on all strategic targeting without contact.
- `0xc9732–0xc975f` permits a short-known or separately marked company in
  the contact evaluation roster. The exact unknown-company strength
  approximation and all downstream transitions remain open.

Reloaded now maintains side-wide short (2) and long (10) contact counters
and last known positions per living Alliance company. Actual terrain-aware
sight, including the existing radar rule, refreshes both. An incoming
attack is treated as real positional information but does not itself
set the short visual-knowledge flag (Reloaded approximation). Contacts
are sampled at the beginning of each enemy phase, at company handoff or
after completed enemy movement, and when Alliance movement is spotted by
the existing reaction-contact check. The counters age only at the
beginning of the enemy phase; the original update cadence has not been
fully established. This avoids dependence on animation speed.

Known-group allocation and the sole-group late-battle branch use the
short flag, while approach routes and tracked attack goals use remembered
positions where available. Known-group assault allocation does not use a
never-observed member as its route anchor. Previously contacted groups
without a surviving remembered contact no longer retain an indefinite
local contact flag. Conventional AI target selection requires short
knowledge or new side-wide sight, in addition to the existing legal
FIRE map and weapon checks. No change to reaction-fire eligibility,
player fog, special-action eligibility or the documented strategic
fallback for unknown targets. Actual current positions can still be
used in that fallback, in cohort topology, or by existing special
mechanics; this is not a full simulation of the original intelligence
model.

Ordinary order-6 patrol goals are now validated against the terrain
connected component of their live leader once per phase. A valid
unreached goal is preserved; an unreachable or completed goal is
replaced by a random reachable tactical tile. Occupancy and actual AP
remain enforced by the movement executor. This is a consistency repair
to Reloaded's random destination policy, not a disassembly-proven
original patrol selection algorithm. Order 9 still has no new allocator.

Disk v8 is deliberately unchanged. In-memory snapshots preserve the
contact ledger; loading from disk starts with no historic ledger and
rebuilds observations from actual sight. Full on-disk contact persistence
requires a versioned save extension, rather than silently overloading
legacy fields. Historical paragraphs above describe earlier passes,
not the current absence of short/long counters.

Regression cases: observe, miss one update (short=1), miss a second
(short=0, long=8), continue until positional expiry, reacquire at a
different position; incoming fire without direct sight refreshes only
the long timer. Campaign acceptance should include a scout behind a
ridge, radar/shared artillery spotting, an Alliance unit leaving
contact, a destroyed bridge isolating a patrol objective, and a
save/reload during lost contact. Full Windows build, original timing
parity and runtime performance are not established by these tests.


## Reconnaissance follow-up: partial-knowledge power and SCOUT allocation

The supplied EN executable was extracted from `SPELL/SPELCROS.EXE` and
its SHA-256 checked again:
`ff6b6554a2a8c532a2a2ed2c6d437ce63b7fc6b480efb29e9f7e14f441837623`.
These observations come from static x86 disassembly (file offsets).

### Unknown company strength

- `0xc6ea4–0xc6f29` distinguishes recently known (short counter) from
  marked companies (short knowledge or nonzero position timer). The
  group counts marked members and all living members separately.
- `0xc6f39–0xc6fb3` sums weighted power via `0xc74ee` for living
  unmarked Alliance companies across all groups, counts them and uses
  signed integer division. With no unmarked companies the mean is zero.
- `0xc7063–0xc7098` sums marked-company power and selects its strongest
  marked company; `0xc7192–0xc71c9` adds
  `(total living - marked) * mean unmarked power` to that sum.
- The weighted power helper `0xc74ee–0xc7538` uses light + 2*armour +
  2*air attack. This is a separate ranking statistic. The detailed
  ratio at `0xcb6ea–0xcb969` actually iterates all living members of
  both groups, without a marked-company filter. Replacing the pairwise
  ratio with an estimated ratio would contradict that evidence.

Reloaded computes the common unknown mean once per planning pass and
uses the recovered estimate for idle assault priorities and the known
late-battle target selection. A short-known member admits a group to
the known list; its representative may be a stronger member marked
only by long memory. If no marked representative exists, the existing
strategic fallback uses a live member and route search. The estimate
intentionally uses the aggregate real strength of unknown companies,
as DOS does; it is not a strict fog-of-war intelligence model.

### Order 6 — reconnaissance

- `0xbcbad–0xbcc00` enumerates Alliance groups with group flag 0x04
  (marked). With none, `0xbcc06–0xbcc3a` calls `0xcafa4` for the
  leader's exploratory position.
- `0xbcc43–0xbcc94` selects the first marked group without selection
  flag 0x02; `0xbcc9d–0xbcce0` clears the flags when all have been
  selected and restarts the cycle. `0xbcce6–0xbccfd` marks the selected
  group and stores the target. `0xc6e0c` clears the selection bit
  during group refresh.
- `0xbf022–0xbf0c5` scans members of the selected group; it keeps
  nearest-member and separately unflagged-member candidates. The
  following branches use movement routes and affordable tiles
  (`0xbf0dd–0xbf277`). This confirms scouting toward a group is
  distinct from simply assigning a random battlefield coordinate.
- `0xcafa4–0xcb0e6` builds a movement candidate list using
  `0xa00e7` and `0xa014d`. It finds the maximum distance by
  `0xa4250`, admits candidates at distance >= maximum-1, caps that
  list at 50 and picks randomly. The movement candidate generator
  reads movement/AP fields at `0xa0264–0xa0299` and records tiles,
  AP costs and move flags at `0xa0c32–0xa0c60`.

Reloaded now rotates ordinary scouts among reachable marked Alliance
cohorts using their recorded positions. Claims are phase-local member
IDs; they restart when all eligible cohorts have been selected.
A remembered target with no terrain approach (or already reached)
does not consume a claim. With no usable marked group, a synchronous
zero-heuristic search of the existing movement graph enumerates tiles
affordable with the leader's real remaining AP. The frontier helper
uses the recovered staggered metric, maximum-minus-one band and
50-candidate limit. Random selection occurs once per group per phase.
The shared HUD result, ordinary A* path modes, reaction fire, AP,
order IDs and v8 disk format are unchanged.

This is not a complete port of per-company DOS scout route mode 4:
Reloaded uses a shared group goal and last-known positions rather than
all live target coordinates. Claim ordering follows current cluster
order, route eligibility is an additional consistency safeguard and
the movement candidate enumeration order may differ from DOS.
DEEP_SCOUT still has no newly invented assignment condition.

The contact decay loop is within the Alliance housekeeping routine:
`0x54397–0x543c4` iterates living Alliance slots and
`0x54424–0x54469` tests AP and updates a consecutive-idle counter
before `0x5458f–0x54631` refreshes/ages contact. This supports
round-level rather than animation-tick aging. The containing function
starts at `0x44f3f` (call at `0x44dc3`). No claim is made about
exact ordering of all updates inside an original round; the prior
once-per-enemy-phase cadence is retained.

Added native helper tests for integer truncation, no unknown members,
all-unknown and mixed groups, unclaimed scout selection, claim reuse,
unreachable groups, frontier width and cap. Source guards verify both
planning call sites use the estimate while the detailed combat ratio
is unchanged, and the scout range enumerator shares real movement
costs without changing AP. Campaign checks still needed: two scouts
with two marked cohorts; one remembered group across a blocked bridge;
no-contact patrol with road and slope costs; a long-memory-only
representative in a recently known group; unknown average changing as
companies are discovered. Full game build and original replay parity
remain unverified.
