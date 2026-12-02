import hashlib
import json
import struct
import sys
import tempfile
import unittest
import wave
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from make_voice_replay import pack_recordings
from score_voice_replay import read_capture
from voice_recordings import RATE


class RecordedSuite(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.input = self.root / "original"
        self.input.mkdir()
        self.archive = self.root / "batch.zip"

    def wav(self, name, values, rate=RATE):
        raw = struct.pack(f"<{len(values)}h", *values)
        with wave.open(str(self.input / (name + ".wav")), "wb") as w:
            w.setparams((1, 2, rate, 0, "NONE", "not compressed"))
            w.writeframes(raw)
        return raw

    def test_multiple_takes_repack_and_score(self):
        a = self.wav("temperature__s01", [11, -10] * 800)
        b = self.wav("temperature__s02", [-32768, 32767] * 800)
        pack_recordings(self.archive, self.input)
        with zipfile.ZipFile(self.archive) as z:
            manifest = z.read("manifest.json")
            data = json.loads(manifest)
            self.assertEqual(data["source"], "recordings")
            cases = data["cases"]
            self.assertEqual([c["command"] for c in cases], [1, 1])
            self.assertEqual([c["take"] for c in cases], ["s01", "s02"])
            self.assertEqual(cases[0]["levels"]["warnings"], ["low_speech_level"])
            self.assertEqual(cases[1]["levels"]["full_scale_samples"], 1600)
            self.assertEqual(z.read("suite.pcm"), a + b)
            self.assertEqual(cases[1]["pcm_sha256"], hashlib.sha256(b).hexdigest())
            self.assertIn(f'"temperature__s02", {len(a)}u, {len(b)}u', z.read("cases.inc").decode())
            records = ["begin " + hashlib.sha256(manifest).hexdigest()]
            for case in cases:
                records.extend(["case " + case["name"], "wake", "command 1 1 0", "end 2 1 0 1"])
            records.append("complete")
            self.assertEqual(read_capture(["MO_REPLAY " + r for r in records], manifest),
                             [(c["name"], []) for c in cases])
        (self.input / "temperature__s02.wav").unlink()
        pack_recordings(self.archive, self.input)
        with zipfile.ZipFile(self.archive) as z:
            self.assertNotIn("audio/temperature__s02.wav", z.namelist())
            self.assertEqual(z.read("suite.pcm"), a)

    def test_bad_take_preserves_previous_batch(self):
        self.wav("silence", [0] * 100)
        pack_recordings(self.archive, self.input)
        original = self.archive.read_bytes()
        for name, samples, rate in (("distance", [0]*100, RATE), ("resume", [10]*100, 44100),
                                    ("unknown", [10], RATE), ("expired_window", [10]*100, RATE)):
            with self.subTest(name=name):
                self.wav(name, samples, rate)
                with self.assertRaises(ValueError):
                    pack_recordings(self.archive, self.input)
                self.assertEqual(self.archive.read_bytes(), original)
                (self.input / (name + ".wav")).unlink()

    def test_empty_truncated_and_over_budget(self):
        with self.assertRaises(ValueError):
            pack_recordings(self.archive, self.input)
        self.wav("temperature", [1000] * 100)
        p = self.input / "temperature.wav"
        raw = p.read_bytes()
        for data in (raw[:-3], raw[:40] + struct.pack("<I", 8*1024*1024) + raw[44:]):
            p.write_bytes(data)
            with self.assertRaises(ValueError):
                pack_recordings(self.archive, self.input)
            self.assertFalse(self.archive.exists())


if __name__ == "__main__":
    unittest.main()
