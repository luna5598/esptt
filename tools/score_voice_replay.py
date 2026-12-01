"""Score an S31 replay serial capture against the manifest shipped with its probe."""
import argparse
import hashlib
import json
import re
from pathlib import Path

PHASE = {"idle": 0, "running": 1, "waiting": 2, "stopped": 4}
ANSI = re.compile(r"\x1b\[[0-9;]*m")


def read_capture(lines, manifest_bytes):
    digest = hashlib.sha256(manifest_bytes).hexdigest()
    cases = json.loads(manifest_bytes)["cases"]
    results = []
    started = complete = False
    events = None
    for line in lines:
        _, marker, record = ANSI.sub("", line).partition("MO_REPLAY ")
        if not marker:
            continue
        fields = record.split()
        if fields == ["begin", digest] and not started:
            started = True
        elif not started or complete or not fields:
            raise ValueError("missing, repeated or mismatched replay session")
        elif fields[0] == "case" and events is None and len(results) < len(cases):
            if fields != ["case", cases[len(results)]["name"]]:
                raise ValueError("case name/order mismatch")
            events = []
        elif events is not None and (fields == ["wake"] or fields == ["timeout"]):
            events.append(tuple(fields))
        elif events is not None and fields[0] == "command" and len(fields) == 4:
            events.append(("command", *(int(x) for x in fields[1:])))
        elif events is not None and fields[0] == "end" and len(fields) == 5:
            if int(fields[1]) != len(events):
                raise ValueError("serial capture lost or duplicated a recognition event")
            results.append((events, tuple(map(int, fields[2:]))))
            events = None
        elif fields == ["complete"] and events is None and len(results) == len(cases):
            complete = True
        else:
            raise ValueError(f"unexpected or incomplete replay record: {record.strip()}")
    if not complete:
        raise ValueError("incomplete replay capture")
    return [(case["name"], verdict(case, events, state))
            for case, (events, state) in zip(cases, results)]


def verdict(case, events, state):
    issues = []
    sequence = [e[0] for e in events]
    wakes = sequence.count("wake")
    if wakes < int(case["wake"]):
        issues.append("missed_wake")
    if wakes > int(case["wake"]):
        issues.append("false_wake")
    commands = [e for e in events if e[0] == "command"]
    expected = case["command"]
    if expected and not commands:
        issues.append("missed_command")
    if len(commands) > int(bool(expected)):
        issues.append("false_trigger")
    if expected and any(e[1] != expected for e in commands):
        issues.append("wrong_command")
    if any(e[3] != 0 for e in commands):
        issues.append("action_rejected")
    if any(e[3] == 0 and (not expected or e[2] != expected) for e in commands):
        issues.append("wrong_action")
    wanted = (["wake"] if case["wake"] else []) + (
        ["command"] if expected else ["timeout"] if case["wake"] else [])
    if not issues and sequence != wanted:
        issues.append("event_order_or_timeout")
    target = case["slot"] if case["slot"] is not None else 0
    run = int(case["initial"] != "idle" or bool(expected))
    if state != (PHASE[case["phase"]], target, run):
        issues.append("wrong_course_state")
    return issues


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("serial_log", type=Path)
    args = parser.parse_args()
    try:
        results = read_capture(args.serial_log.read_text(errors="replace").splitlines(),
                               args.manifest.read_bytes())
    except (OSError, ValueError) as exc:
        parser.exit(2, f"Invalid capture: {exc}\n")
    for name, issues in results:
        print(f"{name}: {', '.join(issues) if issues else 'PASS'}")
    passed = sum(not issues for _, issues in results)
    print(f"{passed}/{len(results)} cases passed")
    raise SystemExit(int(passed != len(results)))
