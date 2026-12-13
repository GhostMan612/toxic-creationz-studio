# Decision Register (WP-07)

Every previously flagged "Glenn's call" item has exactly one status here:

- **DECIDED** - settled by Glenn; do not re-open without new evidence.
- **OPEN** - Glenn's decision; no default is being changed while it is open.
- **PROVISIONAL** - a working default is pinned; **Glenn may change it**. The
  default is what the code does today, not a new decision.
- **OBSOLETE** - no longer applicable.

Related: `docs/LICENSE-STATUS.md` (WP-06), `docs/LICENSE-ELECTION.md`,
`docs/REPO_STATE.md`, `docs/state/`.

| ID | Item | Status | Pinned default / current state |
| --- | --- | --- | --- |
| DEC-001 | TCS's own licence | **DECIDED** | Personal Use License, root `LICENSE` (Glenn, 8 Dec 2026) |
| DEC-002 | Upstream JUCE/Tracktion elections | **OPEN** | No commercial licence recorded; AGPL §13 review still open |
| DEC-003 | `/MT` vs `/MD` + VC++ redist | **PROVISIONAL** | `/MD` (MSVC default) + documented VC++ Redist requirement |
| DEC-004 | Code signing route | **OPEN** | Artifacts are unsigned |
| DEC-005 | Inno Setup + `release.yml` | **PROVISIONAL** | Deferred; releases via `gh release` with the validated ZIP |
| DEC-006 | Default loudness target | **PROVISIONAL** | `-14 LUFS` coded default; `-16` SFX/VO split open |
| DEC-007 | Consent-gate rollout | **PROVISIONAL** | Gate built but opt-in (`TCS_CONSENT_GATE` unset) |
| DEC-008 | APVTS vs ValueTree | **PROVISIONAL** | Tracktion `ValueTree` is the house pattern |
| DEC-009 | Oboe pin | **PROVISIONAL** | `1.9.3` shipped; Android handbook recommends `1.11.2` |
| DEC-010 | Binary version metadata | **PROVISIONAL** | CMake `0.1.0` remains; Git tag (`v2.7.0`) is the release version |
| DEC-011 | MCP tool consolidation (M-D4) | **PROVISIONAL** | No consolidation (89 tools) |
| DEC-012 | Godot 4 placement scope | **OPEN** | Engine-side reference placed; domain-book commissions are Glenn's |
| DEC-013 | FFmpeg dBTP pin | **OPEN** | `-1.0` (Tracktion book) vs `-1.5` (FFmpeg book) tension |
| DEC-014 | JUCE 9.0.5 -> 9.0.6 bump | **OPEN** | Pinned one patch behind |
| DEC-015 | WO-040+ candidate pick (808 / LAN / Android) | **OBSOLETE** | All three shipped under Glenn's explicit override: `v2.4.0`, `v2.5.0`, `v2.6.0` |

## Notes

- A **PROVISIONAL** row is not a silent settlement: it records what the code does
  today and marks it changeable. Changing one is a Glenn decision, not an agent
  edit inside a PR body.
- The RECON-GOD campaign plan is `docs/blueprints/WO-MASTER-2026-12-13-R2.md`.
- The 6 Dec masterbook closeout decisions stay in
  `docs/decisions/masterbook-closeout-2026-12-06.md`.
