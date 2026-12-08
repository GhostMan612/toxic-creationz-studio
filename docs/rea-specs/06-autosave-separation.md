# REA Spec 06 — Autosave separation

**Status:** spec only — clean-room behavioral spec distilled from REA
pass 2 §2.1/§2.2/§2.4/§2.8 and §4 pattern 4. No code copied, no build
started. **TCS has no license** — this spec adds no external code and
names no license for TCS.

**Sources:** REA pass 2 report
(`docs/state/rea/rea-report-pass2-2026-12-07.md`), §2.1 (LMMS), §2.2
(Ardour), §2.4 (Hydrogen), §2.8 (Zrythm), §4 pattern 4. TCS paths
verified live against main `b2ecea0c` during this distill (see TCS
mapping).

## Purpose

State the autosave rule TCS already implements (T-02) as a
conformance spec against four independent implementations, and record
the gaps between TCS's current shape and the upstream consensus: the
recovery file must never be the live file, the write must be atomic,
and autosave must only fire when it is safe to do so.

## Upstream evidence

All cites are paraphrase with file:line references. No upstream
source text is reproduced in this spec.

### LMMS — single-generation backup, 2-minute default

- `LMMS/lmms` @ `dc2b71ed` (GPL-2.0, ideas-only).
  `DataFile::writeFile()` (`src/core/DataFile.cpp:315,346-347,433-438`)
  writes via `QSaveFile` to `<file>.new`, then rotates the current
  file to `<file>.bak`. One `.bak`, overwritten each save —
  single-generation, not versioned (pass-1 correction, confirmed by
  whole-tree read).
- Autosave default 2 min (`include/MainWindow.h:95-96`).

### Ardour — `.pending` + atomic rename, 120 s, versioned migration

- `Ardour/ardour` @ `a505d842` (GPL-2.0-or-later, ideas-only).
  Autosave default = 120 s
  (`libs/ardour/ardour/rc_configuration_vars.inc.h:214`) — the same
  2 min as LMMS.
- Autosave writes a `.pending` file plus an atomic temp+rename — the
  live session file is never written directly by autosave.
- Snapshot migration = versioned backup: an older session is copied
  one time to `backup/<snapshot>-<oldversion>.ardour`, and the GUI is
  notified only on a major/hecta change
  (`libs/ardour/session_state.cc:1280-1330`);
  `CURRENT_SESSION_FILE_VERSION = 7004` (`libs/ardour/wscript:10`).
- Three-way quit-guard dialog
  (`gtk2_ardour/ardour_ui_session.cc:1201-1260`).

### Hydrogen — hidden sibling file, deleted on clean start

- `hydrogen-music/hydrogen` @ `857cab6` (GPL-2.0-or-later,
  ideas-only). Autosave = a hidden sibling file
  `.<name>.autosave.h2song`, deleted on clean start; project-backed
  songs get none (`Filesystem.cpp:1439-1499`;
  `MainForm.cpp:676-693,748-765`).

### Zrythm — autosave compiled out, but the checklist survives

- `Zrythm/zrythm` @ `9997895e` (AGPL-3.0-or-later, ideas-only).
  `ProjectSaver::autosave_cb()` body is entirely inside `#if 0`
  (`project_saver.cpp:208-305`, returns 0); backup-dir code likewise
  (`:127-157`). Zrythm currently ships no working autosave —
  cautionary data point, not a pattern to copy.
- The disabled design is still the best "when is it safe to autosave"
  checklist seen anywhere in either pass: skip while rolling/count-in,
  while master peak ≥ 0.0001, mid-action, if no new action, if any
  modal window is open.

## Exact TCS mapping

TCS already implements the recovery-file pattern as T-02. All paths
below were verified live against main `b2ecea0c` during this distill
(raw file reads at that SHA):

