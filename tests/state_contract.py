"""Check the same /api/state sample over desktop HTTP and firmware loopback HTTP."""
import json
import re
import sys
from pathlib import Path


def check(state, *, agent_enabled, microphone, range_recovery=None):
    assert re.fullmatch(r"[0-9a-f]{16}", state["boot"])
    assert state["bus_ready"] is True and state["bus_fault"] is False
    assert state["agent_enabled"] is agent_enabled
    assert state["startup"] == {"limb_bus": {"stage": "ready", "error": 0},
                                "microphone": {"stage": microphone, "error": 0}}
    slots = state["slots"]
    assert [s["name"] for s in slots] == ["左手", "右手", "左脚", "右脚"]
    for slot in slots:
        assert type(slot["generation"]) is int and slot["generation"] >= 0
        assert type(slot["present"]) is bool and type(slot["fresh"]) is bool
        assert isinstance(slot["status"], str) and type(slot["tip"]) is int
    temp, distance, empty = slots[0], slots[2], slots[3]
    assert temp["recovery"] is None and empty["recovery"] is None
    assert distance["recovery"] == range_recovery
    assert temp["fresh"] and temp["tip"] == 1 and temp["distance_mm"] is None
    assert type(temp["temp_centi"]) is int and 2000 <= temp["temp_centi"] <= 2400
    assert type(temp["humidity_centi"]) is int and 4000 <= temp["humidity_centi"] <= 5500
    assert distance["fresh"] and distance["tip"] == 2 and distance["distance_mm"] == 300
    assert type(distance["distance_mm"]) is int
    assert distance["temp_centi"] is None and distance["humidity_centi"] is None
    assert not empty["present"] and not empty["fresh"] and empty["status"] == "empty"
    assert empty["temp_centi"] is empty["humidity_centi"] is empty["distance_mm"] is None
    course = state["course"]
    assert course["phase"] == "idle" and course["goal"] == 10 and course["samples"] == []
    assert course["timer_paused"] is False
    for field in ("run", "tip", "slot", "elapsed_ms", "events"):
        assert type(course[field]) is int and course[field] == 0


if __name__ == "__main__":
    log = Path(sys.argv[1]).read_text(encoding="utf-8", errors="replace")
    rows = re.findall(r"MOBAN_STATE_JSON (\{[^\r\n]+\})", log)
    assert len(rows) == 1, "Missing or repeated firmware HTTP snapshot"
    check(json.loads(rows[0]), agent_enabled=True, microphone="disabled", range_recovery={
        "cause": "bus_unavailable", "complete": True, "elapsed_ms": 982, "after_reply_ms": 80,
    })
