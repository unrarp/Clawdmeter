---
paths:
  - "firmware/src/net.cpp"
  - "firmware/src/net.h"
  - "firmware/tools/mdns_spike/**"
---

# Networking rules

Network calls block, and `net_tick()` shares the main loop with the display, so every
call freezes the screen until it returns.

- **Make at most one blocking call per tick, with both timeouts set.**
  `setConnectTimeout` and `setTimeout` are independent; a server that accepts the
  connection and then stalls is bounded only by the second.
- **Start a retry throttle before the call it limits, not after it succeeds.**
  Otherwise a call that fails early is retried on every loop. A rejected token must also
  stop being used until the broker replaces it.
- **A WiFi reconnect starts fresh:** resolve the broker again and allow an immediate
  token fetch, since the host's address may have changed.
- **WiFi doesn't recover by itself from `WL_CONNECT_FAILED` or `WL_NO_SSID_AVAIL`.**
  Call `WiFi.begin()` again, on a debounce.
- **Resolve `.local` names with `MDNS.queryHost()`, not `WiFi.hostByName()`**, which
  failed on the user's network while mDNS worked. It blocks for up to 2 s. Test any new
  mDNS dependency on hardware with `firmware/tools/mdns_spike`.
  → see `docs/decisions/2026-07-02-mdns-queryhost-not-hostbyname.md`
- **Each provider's health is independent, and problems the user can fix outrank stale
  data** (`net_provider_health()`). `loop()` polls it but repaints the WiFi page only on
  a change or new usage data; don't add a timed refresh.
- **Treat a `200` with missing fields as a failure and keep the last good values.** A
  provider can change its response without notice, and a missing field would read as 0%.
- **Don't switch Claude to `/api/oauth/usage`.** It rejects the inference-only token
  and is tightly rate-limited.
  → see `docs/decisions/2026-06-02-api-oauth-usage-rate-limit.md`

The broker's `/tokens` contract is in `.claude/rules/daemon.md`; read it before
changing `fetch_tokens()` or `apply_token()`.
