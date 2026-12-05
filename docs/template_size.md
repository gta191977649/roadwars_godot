# Size-optimized Windows export template

The standalone executable embeds a Godot project pack. Most of its size is the
Godot runtime, not original game assets. The native game extension remains a
separate DLL; the deployable directory must contain exactly `RoadWars-RE.exe`
and `roadwars_godot.dll`.

## Reproduction

```powershell
python scripts/build_template.py --jobs 8
.\build.ps1 --release
.\build.ps1 --config Debug
```

The template builder checks the engine commit in `scripts/dependencies.lock.json`
and requires clean tracked engine sources. By default it obtains that revision
in `build/tools/godot-size-src`; `--source` can select another clean checkout of
the same revision. Python/SCons and a Windows x64 MinGW toolchain are required.
The compiler runtime is linked statically.

`platform/godot/template_size.py` records the SCons options. Only FreeType,
advanced text shaping, GDScript and glslang modules are enabled. Vulkan and OpenGL,
3D rendering, audio, native input, GDExtension, GUI dialogs, Unicode shaping,
project overrides and diagnostic scripts remain available. Command-line path
and script overrides remain enabled for the existing graphics backend probe;
its script is embedded in the production EXE, without another deployment file. Original model,
image, video and audio decoding is provided by the project's portable code and
Windows adapters. Godot physics, navigation, XR, unused networking and asset
import modules are removed. Direct3D 12 remains unavailable in the game's existing
graphics settings. Size optimization uses the validated `size` mode without engine debug symbols.
The more aggressive `size_extra` mode failed Vulkan pixel fixtures on the
validated MinGW toolchain, both with and without LTO, and is not shipped.
LTO is disabled: the tested full-LTO variant offered no size improvement. The game DLL still follows the selected Debug/Release setting.

The completed template and provenance are staged in
`build/tools/export_templates-size/<version>.stable`. Packaging prefers this
local template only when its engine commit, profile hash and binary hash match.
A changed profile or binary requires rebuilding the template. If no size template
is installed, packaging retains its existing full-template fallback. An explicit
`python scripts/package.py --templates-dir <directory>` selects another template.

The original full templates remain untouched. Build logs, source checkouts,
static libraries and tests remain under `build/`, outside the two-file package.

## Validation

```powershell
python scripts/smoke_template.py --template build/tools/export_templates-size/4.7.2.stable/windows_release_x86_64.exe
python scripts/smoke_package.py --package bin/Release --render
python scripts/smoke_package.py --package bin/Debug --render
```

The template fixtures use a separate project and user-data namespace. They cover
RID lifetime, rendered Vulkan/OpenGL pixels, fog, original menus and assets,
Single/Quick and Season, graphics settings, native audio mixing, directory
selection/retry and the debug overlay. Package fixtures copy only the EXE and DLL
into private original-asset fixtures and test discovery without repository
configuration, missing assets, explicit selection and race startup. The `--render`
option also starts native Vulkan/OpenGL menus and races and verifies the embedded
backend probe from the two-file distribution. The template suite checks saving
a different backend from both running backends, including the child GPU probe. Logs and
measurements are retained locally under `build/template-validation`.

This is infrastructure validation, not new reverse-engineering completion or
proof of equivalence with the original game executable.
