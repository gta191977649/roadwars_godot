# Reverse-engineering progress audit

Date: 2026-10-28. Source: current working tree, including uncommitted work.
Reference executable SHA256: `93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8`.

## Result

The playable reconstruction has live Single/Quick, Garage, Season/profile and
Replay paths, but full original-game reconstruction is not close to a defensible
completion claim. The registry's narrow confirmed-required denominator is still
incomplete. No whole-game percentage or remaining calendar estimate is justified.

| Required function state | Count | Share of 525 |
| --- | ---: | ---: |
| Implemented, not verified | 85 | 16.2% |
| Analyzing with actual RE implementation marker | 234 | 44.6% |
| Analyzing with stub-only mapping | 162 | 30.9% |
| Analyzing without source mapping | 44 | 8.4% |
| Verified | 0 | 0.0% |

440/525 (83.8%) confirmed-required functions have not reached implemented status.
This is **not** 83.8% of total game effort. The 234 mapped partial functions have
real recovered behavior, but markers do not establish full branch coverage. The
206 without actual implementation markers comprise 162 stub-only and 44 unmapped
entries; some may have supporting recovered behavior elsewhere, so this is a
mapping/state finding rather than proof that every branch is absent.

Of 9,295 recognized functions, 7,305 have undecided scope (78.6%). They are not
completed exclusions and must be classified before a stable total denominator
exists. 1,465 are excluded (773 thunks and 692 library/import entries). Known
classes/types total 132, including framework classes; 9,035 functions have no
assigned original class owner. This is not an inventory of 132 recovered gameplay
classes.

## Functional state and remaining work

| Area | Current evidence-backed state | Remaining acceptance or recovery |
| --- | --- | --- |
| Single/Quick and Garage | Menu launch, six stores, purchase/sale/repair, live races and restarts are connected; installed catalog acceptance covers 144 character/track startup combinations | Catalog acceptance completes zero races; exhaustive complete races, lap counts and elimination branches are not covered |
| Season/profile | Native codec, six-car grids, both directions, AI preparation, settlement, final awards, reload and deletion are connected | Full original-runtime comparison, whole-executable shared RNG parity, legacy accented name input and complete containing native functions remain open |
| Replay | Recorder, actual events, seeks, seven UI controls, camera changes and native exit semantics are connected | Every overlapping weapon/effect combination, destroyed states, long-duration ring/seek behavior and original-runtime audiovisual comparison remain open |
| Physics/AI/combat | Substantial portable kernels, live damage/effects/scene attacks and fixed-step regression exist | Broad initialization/dispatch functions and unmapped branches remain partial; all 21 weapon factory names do not prove complete weapon behavior |
| Graphics/frontend | Original assets, layouts, rendering and many animations are live | Full original LOD/culling/hierarchy/environment-map behavior and pixel/animation timing parity are not established |
| Audio | Original sample decoding and native playback are connected; current ending music has a no-CD implementation | QMDX attenuation/Doppler/cone/channel arbitration and CD behavior are not fully recovered; ending music report has no completed acceptance section yet |
| Options/input/network | Options screens exist | Graphics/game/keyboard/joystick editing explicitly triggers unavailable_business_action in the current menu; legacy device enumeration and multiplayer need further inventory/recovery |
| Original source ownership | Portable reconstructed owners exist | Most original class/layout/source ownership is unresolved |

## Registry and documentation audit findings

- `progress.py check` passed for all 9,427 rows during this audit. This checks
  structural consistency and generated output, not behavioral completeness.
- All 85 implemented rows have evidence fields. None is marked verified; passing
  reconstruction tests is intentionally not promoted to original-runtime parity.
- Three actual-marker functions remain undecided/not_started: `004228c5`,
  `00422930` (vehicle damage visuals) and `005170b0` (CRT RNG). Their categorization
  and status need a focused evidence review; no automatic promotion was made.
- Historical reports are not all current. `frontend_validation.md` still says
  race/save/purchase execution is unavailable; `menu_frontend.md` retains an older
  unavailable Season START audit; `competition_validation.md` retains an old
  unavailable Replay statement. Later integration reports and current code
  supersede these statements. Broad grep counts would overstate missing features.
- Current Single combat text still describes debug equipment as read-only and
  an old default seed policy. The new damage repair/invincibility controls and
  later launcher policy supersede that wording. These modern diagnostic additions
  do not count as original-function reverse-engineering completion.
- `Result::unavailable` is also used for missing/malformed assets and validation
  guards. Counting such returns is not a reliable count of absent features.

## Recommended order

1. Finish scope classification and reconcile stale evidence summaries. Review the
   three actual-marker undecided functions without inflating status.
2. Audit the 206 required stub-only/unmapped entries by callers and gameplay reach;
   prioritize branches reached by normal play and the unsupported options flows.
3. Close partial native-function branches in race dispatch, AI/combat, Season and
   Replay. Track per-branch gaps rather than marking a large function complete
   from one successful flow.
4. Add reference-runtime captures/traces for rendering, audio, collision and RNG,
   then advance only specifically supported functions to verified.
5. Broaden complete-race/end-state acceptance after those gaps are resolved.

This audit did not change statuses, run the original executable, rebuild code or
rerun gameplay tests. Runtime/test results above are attributed to retained
acceptance reports, not represented as newly executed audit checks.

## Sources

- `docs/functions.csv`, `docs/Progress.md`, `scripts/tracking.py`
- `docs/single_race_validation.md`
- `docs/agent/evidence/season_integration.md`
- `docs/agent/evidence/season_profile.md`
- `docs/agent/evidence/single_replay_reconstruction.md`
- `docs/agent/evidence/single_race_combat_status.md`
- `docs/agent/evidence/track_render_pipeline.md`
- `docs/agent/evidence/render_global_states.md`
- `docs/agent/evidence/combat_audio.md`
- `docs/agent/evidence/race_end_music.md`
- `game_src/unresolved/menu_frontend.cpp` (unsupported option editing)

## Machine-readable snapshot

```json
{
  "date": "2026-10-28",
  "binary_sha256": "93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8",
  "functions": 9295,
  "classes": 132,
  "scope_status": {
    "required": {
      "analyzing": 440,
      "implemented": 85
    },
    "undecided": {
      "not_started": 7304,
      "analyzing": 1
    },
    "excluded": {
      "not_started": 1465
    }
  },
  "actual_marker_functions": 322,
  "stub_only_functions": 423,
  "required_actual_marker_functions": 319,
  "required_stub_only_functions": 162,
  "required_without_mapping": 44,
  "unassigned_function_ownership": 9035
}
```
