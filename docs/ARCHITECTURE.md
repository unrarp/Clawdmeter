# clawdmeter Architecture

## Overview

clawdmeter shows Claude and Codex usage on a small AMOLED screen. It has two halves:

- **Firmware** (ESP32-S3/C6; PlatformIO, Arduino, LVGL) fetches usage from each
  provider's API over TLS about every 60 s and renders it.
- **Host token broker** (`daemon/token_broker.py`) gives the device its credentials.

## Key decisions

| Decision | Choice | Why |
|---|---|---|
| MCU framework | Arduino on a pinned pioarduino release (`platformio.ini`) | The GFX library needs Arduino Core 3.x; stock `espressif32` ships 2.x |
| UI toolkit | LVGL 9, configured with `-D` build flags | Settings can differ per env, e.g. `LV_USE_SNAPSHOT=0` on the C6 |
| Claude usage source | Headers of a 1-token `POST /v1/messages` | `/api/oauth/usage` rejects the inference-only token and is tightly rate-limited |
| Fonts | Pre-generated bitmaps | No RAM or CPU cost at render time |
| Splash animations | Header generated at build time | Source data is about 3.8 MB; the header is about 11 MB |
| Power-off | The PMU cuts power, not ESP deep sleep | Draw falls to about µA, and the PWR button always wakes it |
| Broker runtime | Python standard library only | Nothing to install on the host |

The reasoning and rejected options are in [`docs/decisions/`](decisions/README.md).

## System

Usage data comes directly from each provider's API. The device asks the broker only for
credentials, on first boot (empty NVS) or after a provider 401/403, and usage data never
passes through it.

```
                              ┌───────────────────────────────┐
        credentials only      │       Host token broker       │
   ┌──── (first boot, or ─────┤    daemon/token_broker.py     │
   │      provider 401/403)   │  GET /tokens · X-Broker-Key   │
   │      200 ok · 409 reauth └───────────────────────────────┘
   ▼
┌──────────────────────────┐    usage fetch ~60s    ┌───────────────────────────────┐
│     clawdmeter device    │─── direct TLS, per ───▶│         Provider APIs         │
│  ESP32-S3 / C6 + AMOLED  │    provider; mapped    │ api.anthropic.com/v1/messages │
│  net.cpp → ProviderUsage │    → ProviderUsage     │ chatgpt.com/backend-api/wham  │
│  ui.cpp · splash (LVGL)  │◀──── usage figures ────┤            (Codex)            │
│  token_store (NVS cache) │                        └───────────────────────────────┘
└──────────────────────────┘
   WiFi STA · resolves <broker>.local via mDNS · no pairing, no MAC cache
```

## Project structure

```
clawdmeter/
├── firmware/
│   ├── platformio.ini      # one [env:…] per board; build_src_filter selects the folder
│   ├── scripts/            # gen_splash.py — PlatformIO pre-build hook
│   └── src/
│       ├── main.cpp        # entry point + main loop (boot order: Data and control flow)
│       ├── *.cpp / *.h     # shared app: net, ui, splash, usage_rate, idle, token_store
│       ├── data.h          # ProviderUsage/UsageData + PROV_* enum — provider source of truth
│       ├── hal/            # HAL interface (display/touch/input/power/imu); shared code calls only this
│       └── boards/<name>/  # per-board HAL impl, one compiled per env (216 · 18 · 216_c6; template/ is the copy source)
├── daemon/                 # host token broker (stdlib-only) + install scripts
├── tools/                  # asset pipelines: svg_pipeline/ (splash) · png_to_lvgl.js (icons)
├── docs/                   # ARCHITECTURE.md · decisions/ (ADRs) · porting/ · plans/
└── .claude/rules/          # path-scoped rules: boards · daemon · networking · fonts · splash · ui
```

## Data and control flow

```
boot: board_init() → display → idle/power/imu/touch HAL → lv_init() → net_init() → input HAL → ui_init()
                                                     │
WiFi STA connects → resolve <broker>.local (mDNS)    │
                                                     ▼
   on empty NVS or provider 401/403 ──► GET /tokens (X-Broker-Key)
                                          200 all-ok | 409 some need re-auth
                                                     │
   tokens cached in NVS (token_store) ◄──────────────┘
                                                     │
   every ~60s: fetch_claude / fetch_codex (TLS, direct provider API)
        map result → ProviderUsage (s_usage[prov])   │
                                                     ▼
   usage_rate_sample(prov, pct) per provider → usage_rate_group() = max tier
                                                     │
   splash_pick_for_current_rate(): low-battery clip if battery_is_low(),
        else a clip from the current rate tier       │
                                                     ▼
   the UI renders provider panels + WiFi-page health verdicts;
   idle_tick() dims after ~6 min, powers off after ~12 min (battery only)
```

Tokens are cached in NVS (`token_store`), so a reboot doesn't contact the broker unless a
token has been rejected. TLS, timeout and mDNS details are commented in `net.cpp`.

## Boards and the HAL boundary

Shared app code never sees board-specific code. It reaches hardware only through the HAL
(`firmware/src/hal/*.h`: display, touch, input, power, imu), which each board folder
implements:

```
  shared code (main · ui · splash · net · usage_rate · idle)
        │  calls only hal/*.h + board_caps()
        ▼
  hal/*.h   (interface — no implementation)
        ▲
        │  implements
  boards/<name>/*.cpp   (one folder compiled per env)
```

`build_src_filter` compiles the shared code plus exactly one `boards/<name>/` folder per
`[env:…]`. Hardware differences are handled by capability, **never by which board it is**
(no `#ifdef BOARD_<name>` in shared code):

- **At runtime**, shared code queries `board_caps()`; for example, `loop()` reads the
  second button only when `button_count >= 2`.
- **At compile time**, `BOARD_HAS_PSRAM` (a build flag in `platformio.ini`) is the one
  capability macro shared code reads. The `BOARD_HAS_*` flags in `board.h` are for the
  board's own files.

A board folder holds:

- `board.h` — pins, I2C addresses, `BOARD_HAS_*` flags
- `board_init.cpp` — pre-display bring-up (Wire + any reset-gating IO expander or PMU rail)
- `caps.cpp` — the `BoardCaps` instance
- one `.cpp` per HAL — display, touch, input, power, imu

To add a board, copy `boards/template/` and add an `[env:…]` block; no shared file
changes. See `docs/porting/` for the steps, the HAL contract and capability flags, and
`.claude/rules/boards.md` for hardware traps. Pins and I2C addresses are in each
`board.h`.

## Providers

Each provider is a row in parallel tables keyed by the `PROV_*` enum in `data.h`. Fetch
scheduling, screens, WiFi rows and animations all loop over `PROVIDER_COUNT`, with no
per-provider branches.

| Table / hook     | Lives in                 | Holds |
|------------------|--------------------------|-------|
| `PROVIDERS[]`    | `net.cpp`                | broker key + the `fetch_*()` that scrapes the provider API into `ProviderUsage` |
| `s_cred[]`       | `net.cpp`                | the provider's token (+ account) buffers |
| `UI_PROVIDERS[]` | `ui.cpp`                 | display name, logo, accent color, "absent" message, animation catalog |
| broker key       | `daemon/token_broker.py` | where the host reads that provider's credentials |

Each `fetch_*()` maps the response straight into a `ProviderUsage`; there is no
intermediate format. A `static_assert` in `ui.cpp` deliberately fails the build when a
provider is added without its hand-placed WiFi-page row (`wifi_prov_y[]`).

To add a provider, follow `docs/porting/adding-a-provider.md`.
