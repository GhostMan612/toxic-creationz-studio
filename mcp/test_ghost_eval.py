"""Golden eval for the built-in Ghost knowledge guide (QA-D).

The guide lives in C++ (src/GhostKnowledge.cpp) and is mirrored here in
pure Python so the suite can measure retrieval quality without building
the app. Two gates:

1. Recall@5 >= 0.85 on the positive cases in
   mcp/tests/golden/ghost_queries.jsonl, and every negative case asserts
   no-match (empty top-5, "Boo" fallback text). Deterministic, zero
   network, plain unittest.
2. A drift test parses the C++ section table and asserts the JSONL ID
   universe AND this file's mirror table equal it exactly, so a table edit
   that changes retrieval fails loudly instead of silently shifting the
   goldens.

Mirror fidelity notes (GhostKnowledge.cpp scoreSection / answer /
topSectionIds):
- Tokenise the lowercased question on " ,.?!:;" and drop empty tokens.
- Skip words shorter than 3 characters.
- +3 when the word is a substring of the section keywords (all lowercase);
  +2 when the word is a substring of the section title, case-sensitively
  (the C++ code does NOT lowercase the title, so only lowercase title
  words can match).
- answer() takes the FIRST section with the strictly highest score; a
  best score <= 0 falls back to record-arming with the "Boo" text.
- topSectionIds() stable-sorts by score descending (table order breaks
  ties) and returns only scores > 0, at most 5.

Known scorer weakness, pinned not hidden (ghost_trap_queries.jsonl):
the scorer matches by SUBSTRING, so short query words fire on longer
keywords ("tap" matches "tape", "rec" is a literal step-rec keyword,
"plan" matches the "platform" title word, "key" matches "keyboard").
Those cases are asserted as currently-retrieved traps: if the scorer
is ever fixed to match whole words, these tests fail on purpose and the
trap file must be retired with them. Do NOT "fix" these tests by
editing the goldens to hide the traps.
"""

from __future__ import annotations

import json
import re
import unittest
from pathlib import Path

_MCP_DIR = Path(__file__).resolve().parent
_GOLDEN_DIR = _MCP_DIR / "tests" / "golden"
_CPP = _MCP_DIR.parent / "src" / "GhostKnowledge.cpp"

