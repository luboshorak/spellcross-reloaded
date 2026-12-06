# Issue #250 — retail tactical healing

Evidence: English SPELCROS.EXE, 1,632,112 bytes, SHA-256
`ff6b6554a2a8c532a2a2ed2c6d437ce63b7fc6b480efb29e9f7e14f441837623`.
Executable instruction locations below are physical file offsets (**FO**), not runtime addresses. Record fields and encoded operands are separate address spaces; see [address conventions](reverse-engineering-addresses.md).
Reproduce with `objdump -D -b binary -m i386 -M intel --start-address=0x5ae28 --stop-address=0x5af23 SPELCROS.EXE`.

| Evidence | Rule |
|---|---|
| 0x5AE45..0x5AE6D | min(active, wounded) |
| 0x5AE70..0x5AEB8 | nominal count 1: reduce damage by 300, floor zero |
| 0x5AEBA..0x5AEE4 | multi-member: clear fractional remainder, transfer healed members |
| 0x5AEEA..0x5AF05 | zero AP and OR status byte with 0x40 |
| 0x46825, 0x54179 | clear healing bit at own side AP restoration |
| 0xAB4F1, 0xAB519 | +30 target / -20 attacker hit percentage points |
| 0xAB53A..0xAB5A8 | difficulty modifiers follow, then clamp 20..100 |
| 0x4E38B, 0x51AC4, 0x54DDE | three calls to shared heal routine |

The AI scoring routine 0xCA507 tests healing at 0xCA655, 0xCA69C,
0xCA796, 0xCA81A and 0xCA89B. All five operands resolve to float 2.0
in LE object 3: file page base 0x116c00 plus 0x4584, 0x4588, 0x4590,
0x459c and 0x45a8. The result is compared as a candidate score at
0xBC5F1, 0xC0D24, 0xC4289 and stored in candidate records at 0xC4CC7.
It is not a double-damage rule. The first #250 implementation applied
this isolated factor to the positive AIGroupPairScore curve, causing
observed excessive focus fire on healing companies. PR #254 removed
that approximation. The combined follow-up reconstructs the complete
target-value function and its weapon-effect input rather than restoring
the isolated multiplier or inventing a new tuning factor.

See [Retail AI target evaluation](original-tactical-ai-target-evaluation.md)
for exact formulas, source addresses, runtime field mappings, tests and
remaining integration boundaries. The verified +30/-20 hit modifier
and temporary flag remain intact.

## Integration

- MapUnit::CanHeal is the shared action guard. Full positive AP,
  living company, wounds/repairable damage, no panic/freeze/paralysis
  or active animation. A successful action sets healing and spends AP.
- Individual HUD and group heal use this shared logic. UI refresh
  updates AP and movement/fire ranges; group membership is untouched.
- MapUnit::ResetAP clears healing, so Alliance remains vulnerable
  during Other Side's turn and vice versa. Copy/snapshot retains the
  field. ResetHealth clears it. Ordinary weapon hits use the additive
  modifier; no blanket damage or special-action multiplier.
- SCSAVE payload v9 adds one byte after freeze_turns in the common
  live/event unit serializer. v1–v8 load with healing false, preserving
  the v8 numbered-group layout. An older executable cannot read v9.
- Strategic victory recovery (#155) is intentionally unchanged.
- AI action 4 is dispatched to Heal at 0x54DDE (decision call at
  0x54B95). The remaining-company fallback at 0xC3DEE..0xC3E08
  checks wounds or fractional damage and returns action 4.
  Reloaded uses a conservative idle fallback after legal attack,
  special action and movement attempts; static defenders can heal
  without moving, while dormant and kamikaze/suicide orders stay
  intact. Pending movement retries take precedence. Shared CanHeal
  requires full AP and valid wounds/repairable damage.
  Earlier probabilistic AI branches around 0xBD5FB and 0xBE61D
  have not been fully mapped to the retail order system, so this is
  not a complete reconstruction of autonomous heal selection.

## Verification

The standalone test covers the issue example, all single-member
damage states, invalid/dead and no-wounds inputs, hit modifiers,
and all valid multi-member populations up to 100. A wiring regression guards the whole-score AI selector against
reintroducing a standalone healing target bonus while preserving the
actual hit modifier.
The retail integration regression checks AP, UI bar, repeat-heal
guard, status round trip, phase refill and frozen/paralyzed/panic
guards. Run the existing retail Windows integration harness with
original data before merging. Also manually check old v8 saves,
Continue, group healing of mixed companies, enemy phase duration,
AI targeting, and strategic recovery. No CZ executable or DOSBox
dynamic trace is claimed.
