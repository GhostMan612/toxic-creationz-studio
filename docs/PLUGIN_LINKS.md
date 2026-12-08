# Curated Free & Open-Source VST3 Plugins

Verified 27 Nov 2026. All entries ship VST3 for Windows; install the VST3 DLL into
`C:\Program Files\Common Files\VST3` (or your configured VST3 folder), then use
**Scan VST3** in Toxic Creationz Studio. Links open only on tap, in your own
browser. The app never downloads, runs installers or phones home.
Links only — no plugin binaries are bundled or distributed by TCS.

| Plugin | What It Is | License | Official Link |
| --- | --- | --- | --- |
| Surge XT 1.3.4 | Full hybrid synth, 2,800+ patches | GPL-3.0-only | https://surge-synthesizer.github.io/ |
| Vital | Modern wavetable synth, spectral warping | GPL-3.0-only | https://vital.audio/ |
| Dexed | Yamaha DX7 FM emulation, loads DX7 sysex | GPL-3.0-only | https://asb2m10.github.io/dexed/ |
| OB-Xd | Oberheim-style analog poly synth | GPL-3.0-only | https://www.discodsp.com/obxd/ |
| Helm | Clean poly synth, light on CPU | GPL-3.0-only | https://tytel.org/helm/ |
| Odin 2 | 24-voice wavetable/FM/subtractive | GPL-3.0-only | https://www.thewavewarden.com/odin2 |
| ChowKick | Open-source kick synth (ChowDSP family) | BSD-3-Clause | https://github.com/Chowdhury-DSP/ChowKick |
| TAL-NoiseMaker | Free workhorse synth | Freeware (not open source) | https://tal-software.com/products/tal-noisemaker |

## Adding an entry

Propose it in a PR/branch, get Glenn's approval, then update **both** this table
and the compiled `static const` table in `src/PluginLinksComponent.cpp`. The
repo-root parity test in `mcp/test_mcp_server.py` asserts both contain the exact
same eight official `https://` URLs. Official developer pages only — no scraped
databases, no affiliate links, no re-hosted binaries.
