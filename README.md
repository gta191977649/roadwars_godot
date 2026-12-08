# RoadWars 2000 Reversed

A reverse-engineered version of Road Wars (2000) featuring modern hardware compatibility, enhanced graphics, and an upgraded rendering pipeline.



**Work in progress:** menus, racing, AI and vehicle combat are partially reconstructed. Gameplay uses a fixed 60 Hz simulation with interpolated rendering. Original game assets are required and are not included.

## Original vs. Enhanced

Original preserves the classic rendering style; Enhanced adds modern lighting, shadows, atmosphere and material effects. Both modes below run in this reconstruction.

**Undersea Tunnel (Jackknife)**

![Undersea Tunnel: Original on the left, Enhanced on the right](docs/comparisons/undersea_tunnel.webp)

**Garage**

![Garage interface: Original on the left, Enhanced on the right](docs/comparisons/garage.webp)

**Dark Forest**

![Dark Forest: Original on the left, Enhanced on the right](docs/comparisons/dark_forest.webp)

**Venom Beach**

![Venom Beach sunlight: Original on the left, Enhanced on the right](docs/comparisons/venom_beach.webp)

## Run

On Windows x64, copy `RoadWars-RE.exe` and `roadwars_godot.dll` from `bin/Debug` or `bin/Release` into your original game folder, then launch `RoadWars-RE.exe`. You can also launch elsewhere and select the installation when prompted. Startup checks that the original executable and data archives match the supported version.

Open **Options > Graphics > GRAPHIC PIPELINE** to choose **Original** or **Enhanced**. Press **Escape**, then **YES** to apply and save. **DISPLAY SETTINGS** controls resolution, window mode, VSync and rendering API; API changes require a restart.

Menus and HUD adapt to window resizing and different aspect ratios. Startup logos, Title and Loading retain their proportions with black borders.

| Action | Controls |
| --- | --- |
| Navigate / confirm menus | Arrow keys / Enter, or mouse |
| Steer / accelerate / brake | WASD or arrow keys |
| Handbrake | Space |
| Back / pause | Escape |
| Debug console / pointer | F8 or backtick |

For photography and scene editing, open the console and enter `/trackview`. Use **P** to switch rendering modes, **F12** for a clean screenshot, or **Shift+F12** for a matched comparison.

## Build from source

Requires Python 3.10+, CMake 3.24+, Ninja, a C++20 compiler, and Godot **4.7.2** with matching export templates. Windows x64 is the validated platform.

1. Copy `config.example.json` to `config.local.json`.
2. Set `godot_executable` and `game_dir`. The game directory must contain `Data.pak` and `Data.pkh`.
3. From the repository root:

```powershell
python scripts/build.py deps
python scripts/build.py --run --debug
```

Debug is the default build configuration. `--debug` enables runtime tools and uses the configured game directory. For a Release build, run `python scripts/build.py --release`.

On Windows, close the running game before rebuilding its executable. Known temporary
files left by an interrupted Godot export are preserved under `build/package-residue`
automatically; they no longer cause a complete package to fail validation.

Start a race directly:

```powershell
python scripts/build.py --run --debug --race --track "Dark Forest" --car Animal --ai 5
```

Build and test the portable core without Godot or original assets:

```powershell
python scripts/build.py core
python scripts/build.py test --preset core
```

## More information

- [Graphics settings](docs/graphics.md)
- [Trackviewer controls and captures](docs/trackviewer.md)
- [Responsive UI](docs/responsive_ui.md)
- [Smaller Windows builds](docs/template_size.md)
- [Reconstruction status and limitations](docs/reverse_engineering_audit.md)