# Mirror of the knowledgeSections table in src/GhostKnowledge.cpp:
# (section id, title, keywords, answer text). Kept in table order; the
# drift test asserts it equals the C++ table exactly.
SECTIONS: list[tuple[str, str, str, str]] = [
    ("record-arming", "Record your first take",
     "record arm countin take rec track microphone",
     "Arm a track, optionally enable Count-In, press Rec, play, then Stop. "
     "Your take lands as a clip on the armed track."),
    ("piano-roll-step-rec", "Piano roll and Step Rec",
     "piano roll step rec notes midi clip grid keyboard",
     "Open Keys to show the piano roll, select a MIDI clip, click the grid "
     "to add notes, or tap Step Rec to enter notes in time."),
    ("mixer-eq-meters", "Mixer, EQ and meters",
     "mixer fader pan eq meter gain volume balance",
     "Open Mixer, drag the fader for level and the pan knob for placement, "
     "then shape tone with the three-band EQ. Watch the meter."),
    ("rack-patching-hardware", "Rack patching and hardware modules",
     "rack patch cable module 808 sampler tape sidechain cv pin",
     "Open Rack, add a module with +, drag between output and input pins to "
     "patch, and right-click a cable to disconnect it."),
    ("bgm-solver", "BGM solver and song forms",
     "bgm generate beat genre key scale seed song form bars",
     "In the BGM Gen bar choose a genre and key, then scale, bars and a "
     "seed. Hit Randomize for variety and Generate BGM to lay out stems."),
    ("waveform-bounce", "Waveform editor and bounce-to-take",
     "wave edit bounce normalize reverse fade take clip",
     "Select an audio clip, open Wave Edit, pick a range and apply "
     "normalize, reverse or fade. The result is a take; the original stays "
     "intact."),
    ("mixdown-export", "Mixdown export",
     "export wav mixdown master file render loop",
     "Set the export range or use the default edit length, then click "
     "Export WAV. The file is written as 44.1 kHz / 16-bit PCM."),
    ("transcription", "Audio-to-MIDI transcription & clip identification",
     "transcribe pitch midi yin basic note audio identify selected clip generate",
     "Select an audio clip and run Wave-to-MIDI or Match FX. The YIN or "
     "basic-pitch backend writes a MIDI clip you can quantize to a key and "
     "scale."),
    ("voice-acting-booth", "Voice Acting booth & local voice tools",
     "voice vo booth script teleprompter adr punch roll character clone locally",
     "Open VO Booth, load a practice script, arm the vocal track and read "
     "the teleprompter. Use Punch and Roll to replace a take."),
    ("cross-platform", "Cross-platform notes",
     "windows mac ubuntu linux core isolation oboe android vst3 build",
     "tcs_core stays platform-neutral; the desktop UI lives in AIDAW. "
     "Windows uses MSVC, macOS and Ubuntu build tcs_core_isolation, and "
     "Oboe defines apply to the core only."),
    ("game-audio-forge", "Game Audio Forge",
     "game sfx forge godot manifest adaptive stems bark loop",
     "In Game Forge, forge seeded SFX variations, export a seamless loop "
     "or adaptive stems, then export a Godot audio pack with "
     "audio_manifest.json."),
    ("live-soundboard", "Pathfinder God live soundboard",
     "rpg soundboard biome mood pad gm voice encounter dice dragon",
     "In RPG Board pick a biome and mood, tap a pad to fire a procedural "
     "SFX, assign custom WAVs to the six user slots, and swap the GM voice "
     "preset."),
]

_FALLBACK_TEXT = (
    "Boo. I only know the built-in guide. Try asking about recording, the "
    "mixer, rack patching, BGM, voice booth, game audio or the RPG board."
)

_DELIMITERS = re.compile(r"[ ,.?!:;]+")


def _tokenize(question: str) -> list[str]:
    return [t for t in _DELIMITERS.split(question.lower()) if t]


def _score_section(section: tuple[str, str, str, str], question: str) -> int:
    _section_id, title, keywords, _answer = section
    score = 0
    for word in _tokenize(question):
        if len(word) < 3:
            continue
        if word in keywords:
            score += 3
        if word in title:
            score += 2
    return score


def _scores(question: str) -> list[int]:
    return [_score_section(section, question) for section in SECTIONS]


def mirror_top_section_ids(question: str, max_count: int = 5) -> list[str]:
    """Mirror of GhostKnowledge::topSectionIds (stable sort, scores > 0)."""
    scores = _scores(question)
    ranked = sorted(range(len(SECTIONS)), key=lambda i: -scores[i])
    return [SECTIONS[i][0] for i in ranked[:max_count] if scores[i] > 0]


def mirror_answer(question: str) -> tuple[str, str]:
    """Mirror of GhostKnowledge::answer -> (section_id, text)."""
    scores = _scores(question)
    best_score = -1
    best_index = 0
    for i, score in enumerate(scores):
        if score > best_score:
            best_score = score
            best_index = i
    if best_score <= 0:
        return "record-arming", _FALLBACK_TEXT
    return SECTIONS[best_index][0], SECTIONS[best_index][3]


def _load_jsonl(path: Path) -> list[dict]:
    cases = []
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if line:
            cases.append(json.loads(line))
    return cases


def _parse_cpp_table(path: Path) -> list[tuple[str, str, str]]:
    """Parse the knowledgeSections rows: first three quoted fields each."""
    text = path.read_text(encoding="utf-8")
    rows = re.findall(r'\{\s*"([^"]+)",\s*"([^"]+)",\s*"([^"]+)",', text)
    return rows


