# License Status (WP-06)

**Not legal advice.** This records the repo's current position; qualified review
is still required for the upstream questions.

## TCS's own code

- **License:** Toxic Creationz Studio Personal Use License (`LICENSE` at the repo root).
- **Scope:** private, personal use. TCS is not open source. The GitHub repo stays public.
- **Decision:** Glenn, 8 Dec 2026 (~18:50 CST). See `docs/LICENSE-ELECTION.md` for the dated record.

## Upstream dependencies

| Component | Pin | License (verified upstream) | Commercial licence in repo? |
| --- | --- | --- | --- |
| JUCE | `d60b7a7` (9.0.5) | **AGPL-3.0-only OR commercial** (dual) | No |
| Tracktion Engine | `c629312` | **GPL-3.0-or-later OR commercial** (dual) | No |

- The upstream **elections are open** (Glenn's call). No commercial licence, key,
  revenue-threshold record or purchase record exists in this repo. Do **not**
  assume one is held or not held.
- Other dependencies and their terms are inventoried in `sbom.cdx.json`.

## Network / AGPL section 13 note

JUCE is AGPL (or commercial). The AGPL's section 13 network-use question applies
to any network interaction with the AGPL-covered work:

- loopback IPC surfaces: `127.0.0.1:9450` (DAW JSON-RPC) and Ollama `127.0.0.1:11450`;
- the **LAN companion** (`0.0.0.0:9460` only while the user explicitly starts it,
  WO-041), which is reachable from other devices on the local network.

This remains an **open qualified-review question**. It is recorded, not settled
here. If the JUCE commercial route is chosen, this note becomes moot for the
AGPL half; the Tracktion GPL half is a separate election.

## Enforcement

- DAW IPC token + scope enforcement (`DawIpcServer`, Q-01/P-01) and the Python
  bridge's token handling are unchanged.
- The consent gate remains **opt-in** (`TCS_CONSENT_GATE` unset by default).
- No license, key or secret is committed.
