"""Plugin-links parity (A-m4): the three plugin tables must agree row-for-row.

The tables live in three places — ``docs/PLUGIN_LINKS.md``, the README.md
Free Plugins table, and the compiled ``src/PluginLinksComponent.cpp``
table — and they have drifted before (Surge XT was "Open source (GPL3)" in
one and plain "Open source" in another, and the labels were loose words
instead of SPDX ids). The URL half of this parity already exists as
``test_wo031_plugin_link_parity`` in ``mcp/test_mcp_server.py``; this file
extends it to licence labels WITHOUT touching that file (a UVR5 Phase A
coordinator owns it). It mirrors the URL extraction so the two tests cannot
disagree about what a URL is.

Licence labels, verified against upstream 8 Dec 2026 (GitHub license API /
LICENSE file at the source repo):
- Surge XT, Vital, Dexed, OB-Xd, Helm, Odin 2: GPL-3.0-only
  (GitHub reports the legacy id "GPL-3.0"; Odin 2's LICENSE header states
  "distributed under the GNU GPLv3 license" — licensee says NOASSERTION
  because of the custom header line, the text itself is unambiguous;
  its bundled Aldrich font is OFL-1.1, not the synth code).
  OB-Xd's table link is the discoDSP distributor page; the source is
  2DaT/Obxd (GPL-3.0).
- ChowKick: BSD-3-Clause.
- TAL-NoiseMaker: Freeware (not open source).
"""

import re
import unittest
from pathlib import Path

_MCP_DIR = Path(__file__).resolve().parent
_ROOT = _MCP_DIR.parent

_LINKS_ONLY = "Links only — no plugin binaries are bundled or distributed by TCS."

_URL_RE = r"https://[a-zA-Z0-9][^\s\"|]*"

# Expected rows in order: (name, licence label, official URL).
EXPECTED = [
    ("Surge XT 1.3.4", "GPL-3.0-only", "https://surge-synthesizer.github.io/"),
    ("Vital", "GPL-3.0-only", "https://vital.audio/"),
    ("Dexed", "GPL-3.0-only", "https://asb2m10.github.io/dexed/"),
    ("OB-Xd", "GPL-3.0-only", "https://www.discodsp.com/obxd/"),
    ("Helm", "GPL-3.0-only", "https://tytel.org/helm/"),
    ("Odin 2", "GPL-3.0-only", "https://www.thewavewarden.com/odin2"),
    ("ChowKick", "BSD-3-Clause", "https://github.com/Chowdhury-DSP/ChowKick"),
    ("TAL-NoiseMaker", "Freeware (not open source)",
     "https://tal-software.com/products/tal-noisemaker"),
]


def _parse_markdown_table(text):
    """Yield (name, licence, url) for each `| Name | desc | License | URL |` row."""
    rows = []
    for line in text.splitlines():
        line = line.strip()
        if not line.startswith("|"):
            continue
        cells = [c.strip() for c in line.strip("|").split("|")]
        if len(cells) != 4 or cells[0] in ("Plugin", "Name"):
            continue
        if set(cells[0]) <= set("- "):
            continue
        rows.append((cells[0], cells[2], cells[3]))
    return rows


def _parse_cpp_table(text):
    """Yield (name, licence, url) for each `{ "Name", "desc", "lic", "url", bool }`."""
    rows = []
    pattern = re.compile(
        r'\{\s*"([^"]+)",\s*"[^"]*",\s*"([^"]+)",\s*"(https://[^"]+)",\s*(true|false)\s*\}')
    for m in pattern.finditer(text):
        rows.append((m.group(1), m.group(2), m.group(3)))
    return rows


class PluginLinksParityTests(unittest.TestCase):
    def test_three_tables_agree_row_for_row(self):
        doc = (_ROOT / "docs" / "PLUGIN_LINKS.md").read_text(encoding="utf-8")
        readme = (_ROOT / "README.md").read_text(encoding="utf-8")
        cpp = (_ROOT / "src" / "PluginLinksComponent.cpp").read_text(encoding="utf-8")
        doc_rows = _parse_markdown_table(doc)
        readme_rows = _parse_markdown_table(readme)
        cpp_rows = _parse_cpp_table(cpp)
        self.assertEqual(len(doc_rows), 8, "PLUGIN_LINKS.md row count")
        self.assertEqual(len(readme_rows), 8, "README.md row count")
        self.assertEqual(len(cpp_rows), 8, "PluginLinksComponent.cpp row count")
        for label, rows in (("PLUGIN_LINKS.md", doc_rows),
                            ("README.md", readme_rows),
                            ("PluginLinksComponent.cpp", cpp_rows)):
            with self.subTest(table=label):
                self.assertEqual(rows, EXPECTED)

    def test_urls_match_existing_parity_shape(self):
        """Same URL extraction as test_wo031: the two tests cannot disagree."""
        doc = (_ROOT / "docs" / "PLUGIN_LINKS.md").read_text(encoding="utf-8")
        cpp = (_ROOT / "src" / "PluginLinksComponent.cpp").read_text(encoding="utf-8")
        doc_urls = {u.rstrip(",") for u in re.findall(_URL_RE, doc)}
        cpp_urls = {u.rstrip(",") for u in re.findall(_URL_RE, cpp)}
        self.assertEqual(len(doc_urls), 8)
        self.assertEqual(doc_urls, cpp_urls)

    def test_links_only_line_present(self):
        # Normalise whitespace: the sentence may wrap across lines in prose.
        def flat(text):
            return re.sub(r"\s+", " ", text)
        doc = flat((_ROOT / "docs" / "PLUGIN_LINKS.md").read_text(encoding="utf-8"))
        readme = flat((_ROOT / "README.md").read_text(encoding="utf-8"))
        cpp = (_ROOT / "src" / "PluginLinksComponent.cpp").read_text(encoding="utf-8")
        self.assertIn(_LINKS_ONLY, doc)
        self.assertIn(_LINKS_ONLY, readme)
        # The compiled table records it as a comment above the entries
        # array (the UI footnote already states no downloads/installers).
        self.assertIn(_LINKS_ONLY, cpp)

    def test_licence_pill_fits_longest_label(self):
        """The UI pill must fit "Freeware (not open source)" (~150 px at 11 pt).

        The old 84 px pill fit "Open source" only; a longer label would
        centre-clip to gibberish. Guards the geometry, not the pixels.
        """
        cpp = (_ROOT / "src" / "PluginLinksComponent.cpp").read_text(encoding="utf-8")
        m = re.search(r"fillRoundedRectangle \(static_cast<float> \(getWidth\(\) - (\d+)\), "
                      r"static_cast<float> \(y \+ 5\),\s*([\d.]+)f, 18\.0f, 4\.0f\)", cpp)
        self.assertIsNotNone(m, "licence pill geometry not found")
        self.assertGreaterEqual(float(m.group(2)), 150.0)


if __name__ == "__main__":
    unittest.main()