class GhostEvalTests(unittest.TestCase):
    def test_golden_recall_at_5(self) -> None:
        """Recall@5 >= 0.85 on positives; every positive's expected section
        is also the top-1 hit, and the top-1 answer text contains the
        golden's expected substring."""
        cases = _load_jsonl(_GOLDEN_DIR / "ghost_queries.jsonl")
        positives = [c for c in cases if not c["negative"]]
        self.assertEqual(len(positives), 48, "golden set must hold 48 positives")
        self.assertEqual(
            len([c for c in cases if c["negative"]]), 12,
            "golden set must hold 12 negatives")
        hits = 0
        failures: list[str] = []
        for case in positives:
            top5 = mirror_top_section_ids(case["query"])
            expected = case["expected_ids"][0]
            if expected in top5:
                hits += 1
            else:
                failures.append(f"{case['query']!r}: top-5={top5}")
            with self.subTest(query=case["query"]):
                self.assertEqual(top5[:1], [expected],
                                 f"expected top-1 {expected}, got {top5}")
                section_id, text = mirror_answer(case["query"])
                self.assertEqual(section_id, expected)
                self.assertIn(case["expected_text_contains"], text)
        recall = hits / len(positives)
        self.assertGreaterEqual(
            recall, 0.85, f"Recall@5 {recall:.3f} below 0.85: {failures}")

    def test_golden_negatives_assert_no_match(self) -> None:
        """Every negative case retrieves nothing and gets the Boo text."""
        cases = _load_jsonl(_GOLDEN_DIR / "ghost_queries.jsonl")
        negatives = [c for c in cases if c["negative"]]
        for case in negatives:
            with self.subTest(query=case["query"]):
                self.assertEqual(mirror_top_section_ids(case["query"]), [])
                section_id, text = mirror_answer(case["query"])
                self.assertEqual(section_id, "record-arming")
                self.assertTrue(text.startswith("Boo"))

    def test_golden_ids_cover_every_section(self) -> None:
        """Each of the 12 sections has exactly 4 positive golden cases."""
        cases = _load_jsonl(_GOLDEN_DIR / "ghost_queries.jsonl")
        from collections import Counter
        counts = Counter(
            c["expected_ids"][0] for c in cases if not c["negative"])
        self.assertEqual(
            dict(counts),
            {section_id: 4 for section_id, _, _, _ in SECTIONS})

    def test_drift_cpp_table_matches_mirror_and_goldens(self) -> None:
        """The C++ table is the source of truth: the mirror and the JSONL
        ID universe must equal it exactly."""
        cpp_rows = _parse_cpp_table(_CPP)
        self.assertEqual(len(cpp_rows), 12, "C++ table must hold 12 sections")
        mirror_rows = [(s, t, k) for s, t, k, _ in SECTIONS]
        self.assertEqual(mirror_rows, cpp_rows,
                         "mirror table drifted from src/GhostKnowledge.cpp")
        cases = _load_jsonl(_GOLDEN_DIR / "ghost_queries.jsonl")
        golden_ids = {c["expected_ids"][0] for c in cases if not c["negative"]}
        cpp_ids = {row[0] for row in cpp_rows}
        self.assertEqual(golden_ids, cpp_ids,
                         "golden ID universe drifted from the C++ table")

    def test_substring_traps_are_known_scorer_weaknesses(self) -> None:
        """PINNED KNOWN FAILURES (see module docstring): the substring
        scorer currently retrieves these trap sections. If the scorer is
        fixed to match whole words, delete this test WITH the trap file —
        do not edit the trap queries to hide them."""
        traps = _load_jsonl(_GOLDEN_DIR / "ghost_trap_queries.jsonl")
        self.assertEqual(len(traps), 5)
        for trap in traps:
            with self.subTest(query=trap["query"]):
                top5 = mirror_top_section_ids(trap["query"])
                self.assertIn(
                    trap["trap_section"], top5,
                    f"trap no longer fires for {trap['query']!r}: {top5} — "
                    "the scorer may have been fixed; retire this test and "
                    "ghost_trap_queries.jsonl together")


if __name__ == "__main__":
    unittest.main()
