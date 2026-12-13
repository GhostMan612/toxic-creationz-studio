# Device Results (C-10)

Append-only log of release smoke results run on real hardware. Each row is
one release, one machine, one run of `scripts/test-release-smoke.ps1` against
the published release zip.

**The first entry is DEVICE-SIDE.** It must run on Glenn's Windows machine
against a real release zip — it cannot run on the Linux VM (no Windows
toolchain, no exe). Leave this file empty until that first device run lands;
do not back-fill it from CI logs (CI proves what CI built, not what users
download).

| Date | Version / tag | Head SHA | Machine / OS | Zip SHA-256 (first 12) | Smoke result | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| | | | | | | |

## Android APK device launch smoke (WO-042)

Reusable checklist: [docs/qa/ANDROID_DEVICE_CHECKLIST.md](qa/ANDROID_DEVICE_CHECKLIST.md).
D15 record: [docs/qa/runs/2026-12-12_b08a1dc4d70a82435d92baabe4d313e08b1f51e1.json](qa/runs/2026-12-12_b08a1dc4d70a82435d92baabe4d313e08b1f51e1.json).

Separate from the desktop C-10 log above: the published `v2.6.0`
`app-debug.apk` (not the desktop ZIP) installed over ADB on real hardware
and launched. It verifies install, startup, UI rendering and the Oboe/AAudio
stream opening; it does not measure drum output by ear and does not run
`scripts/test-release-smoke.ps1`.

| Date | Version / asset | Merge SHA | Device | APK SHA-256 (first 12) | Result | Notes |
| --- | --- | --- | --- | --- | --- | --- |
| 2026-12-12 | v2.6.0 `app-debug.apk` | b08a1dc4d70a | Moto G 2025 (`ZT4222BMWN`), Android | 1bf32e006a1f | PASS | `adb install -r` OK; launch OK; no `FATAL EXCEPTION`/`UnsatisfiedLinkError`; AAudio `requestStart` returned 0 and stream reached STARTED; screenshot rendered |
| 2026-12-12 | v2.6.0 `app-debug.apk` | b08a1dc4d70a | Blu B160V (`7040016025040287`), arm64-v8a | 1bf32e006a1f | PASS | `adb install -r` OK; launch OK; no `FATAL EXCEPTION`/`UnsatisfiedLinkError`; `OboeAudio: openStreamInternal() OUTPUT — OboeVersion1.9.3`; screenshot rendered |
