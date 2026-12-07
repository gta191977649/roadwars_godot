# Diagnostic extensions

These are modern tools, not recovered game functions. Portable code owns bounded
thread-safe log storage, stream capture and frame timing. It has no ImGui or Godot
dependency. ImGui UI and diagnostic projection live in `platform/godot/debug`.

The user explicitly requested restoration of the original ImGui tools. All six
windows are retained: Console, Render profile, Race Debug, AI States, Enhanced Graphics
and Enhanced VFX. The original pinned imgui-console supplies command history,
completion, scrolling, help and commands. The Godot adapter supplies logging,
Unicode keyboard/mouse/wheel/focus events and a DPI-scaled font atlas.

Console and race windows start collapsed; F8/backquote toggles mouse capture.
Clicking the game background resumes game focus. Escape remains reserved for the
original pause/menu flow. Race options expose routes, checkpoints, collision shapes,
AI state, inspection, Auto Drive, deferred track changes, repair and invincibility.
Graphics/VFX windows edit the current native Godot presentation settings.

The dedicated ImGui canvas adapter uses retained Node2D canvas items, node-owned
clipping and the font texture. It creates no Godot Control widgets and no per-frame
ArrayMesh. Vertex lists are converted once per ImGui list and shared between draw
commands. This debug-only submission exception does not restore ServerRenderer,
NativeCanvas, CanvasDrawList, a general triangle-array interface or a 3D backend.
Game UI and Original/Enhanced world rendering still use native Godot scene owners.

Timing records one wall-clock sample per distinct engine process frame, including
manually stepped presentation. The 600-sample graph includes every sample. It reports
frame intervals, not isolated GPU execution time. The retired light-visibility compute
pass and its unavailable timing control are not recreated.

Validation commands (all engine wrappers select the silent Dummy audio driver):

```powershell
python scripts/build.py godot
ctest --test-dir build/godot -R debug_overlay --output-on-failure
python scripts/smoke_debug_overlay.py --headless
python scripts/smoke_debug_overlay.py --track "Dark Forest"
python scripts/smoke_competition_godot.py --headless --seed 31
```

The standalone ImGui contract tests operate the actual window/context state, controls,
DPI rebuilds, log bounds and stream restoration. Native smoke tests exercise input,
focus, absence of Control nodes, restarts and teardown through the real adapter.

Material Lab is also an ImGui window, opened from Enhanced Graphics. Its Godot
script retains only preview nodes, material edits and persistence policy. The preview
texture is displayed by ImGui; parameter widgets and the PNG browser create no
Godot Window, Control, SubViewportContainer or FileDialog.
