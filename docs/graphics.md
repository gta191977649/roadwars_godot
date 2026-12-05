# Graphics settings

Graphics opens on the saved style. Use Left/Right or Enter on GRAPHIC PIPELINE to
select Original or Enhanced. The selection and option edits stay in the draft until
the player leaves Graphics with Escape or Back. If anything changed, YES applies
and saves the draft, and NO discards it. Escape in the dialog returns to editing.
Leaving with an unchanged draft goes straight back. RESTORE DEFAULTS updates the
displayed page's draft values. Both styles remember their options across restarts.
Existing preferences without a pipeline key select Original.

Original exposes the reconstructed view distance, vehicle detail, special effects,
skid marks and chrome controls, plus texture resolution and filtering. Enhanced
uses the original sky and track geometry with a separate atmosphere for each of
the twelve tracks. Sun direction, ambient fill, haze and fixture colors are authored
for this mode. Per-pixel lighting, real-time sun shadows and paint roughness apply
to race geometry. Static flare meshes provide local light anchors.

Enhanced defaults to Balanced. Performance, Balanced and Cinematic use sun shadow
distances of 35, 90 and 160 world units, respectively, and up to zero, four or
eight nearby local lights. Performance disables fog and bloom. Editing shadows,
lights, fog, light shafts or bloom updates the displayed preset to Custom when the values differ
from all three presets.

DISPLAY SETTINGS opens the shared monitor, resolution, window mode, VSync, frame
limit, rendering API, AA and internal scale controls. Back returns to the style
page. Window changes require confirmation within 15 seconds. Simulation timing
remains fixed at 60 Hz.

## Enhanced Classic

Both styles draw the installed meshes, UVs, diffuse textures, transparency and vertex
normals. When an asset omits normals the race adapter derives them from the original
indexed triangles. Gradients and contact shadows come from lights and visibility.
The renderer preserves the mesh colours used for tinting and baked shading, softening
their dark contribution under dynamic lighting. Paint and identified glass receive
dielectric highlights and sky reflections. Details painted into a shared diffuse
atlas retain the material response of their mesh part.

The twelve sections in `platform/godot/rendering/track_environments.cfg` are embedded
in the extension. Each controls the sun, sky, ambient fill, distance and height fog,
scattering, shadows, exposure, grading and bloom. The original painted sky dome
supplies the panorama; an altitude-dependent extinction term and forward solar lobe
add atmospheric perspective in linear light. Its radiance cubemap mixes in a
hemispherical sky/ground baseline. Forward+ supplies HDR, PCF-filtered directional
shadow cascades, SSAO and shadowed volumetric scattering. Compatibility uses native
depth-tested geometry and lamp haze, with reduced screen-space diagnostics.

Start a race with `--debug`, press F8 for the pointer, and expand **Enhanced Graphics**.
The rendering checkbox and Original view switch the current race in place. Direct
and indirect views isolate light sources. Normals, shadow splits and AO use engine
debug buffers. Use the track sliders and colour pickers for live edits, then
**Save track profile** to store the current track in `user://enhanced_environments.cfg`.
Debug view selection is transient. The regular Graphics page still saves the
player's preferred pipeline through its Escape confirmation.

Run `python scripts/audit_track_atmosphere.py` after packaging Release to capture
three styles and a close roadside view on each track. The audit measures Balanced
three times per track, with 60 seconds of wall-clock sampling per run, five opponents,
1080p, Vulkan and disabled VSync. Its output includes a CSV with each run, a contact
sheet and clips of Frozen Valley, Dark Forest and City Assault. The process exits
with a failure if any measured 1% low falls below 60 FPS.

## Rendering backend

Rendering API selection is independent of art direction. The host offers Metal
on macOS and Vulkan or OpenGL elsewhere. A backend change runs the GPU probe and
takes effect after restart. Vulkan and Metal use Forward+, OpenGL uses Compatibility.

All GPU shaders use Godot Shader Language. Godot owns conversion to the selected
platform API; there are no backend-specific GLSL/HLSL/Metal shader copies.

Confirmed preferences are written atomically to user://graphics.cfg. This is also
the project's startup ProjectSettings override, read before graphics-device creation.
The preceding file is preserved as user://graphics.last-good.cfg. Original installation
files and developer config.local.json are never changed.

Recovery: start with an explicit working engine argument --rendering-driver vulkan
(or metal on macOS), followed by user arguments -- --reset-graphics. This removes
saved preferences after the working driver starts. Explicit engine driver arguments
override the saved startup driver for that run. Restart from the settings page removes
session driver overrides and retains user/game-directory arguments.

## Validation

python scripts/test_graphics.py runs reconstructed GPU settings tests and a second
process verifying that the saved driver is selected during engine startup. Add
--assets to check garage chrome settings and scene teardown. The harness backs up
and restores user graphics files even when a child fails. Native backend support
requires separate platform validation; Windows results do not establish macOS/Linux
runtime compatibility. Original RoadWars is not launched by these checks.

### Race pipeline acceptance

The asset suite exercises both style pages, a legacy preferences file, saving
Enhanced in the frontend and starting a race in a fresh process. The native
race test checks sun shadows, the local-light budget, nearby City Assault
fixtures and teardown. For captures, run the following in a staged validation
project with an original installation. Replace the placeholders with local paths.

```text
godot --path <project> --resolution 960x540 --script res://graphics_pipeline_smoke_test.gd -- --game-dir=<assets> --race "--race-track=Dark Forest" --race-seed=31 --race-ai=2 --no-debug-overlay --benchmark --pipeline-output=<capture-prefix>
```

Benchmark mode samples 600 rendered frames per style or preset after warmup.
It reports the viewport GPU median and the reciprocal of the mean of the slowest
1% of wall-clock frame intervals. Image readbacks are outside the measured interval.
The optional output prefix writes matching moving-camera frames for Original
and Enhanced Balanced. The camera transforms from Original are replayed for the
Enhanced captures.

## Original frontend presentation (2026-10-24)

Graphics now uses the original options background, title/body bitmap fonts at native size, vertically centered rows and selection panel. Available editable rows display left/right arrow glyphs even when the modern host supplies only the current value. Selected labels, values and arrows use the original red-to-yellow gradient; unavailable rows stay gray. Hit testing uses the same native font height and row spacing. Implementation/debug API status text is omitted from the page.

The save question overlays the existing options and reuses `FrontendCustom`'s original dialog assets, button positions, small font and green YES/NO focus color, exactly as the Garage adapter does. Default focus is NO; Left/Right and pointer hit testing select the buttons. Failed saves retain the draft and show the error. Original graphics hardware rows remain modern backend adaptations; this presentation correction does not claim new binary findings or original-runtime equivalence.

Validation: portable graphics menu tests cover draft editing, display timeout, save confirmation, ESC cancellation, NO/discard and YES/save-and-leave. `python scripts/test_graphics.py --assets` exercises native Vulkan/OpenGL, quality, chrome, both style pages, the shared display submenu and the original save-question overlay, restoring the user's graphics preferences afterward.
