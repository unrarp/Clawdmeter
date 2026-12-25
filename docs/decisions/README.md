# Decisions

One line per choice that a future session might reopen. Those under Decisions have a full
doc here. Candidates have only their line, and get a doc if the choice is raised again; a
`demoted:` one used to have a doc, which git history still holds under that name.

## Decisions

- `2026-06-02-api-oauth-usage-rate-limit` — read Claude usage from `/v1/messages` headers, not `/api/oauth/usage`.
- `2026-06-03-axp-power-off-vs-deep-sleep` — power off by having the PMU cut power, not with ESP deep sleep.
- `2026-06-22-upstream-sync-cherry-pick` — port selected upstream changes; never merge or rebase.
- `2026-07-02-mdns-queryhost-not-hostbyname` — resolve `.local` names with `MDNS.queryHost()`.

## Candidates

- demoted: 2026-06-02-bitmap-fonts-vs-runtime-ttf — one pre-generated bitmap font per size; rejected: FreeType or TinyTTF at runtime (needs a PSRAM glyph cache and CPU per glyph, and the C6 has no PSRAM). Revisit if flash runs out first or sizes must be dynamic.
- demoted: 2026-06-02-static-screen-cycle — fixed screen cycle with a "No account" panel; rejected: hiding absent providers' pages (four interacting state changes), hiding only at first boot (indistinguishable from an account that was just removed).
- demoted: 2026-06-03-splash-animations-build-artifact — generate `splash_animations.h` at build time from committed binary data; rejected: committing the header (about 11 MB per change) or JSON (about 15 MB), a Node converter (adds Node to every build).
- demoted: 2026-06-03-wifi-http-transport-gotchas — set both HTTP timeouts, arm the retry throttle before the call, and retry `WiFi.begin()` after terminal failures; rejected: relying on Arduino auto-reconnect (it only acts on `WL_DISCONNECTED`).
- demoted: 2026-06-04-plist-secret-injection — write the broker key into the launchd plist with Python and XML escaping; rejected: `sed`, heredoc or `envsubst` (silently corrupt some keys), sourcing `broker.env` (launchd can't), restricting key characters (needless limit on the user).
- demoted: 2026-06-05-condition-driven-splash-animations — match the low-battery clip by name in firmware; rejected: a `role` field in `animations.json` (spreads one concept across four pipeline stages). Revisit if such clips multiply.
- demoted: 2026-06-05-usage-rate-per-provider-tiering — track usage rate per provider and use the highest tier; rejected: one shared ring fed the highest percentage (an idle provider hides a busy one), lower thresholds (whole-percent data makes the window length the real limit).
