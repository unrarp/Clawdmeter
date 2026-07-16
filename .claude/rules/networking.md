---
paths:
  - "firmware/src/net.cpp"
  - "firmware/src/net.h"
  - "firmware/tools/mdns_spike/**"
---

# Networking rules

- **`http.setConnectTimeout(N)` ≠ full request timeout** — it caps the TCP connect phase
  only; the response-read phase is `_tcpTimeout` (default 5000 ms), set by the separate
  `http.setTimeout(N)`. A daemon that accepts then stalls before sending headers blocks
  `net_tick()` for `connectTimeout + tcpTimeout` ≈ 8 s without both. Always pair them.
  → see `docs/decisions/2026-06-03-wifi-http-transport-gotchas.md`

- **The broker fetch is gated so a resolve/connect failure can't storm.** `net_tick()`
  sets `s_broker_attempted`/`s_broker_last_attempt = millis()` *before* calling
  `fetch_tokens()`, so even a failure that returns before sending a byte arms the
  `FETCH_INTERVAL_MS` throttle. A provider `401/403` sets `s_need_fetch[prov]` *and*
  `s_tok[prov] = TOK_MISSING` (so the rejected token isn't re-POSTed during the window).
  Clear `s_broker_resolved` and re-arm `s_broker_attempted` on WiFi drop/reconnect so
  the next association re-resolves and refetches.

- **Wall-clock time comes from NTP, kicked off on each WiFi association** via
  `configTzTime(NTP_TZ, NTP_SERVER)` on the connect transition (**non-blocking**, unlike
  `resolve_broker()`'s `MDNS.queryHost()`). There is **no RTC**, and SNTP lands a few seconds *after* associating.
  So the WiFi page's "Updated: HH:MM" does **not** store an epoch at fetch time; it
  reconstructs the instant at render as `time(nullptr) - age_ms` (age from the monotonic
  `net_last_update_ms()`) — stable across repaints, self-heals once the clock syncs. The
  render guards on `time(nullptr) >= 1700000000` (a "clock is plausibly real" floor;
  unsynced newlib starts at 1970) and shows an em-dash until both a fetch and a synced
  clock exist. `NTP_SERVER`/`NTP_TZ` in `net_config.h` (gitignored) with `#ifndef`
  fallbacks in `net.cpp`.

- **The usage-health verdict is per-provider and event-driven, not ticked.**
  `net_provider_health(prov)` returns one verdict per provider (the WiFi page shows a
  `Claude:` and a `Codex:` row), in priority order: `USAGE_OFFLINE` → `USAGE_NEEDS_ACTION`
  → `USAGE_BROKER_DOWN` → `USAGE_NO_TOKEN` → then freshness states
  `USAGE_NO_DATA`/`USAGE_LIVE`/`USAGE_STALE` (off elapsed time since *that provider's*
  last good fetch — `s_last_update_ms[PROVIDER_COUNT]`; `USAGE_STALE_MS` ≈2.75×
  `FETCH_INTERVAL_MS`). Auth/token states outrank freshness because they're actionable;
  providers are independent, so one needing re-auth never changes the other's row.
  Several verdicts are elapsed-time transitions no fetch announces, so `loop()` polls
  both every iteration but repaints the WiFi page **only on a verdict/net-state change**
  (the `last_health[]` latch in `main.cpp`) **plus** one repaint per fresh GET to advance
  the `Updated` line. Don't reintroduce a fixed-interval WiFi refresh. (The Signal/RSSI
  row was dropped for the two provider rows; `net_get_rssi()` still exists as a
  diagnostic but isn't rendered.)

## Device-side provider usage mapping

The device fetches usage **directly** from both providers. Each `fetch_*()` writes its
mapped result straight into `s_usage[prov]` (a `ProviderUsage`); `publish_if_changed()`
hands the array to `main.cpp` via `net_get_usage()` — no wire-JSON round-trip. Tradeoff:
an upstream shape change needs a reflash, not a daemon restart. Fetchers dispatch through
`PROVIDERS[]` (broker key + fn pointer); `ui.cpp`/`main.cpp` loop over `PROVIDER_COUNT`,
so adding a provider is a fetch fn + table rows (see `data.h`), not edits per call site.

- **Claude** (`fetch_claude`): `POST https://api.anthropic.com/v1/messages`. **Codex**
  (`fetch_codex`): `GET https://chatgpt.com/backend-api/wham/usage`. Field-scrape specifics
  (header/JSON shapes, percent vs fraction, epoch vs relative reset) are commented at each
  function in `net.cpp`.
- **Tokens** come from the broker, cached in NVS by `token_store` (see
  `.claude/rules/daemon.md`), reached through the per-provider `s_cred[]` table.
  `ProviderUsage.present` is always `true` — a provider needing re-auth surfaces via the
  WiFi-page health verdict, not by blanking its panel.

## Related decisions

- `2026-06-03-wifi-http-transport-gotchas` — connect vs read timeout pairing.
- `2026-07-02-mdns-queryhost-not-hostbyname` — `resolve_broker()` uses `MDNS.queryHost()`,
  not `WiFi.hostByName()`, for `.local` resolution (commented at `net.cpp` `resolve_broker()`).
