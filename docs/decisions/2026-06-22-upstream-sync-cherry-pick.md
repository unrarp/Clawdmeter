---
date: 2026-06-22
module: repo
tags: [upstream, sync, fork, cherry-pick, merge, rebase, BLE, broker]
---

# Sync with upstream by selective cherry-pick, not merge or rebase

## Context
This repo is a fork of `HermannBjorgvin/Clawdmeter` (`git remote` `upstream`). The
fork has diverged **architecturally**: this fork is WiFi STA + direct-TLS provider
API fetch + host token-broker; upstream is still BLE + host-daemon-polling. At the
2026-06-22 sync the fork was ~38 commits ahead / ~24 behind a shared merge-base
(upstream PR #51).

## Decision / Solution
Sync by **selective port of architecture-neutral commits only**. Each sync:
`git fetch upstream` → `git log --oneline main..upstream/main` → triage each commit
by subject into *architecture-neutral firmware/HAL/display fix* vs *BLE/daemon —
skip*. Treat neutral commits as **designs to re-implement**, not patches — the board
files and HAL headers have drifted on both sides, so few still cherry-pick cleanly
(use `-x` when one does). Don't rely on `git cherry main upstream/main`: hand-adapted
ports never match as patch-equivalent.

## Why
Most upstream commits are BLE/daemon work (Windows bleak/WinRT daemon, BLE bond
self-heal, "hold-to-pair", BLE device rename) that is **dead-on-arrival** here — a
full merge pulls in code you'd only delete, with heavy `ui.cpp`/`main.cpp` conflicts
against the diverged UI. Even neutral picks conflict in localized spots because the
fork rewrote the board files; resolve by keeping the fork's structure and grafting in
the upstream logic. New files from upstream (e.g. `board_rev.h`) must be
`clang-format -i`'d before commit or the pre-commit `make lint test` gate rejects them.

## Alternatives considered
- **Rebase `main` onto `upstream/main`** — rejected: `main` is published to `origin`,
  so rebase rewrites 38+ commits (force-push) and replays conflicts up to 38 times.
- **Full merge of `upstream/main`** — rejected: drags in the BLE/Windows-daemon
  commits that contradict the WiFi/broker architecture, plus heavy UI conflicts.

## Prevention
Before applying a "looks neutral" commit, check it isn't BLE-infra in disguise: e.g.
`98a513a` (PWR long-press/release edges) exists only to drive the BLE hold-to-pair
gesture and collides with this fork's `power_hal_shutdown` on the same button. Prefer
**additive** picks (new code path, default unchanged) over **non-additive** ones that
replace working drivers — the latter (e.g. C6 `9375bd6`, SH8601→CO5300 + orientation
flip) can dark-screen a board you can't easily verify (the C6 can't screenshot). The C6
panel is **SH8601** — `boards/waveshare_amoled_216_c6/display.cpp` instantiates
`Arduino_SH8601`; any upstream pick that flips it to CO5300 contradicts the hardware.

## Related
- `docs/plans/upstream-sync-backlog.md` — per-sync ledger of open, applied, and N/A upstream commits.
