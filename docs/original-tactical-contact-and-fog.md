# Retail tactical contact and fog of war

Status: implementation candidate, not a completed retail runtime comparison.

## Binary evidence

English retail SPELCROS.EXE from the project owner's original archive. SHA-256:
`ff6b6554a2a8c532a2a2ed2c6d437ce63b7fc6b480efb29e9f7e14f441837623`.
Instruction locations are physical file offsets (**FO**), not relocated DOS virtual addresses. Encoded operands and record offsets are separate; see [address conventions](reverse-engineering-addresses.md).

| Offset | Relevant instruction / interpretation |
|---|---|
| 0x898CC | `8B 80 09 E5 43 00 25 80 00 00 00`: read unit flags and mask 0x80. |
| 0x89902 | `C7 45 B4 01 00 00 00`: set local new-contact flag; second occupant path around 0x89937. |
| 0x9ECDC | `A2 71 2E 65 00`: store call result in global stop byte. |
| 0x4C5D5–0x4C840 | Stop/contact condition, morale check, previous unit flag and sight check, contact sound selection and playback call `E8 79 57 08 00`. |
| 0x4CAAC | `80 3D 71 2E 65 00 00`: compare stop flag; branch at 0x4CAB3 can continue instead of finishing the move. |
| 0x4CB48–0x4CBAB | Actual path cost clamped to AP, subtraction `28 82 1F E5 43 00`. |
| 0x90C92, 0x90CC4, 0x90CEA | Tile sight counter updated separately; occupant flag OR 0x80. Additional occupant/tile handling at 0x90D1D. |
| 0x4DE6A–0x4DEB3; 0x5436E–0x54381 | Explicit unit flag set/clear from sight in phase/AP bookkeeping routines. |
| 0x57CA2–0x57CFE | Enemy contact reconciliation around movement; includes extra tile flag path. |
| 0x91C15 | Test 0x80 before enemy marker display. |
| 0x4F74E, 0x4F786 | Unit flag checks in tactical selection/cursor branch. |

Confirmed: new-contact flag, stop byte, sound call, AP accounting, separate tile and unit states, explicit visibility reconciliation and marker flag.
Interpretation used by Reloaded: retain a stationary enemy contact during ordinary allied movement when terrain changes from current to explored; expire or refresh on enemy movement and phase boundaries. This is not a permanent last-known-position ghost. Additional retail flag-clear paths, exact air-specific tile flags, sprite palette, and all attack/reaction exceptions remain to be verified in DOS runtime. Exact sound resource for each unit was not verified.

## Implementation and regression scenarios

- Hummer discovers stationary enemy mid-route: interrupt after actual step, preserve remaining AP, clear route and play one existing contact sound. Panic/enemy movement is not stopped by Alliance notification. Existing defensive fire and scripted events are checked for the completed step.
- Move away and back within phase: darkened terrain, retained enemy; no duplicate notification while contact remains. `was_seen` remains historical discovery; `is_visible` 0/1/2 is unknown/history/contact. Tile sight stays separate.
- Phase changes or enemy moves out of current sight: refresh/expire contact, keep discovery. Later re-acquisition can interrupt again.
- Radar, ray, building and stacked occupant detection share contact observation; radar/form changes rebuild actual allied vision. Enemy/inactive/dead/hidden observers cannot contribute to player fog. Reaction/AI sight uses existing independent rules.
- Shooting-only temporary enemy reveal does not create permanent research/discovery; restore it when the attack ends or is aborted.
- Normal sprite/marker rendering consumes retained visibility; cursor/hover and target eligibility allow retained contacts on explored terrain, not undiscovered terrain. Existing weapon range/terrain constraints still apply. Stacked undiscovered opponent must not mask known contact. Showmap remains explicit override.
- No new save schema: persisted discovery and visibility fields are reused; old saves cannot recover already discarded contacts.
- Group queue cancellation is a deliberate Reloaded UX choice, not a DOS claim. Teleport has contact processing on arrival only. No global rewrite of audio channel scheduling, artillery, AI, or defensive-fire simulation.
- Runtime checklist: Hummer stop and AP, repeated contact, phase transitions, moving enemy, radar up/down and death, aircraft/ground stack, building, teleport, both reaction modes, artillery, group cancel, SeeUnit/TransportUnit/SaveUnit, deployment, save/load, showmap.

Tests: native tactical navigation assertions plus source-wiring checks. Full Windows engine build, original DOS emulation, audio latency and gameplay matrix are still required before release. No proprietary executable or game data is committed.
