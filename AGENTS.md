# Project context

Firmware for a desk-side Claude and Codex usage monitor, plus the small host
service that feeds it credentials. The device fetches usage directly from each
provider over TLS; the host token broker (`daemon/token_broker.py`) only hands out
tokens.

Read [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) before touching the HAL
boundary, adding a board or adding a provider. Shared code never branches on which
board it runs on.

## Working with the maintainer

- They are a senior developer but new to embedded. Explain the hardware reasoning
  and don't assume firmware vocabulary.
- **Brand fidelity matters.** Source the real logo, typeface or artwork, or ask;
  never substitute your own.
- UI work is iterative: land a small change, look at it, refine.
- **Check UI changes yourself instead of asking the user to look.**
  `./screenshot.sh out.png [port]` captures the running device's screen; read the
  PNG. The device boots to the splash and waits for a tap or button, so temporarily
  change `ui_show_screen(SCREEN_SPLASH)` in `main.cpp` to the screen you're editing
  (`SCREEN_PROVIDER_BASE + n` or `SCREEN_WIFI`), and change it back when done. If
  `ffmpeg` is missing or fails, the script can report an old PNG as `Saved:`.
- **Never merge or rebase from upstream** (`HermannBjorgvin/Clawdmeter`). The fork
  has diverged; port selected changes as described in
  [`docs/decisions/2026-06-22-upstream-sync-cherry-pick.md`](docs/decisions/2026-06-22-upstream-sync-cherry-pick.md).

## Build and flash

| Env | Board |
|---|---|
| `waveshare_amoled_18` | 1.8″, 368×448, ESP32-S3 — the maintainer's current device |
| `waveshare_amoled_216` | 2.16″, 480×480, ESP32-S3 |
| `waveshare_amoled_216_c6` | 2.16″, 480×480, ESP32-C6, no PSRAM |

```bash
pio run -d firmware -e waveshare_amoled_18
pio run -d firmware -e waveshare_amoled_18 -t upload --upload-port /dev/ttyACM0
```

- Always pass `-e`; without it, `pio` acts on all three envs.
- The port is `/dev/ttyACM0` on Linux and `/dev/cu.usbmodem*` on macOS. If `pio`
  isn't on PATH, try `~/.platformio/penv/bin/pio`.
- **Know which board is connected before flashing.** The wrong env gives a dark
  screen and no error. [`.claude/rules/boards.md`](.claude/rules/boards.md) says how
  to tell them apart.
- **Two settings fail in confusing ways if changed.** The S3 envs need
  `board_build.arduino.memory_type = qio_opi`, or PSRAM allocations return NULL and
  the screen stays black; the C6 must not have it. The platform must stay on the
  pinned pioarduino release, because the GFX library needs Arduino Core 3.x and stock
  `espressif32` ships 2.x.

## Lint, format and test

- `make lint test` is the pre-commit gate; `make format` fixes formatting. In a
  fresh clone, run `make setup` first: it installs the tools and turns the gate on.
- `clang-tidy` isn't in the gate; `.clang-tidy` has the commands. Expect a few
  `clang-diagnostic-error` lines on xtensa-specific code: the GCC build is the
  source of truth.
- **Never hand-edit or format generated files:** `font_*.c`, `icons.h`, `logos.h` and
  `splash_animations.h`. `README.md` covers regenerating fonts and icons, and
  `tools/README.md` the splash.

## Secrets

WiFi credentials and the broker key live in `firmware/src/net_config.h` (gitignored;
template in `net_config.example.h`), and the broker's own secrets in
`~/.config/clawdmeter/`. Provider tokens are never compiled into the firmware.
