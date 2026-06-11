# Project context

ESP32-S3 / C6 firmware for a desk-side Claude Code usage monitor. Each supported
board lives in its own `firmware/src/boards/<name>/` folder and is selected
via PlatformIO's `build_src_filter`. Adding a board means dropping in a new
folder + a new `[env:...]` block — `main.cpp`, `ui.cpp`, and `splash.cpp`
never see board-specific code. See [`docs/porting/adding-a-board.md`](docs/porting/adding-a-board.md).

Three reference ports today:

- `boards/waveshare_amoled_216/` — original Waveshare ESP32-S3-Touch-AMOLED-2.16 (CO5300, 480×480 square, CST9220 touch, IMU rotation). Build env: `waveshare_amoled_216`.
- `boards/waveshare_amoled_18/` — Waveshare ESP32-S3-Touch-AMOLED-1.8 (SH8601, 368×448 portrait, FT3168 touch, XCA9554 IO expander). Build env: `waveshare_amoled_18`.
- `boards/waveshare_amoled_216_c6/` — Waveshare ESP32-C6-Touch-AMOLED-2.16 (same display as 216, ESP32-C6 MCU). Build env: `waveshare_amoled_216_c6`.

The device fetches usage **directly from each provider's API over TLS** (~60 s); a host **token broker** (`daemon/token_broker.py`) vends only credentials, on first boot and after a 401/403.

## Architecture

Read [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) — the system map plus the board and provider models — before touching the HAL boundary, adding a board, or adding a provider.

## Build / flash

```bash
pio run -d firmware -e waveshare_amoled_216                                     # build 2.16 (default original)
pio run -d firmware -e waveshare_amoled_18                                      # build 1.8 (new port)
pio run -d firmware -e waveshare_amoled_18 -t upload --upload-port /dev/cu.usbmodem101   # flash 1.8 on macOS
pio run -d firmware -e waveshare_amoled_216 -t upload --upload-port /dev/ttyACM0         # flash 2.16 on Linux
```

If `pio` isn't on PATH: try `~/.platformio/penv/bin/pio` (Linux/macOS pio install) or `brew install platformio` on macOS.

Device path differs by OS: `/dev/cu.usbmodem*` on macOS, `/dev/ttyACM0` on Linux. Both expose the ESP32-S3 native USB-JTAG (no boot-mode dance needed).

**You can't tell the two ESP32-S3 boards apart from the USB bus** (identical
`303a:1001` descriptors), and flashing the wrong env gives a dark screen with no
error — identify before flashing, don't guess-and-flash. Identification methods
(serial banner, chip-MAC mapping) are in [`.claude/rules/boards.md`](.claude/rules/boards.md).

## Lint / format

One-time setup: **`make setup`** — creates a gitignored `.venv-dev/`, installs the
pinned tools from `requirements-dev.txt` (self-contained pip wheels; no sudo, Linux
+ macOS), and activates the pre-commit gate via `git config core.hooksPath hooks`.
Idempotent. Versions are pinned because clang-format output drifts between releases.
Configs live at repo root. (Dev tooling only — the broker host install is
`daemon/install*.sh`.)

- **Python — Ruff** (`pyproject.toml`, `[tool.ruff]`): the linter **and** formatter
  for all `*.py` (daemon, tools, firmware scripts). `.venv-dev/bin/ruff check .`
  and `.venv-dev/bin/ruff format .`. The daemon stays stdlib-only — Ruff is dev
  tooling, not a runtime dep.
- **C++ — clang-format** (`.clang-format`): based on Google with the repo's
  conventions (4-space indent, attached braces, left-aligned pointers, 100 cols).
  **Generated data files are excluded via `.clang-format-ignore`** (`font_*.c`,
  `logos.h`, `icons.h`, `splash_animations.h`) — clang-format rewraps their packed
  arrays into a 100k-line diff otherwise. Never format them.
