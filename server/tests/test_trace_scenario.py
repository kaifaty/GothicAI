import pytest

from gothic_ai.scenarios.common import _trace_evidence_line
from gothic_ai.sightings import Sighting

FARM = "in Lobart's farmyard"
PLACES = {"во дворе фермы Лобарта": FARM}
AT_9_07 = 1440 + 9 * 60 + 7


def arrow_observation() -> Sighting:
    return Sighting(
        "TRACE:wall:new:arrow",
        "Стена",
        AT_9_07,
        AT_9_07,
        list(PLACES),
        trace_kind="arrow",
    )


@pytest.mark.parametrize("hero_rows", [1, 3])
def test_trace_evidence_uses_actual_number_after_hero_and_older_wall_trace(hero_rows):
    hero = [f"- В{i}: today 09:00, just now — {FARM}; unarmored." for i in range(1, hero_rows + 1)]
    old = f"- В{hero_rows + 1}: today 08:03, about an hour ago — stuck arrow: Стена; {FARM}."
    sid = f"В{hero_rows + 2}"
    expected = f"- {sid}: today 09:07, just now — stuck arrow: Стена; {FARM}."
    prompt = "\n".join(
        [
            "What you saw firsthand:",
            "The hero:",
            *hero,
            "Traces you saw:",
            old,
            expected,
        ]
    )

    assert _trace_evidence_line(prompt, arrow_observation(), PLACES.__getitem__) == (sid, expected)


def test_trace_evidence_rejects_time_name_and_place_scattered_across_lines():
    prompt = "\n".join(
        [
            "The hero:",
            f"- В1: today 09:07, just now — {FARM}; unarmored.",
            "Traces you saw:",
            f"- В2: today 08:03, about an hour ago — stuck arrow: Стена; {FARM}.",
            "- В3: today 09:07, just now — stuck arrow: Стена; on Onar's farm.",
            f"- В4: today 09:07, just now — displaced object: Стол; {FARM}.",
        ]
    )

    assert _trace_evidence_line(prompt, arrow_observation(), PLACES.__getitem__) == ("", "")


def test_a_hero_sighting_at_the_same_time_and_place_is_not_trace_evidence():
    prompt = f"The hero:\n- В1: today 09:07, just now — {FARM}; weapon drawn."

    assert _trace_evidence_line(prompt, arrow_observation(), PLACES.__getitem__) == ("", "")


def test_broken_evidence_uses_its_own_line_after_hero_and_older_debris():
    observed = Sighting(
        "TRACE:NEWWORLD:vob:19355:broken",
        "сломанный забор",
        AT_9_07,
        AT_9_07,
        list(PLACES),
        trace_kind="broken",
    )
    expected = f"- В3: today 09:07, just now — сломанный забор; {FARM}; age when seen: 1 min."
    prompt = "\n".join(
        [
            "The hero:",
            f"- В1: today 09:07, just now — {FARM}; weapon drawn.",
            "Traces you saw:",
            f"- В2: today 08:03, about an hour ago — сломанный забор; {FARM}; "
            "age when seen: 2 min.",
            expected,
        ]
    )

    assert _trace_evidence_line(prompt, observed, PLACES.__getitem__) == ("В3", expected)
