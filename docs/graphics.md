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
depth-tested geometry and analytic height fog, with reduced screen-space diagnostics.

Start a race with `--debug`, press F8 for the pointer, and expand **Enhanced Graphics**.
The rendering checkbox and Original view switch the current race in place. Direct
and indirect views isolate light sources. Normals, shadow splits and AO use engine
debug buffers. Use the track sliders and colour pickers for live edits, then
**Save track profile** to store the current track in `user://enhanced_environments.cfg`.
Debug view selection is transient. The regular Graphics page still saves the
player's preferred pipeline through its Escape confirmation.

### Enhanced VFX

Enhanced uses the simulation's original emission events, positions, lifetimes and colours.
Each smoke volume widens over its lifetime, rises into the local airflow and loses optical density.
Dust keeps the original contact colour and spreads closer to the ground. Soot rises higher.
Forward+ samples the original weapon atlas for coloured energy, sparks and impact shells.
Fire has a tapered, turbulent core, and nitrous uses a blue exhaust lobe oriented along its emitted velocity.
Headlamps and transient combat lights illuminate the particles. Asphalt,
aggregate and the Frozen Valley ice road use separate roughness responses across compacted and loose ground. On Forward+, Frozen Valley has deeper blue-grey mist in the valley floor and Dark Forest
has shallow, patchy mist in its low ground. The remaining ten tracks use distance haze alone.
The track profile controls bank depth in metres, base elevation and density. The global
volume density is zero. Headlights and authored tunnel fixtures illuminate the same air and tire smoke,
so lining up cars cannot add more fog. The tunnel cover mask suppresses outdoor mist. Performance shortens the
particle range and defaults to static skies. Balanced and Cinematic enable moving cloud
sheets, with two or four projected headlights respectively. These lights use the positions
of the indexed islands in each original headlamp mesh. Their projection and radial
coronas have independent switches. Track flare meshes render their original materials. Static track illumination follows the lamps painted into the installed artwork.

A 128-texel GPU history stores one visibility value per active corona and one for the
sun. It samples resolved opaque depth after the opaque pass. The transparent pass
consumes the history directly. Half-resolution clouds integrate a three-dimensional density field through a finite layer.
Balanced takes six samples and Cinematic takes twelve. An authored horizon in each
panorama's original UV space masks clouds, solar disk and glare behind the painted
scenery. The sky-aperture debug switch displays this mask. Cloud shadows use a
cheaper projection of the same moving weather field.

At race load, opaque static track triangles supply a height interval and distance
to open sky for each covered map cell. Materials evaluate that interval at the
shaded point. Overhead decks block directional diffuse and specular light and
replace sky radiance with an interior fill. At portals the influence tapers over
seven world units. Local lamps still illuminate sheltered surfaces. Nearby headlamps
use shadowed spots that illuminate surfaces and any mist present.
Weapon flashes, impact pools, rear blasts and flame streams supply short-range lights.
Balanced keeps four combat lights and Cinematic eight. Weather is visual
only. The original painted panorama supplies the background.

Expand **Enhanced VFX** in the race debug overlay for live comparison, effect controls
and per-track save/reload. The **GPU timing** checkbox displays the visibility compute
pass. Other effects share the engine's sky, opaque and transparency passes. Pass the
Godot argument `--gpu-profile` before `--` to print the engine's pass timings.

The real-track fixture `atmosphere_route_test.gd` takes the capture directory as
its last user argument. It renders both presets from a fixed simulation seed, saves
four driving frames per preset and reports median and P95 viewport GPU time.
Pass `--detail` before the directory for the Mountain Run ridge mask and pan,
Jackknife tunnel column and portal sequence, or Venom Beach sun and live weapon flash.

The native fixture `enhanced_vfx_test.gd` takes `--race --race-track=<track>
--game-dir=<assets> --vfx-profile --capture-output=<directory>` after the Godot
argument separator. It captures each phase at a fixed camera, records viewport GPU
timings and verifies occluded corona visibility with a depth blocker. The `--volume-only`
variant checks depth-clipped smoke, local scattering, fire and the moving road highlight
in both Forward+ and Compatibility.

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

## Enhanced tunnel and Garage lighting

Enhanced builds its interior lighting from the player's installed track and room meshes. Track
fixtures follow the UV locations of lamps painted into the original wall and ceiling textures.
Each source has a local visibility field and a single diffuse
bounce sampled from the static geometry and its texture colours. Nearby spotlights supply
moving shadows and material highlights. The direct component fades between the spotlight
and the baked field when the camera moves. The roof mask attenuates outdoor sun and skylight
independently of these fixtures.

Each character's Garage is baked around its vehicle stand. The six stores use their own room
geometry, display anchor, fixture positions and key/fill/rim setup. The paint booth uses a
near-neutral key. Tires use a lower, raking key to bring out the tread. The rotating vehicle,
store products and moving doors receive light at their current positions and are excluded
from the static reflection capture. A room owns its lighting during display, including when
stores have been preloaded. Balanced uses up to two live Garage spots and six tunnel spots.
Cinematic allows four and ten respectively and enables Garage screen-space ambient occlusion
on Forward+.

