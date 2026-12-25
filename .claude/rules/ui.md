---
paths:
  - "firmware/src/ui.h"
  - "firmware/src/ui.cpp"
  - "firmware/src/data.h"
  - "firmware/src/main.cpp"
---

# UI rules

- **Keep the screen cycle fixed.** A provider without an account shows a "No account"
  panel instead of losing its page; hiding pages needs several interacting state changes
  that this avoids. That panel is currently unused, because `ProviderUsage.present` is
  always true; re-auth problems show on the WiFi page. → see `docs/decisions/2026-06-02-static-screen-cycle.md`
- **Layouts are fixed and overflow silently.** Positions are absolute, so an extra row
  runs off the panel and a long label is clipped, with no error. The 1.8″ (368×448,
  about 6 rows) is the limit: before adding a row, drop or merge one, prefer short labels
  (`Claude: live`), and compare screenshots from that board.
