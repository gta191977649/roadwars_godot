# RoadWars — C++ / Godot reconstruction

An independent reconstruction of RoadWars, with portable C++20 game logic and
Godot rendering, input and audio through GDExtension.

**Work in progress:** menus, driving, AI opponents and vehicle combat are partially
reconstructed. This is not yet a complete, fully verified replacement for the
original game. Live gameplay uses a fixed 60 Hz simulation with interpolated rendering.

## Build and run

Windows x64 is the currently validated platform. You need Python 3.10+, CMake 3.24+,
Ninja, a C++20 compiler and Godot **4.7.2** (standard single precision).

1. Copy `config.example.json` to `config.local.json`.
2. Set `godot_executable` to your Godot executable and `game_dir` to your original
   game installation containing `Data.pak` and `Data.pkh`.
3. From the repository root, run:

```powershell
python scripts/build.py deps
python scripts/build.py --run
```

Normal launch opens the frontend and detects or asks for the original installation.
Windows/Linux default to Vulkan and also offer native OpenGL. macOS uses Metal.
Direct3D12 and ANGLE are disabled. The official Godot executable is used without
engine source changes. Restart after saving a rendering API change.
To try a race using your configured installation:

```powershell
.\build.ps1 --run --race --track "Dark Forest" --car animal --ai 5 --debug
```

Use arrow keys and Enter in menus; Escape goes back or pauses a race.
Run with `--diagnostic` for a simple rendering test without original assets.

## Scene presentation and frame pacing

GameHost creates the Presentation subtree at runtime. The portable EntityStateBridge
publishes model and camera poses. Its Godot adapter creates named model hierarchies,
mesh and particle nodes, the camera, lights, environment, canvas controls and audio voices.
Meshes and textures are shared Godot resources. Each simulation step keeps its own audio
events when multiple steps occur between display frames.

Capture a live race and plot the render-completion intervals with Python and Matplotlib:

```powershell
python scripts/profile_frames.py --label race60 --drive --seconds 30 --fps-limit 60
python scripts/plot_frame_pacing.py build/frame_profile_race60.json --warmup 10 --output build/race60.png
```

The chart includes every measured interval. The summary excludes the specified warmup
and reports initialization time separately. The capture uses the project's staged extension.
The ImGui panel records one wall-clock sample per engine frame on both live and manually
stepped presentation paths.

## Build and test the portable core

No Godot installation or original assets are needed:

```powershell
python scripts/build.py core
python scripts/build.py test --preset core
```

## Source layout

- `game_src/`: portable game logic and rendering contracts.
- `platform/godot/`: Godot project and engine adapters.
- `scripts/`: builds, packaging and validation tools.
- `tests/`: core and tooling tests.

Original game files are not included; use your own installation. Local AI guides,
research notes and generated function inventories stay out of version control.
Research inventory checks run only when their local records are available.

Build configurations (Windows PowerShell):

```powershell
.\build.ps1 --config Debug
.\build.ps1 --config Release
.\build.ps1 --release --run
.\build.ps1 core --release
.\build.ps1 test --release --preset core
```

Debug is the default. A normal Godot build exports exactly `RoadWars-RE.exe` and
`roadwars_godot.dll` into `bin/Debug` or `bin/Release`. Copy both files into the
original game directory and launch `RoadWars-RE.exe`; the Godot project pack is
embedded in the executable. Original assets are not included. Both configurations
use the standalone release Godot host; Debug/Release selects the native C++ build.
Matching Godot export templates must be installed or available under
`build/tools/export_templates/<version>.stable`.

Tests, probes, static libraries and intermediate files stay under `build/`.
`core` explicitly builds the portable development/test targets. `--debug` enables
runtime diagnostics independently of the build configuration.

A smaller custom engine template can be built with
`python scripts/build_template.py --jobs 8`. Once built, normal builds use it
automatically while retaining the two-file package. See
[template size and validation](docs/template_size.md) for dependencies and checks.

`build.ps1` automatically builds the size template if it is missing or its
locked engine revision/profile/binary hash has changed. Use
`.\build.ps1 --release --rebuild-template` to rerun the template builder.
Normal builds do not run tests.
