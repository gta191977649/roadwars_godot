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

The Bloom setting controls HDR highlights in races, the garage, all six shop views
and the results room. Each circuit has its own highlight threshold, intensity and
blur distribution. Frozen Valley reserves a tight halo for bright glints. City
Assault and Underground admit dimmer lamps, and Venom Beach spreads bright sunset
highlights over a wider area. High increases the authored intensity by 40%.
Race bloom retains HDR highlights up to 12 and distributes more energy into wider
blur levels so lamps and sunlight have a visible halo beyond their source pixels.
The garage and podium sky textures supply exterior radiance through the original
openings. The frame, concrete and floor stay in shade while the display lights
model the car and products. Off also removes the garage skylight halo. HUD and menu text render after the 3D pass.

LIGHT SHAFTS controls screen-space God Rays in Enhanced. The radial integration
uses the main camera's depth texture, including vegetation cutouts, and the same
sun colour and energy as each track's directional light. Warm sunsets have stronger
amber rays; snow retains cold white light and clear daylight uses a restrained halo.
Diffuse-sky tracks (City Assault, Coliseum and Underground) have no solar rays.
Off disables the pass, Medium uses 40 samples and High uses 64. Clouds, the painted
skyline aperture and opaque source occlusion attenuate the rays. The effect fades
at the screen edge and is absent behind the camera; off-screen geometry cannot
cast screen-space shafts. Transparent materials without depth writes cannot mask
them. Camera rays are excluded from water reflection layers.

The main garage uses this same shader and quality control with its warm exterior
spotlight. A local source mask projects the original skylight opening and grille
onto their sill plane, and scene depth blocks rays in front of that plane. Sampling
is concentrated on the projected opening so its thin screen footprint remains
smooth. This also supports the garage source above the camera's image, while
all sampled occluders still come from the visible scene. The former box volume,
authored streak functions and skylight-specific bloom pass have been removed.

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

Enhanced road materials pick up a short red reflection from the active brake-lamp meshes on nearby cars. The reflected highlight follows the viewing angle and surface roughness.

### Enhanced sunlight

Sun-facing views use a bright white solar core, an angular aureole and a wider
colour-filtered glare veil. The veil reaches foreground silhouettes while the
scene retains its directional shadows. It follows the same sun direction as the
sky disk and lighting. Glare uses linear HDR radiance before tone mapping and
bloom; overall exposure is unchanged. Both Forward+ and Compatibility draw it.
Camera glare stays out of water mirror captures; the reflected sky retains the sun.

Each track retains its own atmosphere. Venom Beach has the strongest amber sunset;
Badlands uses dry copper-gold light. Jackknife, Mystic Canyon and Sidewinder have
warmer, broader halos. Mountain Run and RWA Speedway use a smaller daylight halo.
Dark Forest retains subdued green-grey shade, and Frozen Valley uses cold white
glare with blue ambient shadows. City Assault, Coliseum and Underground keep
diffuse lighting without an added visible sun disk.

The visible solar disk is sampled across its actual angular footprint. Geometry,
the painted skyline and clouds limit glare through the native material depth samples. An opaque blocker closes the veil immediately. Sun Glare and Sun Shafts
remain independent debug controls. Per-track `glare_energy` and `glare_radius`
control intensity and angular spread. Saved track overrides retain precedence
over shipped defaults. Original rendering retains its original sky and materials.

Sun shafts integrate a restrained scattering aperture around that disk, so a
nearby ridge hiding the centre no longer switches off light from adjacent sky.
The emitting radius uses `0.65 * glare_radius`; the previous oversized fan and
procedural angular stripes are removed. Geometry and its depth mask supply the
soft ray shapes. Scattering fades more quickly away from the sun and nearly
vanishes when the source leaves the frame. Soft radiance shoulders limit both
airlight and the broad glare halo, preserving foreground detail with high-energy
profiles while retaining a bright solar core. Fully covering the aperture still
removes the effect. The 40/64 sample budgets and existing native ShaderMaterial
pass remain; no additional renderer, viewport or batch is introduced. Local
garage and station apertures keep their separate response.
Compatibility display-encodes low-radiance solar light and applies an additional
display shoulder for its 8-bit additive target.

Forward+ evaluates the smooth directional scattering integral on a cached native
Godot PlaneMesh at roughly eight-pixel spacing, then interpolates that field.
Scene geometry, depth, the solar core, glare and UI remain at native resolution;
the 40/64 integration sample counts are preserved. No extra world render,
viewport, texture or draw pass is added. The grid is rebuilt only on viewport
resize, and shaft toggles reuse cached field/glare meshes. Compatibility retains
its fragment path because its vertex stage does not expose the scene depth.
Local garage and station apertures retain their existing full-resolution path.

