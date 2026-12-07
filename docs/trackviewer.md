# Trackviewer

Open the console with F8 (or the backtick key), expand it if necessary, and enter
`/trackview`. This works from the frontend and during a race. Trackviewer starts
an independent, static scene; leaving returns to the main menu.

## Workspace

The resizable three-column ImGui workspace keeps the photograph in the middle.
The left library has Scene, Vehicles and Layouts categories. The right inspector
has Transform, Vehicle, Camera and Render categories; Vehicle separates Equipment
and Damage. File, Edit, View and Help menus contain document and editing actions.
The top toolbar contains Original / Enhanced selection and capture actions.

Choose an installed track under Scene. Add models under Vehicles, then select a
car in the world or the placed-vehicle list. The same model can be added several
times. Vehicles retain independent equipment, damage and visibility.

Drag a vehicle over the ground or use the coloured axis handles. Transform also
provides position, heading, pitch and roll fields, ground placement, pose reset,
visibility and optional ground snapping. Rotation mode supports all three axes.
Vehicles retain their source proportions.

Equipment provides existing paint jobs, tire type/quality and the front, side
and rear weapon slots. Weapons are displayed at their installed mounts; no combat
simulation runs. Damage controls create deterministic, artistic body deformation
and paint damage through the existing damage operations. Repair resets that car.

## Camera and controls

| Action | Control |
| --- | --- |
| Fly / mouse look | Hold right mouse button |
| Move | WASD |
| Down / up | Q / E |
| Faster / slower flight | Shift / Ctrl |
| Adjust lens or speed | Mouse wheel over the world |
| Temporarily adjust the other wheel setting | Shift + wheel |
| Select wheel setting | Camera > Mouse wheel adjusts |
| Select / move vehicle | Left click / drag |
| Move / rotate tool | T / R |
| Focus selection | F |
| Duplicate / delete | Ctrl+D / Delete |
| Undo / redo | Ctrl+Z / Ctrl+Y |
| Save / open layouts | Ctrl+S / Ctrl+O |
| Original / Enhanced | P |
| Hide all UI and editor markers | Tab |
| Console | F8 / backtick |
| Clean screenshot | F12 |
| Matched comparison | Shift+F12 |
| Release flight, restore UI, or request exit | Escape |

The wheel defaults to FOV. Wheel up zooms in; FOV is limited to 15–120 degrees.
Camera also has a FOV slider, angle presets, movement speed and sensitivity.
New viewers opened from the frontend use the race camera's 50-degree default.
Entering from a race inherits that camera's actual FOV and live rendering profile,
including unsaved sun, bloom and optical-effect adjustments. Saved layouts retain
their explicit FOV. Changing FOV changes the sun's apparent size on screen.
Scrolling over a panel scrolls that panel. Text editing does not move the camera
or trigger editor shortcuts. Losing focus releases flight and held movement keys.

## Original / Enhanced comparisons

Both styles use the existing project pipelines. Switching preserves camera pose,
FOV, car placement, appearance, damage and scene time. Race and viewer use the same
Godot scene renderer, sky shaders, solar shaders and environment implementation.
Resolution, render scale and anti-aliasing stay shared between the two styles.
Filtering follows each race pipeline's policy; choosing a filter in Quality sets
the same filter for both modes. Viewer changes are live only; leaving restores
the game's prior graphics settings.

Render has three categories:

- **Effects:** sun angular radius/halo/direction/intensity/colour, ambient light,
  bloom intensity/threshold/spread, exposure/grading, sun shafts, glare, lens flare,
  fog, clouds, wind, shadows/AO, reflections, ground detail, particles and headlights.
- **Quality:** Performance/Balanced/Cinematic presets, individual effect budgets,
  anti-aliasing, render scale, texture quality/filtering, vehicle detail and foliage.
- **Scene:** environment playback, exact scene time and sky-aperture inspection.

Angular sun/glare controls display degrees and use the existing renderer's radian
values internally. Every effect adjustment uses the shared race parameter/range
tables and native rendering owners. Effects and quality are saved with layouts.
Reset graphics to baseline restores the inherited race profile (or current track
defaults) without changing vehicle placement, camera or the selected pipeline.
Bloom requires a nonzero bloom quality; shafts require sunlight, atmosphere,
the sun disc and Enhanced VFX. The panel explains these dependencies when disabled.

Environment time starts paused. Render can play it or set an exact scene time.
Track rotation, foliage, water, clouds, cloud shadows and time-dependent mist use
the viewer clock. Ordinary gameplay keeps its existing clock behavior.

A snapshot saves the current viewport resolution with all ImGui, HUD, selection
and editing markers hidden. A comparison freezes the composition, captures each
pipeline after rendering has warmed up, and writes:

- `original.png` and `enhanced.png`, without added labels.
- `comparison.png`, with Original on the left and Enhanced on the right.
- `capture.json`, containing the shared scene and capture quality settings.

Output uses unique folders under `user://trackviewer/screenshots/`. File > Open
screenshots folder opens the actual user-data location. Escape cancels a pending
capture; resizing the viewport cancels it with a status message. Both paths restore
the previous style, UI and environment playback state. These names identify the
reconstruction's renderer modes, rather than screenshots of the original executable.

## Layout storage

Layouts are versioned JSON under `user://trackviewer/layouts/`. They include the
track, up to 64 vehicles, appearance and damage settings, positions, angles,
visibility, camera/FOV, scene time and rendering settings.

Layouts > Save / Save as writes the entered name. Loading, switching tracks and
leaving offer Save, Discard and Cancel if the document has changed. Malformed data
or missing vehicle resources leave the current document available with an error
in the status strip. Undo history holds the most recent 100 editing operations.

## Ownership and validation

The requested editor is new host tooling in `platform/debug/`; no editor state or
ImGui dependency is added to `game_src/`. Godot integration remains in the existing
host and scene adapters. Static vehicle previews reuse the garage assembly,
wheel attachment, weapon loading, paint damage and presentation resource owners.
The viewer does not run race AI, physics or race progression.

Validation uses isolated Godot user data and `--audio-driver Dummy`:

```powershell
python scripts/smoke_trackviewer.py --headless
python scripts/smoke_trackviewer.py --headless --from-menu
python scripts/smoke_trackviewer.py
python scripts/smoke_trackviewer.py --render-parity
```

The GPU run saves a workspace preview in its ignored validation project and
prints the comparison output directory. Smoke coverage includes actual console
entry, mouse picking and drag undo, free flight and focus loss, wheel/FOV behavior,
independent damage, equipment, layout round trips, invalid-resource recovery,
pipeline switches, clean capture, cross-track restoration and repeated teardown.
The render-parity fixture starts an actual race, preserves a deliberately changed
sun profile and 67-degree FOV, then compares race/viewer shader sources, native
solar parameters, filtering and sun-disc pixel dimensions. It also clicks the
sun, bloom and shaft sliders, checks native values, verifies live sample budgets,
and tests layout round trips and baseline restoration.
