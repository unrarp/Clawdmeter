---
paths:
  - "daemon/**"
---

# Token broker rules

`daemon/token_broker.py` hands the device credentials that already exist on the host.
It doesn't poll providers or see usage data.

- **The broker never refreshes or mints tokens.** Normal Claude Code and Codex use
  keeps them current; the broker only decides whether each is usable. Don't look for a
  workaround through `codex exec`, which can't refresh either.
- **The status code is the device's contract.** `GET /tokens` returns `200` only when
  every provider has a usable token, otherwise `409` with the usable tokens still
  included and `needs_action` on the rest. Change it together with `fetch_tokens()` and
  `apply_token()` in `net.cpp`; `daemon/test_token_broker.py` pins it.
- **An expired Claude token looks valid here.** It is an opaque `claude setup-token`,
  so the broker can only check that it exists; expiry shows up as the device still
  getting 401s after a refetch. Codex tokens are JWTs, so the broker checks their expiry.
- **Standard library only**, so the host needs no packages.
- **Edits do nothing until the service restarts:** `systemctl --user restart
  clawdmeter-broker` on Linux, or reload the LaunchAgent on macOS. The Linux unit uses
  absolute paths to one checkout and its `daemon/.venv`, so a worktree's copy isn't the
  one running.
- **On macOS the key comes from the installed plist, not `broker.env`.** Rerun
  `daemon/install-mac.sh` after changing it. Never write a secret into a plist with
  `sed`, which silently corrupts keys containing `&`, `|`, `\`, `<` or `>`.
  → see `docs/decisions/2026-06-04-plist-secret-injection.md`
- Files holding secrets stay mode 600 and out of git.

Design rationale: `docs/plans/2026-06-04-token-broker-self-sufficient.md`.