`solar_atmosphere_test.gd` captures normal and sun-facing views, checks the
authored profile, visible-sun coverage, broad glare, opaque occlusion and Original
comparison, then reports GPU timing and checks host RID teardown. Its optical
probe moves above canyon walls after the real ground-level capture so a sun
already hidden by terrain is not mistaken for a missing effect.

### Enhanced vegetation

The Enhanced page exposes **Tree Shader: Off / On**, enabled by default. It is
independent of Performance, Balanced and Cinematic. Preset changes retain the
switch, and restoring Enhanced defaults enables it. Existing preferences without
`tree_shader` default to On. Edits use the same draft/apply/discard flow as the
other graphics options. Off restores the previous Enhanced foliage response;
the Original pipeline and Original comparison view retain their original materials.

Identified stock tree cards, crossed palms, shrubs, forest strips and cacti keep
their original geometry, diffuse artwork and alpha contours. A rough, two-sided
leaf response adds a pigment-filtered transmission lobe when light reaches the
back of the canopy. Sun shadows, cloud shadows, overhead cover and local-light
attenuation also affect transmission. Whole-tree atlases use canopy height and
pigment to limit the response of trunks; cacti use a much weaker response.
The mixed `xtree6` atlas contains livestock and guardrails as well as a tree.
Only its billboard tree parts and foliage UV island receive the new treatment.
Ground grass textures, other billboards and fences are excluded.

A slow world-space breeze varies between plants. Mesh height supplies the root
anchor and bend weights in a separate UV2 stream, preserving original vertex
colours and UVs. Crossed vegetation also has a small leaf flutter. Bounds include
the maximum displacement, and shadow passes use the same deformation. The
interpolated race clock freezes the wind while paused. The implementation draws
on the user's Emerson Rowland 2024 CC0 shader reference without requiring its
authored RGB wind/leaf markers; frost, recolouring and emission are not enabled.

`tree_shader_test.gd` checks stock coverage, root weights, the GPU wind clock,
live switching, presets, Original comparison, scene reload and RID teardown.
Pass `--capture-output=<directory>` for isolated front/back lighting comparisons
using an original plant. `tree_shader_settings_test.gd` checks save/reload and
migration of preferences missing the new key, and can capture the Enhanced menu.
Run these in an isolated project made with `scripts/stage_godot_validation.py`.

### Enhanced race water

Six outdoor water surfaces across five stock tracks use a dedicated optical shader.
The original meshes define the boundaries. Each water body has its own scattering
colour, absorption length, roughness and wave response. Wind patches modulate
longer world-space swells with a low-amplitude ripple layer. A distance field built from the exterior mesh edges locates the banks across rotated UVs and adjacent tiles. Nearby opaque terrain supplies the wet-edge colour. Opaque scene colour and depth supply refraction,
depth absorption and contact foam. Visible horizontal water uses a half-resolution mirrored scene camera on all presets.
Shallow water transmits the refracted bed colour. Where submerged geometry ends, a procedural sediment shelf follows the mapped banks, with optical depth scaled by the track absorption length. The mirrored scene uses angle-dependent weighting, roughness filtering and highlight compression. The nearest visible water level sets the reflection plane. Other elevations and the
cascade use screen-space reflections on Balanced and Cinematic, and sky on Performance. Water follows the interpolated race clock. Visible tires intersecting a horizontal water triangle emit speed-scaled spray and expanding wake crests, which decay after the car stops or leaves the water. Badlands adds aerated falling ribbons and a broken foam line where the curtain enters its pool.

| Stock track | Surface treatment |
| --- | --- |
| Badlands | `xxWater` canyon pools retain green pigment under warm light. `xxWatfall` has separate downhill motion and softer highlights on the existing translucent cascade. |
| City Assault | Low-amplitude, broad highlights on the dark `WaterSq` waterfront. |
| Jackknife | The grey-green `WaterBeach` ribbon uses its mesh outline to place shallow water and drifting, broken foam. The blue `Water` surface above the tunnel keeps its underwater lighting shader. Under the sea tunnel, broad, slowly moving pools of light follow the refracted sun direction across the original asphalt and edge strips. The original water footprint clips the light near the portals, and steel arches interrupt it in the central span. Pale-blue daylight lifts the surrounding glass, steel and road. The Light Shafts setting controls softly widening columns of sunlight in the tunnel volume. Local wave convergence fades each shaft independently and modulates the light reaching the road. Opaque scene depth stops their contribution at the car and road. The underside gently grades from deep blue at grazing angles to pale aqua overhead, with a diffuse solar halo. |
| Mystic Canyon | Broad, slow ripples on the teal `WatDes` beneath the canyon. |
| Sidewinder | Smaller, rougher ripples on `xxWater` alongside the stone embankment. |
| Coliseum, Dark Forest, Frozen Valley, Mountain Run, RWA Speedway, Underground, Venom Beach | No separate liquid surface identified in the stock world mesh and texture survey. Frozen Valley's ice bridge keeps its ice material. |

