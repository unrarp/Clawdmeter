---
paths:
  - "firmware/src/boards/**"
  - "firmware/src/main.cpp"
---

# Board and hardware rules

Each board's `board.h` holds its pins, addresses and wiring notes. To add a board,
follow [`docs/porting/adding-a-board.md`](../../docs/porting/adding-a-board.md).

## Which board is connected?

The two S3 boards have identical USB descriptors (`303a:1001`); whether the C6
differs is unverified. Trying an env to see if the screen lights up is not a safe
probe.

- **Before a correct flash**, only the chip MAC identifies the unit:
  `udevadm info -q property -n /dev/ttyACM0 | grep ID_USB_SERIAL_SHORT`. It survives
  reflashing, but you have to know which board that MAC belongs to; if you don't, ask.
- **On a device already running the right firmware**, the serial boot banner names
  the board: `Dashboard ready (<board name>, <W>x<H>)`.

## Traps

- **A driver class doesn't identify the panel.** The C6 2.16 runs on `Arduino_SH8601` plus
  extra register writes, but Waveshare specifies a CO5300. Check the vendor's spec before
  relying on a chip name in our code.
- **The 1.8 ships in two revisions**, SH8601 or CO5300, detected at boot (`board_rev.h`).
- **Panel reset isn't always a GPIO, and a missed reset is silent.** On the 1.8 an IO
  expander holds the display and touch in reset; on the C6, reset is the PMU's
  `ALDO3` rail, which must be pulsed. Both happen in `board_init()`, which must run
  before `display_hal_init()`. Otherwise the screen stays black; on the C6, display init
  and brightness writes still succeed.
- **On the 1.8, keep expander pin EXIO2 HIGH**, although the schematic calls it an
  amp enable. Driving it low takes the FT3168 touch controller off the I2C bus; see
  `IOX_PIN_PA_EN` in `board.h`.
- **Read the touch controller only from `touch_hal_read()`.** Each read is a full I2C
  transaction that consumes the sample, so a second caller steals the first one's data.
- **The C6 has no PSRAM.** Leave `BOARD_HAS_PSRAM` undefined there; shared code uses
  it to pick small internal-RAM buffers. A full-frame buffer doesn't fit, so
  screenshots are unsupported: check UI changes on an S3 board.
- **Power-off is the PMU cutting power, not ESP deep sleep.** Deep sleep leaves the
  panel and rails powered, and waking it with the refresh button (GPIO0) risks booting
  into download mode. → see `docs/decisions/2026-06-03-axp-power-off-vs-deep-sleep.md`
