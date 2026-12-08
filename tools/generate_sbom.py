#!/usr/bin/env python3
"""Generate the TCS software bill of materials (CycloneDX 1.7 JSON).

Batch C audit A-m1 (P-A4): no SBOM existed anywhere; JUCE ships its own
SPDX SBOM upstream (``JUCE.spdx.json`` at the pinned commit) — this script
cites/vendors that inventory rather than re-deriving JUCE's tree by hand.
Tracktion publishes no SBOM, so its rows are inventoried by TCS itself.

Usage (from the repo root; stdlib only, no syft needed)::

    python tools/generate_sbom.py [--version V] [--out sbom.cdx.json]

- ``--version`` defaults to the latest ``v*`` git tag (``v`` stripped),
  falling back to ``2.3.0`` when git has no tag (same fallback as
  ``CMakeLists.txt`` — the tag is the source of truth, W-02).
- The C++/vendored inventory is pinned in this file (Batch C audit §4,
  re-verified against upstream 8 Dec 2026: JUCE pins via the GitHub API,
  SoundTouch 2.1pre from the vendored ``SoundTouch.h`` at the Tracktion pin,
  JUCE-vendored rows from upstream ``JUCE.spdx.json`` at ``d60b7a7``).
- The Python inventory is resolved live from the current environment
  (``importlib.metadata``): the runtime closure of ``mcp`` + ``pydantic``
  from ``mcp/requirements.txt``, skipping ``extra ==`` markers. The
  committed ``sbom.cdx.json`` was generated with the 8 Dec 2026 venv
  resolution (mcp 1.30.0, pydantic 2.14.4); re-run this script to refresh.
  Python licences come from the distribution metadata
  (License-Expression, then classifier, then License field); a package with
  none is recorded WITHOUT a licence assertion, not guessed (A-m2: the
  transitive tree has no ``pip-licenses`` audit yet).
- Output is deterministic: components sorted by bom-ref, serialNumber is a
  UUIDv5 over the canonical component list, no timestamps. Re-running on
  the same environment must produce byte-identical output.

What this SBOM is NOT: a licence election. JUCE/Tracktion are dual-licensed
and the election is undecided pending D7 — see ``docs/LICENSE-ELECTION.md``.
The SBOM is an inventory; it records both horns where they exist.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import subprocess
import sys
import uuid
from importlib.metadata import metadata, version
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

JUCE_PIN = "d60b7a78030661574a615b586d9325ba7a7fa7dd"
JUCE_PIN_SHORT = "d60b7a7"
TRACKTION_PIN = "c6293127cdc0a8488aea2ae0907f4709ee89c228"
TRACKTION_PIN_SHORT = "c629312"

JUCE_SPDX_URL = (
    "https://github.com/juce-framework/JUCE/blob/"
    f"{JUCE_PIN}/JUCE.spdx.json"
)


def _prop(name: str, value: str) -> dict:
    return {"name": name, "value": value}


def _component(name, version, purl, licenses=None, ctype="library",
               description=None, refs=None, props=None):
    comp = {"bom-ref": purl, "type": ctype, "name": name, "purl": purl}
    if version is not None:
        comp["version"] = version
    if description:
        comp["description"] = description
    if licenses:
        comp["licenses"] = [{"expression": e} for e in licenses]
    if refs:
        comp["externalReferences"] = [{"type": t, "url": u} for t, u in refs]
    if props:
        comp["properties"] = [_prop(n, v) for n, v in props]
    return comp


# --- Pinned C++ / vendored inventory (Batch C §4, verified 8 Dec 2026). ---
def pinned_cpp_components():
    juce_spdx = ("https://raw.githubusercontent.com/juce-framework/JUCE/"
                 f"{JUCE_PIN}/JUCE.spdx.json")
    return [
        _component(
            "JUCE", "9.0.5",
            f"pkg:github/juce-framework/JUCE@{JUCE_PIN}",
            licenses=["AGPL-3.0-only OR LicenseRef-JUCE-Commercial"],
            ctype="framework",
            description="JUCE 9.0.5, statically linked into the exe.",
            refs=[("license",
                   f"https://github.com/juce-framework/JUCE/blob/{JUCE_PIN}/LICENSE.md"),
                  ("bom", juce_spdx)],
            props=[("git-commit-sha", JUCE_PIN),
                   ("sbom-source",
                    "Upstream JUCE.spdx.json (SPDX-2.3, 63 packages) cited, "
                    "not re-derived; see the bom external reference."),
                   ("license-election",
                    "Undecided pending D7 — see docs/LICENSE-ELECTION.md.")]),
        _component(
            "Tracktion Engine", TRACKTION_PIN_SHORT,
            f"pkg:github/tracktion/tracktion_engine@{TRACKTION_PIN}",
            licenses=["GPL-3.0-or-later OR LicenseRef-Tracktion-Commercial"],
            ctype="framework",
            description="Tracktion Engine, statically linked into the exe. "
                        "Publishes no SBOM; inventoried by TCS.",
            refs=[("license",
                   f"https://github.com/tracktion/tracktion_engine/blob/"
                   f"{TRACKTION_PIN}/LICENSE.md")],
            props=[("git-commit-sha", TRACKTION_PIN),
                   ("license-election",
                    "Undecided pending D7 — see docs/LICENSE-ELECTION.md.")]),
        _component(
            "SoundTouch", "2.1pre", "pkg:generic/soundtouch@2.1pre",
            licenses=["LGPL-2.1-or-later"],
            description="Vendored inside Tracktion; enabled in both targets "
                        "(TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1). "
                        "Compiled into the shipped exe: INFERRED, not "
                        "confirmed from a build (Batch C A-M3).",
            props=[("vendored-in",
                    f"tracktion_engine@{TRACKTION_PIN_SHORT}"),
                   ("version-source",
                    "SOUNDTOUCH_VERSION in vendored SoundTouch.h "
                    "at the Tracktion pin."),
                   ("compiled-in", "INFERRED — symbol check from a Windows "
                    "build still owed.")]),
        _component(
            "signalsmith-stretch", "vendored",
            "pkg:generic/signalsmith-stretch@vendored",
            licenses=["MIT"],
            description="Vendored inside Tracktion; compiled-in depends on "
                        "the timestretch backend selected.",
            props=[("vendored-in",
                    f"tracktion_engine@{TRACKTION_PIN_SHORT}"),
                   ("version-source",
                    "No version stamp in the vendored tree; LICENSE.txt "
                    "verified MIT at the Tracktion pin.")]),
        # Airwindows: licence deliberately NOT asserted (Batch C A-m5).
        # The vendored tree at the Tracktion pin contains no LICENCE/COPYING
        # file; do not write MIT here from memory.
        _component(
            "airwindows", "vendored", "pkg:generic/airwindows@vendored",
            description="Vendored inside Tracktion; compiled-in status "
                        "unconfirmed.",
            props=[("vendored-in",
                    f"tracktion_engine@{TRACKTION_PIN_SHORT}"),
                   ("license-status",
                    "NOT VERIFIED — do not assert MIT. No licence file in "
                    "the vendored tree at the Tracktion pin.")]),
        _component("Opus", "1.6.1", "pkg:github/xiph/opus@1.6.1",
                   licenses=["BSD-3-Clause"],
                   description="Vendored in JUCE; in the exe via "
                               "juce_audio_formats.",
                   props=[("inventory-source", f"JUCE.spdx.json at {JUCE_PIN_SHORT}")]),
        _component("opusfile", "0.12-59-g6dfd29e",
                   "pkg:github/xiph/opusfile@0.12-59-g6dfd29e",
                   licenses=["BSD-3-Clause"],
                   props=[("inventory-source", f"JUCE.spdx.json at {JUCE_PIN_SHORT}")]),
        _component("libopusenc", "0.3", "pkg:github/xiph/libopusenc@0.3",
                   licenses=["BSD-3-Clause"],
                   props=[("inventory-source", f"JUCE.spdx.json at {JUCE_PIN_SHORT}")]),
        _component("Oboe", "1.10.0", "pkg:github/google/oboe@1.10.0",
                   licenses=["Apache-2.0"],
                   description="Vendored in JUCE; Android leg only.",
                   props=[("inventory-source", f"JUCE.spdx.json at {JUCE_PIN_SHORT}")]),
        _component("VST3 SDK", "3.8.0",
                   "pkg:github/steinbergmedia/vst3sdk@3.8.0",
                   licenses=["MIT"],
                   description="Vendored in JUCE; in the exe (VST3 hosting).",
                   props=[("inventory-source", f"JUCE.spdx.json at {JUCE_PIN_SHORT}")]),
        _component("LV2", "1.18.0", "pkg:github/lv2/lv2@1.18.0",
                   licenses=["ISC"],
                   description="In the JUCE tree; LV2 hosting not enabled — "
                               "present-but-unused.",
                   props=[("inventory-source", f"JUCE.spdx.json at {JUCE_PIN_SHORT}")]),
        _component("lilv", "0.24.12", "pkg:generic/lilv@0.24.12",
                   licenses=["ISC"],
                   description="In the JUCE tree; LV2 hosting not enabled — "
                               "present-but-unused.",
                   props=[("inventory-source", f"JUCE.spdx.json at {JUCE_PIN_SHORT}")]),
        _component("serd", "0.30.10", "pkg:generic/serd@0.30.10",
                   licenses=["ISC"],
                   description="In the JUCE tree; LV2 hosting not enabled — "
                               "present-but-unused.",
                   props=[("inventory-source", f"JUCE.spdx.json at {JUCE_PIN_SHORT}")]),
        _component("sord", "0.16.9", "pkg:generic/sord@0.16.9",
                   licenses=["ISC"],
                   description="In the JUCE tree; LV2 hosting not enabled — "
                               "present-but-unused.",
                   props=[("inventory-source", f"JUCE.spdx.json at {JUCE_PIN_SHORT}")]),
        _component("sratom", "0.6.8", "pkg:generic/sratom@0.6.8",
                   licenses=["ISC"],
                   description="In the JUCE tree; LV2 hosting not enabled — "
                               "present-but-unused.",
                   props=[("inventory-source", f"JUCE.spdx.json at {JUCE_PIN_SHORT}")]),
        _component("ASIO SDK", "2.3", "pkg:generic/asio-sdk@2.3",
                   licenses=["LicenseRef-Steinberg-ASIO OR GPL-3.0-only"],
                   description="In the JUCE tree; INFERRED not compiled "
                               "(no ASIO define in the Windows build) — "
                               "confirm at build.",
                   props=[("inventory-source", f"JUCE.spdx.json at {JUCE_PIN_SHORT}"),
                          ("compiled-in", "INFERRED not compiled.")]),
        _component("AAX SDK", "2.9", "pkg:generic/aax-sdk@2.9",
                   licenses=["LicenseRef-Avid-AAX OR GPL-3.0-only"],
                   description="In the JUCE tree; not built (no plugin-client "
                               "target).",
                   props=[("inventory-source", f"JUCE.spdx.json at {JUCE_PIN_SHORT}")]),
        _component("Box2D", "2.2.1", "pkg:github/erincatto/box2d@2.2.1",
                   licenses=["Zlib"],
                   description="In the JUCE tree; not linked — record as unused.",
                   props=[("inventory-source", f"JUCE.spdx.json at {JUCE_PIN_SHORT}")]),
        _component("AudioUnitSDK", "1.1.0",
                   "pkg:github/apple/AudioUnitSDK@1.1.0",
                   licenses=["Apache-2.0"],
                   description="In the JUCE tree; not linked — record as unused.",
                   props=[("inventory-source", f"JUCE.spdx.json at {JUCE_PIN_SHORT}")]),
        _component("pslextensions", None, "pkg:generic/pslextensions",
                   licenses=["LicenseRef-Public-Domain"],
                   description="In the JUCE tree; not linked — record as unused.",
                   props=[("inventory-source", f"JUCE.spdx.json at {JUCE_PIN_SHORT}"),
                          ("version-source",
                           "Upstream SPDX records NOASSERTION for the version.")]),
    ]


# --- Python inventory: runtime closure of mcp + pydantic, resolved live. ---
def _norm(name):
    return re.sub(r"[-_.]+", "-", name).lower()


def _python_license(dist_name):
    """SPDX id from distribution metadata, or None (never guessed)."""
    m = metadata(dist_name)
    expr = (m.get("License-Expression") or "").strip()
    if expr:
        return expr
    for classifier in (m.get_all("Classifier") or []):
        if classifier.startswith("License :: OSI Approved :: "):
            tail = classifier.split("::")[-1].strip()
            # Only mapped tails become SPDX ids; anything else is
            # NOASSERTION (never emit a non-SPDX string as an expression).
            mapped = {
                "MIT License": "MIT",
                "BSD License": "BSD-3-Clause",
                "Apache Software License": "Apache-2.0",
                "Mozilla Public License 2.0 (MPL 2.0)": "MPL-2.0",
            }.get(tail)
            if mapped:
                return mapped
            return None
    field = (m.get("License") or "").strip()
    if field and "\n" not in field and len(field) <= 40:
        return field
    return None


def python_components():
    seen, queue = {}, ["mcp", "pydantic"]
    missing = []
    while queue:
        name = queue.pop(0)
        key = _norm(name)
        if key in seen:
            continue
        try:
            seen[key] = version(name)
        except Exception:
            seen[key] = None
            missing.append(name)
            continue
        for req in (metadata(name).get_all("Requires-Dist") or []):
            if "extra ==" in req or "extra==" in req:
                continue  # optional extra, not the runtime closure
            dep = re.split(r"[ ;<>(=~!]", req.strip(), 1)[0]
            if dep and _norm(dep) not in seen:
                queue.append(dep)
    components = []
    for key in sorted(seen):
        ver = seen[key]
        if ver is None:
            continue  # platform/optional requirement, not installed here
        dist_name = key
        lic = _python_license(dist_name)
        comp = _component(
            dist_name, ver, f"pkg:pypi/{dist_name}@{ver}",
            licenses=[lic] if lic else None,
            description="Python runtime dependency (installed by the user "
                        "via pip; no wheel is bundled).",
            props=[("inventory-source",
                    "Resolved live from the generating environment via "
                    "importlib.metadata (runtime closure of mcp + pydantic)."),
                   ("direct-dependency",
                    "yes" if dist_name in ("mcp", "pydantic") else "no")])
        if lic is None:
            comp["properties"].append(
                _prop("license-status",
                      "NOASSERTION — no licence in the distribution metadata; "
                      "do not guess (A-m2: no pip-licenses audit yet)."))
        components.append(comp)
    if missing:
        print(f"warning: {len(missing)} optional/platform requirement(s) not "
              f"installed in this environment, omitted: {', '.join(sorted(missing))}",
              file=sys.stderr)
    return components


def tcs_version(fallback="2.3.0"):
    try:
        tag = subprocess.check_output(
            ["git", "describe", "--tags", "--match", "v[0-9]*",
             "--abbrev=0"],
            cwd=ROOT, text=True, stderr=subprocess.DEVNULL).strip()
        if re.fullmatch(r"v\d+\.\d+\.\d+", tag):
            return tag[1:]
    except Exception:
        pass
    return fallback


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", default=None,
                        help="TCS version (default: latest v* git tag)")
    parser.add_argument("--out", default="sbom.cdx.json",
                        help="output path (default: sbom.cdx.json)")
    args = parser.parse_args()

    ver = args.version or tcs_version()
    components = pinned_cpp_components() + python_components()
    components.sort(key=lambda c: c["bom-ref"])
    canonical = json.dumps(components, sort_keys=True, separators=(",", ":"))
    serial = uuid.uuid5(uuid.NAMESPACE_URL,
                        "toxic-creationz-studio-sbom-" + hashlib.sha256(
                            canonical.encode()).hexdigest())
    bom = {
        "bomFormat": "CycloneDX",
        "specVersion": "1.7",
        "serialNumber": f"urn:uuid:{serial}",
        "version": 1,
        "metadata": {
            "tools": [{"vendor": "TCS",
                       "name": "tools/generate_sbom.py",
                       "version": "1.0"}],
            "component": {
                "bom-ref": "pkg:github/GhostMan612/toxic-creationz-studio"
                           f"@{ver}",
                "type": "application",
                "name": "Toxic Creationz Studio",
                "version": ver,
            },
            "properties": [
                {"name": "inventory-source",
                 "value": "Batch C audit §4 (re-verified 8 Dec 2026); "
                          "JUCE rows cite upstream JUCE.spdx.json."},
                {"name": "license-election",
                 "value": "Undecided pending D7 — see docs/LICENSE-ELECTION.md. "
                          "This SBOM is an inventory, not an election."},
            ],
        },
        "components": components,
    }
    out = Path(args.out)
    out.write_text(json.dumps(bom, indent=2) + "\n", encoding="utf-8")
    print(f"wrote {out} ({len(components)} components, TCS {ver})")


if __name__ == "__main__":
    main()