For Jackknife's sea tunnel, upward views use flowing procedural caustic filaments
instead of the enlarged painted tile and crossed-wave brightness grid. Warped
surface normals support the refracted solar highlight. Reference attribution and
CC BY-NC-SA 3.0 terms are in `docs/agent/evidence/underwater_shader_reference.md`.
Increased filtered
transmission reveals moving light pools on the road, while narrower, stronger
underwater shafts preserve dark gaps. The underside and beam animation follow the
race clock and pause with it. See `docs/agent/evidence/underwater_transmission.md`.

The tunnel water also has geometric swell: Godot refines its original footprint
once into a cached ArrayMesh, then the vertex shader displaces three oblique waves
with analytic normals. Shoreline displacement tapers to zero against the glass.
Original retains the source mesh. No mesh is rebuilt during animation.

The same refracted caustic field lights vehicle bodies and wheels. Four vertex
samples approximate diffuse road bounce using the actual road height stored in
the native cover texture's spare channel. This adds no lights or drawing passes;
it is an approximation rather than full global illumination. Paint, metallic and
roughness affect its response. Sunlight continues to reach cars with Light Shafts
disabled, and all water/car light animation freezes with the race clock.

The water shader is project-authored. Distance fading and grazing-angle reflections
draw on the [Boujie Water Shader](https://github.com/Chrisknyfe/boujie_water_shader)
reference. `water_surface_test.gd` exercises material coverage, presets, frozen
and advancing race time, scene reload and the in-race Original view.

### Enhanced VFX

Enhanced uses the simulation's original emission events, positions, lifetimes and colours.
Each smoke volume widens over its lifetime, rises into the local airflow and loses optical density.
Dust keeps the original contact colour and spreads closer to the ground. Soot rises higher.
Forward+ samples the original weapon atlas for coloured energy, sparks and impact shells.
Engine damage emits short, curling amber flames across the hood. Airflow bends the
tips backwards as speed increases. Charcoal smoke expands above the hot gas, and a
single local light follows its glowing base. Weapon fire retains its own tapered core.
Nitrous projects a continuous jet rearward from the original rear mount. A short
cyan-white core grades into a turbulent blue edge. The boost timer drives ignition,
flow and cutoff, and a small blue light reaches nearby surfaces.
Forward+ Performance and Balanced put smoke, dust and soot into native FogVolumes.
Their original positions, colours, fade, wind drift and expanding ellipsoids feed a
shared lighting/integration grid instead of repeatedly shading overlapping transparent
boxes. Only smoke-capable pools allocate these reusable nodes. Density remains local
to authored puffs and ground mist; lights do not introduce fog. Smoke fades out before
the existing 80-metre volume boundary. Balanced uses an 80x48 grid and Cinematic ground
mist uses 96x64, with temporal reprojection at .75. Empty ground-bank cells skip noise.
Cinematic and the unlit-particle diagnostic retain ray-marched smoke. Its sample budget
adapts to projected size and optical density; a conservative bound rejects invisible
rays before sampling noise. Very faint lobes use a clipped analytic density integral.
Energy rings avoid unused smoke-noise fetches. Fire and nitrous retain their integration
budgets and emission. Lamp-halo depth visibility is evaluated per vertex rather than
repeated nine times per pixel. Balanced also uses the smallest filtered-shadow kernel,
half-size low-cost SSAO, and 37.5% planar-water captures; Cinematic keeps 50% captures.
These changes retain native main-view resolution and vehicle-highlight Bloom.
`python scripts/profile_particles.py --label <name>` isolates direct ray-marched GPU
slots and fog-grid costs. Use `--reuse-project` to retain a staged A/B binary.
`python scripts/profile_2k120.py --label <name>` captures native 2560x1440 Balanced
six-car combat, GPU/frame p99 and 1% lows, using a pinned Release DLL and silent audio.
It feeds actual elapsed time into the existing 60 Hz clock, and defaults to a 120 FPS
render cap and a thirty-second measurement. `--fps-limit 0 --enforce` checks strict
uncapped 120 FPS headroom; ordinary reports retain misses for inspection.
The user selected native 2K with occasional sub-120 frames, rather than reduced rendering scale.
The shared volumetric grid runs only while authored ground mist or visible local smoke
needs it, avoiding integration of an empty grid on clear tracks. Headlamps can illuminate
emitted smoke on clear tracks without adding fog or mandatory light beams.
Compatibility keeps fragment-stage corona depth tests because its scene depth sampler
is unavailable in vertex shaders; Forward+ uses the cheaper per-vertex test.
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

Enhanced Forward+ vehicle headlights use a white-hot centre, a soft coloured halo
and a restrained horizontal streak. Race lamps have a cool white surround; the
workshop uses warm white. Native spotlights still project onto surfaces using the
original lamp-island anchors, visibility and distance-ranked light budget.
No independent cone or fog volume is added for headlights. Native spotlights keep
their surface shadows and may scatter through existing scene mist according to
the existing atmospheric settings. Clear scenes remain clear.

The garage stand now owns a matching presentation rig. It discovers headlamp anchors
in that presentation subtree, follows vehicle rotation/replacement and restores the
original source materials when released. Store displays and Original mode keep
their previous behavior. Screen-depth effects are excluded from room reflection
probe captures. Compatibility retains original lamp sprites and native projection,
without the new corona. `headlight_test.gd` checks facing, depth blocking, absence
of added beam geometry, real garage/race images and resource release.

Each native corona and solar ShaderMaterial samples the scene depth directly.
There is no separate visibility-history compute pass or texture. Half-resolution clouds integrate a three-dimensional density field through a finite layer.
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
and per-track save/reload. Profiling reads native Godot viewport CPU/GPU timings.
Effects use the engine's sky, opaque and transparency passes; no application-owned
visibility compute pass or custom draw-submission backend remains.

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

Underground's `statceil.bmp` station roof is glazed only in Enhanced. The original
texture separates the translucent panes from opaque mullions, with an alpha depth
prepass retaining frame occlusion. Other subway ceilings remain solid. The exterior
sky and scenery are the actual scene behind the roof, rather than a replacement image.
The panes have a milk-blue frosted finish, `.72` opacity and `.94` roughness, with
mip-filtered scene transmission softening exterior detail while leaving mullions opaque.

`StationSkylight` precomputes each pitched roof's height and pane transmission from
its original triangles and UVs. Exterior geometry is tested along the existing sun
direction, and the versioned `user://station_skylight/` cache includes roof, texture,
occluder geometry and solar direction hashes. This aperture admits existing directional
and ambient lighting into the room. No extra lamp or shadow-light pool is introduced.

Depth-clipped world-space God Rays follow the same aperture and sun direction. Only
the nearest station volume within 80 units is active, with 16 integration steps on
Balanced and 24 on Cinematic; Low disables the rays. The scattering strength is `.055`
after the beam-definition review. A five-tap aperture filter keeps a narrow soft edge,
while a smooth contrast curve suppresses dim grille-edge leakage and preserves the
separation between beams. Opaque scene occlusion is retained. Bloom settings are
unchanged. Glass transmission
continues to work with the ray effect disabled.

`station_skylight_test.gd` compares glass against an opaque reference and rays against
the disabled effect, verifies frame/pane masks and opaque-object depth clipping, checks
the one-volume budget, and exercises cached reloads, three restarts and Original
pipeline isolation. Pass an absolute capture directory as its final user argument.

Underground, Badlands, Coliseum, Mountain Run, RWA Speedway, Sidewinder and Venom
Beach attach direct light to the original glow-card fixture positions. The light,
shadow and existing fixture artwork share that anchor. Explicit painted bulb tiles
provide a fallback where no original glow card exists. No additional ceiling lamp
models are generated. Balanced keeps two nearby fixture lights and Cinematic three;
their inverse-square falloff matches the cached direct component.

Covered road regions also have a cached diffuse-only ambient volume. Its samples are
not emitters: they create no direct pool, specular highlight or shadow. Two nearby
ambient samples interpolate rather than add, so the sampling grid cannot become a
pattern of point lights. The other two lookup slots retain the original fixture
lighting. The roof mask tapers the ambient volume at openings. These seven tracks use
cache revision `b16`, invalidating the previous grid-light bake; other tracks retain
their existing cache revision.

Station floor and painted wall panels use restrained detail normals, high roughness
and low exposed-metal coverage. Concrete ceilings remain matte. Material highlights
come from the actual nearby fixture lights and moving headlights. The anonymous
ambient volume has no reflection lobe.
Below-floor probes are relocated into the road's air space to prevent solid-ground
occlusion from blacking out the low corridor.

Cars and the train atlas receive a smaller share of the legacy road-art visibility lift.
Diffuse ambient fill keeps wall and ceiling detail readable. Underground limits bloom intensity,
spread and HDR bleed so paint, chrome and guardrails retain their colour. In covered
track regions, the oversized original flare cards are suppressed while the original
fixture artwork remains visible. Outdoor flare cards keep their original treatment.

The animated Underground trains attach a pair of warm cab lamps to each leading end.
The attachment follows the original cab atlas UVs and existing animated mesh transform.
Coronas use the shared depth-occlusion pass, and projected lights use the existing
distance-ranked headlight pool rather than allocating another shadow-light pool. Their
native light response supplies live highlights on road, walls and passing vehicles.
`train_lighting_test.gd` checks projected-light and corona image differences, animation
attachment, three restart cycles and teardown. No train simulation behavior is changed.

`underground_lighting_test.gd` checks four surveyed station views, the baked-only
fallback, warm colour balance, surface profiles and the live-light budget. Run with
`--race "--race-track=Underground" --race-ai=0 --interior-profile --expect-improved`
and an absolute capture directory as the last user argument. Add `--original` to
check that the Original pipeline creates no interior rig. First entry computes the
bake; subsequent entries restore the same versioned cache. This is an authored
Enhanced treatment, not a claim about the original renderer.

`tunnel_audit_test.gd` surveys covered receiving triangles across the selected course,
prioritizes tunnel materials, and captures up to eight separated views with pixel
readability measurements. Pass an absolute output directory as its last argument.
`--verify-fixtures` additionally rejects generated fixture meshes and independently
checks visible spotlight positions against the original glow-card mesh UV centres.
The twelve stock tracks were surveyed; this is a static-view rendering audit, not a
claim that an automated camera drove every part of each circuit.

Enhanced builds its interior lighting from the player's installed track and room meshes. Track
fixtures follow the UV locations of lamps painted into the original wall and ceiling textures.
Each source has a local visibility field and a single diffuse
bounce sampled from the static geometry and its texture colours. Nearby spotlights supply
moving shadows and material highlights. The direct component fades between the spotlight
and the baked field when the camera moves. The roof mask attenuates outdoor sun and skylight
independently of these fixtures.

Each Garage and store has a live lighting rig. Spotlights illuminate the vehicle stand and
the actual lamp positions recovered from the original halo quads. The lamp lenses, shadows
and room reflections follow the active room. The paint counter uses a neutral inspection
light. The main stand key grazes the body and casts a pool on the floor. A vehicle-only
fill and cool rim shape the windows, wheel arches and roof without lifting the walls.
Both backends integrate the scattered point light through a small sphere around each
fixture, clipped to scene depth. In the main Garage, a shadowed exterior spot aims
through the roof at the stand. The original skylight triangles and grille alpha
define the source mask for the shared screen-space God Rays pass. Both renderers
use scene depth to occlude the opening; the ray pattern follows its actual grille.
Use the interior lighting harness with `--sunshaft` to capture the same view with
the full effect, direct light alone, and the exterior light switched off.
With Enhanced glow enabled, visible sunset highlights in the main garage skylight
bleed a few pixels onto the surrounding roof edge.
The Enhanced room shader suppresses the old halo cards. Room surfaces retain the
original diffuse artwork, including the floor pattern and its painted wear.
Eleven original atlas layouts select material responses for the metal service floor,
rough mineral walls/posts, coated panels, polished lift piston, trusses, mesh and
equipment. Fine normals and roughness variation come directly from the original
diffuse texture; the live pass uses no replacement finish textures or procedural
steel/wear patterns. Metallic coverage and roughness distinguish the piston from
the coated lift base, the cage from the equipment panels, and the rough wall from
the service floor. Normal-variance filtering reduces sparkling in small highlights.
Room fixtures have separate coated housings, bare metal rims and luminous lenses.
Their bodies sit beside opaque original wall/ceiling triangles and connect through
short brackets and backplates; halo sprite centres are not treated as mechanical
mounting points. Main-garage key, fill, rim and fixture lights use warm colours,
with a warm ambient/reflection fill. A sparse 96-particle dust volume drifts slowly
through the light. It is camera-only, has soft fading edges, and introduces no
replacement room textures or global fog. Shop colour-inspection lighting remains
separate from the main garage atmosphere.
On the display cabinet, only the recessed backplate compresses the painted hotspot
into a matte charcoal finish. The frame and grilles retain their metal response.
The three display spots aim at the selected part on its own render layer. A short-range
warm lamp lights the recess, while softer room fixtures pick out the cylindrical housing.
The original sky, signage, vehicle finishes and frontend UI use their own materials.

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

The first visit to a track computes its tunnel lighting bake. Later visits read it from the versioned
`user://interior_lighting/` cache. Changes to the source geometry, texture contents,
fixture placement or bake version select a new cache entry. The original game data is read-only.

The rendered regression fixture accepts an absolute output directory as its final argument.
Add `--workshop` to compare live room lighting, disabled lights and disabled air scattering. Add `--range` to check the tunnel spotlight handoff. Combine `--ground` and `--vehicle-pass` for a fixed-camera ground-layer comparison and a tire-contact check.
Add `--clip` for a tunnel camera pass or rotating Garage preview, `--vehicle-pass` for a shot
following the player model beneath the Dark Forest lights, `--timing` for warmed GPU
frame timings, or `--characters` to visit the twelve character stands. The Garage UI smoke
fixture accepts `--enhanced` to exercise purchases, paint changes and re-entry in this style.

## Art-directed surface normals

Enhanced applies material-specific relief on the racing surface and verges of all twelve stock tracks. The catalog selects by full texture ID, then applies a track-specific strength and optional surface overrides. Sand, snow and ice use distinct slopes. Stone joints, wood grain and pressed metal use the original UV frame. The course wear mask softens grain on the racing line and strengthens it toward the shoulder. Dark Forest's RdDrk retains its compacted-soil profile, and Badlands' ValFlor retains its soil scan at strength 0.32.

Open **Material Lab** from **Enhanced Graphics** in the ImGui race debug interface.
All lab widgets and the PNG browser are ImGui; only the 3D preview uses Godot SubViewport. Choose an original texture ID and compare Original, Flat (Enhanced lighting with zero relief), Archived, Procedural, Scanned and Authored. The sphere and ground preview use a separate viewport with a rotating light. The race shows changes under its own lighting. Closing the lab restores the previous view and discards unsaved edits. **Save approved profile** writes a per-texture override to user://material_lab/approved.cfg. The shipped catalog is res://material_lab/manifest.cfg. Exact IDs include the track to distinguish reused basenames. A new world ID may be registered in the user manifest's [materials] section and loaded on the next course entry. Unknown IDs default to flat. Vehicle body and wheel atlas regions retain their separate finishes.

The PNG picker accepts an existing OpenGL tangent-space normal. Choose Archived first to install a comparison under user://material_lab/archived/<original texture path without extension>.png. This mode cannot be saved as a production source. In Authored mode, saving a profile stores a content-addressed copy of the selected map. Missing sources are reported in the lab and yield flat normals. Decals and signage do not receive procedural detail by filename heuristics.

The offline generator requires NumPy and Pillow. Run **python scripts/material_normals.py build/normal-study --material gravel --width 0.8 --feature-size 0.068 --height-amplitude 0.006 --frequency 1 --seed 71603**. Width, feature diameter and amplitude use metres; the lab displays amplitude in millimetres. The generator uses periodic material-specific height fields with wrapped differences and takes no diffuse input. Separate seeds and wavelengths produce two detail bands. Slopes scale with amplitude and tiling. The shader samples linear RG, reconstructs Z and renormalizes before reoriented normal blending. World XZ follows the ground across mesh boundaries. UV surfaces use Godot SurfaceTool's MikkTSpace frame with per-corner handedness. Mipmaps, anisotropic filtering, normal-variance roughening and a shorter fade for the micro layer control motion shimmer.

The shared scans use OpenGL normals from Poly Haven. Brown Mud Dry by Rob Tuytel spans 1.3 m. Gravel Floor, photographed by Matterfield and processed by Jenelle van Heerden, spans 2.3 m. The bundled 512-pixel tiles are downsampled and renormalized. Both are CC0. [Brown Mud Dry](https://polyhaven.com/a/brown_mud_dry) / [Gravel Floor](https://polyhaven.com/a/gravel_floor) / [Asset license](https://polyhaven.com/license)

## Enhanced vehicle finishes

The twelve chassis layouts use an independent linear coverage atlas, `vehicle_finishes.png`.
Each 256-pixel tile follows the top-down body artwork. Red selects glass, green lamp lenses,
blue grilles and trim, and black enamel. All six liveries and mutable damage skins for a
chassis use the same tile. Lamp activation still comes from the original vehicle
presentation. Host-authored, antialiased UV rectangles add exposed bumper metal on
the BMW, Camaro, Maser, Mustang and Trans Am; existing glass/lens/matte coverage wins
at intersections. Painted and coated utility bumpers retain their authored finish.
No source geometry, normals, UVs or liveries are edited.

Vehicle PBR uses a shared structural library under `vehicle_structures`, generated
by `scripts/vehicle_structure_pbr.py`. Twelve material variants cover gloss/satin
enamel, cast/polished alloy, frame/exposed/coated steel, rubber, matte trim, smoked
glass, lamp glass and scorched surfaces. Normal and ORM-plus-clearcoat atlases are
shared by all twelve chassis and all liveries. Existing coverage masks select the
structure, including exposed damage versus soot; paint remains dielectric while
rims and bare steel use conductive highlights. Chassis surfaces use the shared
`Chasis.bmp` identity. Window/grille coverage supplies a separate panel normal atlas.
Original dark cutouts on metal wheel/chassis surfaces supply restrained recess
normals, preserving the different wheel designs instead of inventing new holes.
Black vehicle glass stays opaque, but receives its smooth PBR variant and existing
sky/local-light reflection. No screen-space reflection pass is restored.

The material-authoring constraint is the original worn industrial art style. The
original low-resolution colour art, logos, painted wear and liveries remain the
visual foundation. New normal detail follows existing structures rather than
embossing text or adding unrelated panel lines; paint micro-relief is much weaker
than metal relief. Existing low-energy paint sky response prevents broad whitening.

Paint has a smooth direct-light clearcoat lobe so structural normal detail does
not break up the roof/shoulder highlight that feeds soft Bloom. Garage paint uses
the same explicit light evaluation as race paint, with a restrained 1.22 highlight
gain and .17 coat roughness. Race gain/coat width follow authored sun energy and
cloud coverage; light colour, attenuation, native shadows, roof cover and City
Assault's zero directional specular remain authoritative. Sky/probe clearcoat is
excluded from enamel independently of this direct lobe. Real lights produce the
highlights, with no emissive overlay. Existing Bloom quality controls and authored
scene/track thresholds, intensity and spread still apply.

Enhanced enamel uses a pigmented base (roughness .30) and a separate dielectric
clearcoat (.72 strength, .18 roughness). In races, the captured direct-light
clearcoat remains active, but enamel excludes its separate sky-IBL coat. Its base
sky-specular response is attenuated by 94-99.6%, strongest at grazing angles, to
retain the livery colour instead of bleaching body edges. Trim and exposed damage
metal retain their environment response. Deep black glazing is an opaque next
pass over the same mesh, writing scene depth and admitting no background. The
opaque body pass excludes only the window mask, preserving opaque paint depth and
shadow behavior. Window pigment is nearly black; surrounding-scene reflections
describe the pane instead of direct background transmission. No interior geometry
is added. Standalone window textures use the same treatment. Original mode retains
the original opaque window artwork.

Rim faces, sidewalls and the two tread strips are shaded separately
on the stock wheel atlas. The tread slope follows the spinning UVs and fades at subpixel
scale. Slicks use their original smooth contact surface. Rim centres have a softer
metal finish (.32 roughness), with a polished outer lip (.18 roughness); metalness
is .94. Bare bumpers use .96 metalness and .19 roughness. The custom race light
function applies conductor Fresnel and suppresses diffuse on all vehicle metal,
and uses the actual clearcoat roughness instead of a hard-coded broad highlight.
Mutable damage skins also bind the undamaged version of the same livery. The shader
compares raw paint samples before vertex lighting/tint, using matched texture filters,
so unchanged white stripes and numbers remain enamel. Changed bare-metal pixels use
.82 metalness, .46 roughness and no clearcoat; dark scorched pixels use a rough,
non-metallic finish. Glass, lamp covers and matte trim retain their existing masks.
Forward+ damage reflections use a broader trace than polished trim. Repair, repaint,
replay and garage transfer follow the existing current-paint updates automatically.
`damage_material_test.gd` checks the production finish outputs, stripe exclusion,
restoration after paint updates, and matching surface/reflection livery references.
The metal rim lip also has a restrained .14 clearcoat accent and a shallow shading
bevel. A small highlight appears where the view and real lighting line up, while
the rim centre and tire keep their previous finish. The accent fades with projected
texel footprint to avoid distant shimmer, and follows the track's directional-light
policy, including City Assault. `wheel_shine_test.gd` compares five view angles with
the accent enabled/disabled and checks that rubber pixels remain unchanged.

Vehicle reflections reuse Godot's existing sky/environment cubemap, derived from
its authored sky texture. No vehicle screen-colour/depth pass, ray march or extra
reflection render remains. Glass receives 5-18% of its native sky response;
paint receives .4-6%, with the lowest response at grazing angles. Native direct
sun/local-light highlights remain separate. Opaque black glass still blocks road
and interior backgrounds. Both Vulkan and OpenGL use this same low-cost policy.
The former screen-reflection shader and material passes have been removed.
`vehicle_shelter_test.gd` checks sky/roof response and blue-enamel colour retention
at a grazing angle. The vehicle reflection probe checks the absence of screen
reflection passes, opaque glass and direct directional highlights. These are modern
presentation choices, not new reverse-engineering claims.

City Assault has no visible sun. Its Enhanced race vehicles suppress directional
specular highlights on paint, metal and glazing, while retaining diffuse skylight,
environment response and local-light highlights. This weather adjustment is limited to
City Assault races; garage and other-track vehicle materials keep their usual response.

Enhanced vehicle glass receives native shadows and shares the body's baked roof-cover,
cloud and station-skylight inputs. Covered fragments suppress directional highlights
and outdoor sky reflection; local lamps and authored station openings retain their
lighting. The paint clearcoat also masks its separate sky-IBL lobe below roofs, while
preserving its local-light lobe. This closes the bright rear-window/roof leak in tunnels.
`vehicle_shelter_test.gd` checks live bindings on Coliseum, Jackknife and Underground,
then isolates sun, sky, roof, aperture and local-light response with production shaders.

Vehicle front coronas use twice the previous intensity, a 25% larger source radius,
and a slightly broader white core/halo. Train lights retain their previous settings.
No independent beam geometry is added. The controlled headlight probe grows from
24 to 52 lit pixels while retaining foreground depth occlusion and rear-view attenuation.

Garage vehicle equipment is displayed inactive: force-field, lightning, weapon-flash
and smoke surfaces are omitted while the mounted weapon geometry stays visible.
This is confined to frontend vehicle uploads; race effect handling is unchanged.
Paint-store bottles have explicit container/liquid material roles. Their clear
container blends after the fill without writing depth and never uses opaque smoked
vehicle glazing. Dense lacquer keeps each product's authored colour, adds a coloured
metallic sheen and restrained clearcoat highlights, and remains visible through the
container. Original geometry, UVs and six paint-selection colours are preserved.
Weapon/spray-gun, engine and armour UV sheets now have five authored normal/ORM
pairs under `showroom_finishes`. ORM stores occlusion, roughness and metalness;
the normal maps retain brushed, ribbed and recessed detail without changing meshes.
Steel barrels and receiver hardware, coated housings, labels and rubber grips have
separate responses. These maps are generated by `scripts/showroom_weapon_pbr.py`
from authored UV regions and procedural detail, without sampling original albedo.
Plate bevels, rivets and muzzle-bore rings add macro relief around the existing
artwork's holes. Sampling follows the original bottom-up texture convention and
converts the green-up OpenGL normals into that UV frame. No holes are cut into or
added to source meshes; original silhouettes and colour artwork are retained.
Only Enhanced Garage/store equipment uses them. The existing sky/probe and lights
provide their reflections; no screen-space trace or extra reflection render is added.
Liquid alpha varies from .76 to .92 with viewing angle to keep dense colour with
some transmission; glass uses a much lighter .055-.255 edge-weighted coverage.
Both layers avoid transparent depth writes, with glass drawn after the fill.
`showroom_material_test.gd` checks all six colours and container layering on Vulkan
and OpenGL; the original-asset frontend scene test covers equipped Missile Jammer
models without force-field surfaces across the vehicle roster.

## Original frontend presentation (2026-10-24)

Graphics now uses the original options background, title/body bitmap fonts at native size, vertically centered rows and selection panel. Available editable rows display left/right arrow glyphs even when the modern host supplies only the current value. Selected labels, values and arrows use the original red-to-yellow gradient; unavailable rows stay gray. Hit testing uses the same native font height and row spacing. Implementation/debug API status text is omitted from the page.

The save question overlays the existing options and reuses `FrontendCustom`'s original dialog assets, button positions, small font and green YES/NO focus color, exactly as the Garage adapter does. Default focus is NO; Left/Right and pointer hit testing select the buttons. Failed saves retain the draft and show the error. Original graphics hardware rows remain modern backend adaptations; this presentation correction does not claim new binary findings or original-runtime equivalence.

Validation: portable graphics menu tests cover draft editing, display timeout, save confirmation, ESC cancellation, NO/discard and YES/save-and-leave. `python scripts/test_graphics.py --assets` exercises native Vulkan/OpenGL, quality, chrome, both style pages, the shared display submenu and the original save-question overlay, restoring the user's graphics preferences afterward.

## Native presentation ownership

Original and Enhanced use the same Godot scene/resource ownership boundary. Geometry,
LOD display selection, Camera3D clipping, native occluders, mesh nodes and UI nodes all
belong to the Godot layer. Gameplay visibility remains independent of camera culling.
World and game UI presentation do not allocate rendering RIDs or submit custom draw batches.
The user-authorized ImGui debug layer has a separate, platform-only canvas submission path.
Coronas and solar effects sample native scene depth through ShaderMaterial; the old
visibility-history compute compositor and its separate GPU timing control are removed.

Frontend and HUD image records contain semantic rectangles, atlas regions, gradients and
rotation, realized by persistent TextureRect/AtlasTexture nodes. Debug windows, graphs and
markers use restored ImGui, with no Godot Control widgets. The dedicated platform adapter
owns retained Node2D canvas commands and the font texture: an explicit diagnostic exception.
NativeCanvas, CanvasDrawList, ServerRenderer and PresentationResources remain deleted.
SceneState stores retained host values; native realization helpers are private. No game UI
path creates a new mesh from submitted triangles each frame.
