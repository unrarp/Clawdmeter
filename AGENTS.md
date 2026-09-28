# Project context

ESP32-S3 / C6 firmware for a desk-side Claude Code usage monitor. Each supported
board lives in its own `firmware/src/boards/<name>/` folder and is selected
via PlatformIO's `build_src_filter`. Adding a board means dropping in a new
folder + a new `[env:...]` block — `main.cpp`, `ui.cpp`, and `splash.cpp`
never see board-specific code. See [`docs/porting/adding-a-board.md`](docs/porting/adding-a-board.md).

Three reference ports today:

- `boards/waveshare_amoled_216/` — original Waveshare ESP32-S3-Touch-AMOLED-2.16 (CO5300 display, 480×480 square, ESP32-S3, IMU auto-rotation). Build env: `waveshare_amoled_216`.
- `boards/waveshare_amoled_18/` — Waveshare ESP32-S3-Touch-AMOLED-1.8 (368×448 portrait, ESP32-S3; two auto-detected panel revisions). Build env: `waveshare_amoled_18`.
- `boards/waveshare_amoled_216_c6/` — Waveshare ESP32-C6-Touch-AMOLED-2.16 (SH8601 panel — *not* the 216's CO5300 — same 480×480 form factor, ESP32-C6 MCU). Build env: `waveshare_amoled_216_c6`.

The device fetches usage **directly from each provider's API over TLS** (~60 s); a host **token broker** (`daemon/token_broker.py`) vends only credentials, on first boot and after a 401/403.

## Architecture

Read [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) — the system map plus the board and provider models — before touching the HAL boundary, adding a board, or adding a provider.

## Build / flash

```bash
pio run -d firmware -e waveshare_amoled_216                                     # build 2.16 (no default_envs — always pass -e)
pio run -d firmware -e waveshare_amoled_18                                      # build 1.8 (new port)
pio run -d firmware -e waveshare_amoled_18 -t upload --upload-port /dev/cu.usbmodem101   # flash 1.8 on macOS
pio run -d firmware -e waveshare_amoled_216 -t upload --upload-port /dev/ttyACM0         # flash 2.16 on Linux
```

If `pio` isn't on PATH: try `~/.platformio/penv/bin/pio` (Linux/macOS pio install) or `brew install platformio` on macOS.

Device path differs by OS: `/dev/cu.usbmodem*` on macOS, `/dev/ttyACM0` on Linux. All three boards expose the chip's native USB-Serial-JTAG (no boot-mode dance needed). Board identification and per-board flash traps live in [`.claude/rules/boards.md`](.claude/rules/boards.md); read it before flashing or changing board/HAL code.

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
  `bugprone-*`/`performance-*`/`portability-*`/analyzer families (stylistic
  `misc-*`/`modernize-*`/`readability-*` are off). clang-tidy parses with the
  clang frontend, so a few
  `clang-diagnostic-error` lines for xtensa-gcc-specific constructs are expected —
  the GCC build is the source of truth.

**Enforcement (two layers):**

- **Format on edit** — `.claude/hooks/format.sh` (a `PostToolUse` hook in
  `.claude/settings.json`) runs ruff / clang-format on each file right after it's
  edited. Non-blocking. Both files are committed (un-ignored in `.gitignore`).
- **Lint + tests on commit** — `hooks/pre-commit` runs `make lint test`
  (`ruff check` + `ruff format --check` + `clang-format --dry-run -Werror`, then
  the stdlib unittest files and the host C++ tests in `firmware/test/`, built
  straight with `g++` — so they must stay free of Arduino/LVGL includes), a
  check-only gate that blocks the commit on any violation. Activated by `make setup` (sets
  `core.hooksPath=hooks` — worktree-safe, no per-clone symlink). clang-tidy is
  deliberately NOT in the gate (needs the compile DB, too slow) — run it manually.
  `make format` applies all fixes in bulk.

## QA your own UI changes — don't ask the user

The firmware ships a `screenshot` serial command that dumps the LVGL framebuffer. `./screenshot.sh out.png [port]` captures a PNG sized to the active display (480×480 or 368×448). **Use this on every UI iteration** — Read the PNG with the Read tool, verify the change visually, iterate. Script auto-picks the macOS/Linux default port and falls back to pio's bundled Python if pyserial isn't on the system Python.

The boot screen is `SCREEN_SPLASH` and only advances on a physical button press or screen tap, so a fresh flash will sit on the splash. To screenshot the screen you're actually editing without asking the user to touch the device, **temporarily change the default boot screen** in `main.cpp` (search for `ui_show_screen(SCREEN_SPLASH);`) to a provider screen (`SCREEN_PROVIDER_BASE` is the first provider, `SCREEN_PROVIDER_BASE + 1` the next) or `SCREEN_WIFI`, do your iteration, then revert before committing. (`screenshot.sh` shells out to `ffmpeg` for the raw→PNG step — install it first: the raw capture lives in a temp file deleted on exit, so a failed conversion leaves nothing to decode, and a stale PNG from an earlier run can still be reported as `Saved:`.)

## Critical gotchas

These are the always-relevant setup constraints. Board/display/touch HAL traps live in [`.claude/rules/boards.md`](.claude/rules/boards.md); font generation traps live in [`.claude/rules/fonts.md`](.claude/rules/fonts.md); splash generation traps live in [`.claude/rules/splash.md`](.claude/rules/splash.md).

1. **OPI PSRAM** required on the S3 envs: `board_build.arduino.memory_type = qio_opi` in platformio.ini. Without this, `MALLOC_CAP_SPIRAM` returns NULL and the screen is black. The C6 env has no PSRAM at all and deliberately omits both that key and `-DBOARD_HAS_PSRAM` — see the no-PSRAM foot-guns in [`.claude/rules/boards.md`](.claude/rules/boards.md).
2. **pioarduino platform required.** GFX Library for Arduino needs Arduino Core 3.x (`esp32-hal-periman.h`), not the 2.x that standard `espressif32` ships. We pin `pioarduino/platform-espressif32` 55.03.38-1.

## Icons & splash regen (tooling-driven)

All are script-generated — don't hand-edit the output (`firmware/src/icons.h` and `logos.h` packed arrays, `firmware/src/splash_animations.h`). Icon + asset-pipeline steps in `tools/README.md`; the splash build-artifact rule lives in [`.claude/rules/splash.md`](.claude/rules/splash.md) (enforcement: `.clang-format-ignore` never formats them, `.gitignore` never commits `splash_animations.h`).

## Working style

The maintainer is a senior dev but an embedded beginner: explain hardware-level reasoning, don't assume firmware fluency. Brand fidelity matters — never substitute your own art or type for the intended third-party assets; source the real thing or ask. UI work is iterative: land a small change, screenshot it (above), then refine.
Before syncing from upstream (`HermannBjorgvin/Clawdmeter`), read
[`docs/decisions/2026-06-22-upstream-sync-cherry-pick.md`](docs/decisions/2026-06-22-upstream-sync-cherry-pick.md) — never merge or rebase.

## Daemon / host side

The host runs a lightweight **token broker** (`daemon/token_broker.py`, Linux + macOS): it vends credentials only, no polling and no usage field-mapping. `systemctl --user start clawdmeter-broker`. Broker rules — token sourcing, the `200`/`409` contract, and operating foot-guns — live in [`.claude/rules/daemon.md`](.claude/rules/daemon.md) (applies to `daemon/**`; read it too when touching the broker fetch in `net.cpp`). Device-side broker-fetch gating, usage-health, and provider API contracts live in [`.claude/rules/networking.md`](.claude/rules/networking.md) (applies to `net.cpp`); HTTP timeouts, the CA bundle, and mDNS are commented in `net.cpp` itself.

WiFi creds + broker host/port + `BROKER_KEY` live in `firmware/src/net_config.h` (gitignored; see committed `net_config.example.h` template — real creds are never committed). No provider tokens in firmware. `daemon/install.sh` / `daemon/install-mac.sh` set up a venv (the broker is stdlib-only) and write the broker secret + Claude setup-token under `~/.config/clawdmeter/`.
