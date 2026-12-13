# Android Device Smoke Checklist (WO-042 / WP-08)

The Android APK has no automated instrumentation, so this checked-in checklist is
the manual gate. Run it before attaching an APK to a release and record the result
in `docs/qa/runs/<date>_<sha>.json` (D15 shape) and `docs/device-results.md`.

## Prerequisites

- `adb devices -l` lists the target device (`arm64-v8a`).
- The APK SHA-256 matches the published asset (`v2.6.0`: `1bf32e006a1f...`).

## Install and launch

```powershell
adb -s <serial> install -r app-debug.apk
adb -s <serial> logcat -c
adb -s <serial> shell am start -n com.toxiccreationz.studio/.MainActivity
```

Pass: `Success` install, activity starts.

## Checks

| # | Check | Pass criterion |
| --- | --- | --- |
| 1 | Crash-free launch | no `FATAL EXCEPTION` / `UnsatisfiedLinkError` in logcat |
| 2 | Audio stream | AAudio `requestStart` returns 0, or `OboeAudio: openStreamInternal() OUTPUT` logged |
| 3 | UI renders | screenshot shows the tabbed shell (808 / LAN / DEBUG) |
| 4 | 808 pads | a voice pad triggers audio (audible and/or peak meter moves) |
| 5 | Step row | toggling a step changes that step's state |
| 6 | Play / Stop | sequencer starts and stops without a crash |
| 7 | BPM slider | 60–200 range moves without a crash |
| 8 | Euclid | fill applies without a crash and the step row refreshes |
| 9 | Diagnostics | telemetry shows API / sample rate / frames per burst; engine restart works |
| 10 | LAN tab | non-private host rejected; a valid private host opens the WebView (needs the companion running) |

## Executed runs

- **2026-12-12** — Moto G 2025 (`ZT4222BMWN`) and Blu B160V (`7040016025040287`), APK `1bf32e00…` from `v2.6.0`:
  checks 1, 2, 3 and 9 passed on both; 4–8 verified for startup/no-crash only (no audible audit);
  10 not exercised end to end. Record: `docs/qa/runs/2026-12-12_b08a1dc4d70a82435d92baabe4d313e08b1f51e1.json`.
