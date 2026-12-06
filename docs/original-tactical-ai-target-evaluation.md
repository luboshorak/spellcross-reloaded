# Retail tactical AI target evaluation — #250 follow-up

Scope: reconstruct the complete nonnegative-input target-value routine and
its input weapon-effect evaluator for direct-shot target selection. Do not
replace the distinct strategic/group/order and movement allocation
algorithms with a global score. The healing limit, AP and real hit chance
remain as in #250; #251's presentation remains separate from simulation.

## Reproducible evidence

English SPELCROS.EXE, 1,632,112 bytes, SHA-256
`ff6b6554a2a8c532a2a2ed2c6d437ce63b7fc6b480efb29e9f7e14f441837623`.
All executable locations below are physical file offsets (**FO**) unless labelled data operands. See [address conventions](reverse-engineering-addresses.md).
Use GNU objdump `-D -b binary -m i386 -M intel --start-address=0xca507 --stop-address=0xca90c`.
Original COMMON.FS JEDNOTKY.DEF is 87 x 207-byte EN records; type 30 and 31
are Radar 1R/2R, 71 is Conjurer. All 87 retail base defence values are > 0.

### 1. Weapon effect (E)

`0xCA2C1` checks the attacker's weapon against target class flags
0x04 (air), 0x10 (light), 0x20 (armour). Getters 0xAA7A8 and 0xAA7E0
read the unit record's effective defence and class-specific attack
(unsigned bytes at 0x43E517 and 0x43E513..0x43E516, stride 0x3182).
An incompatible attack returns -100. For the AP-draining weapon flag
0x04, 0xCA37C..0xCA3EC returns 10 if target max AP minus pending stolen
AP is >= target AP per shot; otherwise -100. Do not equate AP spent
moving/healing with stolen AP. Other weapons call 0xAB5B8 with
attack override -1, randomize attack/defence flag 0, base defence flag 1.

Let d = attack - target defence (no entrenchment). At 0xAB6F1..0xAB777:

- d > 14: 100; 0 <= d <= 14: 16 + floor(d*d*84/196).
- d < -10: 1; -10 <= d < 0: 16 - floor(d*d*16/100).
- Add 10 for fire projectile versus fire-sensitive target (0xAB791..0xAB7BD).
- Original Hard OS->Alliance adds one 0..5 random draw; Easy subtracts
  it (reverse sign for opposite sides, 0xAB7C1..0xAB857).
- Clamp final result to 4..100 (0xAB857..0xAB871). No per-shot accuracy
  calculation, healing hit modifier or actual attack RNG is invoked here.
  Disabled ordinary attackers and incompatible pairs are rejected.
  All relevant callers only evaluate positive E.

### 2. Target-value function (0xCA507..0xCA90B)

Target index is first arg, shooter second, E third. Read nominal, active,
wounded and damage remainder at 0x43E52F..0x43E533.
For a single member, H=(1000-damage+floor(damage*60/100))/1000.
For a group, H=(active+floor(wounded*60/100))/nominal.
0xCA60E..0xCA633 sets H=1 if H>0.5, else max(H,0.2).
Thus valid single-member damage always produces H=1 on this particular
curve; this is not the HUD health percentage.

| Routine branch | Score before integer truncation |
|---|---|
| 0xCA63F..0xCA67B, type 30/31 | 4*E*healing multiplier; no other multipliers |
| 0xCA686..0xCA6CB, type 71 | 4*E*healing multiplier*H; no other multipliers |
| 0xCA6D0..0xCA7E7, ordinary positive return weapon | E*(A/D)*H*(A/10)*multipliers |
| 0xCA87B..0xCA8EC, zero return weapon | E*0.2*H*multipliers |

A is the target's attack versus the SHOOTER's class, D is the TARGET's
own defence, not the shooter's defence. The positive branch computes
and spills each float32 intermediate in the above order. Negative ratio
branch 0xCA7EA..0xCA86D is unreachable with nonnegative retail byte values
and positive E. All normal branches truncate toward zero (0xD72EE)
and force a zero integer result to 1 (0xCA8EF..0xCA8FC).

