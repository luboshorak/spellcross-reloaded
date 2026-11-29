# Compact tactical unit selection

Opt-in via Units > Quick unit selection or Ctrl+U. Default off for each application session.
The canvas-only 276 x 74 DIP panel sits above the retail HUD on the lower left, with the original two rows of five cells and a sixth column for Scout and Heal. Counts represent living, active, deployed friendly units across the map. The panel uses custom line pictograms, small rounded translucent tiles, a muted palette and the existing menu font. No retail icon bitmap is loaded for this panel. Click a category, Scout, All, or Type (same underlying type as the active company, including paired transformation states); Shift+click adds to the transient group. Escape leaves group mode as before. Numbered group membership is never overwritten. Group movement uses the existing group command machinery; no new movement, attack or save logic.

The new top-level Units menu exposes every selection command independently of panel visibility. Mobile infantry follows the live air/ground layer for category counts and selection. Hover Type to see the reference unit name.

Manual verification still required:
- Czech/English, windowed/fullscreen, map zoom and UI DPI; original HUD untouched.
- Empty categories and right/left/wheel clicks on panel must not issue map orders or pan.
- Děla/Arty includes only artillery IDs 24–28; Roland/Gepard/AMX13 are PVO, both Destructor states and UDES are tanks. Unknown armored units do not fall back to artillery.
- Type selects the active company's type family (7/8, 35/36, 17/73 are paired transformations); Shift adds without duplicates; numbered groups remain unchanged.
- Click on terrain follows existing group movement; Escape restores solo controls and range overlays.
- Confirm inactive, dead, hidden, enemy and undeployed units excluded; panel absent during deployment, tutorials and result screens; selection blocked during enemy/reaction/panic phase or current group move.
- Load an existing save, complete a mission, and confirm no save format changes.

No Windows or Linux GUI build/run is performed by this change itself.

## Contextual group actions
For selected groups, compact directional action pairs appear above the main panel only if relevant. The Units > Group actions submenu exposes the same commands. Deploy/undeploy, takeoff/land, radar on/off and turret up/down use native per-unit starters and AP charges. The count is the number currently ready. Already-correct states, insufficient AP, disabled or busy units are skipped; a blocked landing or takeoff is skipped rather than moving the company automatically. Native Tick advances pending animations; movement/attack/end turn are blocked until the batch finishes. No save format changes. Verify mixed and homogeneous groups, low AP, occupied air/ground layer, off-screen units, save availability, and view/range refresh after the last animation.

## Scout role
Scout is an overlapping selection containing Rangers (2), Hummer (29), MI24 (32) and both UDES states (35/36). It does not change their regular categories, unit stats, upgrade requirements or All counts. Both the menu and the panel use the shared matcher for counts and selection. Check Scout with no reference unit, mixed states, Shift+click and UDES turret actions; ensure a Scout click never triggers a neighboring selection or map order.

## Heal selected units
The twelfth tile (under Scout) and Units > Heal selected units are commands, not selection filters. Their target is the current temporary/numbered group, or the single selected unit if group mode is off. Only active living friendly units with full positive AP, wounds or repairable damage, no panic/paralysis/freeze and no pending animation can heal. Native Heal() consumes the whole AP pool and does not resurrect casualties. The tile counts eligible selected companies; zero is disabled and leaves selection unchanged. Verify mixed healthy/wounded/damaged/partial AP units, a HUD reference outside the group, no selection, single selection, repeated clicks, enemy turn, animation and movement guards, and AP/range refresh. Panel remains 276 x 74 DIP.
