# LAN Web Companion Security Gate (P-08 / PY-O)

**Status: GATE — not a build plan.** The LAN Web Companion (WO-040+ candidate)
is **DO-NOT-BUILD** until Glenn gives an explicit go/no-go. This document is
the gate it must pass first: the companion may not be started until all seven
prerequisites below are PASS. Do not design or build the companion in this PR.

## Why the gate exists

No HTTP surface exists in this repo's Python code today (verified by grep on
main `f60e30e`, 6 Dec 2026): zero hits in `mcp/` for `uvicorn` / `FastAPI` /
`flask` / `http.server` / `BaseHTTPRequestHandler` / `streamable` / `sse` /
`websocket` / `0.0.0.0`. The only HTTP in the Python code is *outbound*:
`urllib.request.urlopen` in `llm_router.py` (`_chat`, `:111-129`) and the
preset URLs (`:18-21`). `mcp.run()` is called with no arguments
(`daw_mcp_server.py:1422`); FastMCP's default transport is stdio (the code
passes no `transport=` argument and nothing in the repo configures an HTTP
transport). The only listener in the system is the C++ socket on
`127.0.0.1:9450` (`src/DawIpcServer.cpp:260`, `src/DawIpcServer.h:38`).

The moment any HTTP listener fronts this bridge on the LAN, every finding in
the Python API audit and Q-01/Q-02/Q-08 becomes remotely reachable, and the
current code has none of the controls the book requires for that step.

## The seven prerequisites

| # | Prerequisite | Status on `f60e30e` | Evidence |
| --- | --- | --- | --- |
| 1 | **Per-launch bearer token + scope (Q-01 + P-01).** The companion must present the Q-01 token; the token must carry the P-01 scope (`read` vs `mutate` vs `destructive`). A LAN listener with no token repeats Q-01 on the network. Exposes: all 75 tools; the destructive set must require the higher scope. | **FAIL** | No token exists anywhere in the bridge (`daw_mcp_server.py` has no auth); P-01 scope plumbing is itself unbuilt. |
| 2 | **Loopback by default, explicit opt-in for LAN (Pack 6 §6.3 bind rule).** Bind `127.0.0.1` unless the user explicitly enables LAN, and then require the per-device bearer token the book prescribes. The DAW socket's `127.0.0.1` bind is the current model — the companion must not silently widen it. | **PARTIAL — loopback half PASS, LAN half FAIL** | Loopback half PASS: the existing socket binds `127.0.0.1` (`src/DawIpcServer.cpp:260`). The opt-in + per-device-token half does not exist: there is no LAN listener and no opt-in flag to gate it. |
| 3 | **Rate limiting with 429 (P-04, Pack 6 §6.3).** Token-bucket per client + per-tool in-flight caps before any heavy tool (render, transcribe, separate, LLM) is reachable over HTTP; the stdio bridge's lack of limits is tolerable locally and indefensible on a LAN. | **FAIL** | No rate limiting anywhere in `mcp/`; no 429 path exists. |
| 4 | **SSRF guard on the LLM router (P-02, Pack 6 §6.2).** `assert_safe_public_url` + per-provider host allowlist must land *before* the companion, because the companion would make `configure_ai_brain(base_url=...)` remotely callable. | **FAIL** | `llm_router.py:99` takes `base_url` from config/preset with no allowlist check; `configure_ai_brain` accepts a caller-supplied `base_url` (`daw_mcp_server.py:1154-1165`). |
| 5 | **Path jail on every file tool (P-03 + Q-02/Q-03).** `resolve_inside` on all import/export/config paths before LAN exposure; the companion must not be the first caller that can reach the export handlers from another machine. | **FAIL** | No `resolve_inside` / path-jail helper exists in `mcp/`; import/export handlers take caller paths today. |
| 6 | **Error-envelope redaction (P-06) + security headers (Pack 6 §6.3).** Fixed error shape with no paths/stack traces, `X-Content-Type-Options: nosniff`, and no server banner — the stdio bridge leaks paths today only to the local client; over HTTP that leak goes to the network. | **FAIL** | Error returns carry paths and library error text to the caller (Python API audit, error-envelope finding); no HTTP server exists to carry headers at all. |
| 7 | **Secrets (Q-08 + P-07).** No plaintext key file and no unpinned adapter may be reachable from the companion's config surface; the companion's own credential (per-device token) must not be stored next to the AI-brain key file. | **FAIL** | `ai_brain_secrets.json` is a plaintext key file by design (`mcp/llm_router.py:46-47` — path under `~/Documents/Toxic Creationz Studio/`); adapter pinning (P-07) is unbuilt. |

**Gate verdict: 0 of 7 PASS (item 2's loopback half is the only PASS, and
only for the existing socket). The companion may not be started.**

## Rules for the future work

- When the companion is scoped (WO-040+), reference this gate from its spec;
  each item is re-checked against the code at that time, not assumed from this
  document.
- The companion must not be the first caller of any tool it exposes: items
  4 and 5 exist precisely because `configure_ai_brain(base_url=...)` and the
  export handlers are reachable by the local bridge today.
- A LAN listener with no token repeats Q-01 on the network. There is no
  "LAN for testing" exception to item 1.
