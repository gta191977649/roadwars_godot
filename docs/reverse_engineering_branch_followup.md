# Normal-play branch recovery follow-up

Date: 2026-10-28. Reference executable SHA256:
`93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8`.
This report covers the current working tree including prior uncommitted changes.

## Implemented branches

| Area | Confirmed correction | Detailed evidence |
| --- | --- | --- |
| Initialization | Startup settings load/caller override, retained joystick setting and software/reference-renderer hardware gate; loose TXT localization conversion and precedence shared with frontend | `docs/agent/evidence/initialization_branch_followup.md` |
| Race dispatch and AI | Live per-participant obstacle views feed the existing round-robin scan; route/distance/height broadphase, live speed of cached target, destroyed-car avoidance and native offset convergence, dead-car zero controls, moderate obstruction coasting | `docs/agent/evidence/race_ai_dispatch_followup.md` |
| Weapons | Smoke Screen retains callback after emission stops so remaining real particles age; removal follows previous-update emitter-empty latch; reactivation while draining remains allowed | `docs/agent/evidence/weapon_branch_followup.md` |
| Replay | Exact explicit seeks copy selected-sample steering/wheel/nitrous/packed angles and preserve route node; continuous playback chooses correct discrete fields at exact interior sample boundaries | `docs/agent/evidence/replay_discrete_seek_followup.md` |

Localization preparation intentionally performs conversion in memory and preserves
installation files. Legacy destructive cache updates are not replicated. The
fixed60Hz live clock is unchanged. No original class/source ownership is invented.

## Executed validation

| Check | Result |
| --- | --- |
| Portable core build | Passed |
| Core CTest | 73 passed, 2 optional asset cases skipped, no failures |
| Final added AI convergence regression | Target rebuilt; targeted CTest passed |
| Installed AI routes | Dark Forest and RWA Speedway all-node checks passed |
| Installed localization | Eight real localization tables decoded and expected translated strings passed |
| Installed weapon coordinator | All21 weapon configuration/lifecycle profile passed, including new smoke regressions |
| Installed Replay | Dark Forest/Animal/5 AI and Badlands/Kitiara/2 AI passed: actual projectile/event owners, seek/pause/cameras, exit side effects, 120 resumed ticks and subsequent complete one-lap races |
| Complete-race frame independence | Dark Forest/Animal six-car race:10,15,30,60,75,120,144,240FPS and350/900ms jitter produced bit-identical complete traces |
| Godot extension build | Passed; production DLL updated |
| Native adapter CTest | frontend_video_audio and debug_overlay both passed |
| Native Vulkan Replay | Real pause-menu entry, seven controls, exit/resume, rear view and teardown passed |
| Native Vulkan frontend | Configured screen/variant rendering and lifecycle passed; this includes fixture-only network views and does not establish network gameplay |
| Registry/boundaries | update/check and portable boundary validation passed |

Native tests used the isolated `build/branch-recovery-validation` project and user
data namespace. Replay capture `build/frontend_captures/replay.png` was inspected.
Local logs include `build/replay_branch_followup.log`,
`build/replay_badlands_branch_followup.log`,
`build/competition_dark_forest_animal_5_1_timing.log`,
`build/roadwars_frontend_localization_test_branch_followup.log`, and
`build/roadwars_vehicle_combat_test_branch_followup.log`.

## Remaining work and registry interpretation

These are concrete omitted branches recovered from static original evidence,
not completion of all five entire subsystems. Remaining work includes legacy
initialization/device/mixer/CD/callback ownership, network race dispatch, native
ABI/cache/undefined-latch behavior, weapon victim-hit/audio/impact boundaries,
Replay coincident-event cursor/equality and ring/seek combinations, destroyed-state
acceptance, and original executable audiovisual/runtime trace comparisons.

The confirmed-required denominator remains525 functions, with85 implemented and
0 verified. 235 analyzing functions now have actual RE implementation markers.
Containing native functions remain analyzing where other branches are unresolved.
No function was promoted merely because a build, marker or reconstruction test
passed. The audit snapshot in `docs/reverse_engineering_audit.md` predates this
follow-up and is retained as a dated snapshot rather than silently rewritten.
