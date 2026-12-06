# Reverse-engineering address conventions

Use explicit address spaces for all new executable evidence. A hex number
alone is not a reproducible disassembly reference.

| Label | Meaning |
| --- | --- |
| **FO** | Physical byte offset in the original executable file (zero-based). |
| **LE-VA** | Virtual address in a reconstructed LE object, including its declared virtual base. |
| **OBJ+** | Offset relative to the named LE object, without its base. |
| **REC+** | Field offset within a unit, group, tile, save or resource record; not an executable address. |
| **OPERAND** | Absolute address or literal encoded in an instruction. Identify the referenced object if resolved; do not treat it as FO. |

For each evidence block record edition/patch, file name, size and SHA-256
where available, object/base, address type, and disassembly command or
mapping method. Distinguish the observed instruction, decoded semantics and
Reloaded interpretation. Never transfer an address between EN and CZ by
assuming the same layout.

## EN retail example

The EN retail `SPELCROS.EXE` used in the AI and healing studies has
1,632,112 bytes and SHA-256
`ff6b6554a2a8c532a2a2ed2c6d437ce63b7fc6b480efb29e9f7e14f441837623`.
LE header FO `0x2c80`; the recorded first code object has LE-VA base
`0x10000` and file data beginning at FO `0x3ec00`.
The actual LE object/page mapping determines the correspondence. Only in
a verified contiguous, file-backed portion of that object may one use
`FO = 0x3ec00 + (LE-VA - 0x10000)`. Do not apply this shortcut globally
to other objects, sparse pages, other editions or data operands.

For a raw-file instruction slice, use the actual FO:
```sh
objdump -D -b binary -m i386 -M intel --start-address=0x5ae28 --stop-address=0x5af23 SPELCROS.EXE
```
This is the #250 healing study's raw offset range; raw disassembly of
the whole executable does not reconstruct the LE virtual map or fixups.
For LE-VA evidence, reconstruct object pages from the LE tables, then
disassemble the mapped object using its base. Preserve the original
bytes and mapping metadata; document any tool rebasing.

## Existing research address index

| Document | Address space |
| --- | --- |
| [AI groups](original-tactical-ai-groups.md), [target evaluation](original-tactical-ai-target-evaluation.md) | FO, except identified object/record offsets and operands |
| [Healing #250](issue-250-tactical-healing.md), [movement #251](issue-251-tactical-movement.md), [contact/fog](original-tactical-contact-and-fog.md) | FO, except separately identified operands |
| [Reaction #188](issue-188-tactical-reaction-fire.md), [deep EN reaction study](Spellcross_reaction_fire_original_vs_reloaded_2026-11-22.md) | LE-VA for executable code, base `0x10000`; unit record fields are REC+ |
| [Retail finale](retail-campaign-finale.md) | LE-VA; separate CZ/EN studies, no assumed shared offset |

These labels clarify existing documented provenance; they do not
constitute a fresh independent disassembly or retroactively verify every
historical address. Where a historical note does not identify a space
or exact binary hash, mark it unknown and recover it from the original
research before converting it. Retain the original address as published.
