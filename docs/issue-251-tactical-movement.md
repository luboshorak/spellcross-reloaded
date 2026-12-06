# Issue #251: original movement presentation options

English retail SPELCROS.EXE (SHA-256 ff6b6554a2a8c532a2a2ed2c6d437ce63b7fc6b480efb29e9f7e14f441837623).
Executable code/string locations below are physical file offsets (**FO**); explicitly named data operands are not FO. See [address conventions](reverse-engineering-addresses.md).

- Strings 0x11a132 and 0x11a14a identify SetMovementTypeAlliance and
  SetMovementTypeOtherSide. 0x11aba6..0x11abb6 stores Normal, Fast, Jump.
- Configuration parser 0x9ceeb..0x9cf87 writes 0=Normal, 1=Fast, 2=Jump
  to two independent data operands 0x272395/0x272397. The binary
  defaults at 0xb7f7d/0xb7f84 are Fast. The supplied archive's CFG
  explicitly sets both to Jump. Save serializer 0xb7d32..0xb7e41
  emits the corresponding names.
- 0x4609b..0x460c4 loads Alliance presentation; 0x53e13..0x53e45
  loads Other Side. Jump sets the animation control operand 0x64f8e4
  to 1; Normal/Fast set it to 2. 0x9dd4d..0x9dd64 selects an
  interpolation increment of 2 or 4 (Fast).
- 0x9e609 and 0x9e692 multiply the interpolation counter by this
  increment. 0x9e35b and 0x9e858 branch around animation in Jump.
  0x9dd09..0x9dd4a temporarily skips presentation for units without
  the required visibility flags; 0x9eeb3 restores the control operand.

## Reloaded candidate

The original tactical HUD options panel (FormMapOptions, BATTOPS.QH
movement region 118,24,169,91) already contains the movement heading and
mission objectives. Restore the six in-panel selections using its existing
retail font/palette and shared native paint/hit-test geometry. No separate
dialog, menu-bar entry or strategic/home menu is added. Both preferences
persist to INI outside game saves. Selected row uses the existing yellow
palette index; clicking a mode keeps the panel open. The row positions are
based on the existing panel layout; exact retail pixel comparison remains
to be checked.
Default remains Jump for backward compatibility (explicitly a Reloaded
decision, not the binary's default). Normal/Fast interpolate visible
non-teleport unit sprites at 30 ms using normalized phase 2/4 of 16.
The ratio is recovered; absolute DOS timing and slope interpolation
are not calibrated. Camera behavior is unchanged.

A real tile step remains in the existing shared movement state machine.
The transient per-unit phase never changes occupancy, AP, LOS, A*
route, movement costs, reaction fire or script events; all occur once at
arrival. Hidden enemies and enemy crossings involving a non-visible tile
retain Jump without disclosing unseen movement. Teleports retain the
existing specialized effects. Route cancellation resets phase, and
snapshot copies reset it with the existing transient movement state.
Rendering moves the sprite, shadow caster and selection marker, not
terrain geometry or hit testing.

Test on Windows: independent choices and relaunch persistence; all
six mode/side combinations, two-tile and multi-tile movement, changing
options while moving, group cancellation, reactions and new contacts
at arrival, AI hidden/visible transitions, terrain slopes and aircraft,
teleport effects, and save/load. Absolute DOS timing and terrain
draw-order parity are not claimed. A live DOSBox comparison and full
Windows build are still required.
