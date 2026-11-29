# Compact tactical unit selection

Opt-in via Game > Quick unit selection or Ctrl+U. Default off for each application session.
The canvas-only 230 x 74 DIP panel sits above the retail HUD on the lower left, with two rows of five cells. Counts represent living, active, deployed friendly units across the map. The panel uses retail company icons, muted palette and the existing menu font. Click a category, All, or Type (same exact tactical type as the active company); Shift+click adds to the transient group. Escape leaves group mode as before. Numbered group membership is never overwritten. Group movement uses the existing group command machinery; no new movement, attack or save logic.

Manual verification still required:
- Czech/English, windowed/fullscreen, map zoom and UI DPI; original HUD untouched.
- Empty categories and right/left/wheel clicks on panel must not issue map orders or pan.
- Type selects exact type IDs; Shift adds without duplicates; numbered groups remain unchanged.
- Click on terrain follows existing group movement; Escape restores solo controls and range overlays.
- Confirm inactive, dead, hidden, enemy and undeployed units excluded; panel absent during deployment, tutorials and result screens; selection blocked during enemy/reaction/panic phase or current group move.
- Load an existing save, complete a mission, and confirm no save format changes.

No Windows or Linux GUI build/run is performed by this change itself.
