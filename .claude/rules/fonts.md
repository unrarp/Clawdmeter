---
paths:
  - "firmware/src/font_*.c"
  - "firmware/src/fonts.h"
  - "firmware/src/ui.cpp"
---

# Font rules

- **There is no runtime rasterizer, so every size is its own generated file.** To add
  one, generate `font_<face>_<size>.c`, declare it in `firmware/src/fonts.h` and add the
  size to the README's regeneration loop, which has drifted before.
  → see `docs/decisions/2026-06-02-bitmap-fonts-vs-runtime-ttf.md`
- **Don't hand-patch `lv_font_conv` output (1.5.3 or later) or restyle it to match older
  files** such as `font_mono_32.c`. It already works with LVGL 9.
- **A missing glyph renders as an empty box with no build error**, and coverage varies
  by file. Use ASCII (`...`, `-`, `"`) rather than typographic characters, or confirm
  with a screenshot.
