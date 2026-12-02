# Experimental D3D11 direct presentation

Enable GPU acceleration and a supported tactical graphics effect in the game.
Opt into the new path before launching the executable (PowerShell):

```powershell
$env:SPELLCROSS_D3D11_DIRECT = "1"
# Launch the game normally from this shell.
```

Unset the variable (Remove-Item Env:SPELLCROSS_D3D11_DIRECT) to restore the
existing renderer. Default is unchanged. Normal tactical GPU frames can now
present the packed R32_UINT compute output directly to an RGBA8 DXGI swap
chain using a fullscreen triangle. No staging copy or Map/readback is needed
on that path. The indexed HUD remains part of the computed frame. Native HUD
button child windows still paint themselves; their compatibility needs real
Windows testing. The blt-model swap chain is intentional while GDI remains
in use.

Box selection, tactical information, quick unit and mission result overlays,
subforms, CPU-only effects, and failures use the original bitmap path. The
profiler logs samples but does not draw its GDI overlay during direct frames.
RENDER_GPU logs presentation changes; RENDER_PERF gpu_readback_ms is zero
for direct frames. This does not claim zero total CPU/GPU synchronization.

Manual validation: compare colors and HUD on/off; hover/press HUD buttons;
open and close each overlay/dialog; switch fullscreen/windowed and resize;
test 100/125% DPI and zoom, range overlays, mission transitions, unsupported
hardware, and disable GPU acceleration. Compare logs with and without opt-in.
Existing readback tests must continue passing. Direct presentation must be
validated on real Windows graphics hardware before enabling by default.
