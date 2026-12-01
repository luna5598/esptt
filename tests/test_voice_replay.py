import hashlib
import json
import sys
import tempfile
import unittest
import wave
from dataclasses import asdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from make_voice_replay import CASES, RATE, generate
from score_voice_replay import read_capture, verdict


class ReplayTests(unittest.TestCase):
    def test_audio_pack(self):
        with tempfile.TemporaryDirectory() as folder:
            out = Path(folder)
            generate(out)
            manifest = (out / "manifest.json").read_bytes()
            cases = json.loads(manifest)["cases"]
            packed = (out / "suite.pcm").read_bytes()
            index = (out / "cases.inc").read_text()
            self.assertIn(hashlib.sha256(manifest).hexdigest(), index)
            offset = 0
            for case in cases:
                with wave.open(str(out / "audio" / (case["name"] + ".wav")), "rb") as wav:
                    self.assertEqual((wav.getnchannels(), wav.getsampwidth(), wav.getframerate()),
                                     (1, 2, RATE))
                    self.assertEqual(wav.getnframes(), case["samples"])
                    raw = wav.readframes(wav.getnframes())
                self.assertEqual(any(raw), case["name"] != "silence")
                self.assertEqual(raw, packed[offset:offset + len(raw)])
                self.assertIn(f'"{case["name"]}", {offset}u, {len(raw)}u', index)
                self.assertEqual(hashlib.sha256(raw).hexdigest(), case["pcm_sha256"])
                offset += len(raw)
            self.assertEqual(offset, len(packed))

    def test_capture_integrity(self):
        case = asdict(CASES[0])
        manifest = json.dumps({"cases": [case]}).encode()
        records = ["begin " + hashlib.sha256(manifest).hexdigest(), "case temperature", "wake",
                   "command 1 1 0", "end 2 1 0 1", "complete"]
        def read(items):
            return read_capture(["\x1b[32mI (10) probe: MO_REPLAY " + item + "\x1b[0m" for item in items],
                                manifest)
        self.assertEqual(read(records), [("temperature", [])])
        for bad in (records[:-1], records[1:], records + records, records[:2] + records[3:],
                    [records[0], *records[2:]],
                    ["begin other", *records[1:]], [records[0], "case distance", *records[2:]]):
            with self.assertRaises(ValueError):
                read(bad)

    def test_failures_are_distinguishable(self):
        temp = asdict(CASES[0])
        wake = ("wake",)
        self.assertIn("missed_wake", verdict(temp, [], (0, 0, 0)))
        self.assertIn("missed_command", verdict(temp, [wake, ("timeout",)], (0, 0, 0)))
        self.assertIn("wrong_command", verdict(temp, [wake, ("command", 2, 2, 0)], (1, 2, 1)))
        self.assertIn("wrong_action", verdict(temp, [wake, ("command", 1, 2, 0)], (1, 2, 1)))
        self.assertIn("wrong_course_state", verdict(temp, [wake, ("command", 1, 1, 0)], (1, 2, 1)))
        self.assertIn("action_rejected", verdict(temp, [wake, ("command", 1, 1, 3)], (0, 0, 0)))
        self.assertIn("event_order_or_timeout", verdict(temp, [("command", 1, 1, 0), wake], (1, 0, 1)))
        quiet = asdict(next(c for c in CASES if c.name == "silence"))
        issues = verdict(quiet, [wake, ("command", 1, 1, 0)], (1, 0, 1))
        self.assertIn("false_trigger", issues)
        self.assertIn("false_wake", issues)
        for c in CASES:
            if not c.command:
                events = [wake, ("timeout",)] if c.wake else []
                self.assertEqual(verdict(asdict(c), events, (0, 0, 0)), [])


if __name__ == "__main__":
    unittest.main()
