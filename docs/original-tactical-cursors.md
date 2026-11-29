# Original tactical cursors

Evidence: the Czech retail manual, printed page 9, "Typy kurzoru myši", and
the English retail `DATA/COMMON.FS` archive (1,148 entries). The original
cursor records are indexed pixels preceded by width and height, no hotspot
metadata. All use transparent index 0 and visible indices 250, 251, 254, 255.
`CURSOR.PAL` is byte-identical to the last six entries of `SYSTEM.PAL`.

| Resource | Dimensions | Purpose |
| --- | --- | --- |
| SIPKA.CUR | 12x17 | pointer |
| DOJAZD.CUR | 16x17 | move |
| SELECT.CUR | 16x16 | select |
| WAIT.CUR | 16x18 | wait |
| OTAZNIK.CUR | 16x16 | action choice |
| UNT_INF.CUR | 16x17 | unit information |
| TARGT_D.CUR | 20x24 | ground target |
| TARGT_U.CUR | 20x21 | air target |
| TARGT_UD.CUR | 20x24 | attack choice |

The plain attack crosshair pictured in the manual has no separate CUR entry
in this English archive. It is reconstructed from the common crosshair
pixels in TARGT_D and TARGT_U at runtime. Arrow-bearing cursors use a
top-left hotspot (implementation assumption; no hotspot encoded).
No original files are distributed in the repo.

Interaction: reuse the current click action bitmask, distinguish single
target from stacked visible layers, two fire layers from mixed actions,
show WAIT for global tactical input locks including reaction fire, group
movement and quick group actions, including when the pointer remains on End
Turn. Keep the existing deployment and idle HUD semantics, and restore the
pointer for the mission debrief. Refresh stationary cursor at 10 Hz, including after camera pan,
keyboard selection and turn changes. This is a UI-only change: no combat,
movement, visibility, AP, AI or input rules are modified.

The exact DOS executable conditions for the generic vs. layer-arrow cursor
and precise original hotspot have not been independently recovered;
the current distinction is a manual-guided implementation choice.

Manual verification still required in Windows/Linux: hover friendly, valid
and invalid enemies, ground/air stacks, destroyable objects, deployment,
info mode, enemy turn and reaction fire with stationary pointer, return
to player turn, group controls and overlays.

## Player attack wait state

The user's live observation of the original game establishes that WAIT is
also shown during the player's own attack, while another shot is temporarily
blocked. Reloaded now derives this from the selected shooter's non-IDLE
attack state (or KAMIKAZE special action), not from AP or remaining shots.
It refreshes after an accepted shot and when Tick changes the wait state;
when the animation finishes the normal action cursor is restored even if the
mouse has not moved. Selection of a different idle company does not inherit
the old company's attack lock. This does not block additional input or modify
combat mechanics. The exact DOS behavior when selecting another company mid-shot
still needs live comparison.
