---
paths:
  - "daemon/**"
---

# Daemon rules (token broker)

The daemon is **`daemon/token_broker.py`** — a credential broker, **not** a usage
poller. No polling, no usage field-mapping, no OAuth refresh. The device fetches usage
**directly** from the provider APIs and maps each response into a `ProviderUsage`
on-device (see `.claude/rules/networking.md`); the broker only hands over fresh tokens
when asked (first boot, or after a provider `401`/`403`). Design rationale:
`docs/plans/2026-06-04-token-broker-self-sufficient.md`.

- **`GET /tokens` returns `200` only when every provider has a working token, else
  `409` (usable providers still carry theirs; the rest carry `needs_action`) — this is
  the device's whole decision tree.** Contract pinned by `daemon/test_token_broker.py`
  (`test_both_usable_is_200`, `test_missing_claude_is_409_but_codex_token_present`, etc).

- **The broker NEVER refreshes or mints tokens (locked constraint).** It only reads
  credentials already on the host (kept current by normal Claude Code / Codex CLI use)
  and decides usable-vs-needs-action. No `grant_type=refresh_token`, no CLI subprocess.
  `codex exec` *cannot* refresh ("auth token refresh is not supported in exec mode"),
  so pass-through is the only viable shape.

- **Token sourcing, per provider:**
  - **Claude** = a `claude setup-token` (inference-scoped, ~1 yr). Read from
    `CLAUDE_CODE_OAUTH_TOKEN` env, else `~/.config/clawdmeter/claude_setup_token`
    (override: `CLAWDMETER_CLAUDE_TOKEN_FILE`). Forwarded **verbatim** — a raw token,
    not a JSON blob. Expiry isn't locally readable, so **presence is the only gate**; a
    truly-expired token surfaces only as the device's retry still 401-ing.
  - **Codex** = `tokens.access_token` + `tokens.account_id` from `~/.codex/auth.json`.
    The access_token is a JWT (~10-day life); `jwt_exp()` decodes its `exp` locally and
    the broker serves it while >5 min from expiry (`CODEX_EXP_MARGIN`), else `409`.

- **`CLAWDMETER_BROKER_KEY` is required (never allow-all, `hmac.compare_digest` only).**
  Contract pinned by `daemon/test_token_broker.py` (`test_tokens_no_key_forbidden`,
  `test_tokens_wrong_key_forbidden`, `test_tokens_empty_key_forbidden`).

- **Stdlib-only — no `httpx`/`asyncio`/subprocess.** `ThreadingHTTPServer` +
  `signal`/`threading` cover everything, including the shutdown deadlock caveat
  (commented at the signal handler in `main()`, `token_broker.py`). Tests:
  `daemon/test_token_broker.py`.

- **Editing the script changes nothing until restart** — `systemctl --user restart
  clawdmeter-broker` (Linux) or reload the LaunchAgent (macOS), or the old logic stays
  resident. The unit's `ExecStart` points at the venv python + `daemon/token_broker.py`
  (absolute) — repoint when switching between the worktree and the main checkout.
  Secrets under `~/.config/clawdmeter/` (`broker.env`, `claude_setup_token`), mode 600,
  never committed.

- **After any rename or removal, run `git grep <old-name>` repo-wide before closing the
  task.** Diff-scoped review (incl. /xverify) only flags changed lines; stale references
  in *unchanged* files (install commands, READMEs) are invisible to it.

## Related decisions

- `2026-06-04-plist-secret-injection` — never inject a secret into a launchd plist with
  `sed` (corruptible on `&`/`|`/`\`/`<`/`>`); inject via python `xml.sax.saxutils.escape`
  instead (commented at the plist-rendering block in `daemon/install-mac.sh`).
