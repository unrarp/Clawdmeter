---
paths:
  - "firmware/src/splash.cpp"
  - "firmware/src/splash.h"
  - "firmware/src/splash_geometry.h"
  - "firmware/test/test_splash_geometry.cpp"
  - "firmware/src/usage_rate.cpp"
  - "firmware/src/usage_rate.h"
  - "tools/svg_pipeline/**"
  - "tools/svg_anim_data/**"
  - "firmware/scripts/gen_splash.py"
---

# Splash animation rules

- **`splash_animations.h` is a gitignored build artifact — never commit or hand-edit
  it.** The PlatformIO pre-build hook (`firmware/scripts/gen_splash.py`) regenerates it
  from `tools/svg_anim_data/` (`.bin` + `manifest.json`, the source of truth) before
  every `pio run`; a fresh checkout needs no manual step. → see
  `docs/decisions/2026-06-03-splash-animations-build-artifact.md`

- **Condition-driven clips are keyed by their `name` string, not by `group`.** The
  low-battery clip (`LOW_BATT_ANIM_NAME = "idle low battery"`) is matched by name in
  `resolve_group_lists()`, pulled out of the rate-tier rotation, and shown only while
  `battery_is_low()`. It must be excluded from **every** selection path (tier rotation
  *and* `splash_next()`'s manual cycle), with battery state seeded before the first
  `ui_show_screen(SCREEN_SPLASH)`. **Foot-gun:** renaming it in `animations.json`
  without updating `LOW_BATT_ANIM_NAME` silently disables the override — boot logs
  `low-battery clip '…' not in set`; check the serial log if it stops appearing. → see
  `docs/decisions/2026-06-05-condition-driven-splash-animations.md`

- **Animation rate tier is per-provider: feed each provider's `session_pct` into its
  own ring and take the max group — never collapse to the max-level provider first.**
  `usage_rate_sample(prov, pct)` keeps a ring per `PROV_*`; `usage_rate_group()`
  returns the max tier across them (`usage_rate.cpp`). Collapsing to `max(session_pct)`
  then tracking that one number's rate lets a flat-but-high provider (Codex idle at 55%)
  mask a climbing one (Claude) → splash stuck on idle. Two more load-bearing constraints:
  (1) `session_pct` reaches the ring **whole-percent quantized** (`fetch_claude` rounds
  ×100; Codex's `used_percent` is an int), so the window (`RING_SIZE`×~60s ≈ 9 min) must
  stay ≤~10 min — a single 1% crossing must clear Normal (1%÷9min ≈ 0.11); **widen the
  window, don't lower thresholds**. (2) Keep the staleness guard in `group_for`
  (`millis() - newest > 3×MIN_WINDOW_MS`) — when no provider publishes (e.g. WiFi down)
  it is the only thing that ages the tier out to idle. → see
  docs/decisions/2026-06-05-usage-rate-per-provider-tiering.md

- **On PSRAM-less boards the splash bypasses LVGL** (`SPLASH_DIRECT_DRAW`, gated on
  `!BOARD_HAS_PSRAM`): each grid row is upscaled into a strip buffer and only its changed
  span is pushed via `display_hal_draw_bitmap()`. Anything that makes LVGL repaint the
  splash container erases the art until the next full repaint (re-show or clip switch —
  later frames push changed spans only), so set `force_full` on any new unhide/repaint
  path, as `splash_show()` does; its deferred repaint needs `splash_tick()` to run after
  `lv_timer_handler()` in `loop()`. The art is invisible to LVGL snapshots.
