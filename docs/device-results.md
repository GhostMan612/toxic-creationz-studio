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
