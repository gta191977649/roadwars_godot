"""SCons profile for the standalone Road Wars host, not godot-cpp bindings."""
platform = "windows"
target = "template_release"
arch = "x86_64"
use_mingw = True
use_static_cpp = True
optimize = "size"
lto = "none"
# Keep the conservative size mode; validate actual Vulkan shader output.
debug_symbols = False
extra_suffix = "roadwars_size"
# The existing graphics backend probe launches an embedded script via --script.
disable_path_overrides = False
# Retain both backends exposed by the game's graphics settings.
vulkan = True
opengl3 = True
d3d12 = False
angle = False
# These integrations were also disabled in the previous local template build.
accesskit = False
winrt = False
disable_physics_2d = True
disable_physics_3d = True
disable_navigation_2d = True
disable_navigation_3d = True
disable_xr = True
# Keep GUI, Unicode shaping, GDScript diagnostics and runtime shader compilation.
# Original assets are decoded by portable C++, not Godot resource importers.
modules_enabled_by_default = False
module_freetype_enabled = True
module_text_server_adv_enabled = True
module_gdscript_enabled = True
module_glslang_enabled = True
