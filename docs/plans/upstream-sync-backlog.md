# Upstream sync backlog

Living ledger of upstream (`HermannBjorgvin/Clawdmeter`) commits triaged at each
sync. Strategy and triage rules:
[`docs/decisions/2026-06-22-upstream-sync-cherry-pick.md`](../decisions/2026-06-22-upstream-sync-cherry-pick.md).
Update this file at the end of each sync.

## Open — in rough value order

- `fe7a7ee` + `208c7b0` — Enterprise `overage-*` headers. `net.cpp` reads only
  `unified-5h/7d`, so an Enterprise account would read 0%.
- New board ports: `7fd28d9` (2.06), `5e48c4d` (LCD-1.54), `82d3fb3` (C6-1.8) —
  deferred: no hardware to verify, and both sides' HAL headers have drifted.
- Chime series — needs upstream's `sound_hal.h`, absent here.

## Held for user decision

- `9375bd6` — C6 SH8601→CO5300 driver swap. Non-additive, flips orientation to
  USB-on-side, unverifiable (the C6 can't screenshot); Waveshare specifies a CO5300; needs `4485398` for the orientation.

## Applied

- `4e54363` — amoled-18 CO5300/CST816 panel-rev auto-detect (2026-06-22).
- `debf6f5` — EXIO2 finding, as a `board.h` comment (the fork has no 1.8
  `sound.cpp`, so it was latent) (2026-07-31).
- `6b9fa7c` — full-screen splash on the PSRAM-less C6, re-implemented as
  `SPLASH_DIRECT_DRAW` in `splash.cpp` (2026-07-31).

## Permanently N/A

- All BLE / Windows-daemon work.
- `472676d` — removes an `lv_image_set_scale` cost the fork never had.
- `155489a` — clock (the fork does its own SNTP).
- `72524ef` — idle-when-stale (the fork has `idle.cpp`).
- `98a513a` — PWR long-press/release edges: BLE hold-to-pair infra, collides with
  `power_hal_shutdown` on the same button.
- `ddb812a` + `65e51a0` — brightness ramp, inert without upstream's BLE-era gesture.
- `bd5d45c` — splash tint edits the generated `splash_animations.h`; re-apply in
  the splash generator if wanted.

State as of the 2026-07-31 sync (merge-base `7df64ee` = upstream PR #51).
