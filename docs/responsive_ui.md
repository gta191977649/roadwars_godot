# Responsive UI

The player interface keeps its original 640x480 layout and scales uniformly to
fit the current window. Menus, dialogs and their mouse hit regions share the same
centered transform. HUD groups anchor to the appropriate screen edges. Narrow
and very small windows retain complete content, with correspondingly smaller text.

## Background rules

- Company movies, Intro, Title, Info and Loading are centered over pure black.
  Loading keeps the complete character portrait, message and progress bar visible.
- Ordinary menu backgrounds cover the viewport; foreground UI remains isotropic.
- The race-summary bitmap contains baked rank numbers and panels. It stays aligned
  with the centered foreground, while its outer edge pixels extend into the extra
  background area. Baked UI is not stretched independently of the names and portraits.
- Fullscreen fades and pause masks cover the whole viewport.

Window changes update retained native controls even when the page or dialog is
frozen. Resizing during resource preparation does not attempt to present an
unfinished race HUD, advance loading progress or reconstruct the current session.
Invalid/zero viewport sizes retain the last valid layout until the window recovers.

Debug windows stay within the current viewport and offer scrolling. Trackviewer
switches to Library/Inspector/View selectors in narrow windows, preserving the wide
workspace's column widths and routing scene input only through the visible View.

## Validation

All Godot checks use the silent `Dummy` audio driver.

```powershell
python scripts/build.py core
ctest --preset core --output-on-failure
python scripts/smoke_frontend.py --responsive-ui --driver vulkan
python scripts/smoke_frontend.py --races --driver vulkan
python scripts/smoke_race.py --frontend --headless
python scripts/smoke_cockpit.py --headless
python scripts/smoke_trackviewer.py --headless --from-menu
```

The responsive fixture checks 32 pages at ten sizes and 25 variants at three sizes,
including 4:3, 16:9, 16:10, 21:9, 32:9, square, portrait and extreme narrow/short
windows. It checks actual native transforms, retained-page resizes, black border
pixels and pointer activation. The live race-menu fixture additionally resizes
actual race/Garage Loading pages and checks black borders and unchanged progress.
HUD, cockpit and Trackviewer fixtures cover geometry, input and lifecycle behavior.

These checks validate this reconstruction's presentation. Preview coverage does not
implement unavailable gameplay or network actions, or establish original executable
pixel equivalence. Screenshots and validation logs remain ignored build artifacts.
