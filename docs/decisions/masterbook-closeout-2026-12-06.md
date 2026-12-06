# Masterbook buildout — closeout decisions (Glenn, 6 Dec 2026)

Glenn closed the Masterbook buildout on 6 Dec 2026: **60 sets across all 13 repos. Zero book-sized Matrix gaps left.**

This file records the six closeout calls in full, as decided by Glenn. Repo-relevant calls for Toxic Creationz Studio are flagged at the top.

## Repo-relevant calls for Toxic Creationz Studio

- **QA D15 — MOST RELEVANT.** Adopt the Testing & QA v1.2 M15 fields verbatim. One JSON file per run: `docs/qa/runs/<date>_<sha>.json` (avoids git merge conflicts across PR branches). Status enum: `pass | fail | flaky | quarantined`.
  - TCS note: Glenn's D15 adopts the book's **single-file-per-run** shape as printed. This **overrides** the Wave 5 delta track's TCS reconciliation, which had kept the Wave 4 T2-01 plan's append-only JSONL (`docs/qa/smoke-results.jsonl`) on the grounds that CI cadence makes a single accumulating JSON a merge-conflict risk. Glenn chose one-file-per-run; the T2-01 / T5-01 plan must be re-cut to the D15 shape (one file per run, no accumulating file) before it is built. The T2-01 gap itself (no versioned record of smoke-run results) is still open — nothing in v1.2 or D15 closes it by itself; closing it requires building the record.
  - TCS note: the v1.1 OSS book wording dropped "and license keys" from the tracking sentence (Pack 6 callout: v1 "Track revenue thresholds and license keys explicitly" → v1.1 "Track revenue thresholds explicitly"). That is a wording loss in the book, not a repo change. **TCS keeps tracking license keys anyway, per D7** (Batch C D7: the JUCE/Tracktion commercial-vs-open-source license election, now sharpened into two separate elections — JUCE AGPL-3.0-only vs commercial; Tracktion GPL-3.0-or-later vs commercial — plus the license-key record. D7 is undecided; no license-key, commercial-licence, or revenue-threshold record exists in the repo as of `f60e30e`).
- **Geo D14 — not directly applicable.** Pin the glyph builder to an exact version in `package.json` (never bare npx). Build Latin + extended ranges 0–255 through 768–1023 for one compact fontstack (Noto Sans Regular/Bold). Extend the Pack 9 §4 CI check to fail if `assets/glyphs/` contains only `.keep` stubs. TCS has no glyph asset surface; no action here.
- **TS MCP D12 — adjacent.** Pin floor = `@modelcontextprotocol/server@^2.4.0` AND `@modelcontextprotocol/node`. Flag the v1.1 `toNodeHandler` import line as do-not-paste. Relevant only to TCS's MCP bridge surface (Python FastMCP co-producer + JSON-RPC IPC) if/when its Node side is touched; the TCS MCP server is Python, so this is a watch item, not a build.
- **Godot D11 — not applicable.** Adopt the v1.1 in-frustum warmup wording. Require an active 3D camera frustum; skip on pure-2D `gl_compatibility` loading screens. No Godot surface in TCS.
- **Federal D11 — not applicable.** The v1.1 table row IS the spec — 5% compounded annually to Mar 24, 1986, then DOI general rate. Implement the two-phase function fresh in code, with tests pinned to both Federal Register notices (76 FR 43699; 78 FR 11160). No federal-trust surface in TCS.
- **Flutter D1/C9 — not applicable.** C9 stays parked until the D1 product call — which Flutter apps, if any, to monetize. No Flutter surface in TCS.

## The six calls in full (verbatim from Glenn's closeout record)

```
- QA D15: Adopt the v1.2 M15 fields verbatim. One JSON file per run:
  docs/qa/runs/<date>_<sha>.json (avoids git merge conflicts across PR
  branches). Status enum: pass | fail | flaky | quarantined.
- Geo D14: Pin the glyph builder to an exact version in package.json
  (never bare npx). Build Latin + extended ranges 0-255 through 768-1023
  for one compact fontstack (Noto Sans Regular/Bold). Extend the Pack 9
  §4 CI check to fail if assets/glyphs/ contains only .keep stubs.
- TS MCP D12: Pin floor = @modelcontextprotocol/server@^2.4.0 AND
  @modelcontextprotocol/node. Flag the v1.1 toNodeHandler import line
  as do-not-paste.
- Godot D11: Adopt the v1.1 in-frustum warmup wording. Require an active
  3D camera frustum; skip on pure-2D gl_compatibility loading screens.
- Federal D11: The v1.1 table row IS the spec — 5% compounded annually
  to Mar 24, 1986, then DOI general rate. Implement the two-phase
  function fresh in code, with tests pinned to both Federal Register
  notices (76 FR 43699; 78 FR 11160).
- Flutter D1/C9: C9 stays parked until the D1 product call — which
  Flutter apps, if any, to monetize.
```

Notes from the closeout record:
- QA D15 overrides the audit's "single accumulating file is fine" recommendation — Glenn chose one-file-per-run.
- Pivot queued after closeout (not yet authorized as builds): merging PRs and fixing the live code catches — Pathfinder/Vault DNS-rebinding 403, API 31+ `data_extraction_rules.xml`, IndiOSINT's inbound drop. (None of these three is a TCS catch.)

## Source

Closeout record: `~/workspace/your_files/masterbook-closeout-decisions-2026-12-06.md` (Glenn, 6 Dec 2026).
