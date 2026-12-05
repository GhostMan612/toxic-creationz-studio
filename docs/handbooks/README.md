# Python API Complete 10-Pack Masterbook (Dec 2026)

Reference set handed over by Glenn, 4 Dec 2026. Keep in repo so any agent working the DAW can read the same source.

- `python_api_complete_masterbook_0_i0le.pdf` — Python API Complete 10-Pack Masterbook, all 10 packs, 24 pp (Routes, Pydantic v2 & Async; Auth, Databases, Streaming & Background Jobs; Testing, uv/ruff, MCP Tools & Production Pitfalls; SSE Streaming, Backpressure, Heartbeats & WebSockets; Advanced Asyncio: TaskGroups, Semaphores & Offloading; Production Security: JWT, RBAC, Rate Limits & SSRF Defense; Background Jobs, Idempotency, Webhooks & Queues; Resilient httpx, Retries, Circuit Breakers & Ollama Bridges; Observability, structlog, Alembic & SHA-Pinned CI/CD; Architecture Gallery & Master Index). This is the 10-pack EXPANSION of the original 4-pack (Packs 1–3 reproduced verbatim; Packs 4–9 new; Pack 10 revised — all 4 blueprints rewritten).

Fit here: Pack 6 (DAW bridge + LAN exposure), Pack 8 (DAW bridge httpx), Pack 10 (blueprint D FastMCP half), Pack 3 §3.4 (the template describes THIS server — see below).

CORRECTION — READ FIRST: FastMCP IS real in Glenn's repos — HERE. TCS mcp/daw_mcp_server.py (on main, merge commit c14e19b, PR #27) is a genuine FastMCP server (FastMCP("Toxic Creationz Studio Co-Producer")). The MCP book's "both of Glenn's MCP servers are hand-rolled stdlib" covered vault + overlay only and missed the third surface. Pack 3 §3.4's template describes the TCS server; Pack 8 §3's "Stdlib vs FastMCP" row is the map: vault = stdlib single-shot JSON-RPC POST on --http --port 8790, TCS DAW = FastMCP over stdio, overlay = stdlib NDJSON-RPC.

Working notes (tuned to this repo): `~/workspace/research_notes/python-api-master-handbook-notes.md` (477 → 1,523 lines) on Phoenix's side.