| Spec element | TCS location | Notes |
|---|---|---|
| Recovery file + sidecar | `src/MainComponent.h:191-200` | T-02 comment: a recovery file lives in `Projects/.autosave/<stem>_<parent-hash>.recovery.tracktionedit` with a one-line sidecar (`<stem>_<parent-hash>.recovery.txt`) holding the session file it was taken from, so a recovery can be offered for any session and different folders never share one recovery file. |
| Autosave interval | `src/MainComponent.h:199` | `static constexpr int autosaveIntervalSeconds = 60`. Upstream consensus is 120 s (LMMS + Ardour both) — the 60 s value is TCS's existing choice; changing it is Glenn's call (see below). |
| Autosave clock + recovery offer | `src/MainComponent.cpp:1365-1369` | The autosave clock starts now, not at epoch — an uninitialised `lastAutosaveAt` would fire an autosave on the first timer tick — and a recovery from a previous run is offered once the UI exists (`maybeOfferAutosaveRecovery()`). |
| Autosave file | `src/MainComponent.cpp:2068` | `getProjectsDir().getChildFile("autosave_session.tracktionedit")`. |
| Discard path | `src/MainComponent.cpp:2334-2337` | Discarding throws the unsaved work away — its autosave is deleted for the current edit file (`deleteAutosaveFor(currentEditFile)`). |
| Quit guard | `src/Main.cpp:7335-7342` | `systemRequestedQuit()` routes an OS-level quit through the same shared quit guard instead of a bare `quit()` (T-02 fix: an OS-level quit used to bypass the unsaved-changes guard entirely). |

## Acceptance criteria

1. Autosave never writes the live session file. Every autosave write
   goes to the `.recovery.tracktionedit` file in `Projects/.autosave/`
   (with its one-line sidecar), and only an explicit user save touches
   the live file.
2. The recovery write is atomic: write to a temp file, then rename
   into place. A crash mid-write leaves either the old recovery or
   the new one, never a half-file.
3. A recovery is offered exactly once, after the UI exists, and only
   for the session named in the sidecar. A stale recovery from a
   different folder is never offered for the current session.
4. Discarding unsaved work deletes that session's autosave
   (`deleteAutosaveFor`), so no stale recovery is offered later.
5. Autosave fires only when it is safe, per Zrythm's checklist as
   adapted to TCS: not while rendering/exporting, not mid-action
   (edit epoch moving), not while a modal dialog is open, and not if
   nothing changed since the last autosave.
6. An OS-level quit (`systemRequestedQuit`) always routes through
   the shared quit guard — never a bare quit that bypasses it.
7. The autosave clock starts at session open, not at epoch — no
   autosave fires on the first timer tick.

## Verification commands

```sh
# Autosave + recovery paths exist on main and match the spec
gh api "repos/GhostMan612/toxic-creationz-studio/git/trees/b2ecea0c?recursive=1" \
  --jq '.tree[].path' | grep -E "^(src/MainComponent\.(cpp|h)|src/Main\.cpp)$"

# Recovery-file + sidecar shape in the header (T-02 comment)
gh api "repos/GhostMan612/toxic-creationz-studio/contents/src/MainComponent.h?ref=b2ecea0c" \
  --jq '.content' | base64 -d | grep -n "recovery\|autosaveIntervalSeconds"

# Python suite still green after any MCP-side change (baseline 173 OK
# on the #62 tree; re-verify the count on main first)
python -B -m unittest discover -s mcp -p "test_*.py"
```

The C++ autosave behavior (timer firing, recovery offer, quit
guard) has no VM-runnable verification — Windows runtime runs are
laptop-gated. The acceptance criteria above are testable on the
laptop by: opening a session, waiting past the interval, killing the
app, relaunching, and confirming the recovery offer appears once for
the right session; and by discarding and confirming no stale offer.

## Decisions still Glenn's

- **Autosave interval** — TCS uses 60 s today; LMMS and Ardour both
  use 120 s. The spec proposes 120 s as the upstream-consensus
  default but does NOT change the value: keeping 60 s or moving to
  120 s is Glenn's call.
- **Recovery-file naming** — the `<stem>_<parent-hash>` shape is
  TCS's existing T-02 design; any rename is Glenn's call.
- **Project-backed songs** — Hydrogen gives project-backed songs no
  autosave; TCS's current behavior is not asserted here. Whether
  project-backed sessions get autosave is Glenn's call.
- **TCS's own license** — untouched by this spec; no external code is
  added and no license is named.
- **WO-040+ pick and D7** — untouched by this spec.