Constants from LE object 3: file page base 0x116c00 + operands:
0x4578 = float 1000.0; 0x457c = double 0.2; 0x458c = float 10.0;
0x4584,4588,4590,4594,4598,459c,45a0,45a4,45a8,45ac,45b0 = float 2.0.

Ordinary multipliers, applied independently in order:
- 2 if target status 0x43E509 & 0x40 (healing).
- 2 if target slot 48/49, reserved Alliance SpecUnits.
- 2 if target 0x43E540 & 0x30. 0xB9E97..0xB9F74 and
  0xBA157..0xBA207 derive these bits by matching the fourteen active
  commander records (0x7A6D6..0x7A6E2) to company identity and tier.
  SR maps this to its existing hosted-commander fields, not just
  membership in an officer's formation.

### 3. Caller boundaries

0xC425E..0xC4292 scans legal shot candidates in increasing slot order,
skips nonpositive E, evaluates full score and keeps only strictly
greater candidates. 0xC0CEA..0xC0D38 scans known target candidates in a
separate order branch. 0xBC57A..0xBC5EB chooses an attacker for a given
target and multiplies the score by available shot count. 0xC4CB6 and
0xC4D01 score the candidate in both directions for a more elaborate
position/action evaluator; 0xC4D35 multiplies by an AP-derived count.
0xC2060..0xC2089 has an additional caller-specific Harpy type 50
override. These are not unconditional multipliers for every shot.

## Reloaded integration and limits

- SelectGroupAttackTarget uses both reconstructed routines only after
  existing weapon/range, short-term knowledge and visibility checks.
  A scripted/pinned target without a cohort retains its order.
  Assigned cohort candidates remain ahead of local fallback; tie on
  score uses stable tactical ID as the equivalent of retail slot order.
- Use effective GetAttack/GetDefence (rank, technology and formation
  already integrated). Reverse matchup uses target->GetAttack(enemy).
  Use SpecUnit semantic identity because SR may remap slots 48/49.
  Commander mapping uses actual hosted commander mask/legacy boolean.
- One difficulty roll for valid normal shots; SR's existing RNG stream
  and candidate iteration order are not a DOS RNG trace. The normal
  group-strength estimator 0xCB843, pursuit targets, defensive fire,
  terrain/movement path and group allocation are deliberately unchanged.
  Do not let a healing flag globally retask every enemy group.
- SR currently lacks the separate retail pending next-turn AP-loss
  accumulator (0x43E534); AP-drain target scoring uses max AP as a
  conservative proxy. This change does not invent an AP-debt save
  field or alter combat/AP mechanics. Retail zero-defence/custom data
  is guarded using denominator 1, not undefined x87 conversion.
- No new coefficients, damage multipliers, crowd quotas or arbitrary
  healing priority cap. Some valid healing targets should still
  score highest. The actual +30/-20 hit modifiers remain distinct.
- This ports the target evaluator, not all original order/attacker
  scheduling branches. Pair volley, position evaluator, and entire
  DOS action sequence parity remain separate work.

## Validation

Standalone C++23 test compiled with g++ -O2 -Wall -Wextra -Werror
-pedantic and passed. An independent instruction-level replay of
0xCA507 using the original objdump instructions, original float
constants, modeled getter reads and x87 float32 spills/rounding matched
the C++ target score on 20,000 seeded valid combinations, including
all special type branches, both flags, reserved slots and zero return
weapons. This is not a full native execution of the DOS game: the
available runtime refused the 32-bit ELF harness, so the replay modeled
only the needed instruction semantics. No full DOSBox or Windows
gameplay trace is claimed. The standalone test also covers the
weapon-effect curve, AP-drain branch, health thresholds and a weak
healing company versus a strong nonhealing opponent.

The original strategy regression workflow builds the helper and runs
wiring guards. Windows test: use the same tactical save where the
user observed focus fire, heal weak/strong companies of different
classes, compare selected shots/targets, verify dormant/assigned
groups do not retask and that healing vulnerability remains. Then
exercise all six movement selectors in the original objectives panel.
