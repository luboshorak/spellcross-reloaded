# D3D11 direct presentation (experimental branch)

GPU acceleration in Graphics Settings now selects direct tactical presentation
by default on Windows, including legacy/no-effect frames, deployment, range
previews and dialog dimming. No environment variable is needed. Disable GPU
acceleration for the original CPU renderer. Editor/strategic/menu/video windows
are unchanged.

The D3D11 compute shader writes packed R32_UINT RGB; a full-screen triangle
unpacks it to RGBA8. Present directly into the original wx canvas HWND using
the DXGI blt model. Do not cover the canvas with an opaque native child:
it can suppress WM_PAINT and intercept mouse input, freezing the map.
Flip-model is deferred until the rendering/event loop is decoupled from wx
paint invalidation. The Windows canvas does not use wx composited buffering.
ResizeBuffers updates the swap chain; window/scene switches release it before
GDI draws. Present uses DO_NOT_WAIT where supported to avoid blocking the
GUI on a saturated presentation queue. The existing GUI timer requests a
new paint after a deferred present, even when the map simulation is paused.
No GPU staging texture, CopyResource or Map is used on successful direct frames.

Canvas overlays (box selection, tactical report, quick unit controls and
tooltips, mission results, profiler) are drawn using existing wx drawing
functions into straight-alpha CPU images. Small clipped layers are uploaded
and blended by the GPU in the same order as the original paint path. Native
HUD button and dialog child windows retain their original event handlers.
This still has CPU-authored UI and indexed map uploads; it is not a GPU-only
game engine. wxGraphicsContext rasterization may differ from GDI at edges/text.

If device creation, presentation, or overlay creation fails, use the existing
bitmap/readback or CPU fallback. On builds without wxGraphicsContext, use the
bitmap path. No feature or dialog deliberately requests readback.

RENDER_GPU reports direct DXGI blt or bitmap readback (flip is reserved).
RENDER_PERF includes gpu_direct=2 (flip), 1 (blt), 0 (bitmap/CPU) and
gpu_readback_ms=0.00 on direct frames. The profiler is visible on direct frames.
The timing includes UI rasterization and presentation, not pure GPU time.

Windows smoke test: gpu_test.exe verifies compute and invalid-target fallback;
gpu_test.exe --direct additionally verifies real HWND presentation, layer
submission, absence of a covering child HWND, consecutive frames, resize, and return to bitmap mode using WARP. Run the latter on
an interactive Windows desktop. Verify actual in-game appearance, native HUD
hover/press, input and capture, subforms, debrief, FPS overlay, window/fullscreen
transitions, 100/125% DPI and zoom on real GPUs before merging.
