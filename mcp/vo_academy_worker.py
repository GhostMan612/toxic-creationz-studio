from __future__ import annotations

from typing import Any

VO_CAREER_RESOURCES: list[dict[str, str]] = [
    {
        "name": "I Want To Be A Voice Actor",
        "category": "Free Roadmap",
        "url": "https://iwanttobeavoiceactor.com/",
        "summary": "Dee Bradley Baker's comprehensive free guide to vocal craft, home studios, and casting.",
    },
    {
        "name": "Casting Call Club",
        "category": "Indie Auditions",
        "url": "https://www.castingcall.club/",
        "summary": "Audition hub for indie games, web animations, and anime fan-dubs.",
    },
    {
        "name": "ACX (Audiobook Creation Exchange)",
        "category": "Audiobooks",
        "url": "https://www.acx.com/",
        "summary": "Audiobook narration marketplace and official ACX audio submission specs.",
    },
    {
        "name": "GVAA Rate Guide",
        "category": "Industry Rates",
        "url": "https://globalvoiceacademy.com/gvaa-rate-guide-2/",
        "summary": "Standard non-union voiceover rate benchmarks across animation, games, and commercials.",
    },
]

_QUIZ_BANK: list[dict[str, Any]] = [
    {
        "id": "acx_peak",
        "question": "What is the maximum allowed peak level for ACX audiobook submissions?",
        "choices": ["-0.1 dBFS", "-1.0 dBFS", "-3.0 dBFS", "-6.0 dBFS"],
        "answer_index": 2,
        "explanation": "ACX requires peaks at or below -3.0 dBFS, RMS between -23 and -18 dB, and noise floor <= -60 dB.",
    },
    {
        "id": "adr_skill",
        "question": "In anime dubbing (ADR), what is the primary timing constraint when delivering a line?",
        "choices": [
            "Speaking as fast as possible",
            "Matching lip-flap open/close timing while keeping emotional pauses natural",
            "Whispering to protect vocal cords",
            "Recording without headphones",
        ],
        "answer_index": 1,
        "explanation": "ADR requires matching animated mouth flaps accurately while making mid-sentence pauses feel emotionally real.",
    },
    {
        "id": "vocal_rest",
        "question": "Which habit actually strains vocal cords MORE than normal soft speech?",
        "choices": ["Lip trills", "Room-temperature hydration", "Whispering", "Diaphragmatic hiss breathing"],
        "answer_index": 2,
        "explanation": "Whispering squeezes the vocal folds tightly and causes fatigue; gentle normal speech or silence is safer.",
    },
    {
        "id": "five_p",
        "question": "Which five dials make up the 5-P Character Creation System?",
        "choices": [
            "Pitch, Pace, Placement, Posture, Personality",
            "Power, Plosive, Preamp, Pop-filter, Pan",
            "Phase, Peak, Pitch, Pause, Polish",
            "Projection, Presence, Proximity, Pace, Pitch",
        ],
        "answer_index": 0,
        "explanation": "Adjusting Pitch, Pace, Placement, Posture, and Personality creates distinct characters without throat strain.",
    },
]

_EMOTIONAL_SWITCH_DRILLS: list[dict[str, Any]] = [
    {
        "line": "I left the keys on the kitchen table.",
        "emotions": ["terrified", "furious", "trying not to laugh", "calmly threatening", "heartbroken"],
        "target_seconds": 25,
    },
    {
        "line": "You told me the gate would hold until sunrise.",
        "emotions": ["betrayed", "exhausted", "manic villain", "whispering a secret", "heroic resolve"],
        "target_seconds": 30,
    },
]


def get_vo_career_resources() -> list[dict[str, str]]:
    return [dict(item) for item in VO_CAREER_RESOURCES]


def get_vo_quiz(index: int = 0) -> dict[str, Any]:
    item = _QUIZ_BANK[int(index) % len(_QUIZ_BANK)]
    return {
        "id": item["id"],
        "question": item["question"],
        "choices": list(item["choices"]),
        "total_questions": len(_QUIZ_BANK),
    }


def grade_vo_quiz(question_id: str, choice_index: int) -> dict[str, Any]:
    for item in _QUIZ_BANK:
        if item["id"] == question_id:
            correct = int(choice_index) == int(item["answer_index"])
            return {
                "id": question_id,
                "correct": correct,
                "correct_index": item["answer_index"],
                "explanation": item["explanation"],
            }
    return {"id": question_id, "correct": False, "error": "unknown_question_id"}


def get_vo_tryout_drill(drill_index: int = 0) -> dict[str, Any]:
    drill = _EMOTIONAL_SWITCH_DRILLS[int(drill_index) % len(_EMOTIONAL_SWITCH_DRILLS)]
    return {
        "line": drill["line"],
        "emotions": list(drill["emotions"]),
        "target_seconds": drill["target_seconds"],
        "warmup_checklist": [
            "4-2-15s diaphragmatic hiss x3",
            "Lip trill pitch sirens x5",
            "Tongue twister: Red leather, yellow leather x5",
        ],
    }
