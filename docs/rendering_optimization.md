# Particle submission and stable-transform optimization

Date: 2026-10-28. Windows x64, Godot4.7.2 Vulkan Forward+, Intel Arc B390.
These changes are modern presentation/diagnostic infrastructure, not new
original-executable behavior or a change to physics, RNG or the fixed60Hz clock.

## Implementation

- RacePresentation reuses one counted scratch vector across particle conversions,
  including free-driving spark/tire submissions. Capacity grows only as needed.
- Each combat particle visual records whether it was successfully cleared.
  Inactive or removed pools clear once; already-cleared pools skip renderer calls.
  Reactivation resubmits the actual live data. Failed submissions do not commit
  the clear latch. Capacity/index validation still precedes the fast path.
- Chimneys previously submitted ordinary particles followed by their final ordered
  triangles in the same update. The final ordered triangle submission is now made
  directly once. Draw-order padding and custom triangle shape/size are preserved.
- ParticleResources owns two alternating PackedVector4Array buffer sets. Each is
  resized once and filled through writable pointers. This lets previous material
  references retire before reuse; any remaining engine copy-on-write detach is
  measured rather than claimed absent. Ordinary particles upload three arrays;
  custom triangle pools upload five. Stale triangle uniforms are ignored through
  the per-slot custom-geometry flag when a pool returns to ordinary rendering.
- Interpolation skips instance_set_transform only when previous==current and
  presented==current. An intermediate last displayed pose still settles once.
  Camera, projection, reset and mirrored-transform behavior are preserved.

## Reproducible measurement

`profile_render_workloads.py` creates an isolated Godot project/user namespace,
uses seed1, Dark Forest/Animal/five AI, and records four workloads. Each warms up
360 calls of0.1seconds (still subdivided by the fixed simulation clock), then60
rendered single-tick calls, followed by240 measured1/60second calls. Rendering is
capped at120FPS at1280x720. Workloads cover no overlay, periodic real weapon/nitrous
requests, real pause-menu Replay entry, and two track changes (Badlands then Dark
Forest). Overlay-enabled cases retain the same default collapsed/open windows.
These are controlled presentation-work benchmarks, not wall-clock live-FPS claims.

A diagnostic wrapper traces existing real host step APIs. The counting allocator
records actual allocations/allocated bytes only for instrumented particle conversion
vectors. It does not intercept all process, Godot, driver or GPU allocations.
Packed-array detach counts are separate. Upload bytes mean the logical packed
uniform payload submitted by this adapter, not measured physical GPU bandwidth.
Draw calls are sampled from Godot Performance; raw per-frame values are retained.

Before/after measurements were rerun sequentially without concurrent compilation.
Both staged DLL SHA256 values and all raw frames/captures remain in ignored build/.
The baseline can be remeasured with --reuse-project without overwriting its DLL.

```powershell
python scripts/profile_render_workloads.py --label before_particle_reuse
# Build the optimized implementation.
python scripts/profile_render_workloads.py --label final_particle_reuse
python scripts/compare_render_workloads.py build/render_workloads/before_particle_reuse build/render_workloads/final_particle_reuse
```

| Workload (240 measured frames) | Scratch allocations before -> after | Logical upload bytes before -> after | Transform submissions before -> after | Combat presentation mean us before -> after |
| --- | ---: | ---: | ---: | ---: |
| no_overlay | 126,928 -> 0 | 1,983,600 -> 1,415,440 | 86,812 -> 70,492 | 955.2 -> 696.8 |
| weapons | 139,060 -> 0 | 13,738,320 -> 8,478,512 | 86,640 -> 72,668 | 1045.5 -> 780.7 |
| replay | 116,880 -> 0 | 768,000 -> 768,000 | 89,040 -> 70,800 | 905.4 -> 669.8 |
| track_switch | 93,592 -> 16 | 1,300,880 -> 833,008 | 81,335 -> 57,655 | 839.1 -> 661.8 |

Steady measured conversion allocations are zero in the first three cases. Track
changes perform16 capacity-growth allocations totaling37,672bytes. The weapons
case reduces logical upload bytes38.3%, transform submissions16.1%, and this run's
mean combat presentation work from1045.5us to780.7us (25.3%). This does not imply
an equivalent whole-frame or GPU speedup. Replay uses custom triangles in this
sample and its logical upload size appropriately stays unchanged.

Measured PackedArray COW detaches remain116/122/0/26 across the four optimized
cases. They are not included in the zero scratch-allocation claim. Per-frame draw
counts and the selected gameplay fields match their baseline exactly.

## Memory peaks and limitations

Peak working set is the child Godot process's Windows high-water value; private
bytes are separately sampled every100ms. Godot's own static-memory high-water value
is also recorded. Peaks include initialization, warmup and scene reload, not only
measured frames. They are not VRAM measurements or proof of a leak.

| Workload | Process peak working-set MiB before -> after | Godot static peak MiB before -> after |
| --- | ---: | ---: |
| no_overlay | 1415.5 -> 1465.9 | 196.3 -> 200.7 |
| weapons | 1420.1 -> 1418.1 | 196.3 -> 196.1 |
| replay | 1424.5 -> 1425.5 | 196.3 -> 196.1 |
| track_switch | 2125.8 -> 2157.4 | 217.0 -> 216.9 |

There is no consistent process-peak reduction in these samples. Buffer reuse
trades bounded retained capacity for substantially less allocation churn. Scene
switches still dominate the process high-water mark; driver/engine caching and
asset lifetimes need separate attribution before treating that as a leak or
selecting another batching backend. No MultiMesh/backend or GDScript migration
was introduced. Single-run CPU/GPU timing also varies with system scheduling and
GPU clocks; the deterministic counter changes are the strongest evidence here.

## Executed acceptance

- Core and Godot extension builds passed. Core CTest:73 passed,2 optional installed
  cases skipped; no failures. Godot frontend_video_audio and debug_overlay passed.
- The installed combat-presentation fixture alternates32/64slot pools after
  warmup, checks zero further scratch allocations and independent retained data,
  then verifies particle ownership release.
- Native timing smoke passed eleven render rates plus350/900ms irregular stalls,
  identical300tick vehicle/effect state, interpolation/settling, mirrored wheels,
  camera cuts, resets, pause and lifecycle. The native renderer fixture additionally
  tests settled transform skips, independent particle buffers, empty/reactivate
  transitions and custom-to-ordinary uniform switching.
- Native particle smoke produced visible particles, passed three scene restarts
  and released all owned RIDs. All four final workload captures completed with
  zero owned renderer/debug RIDs at host teardown.
- compare_render_workloads.py passed per-frame draw counts, selected actual race
  state and final RGB captures: no_overlay: 16 changed pixels, maximum channel difference 1; weapons: 15 changed pixels, maximum channel difference 2; replay: 0 changed pixels, maximum channel difference 0; track_switch: 0 changed pixels, maximum channel difference 0.
  The explicit comparison tolerance is at most32pixels with at most2RGB8 codes
  per channel. The final weapons capture was also visually inspected.
- Progress update/check, portable boundaries and diff whitespace validation passed.

Raw data: build/render_workloads/{before_particle_reuse,final_particle_reuse}/.
Native logs: build/timing_smoke_test.gd_particle_reuse.log and
build/particle_smoke_test.gd_particle_reuse.log. No reference EXE parity or
process-wide allocation-free behavior is claimed.