Tunnel spots begin blending into the baked field over 14 world units at the selection boundary.
Their selection radius is 84 units on Balanced and 116 on Cinematic. Each lamp retains its own
local throw, including when several fixtures are visible around a bend.

### Ground surfaces

Each stock track lists its receiving texture names and its own pigment, wheel width,
shoulder width, wear balance and roughness limits in `track_environments.cfg`.
The renderer follows the original forward lap file's optimal line and branch gates.
It samples collision height at each gate. A world-space grid selects nearby line segments
so the shader can evaluate tire and shoulder distances in metres, including on bends.
Reverse races share the same surface wear. Dark Forest's curved tunnel uses its original
cross-road UV strip and a placed deposit at the inside curb.

RWA Speedway has a broad rubber line. City Assault uses a quieter street treatment
across asphalt, alleys and cobbles. Mountain Run has dusty margins, Jackknife has warm
compacted pavement, and Venom Beach carries pale sand onto its circuit shoulders.
Coliseum separates arena grit from tunnel metal. Badlands has broad oxide-colored wear,
Mystic Canyon has softer sand tracks, and Sidewinder has tighter worn paths on granular
roads. Underground distinguishes dark station flooring from street asphalt.
Frozen Valley has cool compressed snow, rough powder and a smoother ice bridge.

The original mesh normals and base UVs supply the lighting and diffuse texture. A separate
mipmapped albedo mask adds grain, tonal variation and broken wear. Surface roughness controls
the spread of highlights. The nearest eight visible tire patches darken ground at their
contact height. Enhanced Graphics > Ground surfaces exposes grain intensity and tiling,
macro intensity, wear, roughness endpoints and contact darkening for the selected track.

Use `ground_course_test.gd` with Forward+, `--fixed-fps 60 --resolution 960x540`,
a fixed race seed and opponent count, and an absolute output directory as the last argument.
It captures the race grid, a fixed surface camera on each track, and a separate snowbank view
on Frozen Valley. `--ground-baseline` also accepts an earlier binary. On RWA Speedway,
`--ground-motion` checks sixteen forward camera positions against an unshadowed reference
in a sunlit road region to detect moving self-shadow patterns.

The first visit computes the local bake. Later visits read it from the versioned
`user://interior_lighting/` cache. Changes to the source geometry, texture contents,
room placement or bake version select a new cache entry. The original game data is read-only.

The rendered regression fixture accepts an absolute output directory as its final argument.
Add `--range` to check the spotlight handoff. Combine `--ground` and `--vehicle-pass` for a fixed-camera ground-layer comparison and a tire-contact check.
Add `--clip` for a tunnel camera pass or rotating Garage preview, `--vehicle-pass` for a shot
following the player model beneath the Dark Forest lights, `--timing` for warmed GPU
frame timings, or `--characters` to visit the twelve character stands. The Garage UI smoke
fixture accepts `--enhanced` to exercise purchases, paint changes and re-entry in this style.

## Enhanced vehicle finishes

The twelve chassis layouts use an independent linear coverage atlas, `vehicle_finishes.png`.
Each 256-pixel tile follows the top-down body artwork. Red selects glass, green lamp lenses,
blue grilles and trim, and black enamel. All six liveries and mutable damage skins for a
chassis use the same tile. Lamp activation and transparency still come from the original
vehicle presentation. Rim faces, sidewalls and the two tread strips are shaded separately
on the stock wheel atlas. The tread slope follows the spinning UVs and fades at subpixel
scale. Slicks use their original smooth contact surface.

## Original frontend presentation (2026-10-24)

Graphics now uses the original options background, title/body bitmap fonts at native size, vertically centered rows and selection panel. Available editable rows display left/right arrow glyphs even when the modern host supplies only the current value. Selected labels, values and arrows use the original red-to-yellow gradient; unavailable rows stay gray. Hit testing uses the same native font height and row spacing. Implementation/debug API status text is omitted from the page.

The save question overlays the existing options and reuses `FrontendCustom`'s original dialog assets, button positions, small font and green YES/NO focus color, exactly as the Garage adapter does. Default focus is NO; Left/Right and pointer hit testing select the buttons. Failed saves retain the draft and show the error. Original graphics hardware rows remain modern backend adaptations; this presentation correction does not claim new binary findings or original-runtime equivalence.

Validation: portable graphics menu tests cover draft editing, display timeout, save confirmation, ESC cancellation, NO/discard and YES/save-and-leave. `python scripts/test_graphics.py --assets` exercises native Vulkan/OpenGL, quality, chrome, both style pages, the shared display submenu and the original save-question overlay, restoring the user's graphics preferences afterward.
