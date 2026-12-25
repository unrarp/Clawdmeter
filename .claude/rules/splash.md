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

- **`splash_animations.h` is a build artifact:** never commit or edit it. A pre-build
  hook regenerates it from `tools/svg_anim_data/`, which is the committed source.
  → see `docs/decisions/2026-06-03-splash-animations-build-artifact.md`
- **The low-battery clip is matched by name.** Renaming it in `animations.json` without
  updating `LOW_BATT_ANIM_NAME` in `splash.cpp` silently disables it; the only sign is a
  boot log line, `low-battery clip '...' not in set`.
- **A clip tied to a device condition must be excluded from every other way of choosing
  a clip**, including the usage-rate rotation and `splash_next()`, and its condition must
  be known before the splash first shows.
  → see `docs/decisions/2026-06-05-condition-driven-splash-animations.md`
- **Measure usage rate per provider, then take the highest tier.** Reducing to the
  provider with the highest percentage first lets an idle one at 55% hide a busy one.
- **If the splash looks too idle, don't lower the rate thresholds or shorten the
  window.** Percentages arrive as whole numbers, so the window has to be long enough to
  bridge gaps between bursts and short enough (about 10 minutes) for a single 1% step to
  count as Normal. Keep the staleness check in `group_for()`; without it a provider that
  stops reporting stays at its last tier.
  → see `docs/decisions/2026-06-05-usage-rate-per-provider-tiering.md`
- **Without PSRAM (the C6), the splash draws straight to the panel and LVGL doesn't know
  it's there.** Anything that makes LVGL repaint the splash container erases the art, so
  new code that shows or repaints it must set `force_full`, as `splash_show()` does.