- **C++ — clang-tidy** (`.clang-tidy`): needs a compile DB first —
  `pio run -d firmware -e waveshare_amoled_18 -t compiledb` writes
  `firmware/compile_commands.json` (gitignored). Then `.venv-dev/bin/clang-tidy
  -p firmware firmware/src/<file>.cpp`. Checks are scoped to high-signal
  `bugprone-*`/`performance-*`/analyzer families; the broad stylistic `misc-*`/
  `modernize-*` families are off by design (they don't fit embedded C-style code).
  Note clang-tidy parses with the clang frontend, so a few `clang-diagnostic-error`
  lines for xtensa-gcc-specific constructs are expected — the GCC build is the
  source of truth.

**Enforcement (two layers):**

- **Format on edit** — `.claude/hooks/format.sh` (a `PostToolUse` hook in
  `.claude/settings.json`) runs ruff / clang-format on each file right after it's
  edited. Non-blocking. Both files are committed (un-ignored in `.gitignore`).
- **Lint on commit** — `hooks/pre-commit` runs `make lint` (`ruff check` +
  `ruff format --check` + `clang-format --dry-run -Werror`), a check-only gate that
  blocks the commit on any violation. Activated by `make setup` (sets
  `core.hooksPath=hooks` — worktree-safe, no per-clone symlink). clang-tidy is
  deliberately NOT in the gate (needs the compile DB, too slow) — run it manually.
  `make format` applies all fixes in bulk.

## QA your own UI changes — don't ask the user

The firmware ships a `screenshot` serial command that dumps the LVGL framebuffer. `./screenshot.sh out.png [port]` captures a PNG sized to the active display (480×480 or 368×448). **Use this on every UI iteration** — Read the PNG with the Read tool, verify the change visually, iterate. Script auto-picks the macOS/Linux default port and falls back to pio's bundled Python if pyserial isn't on the system Python.

The boot screen is `SCREEN_SPLASH` and only advances on a physical button press, so a fresh flash will sit on the splash. To screenshot the screen you're actually editing without asking the user to press a button, **temporarily change the default boot screen** in `main.cpp` (search for `ui_show_screen(SCREEN_SPLASH);`) to a provider screen (`SCREEN_PROVIDER_BASE` is the first provider, `SCREEN_PROVIDER_BASE + 1` the next) or `SCREEN_WIFI`, do your iteration, then revert before committing. (`screenshot.sh` shells out to `ffmpeg` for the raw→PNG step — if it's not installed the capture succeeds but conversion fails; decode the raw RGB565LE yourself or install ffmpeg.)

## Critical gotchas

These are the always-relevant ones. **Board/display/touch HAL foot-guns** (CO5300
rotation, even-aligned flush, touch centralization, axis swap, `board_init()` ordering)
live in [`.claude/rules/boards.md`](.claude/rules/boards.md) — auto-loads when editing
`firmware/src/boards/**` or `main.cpp` (the HAL call sites + boot `setup()` order).

1. **OPI PSRAM** required: `board_build.arduino.memory_type = qio_opi` in platformio.ini. Without this, `MALLOC_CAP_SPIRAM` returns NULL and the screen is black.
2. **pioarduino platform required.** GFX Library for Arduino needs Arduino Core 3.x (`esp32-hal-periman.h`), not the 2.x that standard `espressif32` ships. We pin `pioarduino/platform-espressif32` 55.03.38-1.
3. **Fonts are pre-baked bitmaps — no runtime rasterizer.** Adding a size means generating a new `font_<face>_<size>.c` and declaring it in `firmware/src/fonts.h`. See [`.claude/rules/fonts.md`](.claude/rules/fonts.md).
4. **LVGL RGB565A8 is planar.** `w*h` RGB565 pixels followed by `w*h` alpha bytes; `data_size = w*h*3`, `stride = w*2`. Use `init_icon_dsc(dsc, w, h, data, LV_COLOR_FORMAT_RGB565A8)` for icons that overlap non-uniform backgrounds (e.g. battery over splash). Lucide source PNGs are black-on-transparent — the converter must tint to white or icons render invisible. See `tools/png_to_lvgl.js`.
5. **No board-*identity* `#ifdef` in shared code.** Branch on capability, never on *which* board: use a `BoardCaps` field (runtime) or `#ifdef BOARD_HAS_*` (compile-time) — never `#ifdef BOARD_<name>`. See [`docs/porting/capability-flags.md`](docs/porting/capability-flags.md).

## Icons & splash regen (tooling-driven)

Both are script-generated — don't hand-edit the output (`firmware/src/icons.h` packed arrays, `firmware/src/splash_animations.h`). Splash details live in [`.claude/rules/splash.md`](.claude/rules/splash.md); icon + asset-pipeline steps in `tools/README.md`. `splash_animations.h` is a gitignored build artifact, regenerated by the `pio run` pre-build hook — no manual step to build or flash.

## User profile / preferences

See `~/.claude/projects/.../memory/` files for persistent context (user is an embedded-beginner senior dev, brand-conscious, prefers iterative UI refinement, dislikes me authoring my own art when third-party assets are intended). Always read those memory files at session start.

## Daemon / host side

The host runs a lightweight **token broker** (`daemon/token_broker.py`, Linux + macOS): it vends credentials only, no polling and no usage field-mapping. `systemctl --user start clawdmeter-broker`. **Broker rules — token sourcing, the `200`/`409` contract, and the operating foot-guns — live in [`.claude/rules/daemon.md`](.claude/rules/daemon.md)** (auto-loads when editing `daemon/**`; read it manually too when touching the broker fetch in `net.cpp`, which consumes that contract). The device maps provider responses into `ProviderUsage` itself; on-device API contracts are in [`.claude/rules/networking.md`](.claude/rules/networking.md) (auto-loads on `net.cpp`).

**WiFi / mDNS model:** The device is a WiFi STA; it resolves the broker host as `<hostname>.local` via mDNS (`WiFi.hostByName()`). No pairing, no MAC cache. WiFi creds + broker host/port + `BROKER_KEY` live in `firmware/src/net_config.h` (gitignored; see committed `net_config.example.h` template — real creds are never committed). No provider tokens in firmware. `daemon/install.sh` / `daemon/install-mac.sh` set up a venv (the broker is stdlib-only) and write the broker secret + Claude setup-token under `~/.config/clawdmeter/`.
