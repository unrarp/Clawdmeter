---
date: 2026-07-02
module: firmware/src/net.cpp
tags: [mdns, wifi, hostByName, MDNS.queryHost, lwip, dns, esp32, arduino, broker]
---

# ESP32 `.local` resolution: `MDNS.queryHost()` works where `WiFi.hostByName()` fails

## Context
Broker token fetch failed on a `waveshare_amoled_216` (ESP32-S3) board with
`DAEMON_HOST "rarp-ubuntu.local"`:
```
[E][NetworkManager.cpp:138] hostByName(): DNS Failed for
[net] broker resolve failed: rarp-ubuntu.local
```
Same board, same physical location, same WiFi network that a 1.8" board had
previously used successfully — ruled out AP/location and `WIFI_PS_MAX_MODEM`
power-save as the cause. The host was reachable by other means: `resolvectl query
rarp-ubuntu.local` on the laptop itself resolved fine via mDNS, and avahi-daemon
was active.

## Decision / Solution
Ran `firmware/tools/mdns_spike` (standalone WiFi+mDNS app — no LVGL, no
power-save call) on the same board, same location, same network:
```
[resolve] hostByName("rarp-ubuntu.local") -> FAILED
[resolve] MDNS.queryHost("rarp-ubuntu") -> 192.168.178.48  OK
[http] GET http://192.168.178.48:8080/healthz -> 200  (TCP OK)
```
`WiFi.hostByName()` failed even in total isolation from the rest of the
firmware; `MDNS.queryHost()` (ESP-IDF `mdns` component, initialized via
`MDNS.begin()`) resolved correctly and the full HTTP path worked. Switched
`resolve_broker()` in `net.cpp` to `MDNS.begin()` + `MDNS.queryHost()`,
keeping the existing `IPAddress::fromString()` literal-IP short-circuit for
`DAEMON_HOST` unchanged.

## Why
This framework's sdkconfig has `CONFIG_LWIP_DNS_SUPPORT_MDNS_QUERIES=y`, so
`hostByName()` *should* transparently resolve `.local` names via lwIP's
built-in one-shot mDNS query — but on this network that path failed while the
real `mdns` component's `mdns_query_a()` succeeded against the same responder
(avahi). The two implementations aren't equivalent (likely a query-bit/retry
mismatch on lwIP's side), and this network exposed the gap. Not confirmed at
the packet level.

## Prevention
Don't assume `WiFi.hostByName()` resolves `.local` names reliably — validate
any new on-device mDNS dependency against real hardware with `mdns_spike`
before relying on it (its README already documents this decision branch).

## Related
- `docs/decisions/2026-06-03-wifi-http-transport-gotchas.md` — blocking/timeout
  characteristics of the broker resolve call (still applies; now bounded by
  `MDNS.queryHost()`'s default 2 s timeout instead of `hostByName()`'s ~10–15 s).
- `.claude/rules/networking.md`
