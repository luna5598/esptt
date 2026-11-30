"""Repeated accessory and branch failures on the shared native four-slot bench."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "pc"))
from core import load, snapshot

BOOT = 1
TEMP, RANGE = 1, 2
START_TEMP, START_DISTANCE, RESUME, STOP = 1, 2, 3, 4
OLD_TARGET, WRONG_TIP = 3, 9
CYCLES = 256


class LimbCycles(unittest.TestCase):
    def setUp(self):
        self.core = load()
        self.assertTrue(self.core.bench_init(BOOT))
        self.now = 0
        self.level = 0
        self.tips = [TEMP, TEMP, RANGE, RANGE]
        self.core.bench_attach(3, True)
        self.set_inputs(0)
        self.advance(1500)

    def set_inputs(self, level):
        # A different reading per cycle AND slot exposes frozen or misrouted data.
        self.level = level
        for slot in range(4):
            self.core.bench_distance(slot, 300 + 10 * slot + level)

    def advance(self, ms):
        for _ in range(0, ms, 10):
            self.now += 10
            for slot in range(4):
                self.core.bench_tick(slot, self.now, 2000 + 10 * slot + self.level, 5000)

    def state(self):
        return snapshot(self.core, self.now)

    def check_reading(self, slot, view):
        self.assertTrue(view["fresh"])
        self.assertEqual(view["tip"], self.tips[slot])
        if self.tips[slot] == TEMP:
            self.assertEqual(view["temp_centi"], 2000 + 10 * slot + self.level)
        else:
            self.assertEqual(view["distance_mm"], 300 + 10 * slot + self.level)

    def dispatch(self, action, slot, generation, run):
        return self.core.mo_dispatch(action, BOOT, slot, generation, self.now, run)

    def check_outage(self, target, before):
        # Hold through multiple scan retries. Every healthy slot must publish both
        # sets of new readings while its identity and recovery log stay intact.
        for _ in range(2):
            self.set_inputs(self.level + 1)
            self.advance(1300)
            state = self.state()
            self.assertTrue(state["bus_ready"])
            self.assertFalse(state["bus_fault"])
            self.assertEqual(state["course"]["phase"], "waiting")
            for slot, view in enumerate(state["slots"]):
                if slot == target:
                    self.assertEqual(view["status"], "link_fault")
                    self.assertFalse(view["fresh"])
                    self.assertFalse(view["recovery"]["complete"])
                else:
                    self.check_reading(slot, view)
                    self.assertEqual(view["generation"], before[slot]["generation"])
                    self.assertEqual(view["recovery"], before[slot]["recovery"])

    def first_recovered_sample(self, slot):
        self.core.bench_branch_lines(slot, 0)
        # Inspect every scan so a cached reading or premature completion fails.
        for _ in range(200):
            self.advance(10)
            view = self.state()["slots"][slot]
            recovery = view["recovery"]
            self.assertEqual(recovery["cause"], "link_fault")
            self.assertEqual(recovery["complete"], view["fresh"])
            if view["fresh"]:
                self.check_reading(slot, view)
                self.assertEqual(view["status"], "sample")
                self.assertIsNotNone(recovery["after_reply_ms"])
                self.assertLessEqual(recovery["after_reply_ms"], recovery["elapsed_ms"])
                return view["generation"]
        self.fail("no new sample within 2 s of simulated line release")

    def test_repeated_faults_and_replacements(self):
        for cycle in range(CYCLES):
            slot = cycle % 4
            visit = cycle // 4
            line = 1 + visit % 2  # Each slot sees both SDA and SCL held low.
            with self.subTest(cycle=cycle, slot=slot, line=line):
                state = self.state()
                before = state["slots"]
                original = before[slot]["generation"]
                run = state["course"]["run"]
                self.check_reading(slot, before[slot])
                start = START_TEMP if self.tips[slot] == TEMP else START_DISTANCE
                self.assertEqual(self.dispatch(start, slot, original, run), 0)
                run += 1

                self.core.bench_branch_lines(slot, line)
                self.check_outage(slot, before)
                recovered = self.first_recovered_sample(slot)
                self.assertGreater(recovered, original)
                self.assertEqual(self.dispatch(RESUME, slot, original, run), OLD_TARGET)
                self.assertEqual(self.state()["course"]["phase"], "waiting")
                self.assertEqual(self.dispatch(RESUME, slot, recovered, run), 0)

                self.core.bench_contact(slot, False)
                self.advance(10)
                empty = self.state()["slots"][slot]
                self.assertEqual(empty["status"], "empty")
                self.assertFalse(empty["fresh"])
                self.assertIsNone(empty["recovery"])

                change_type = (visit // 2) % 2 == 1
                if change_type:
                    self.tips[slot] = TEMP if self.tips[slot] == RANGE else RANGE
                self.set_inputs(self.level + 1)
                self.core.bench_attach(slot, self.tips[slot] == RANGE)
                self.advance(1500)
                after = self.state()["slots"]
                for index, view in enumerate(after):
                    self.check_reading(index, view)
                    if index != slot:
                        self.assertEqual(view["generation"], before[index]["generation"])
                current = after[slot]["generation"]
                self.assertGreater(current, recovered)
                self.assertEqual(self.dispatch(RESUME, slot, recovered, run), OLD_TARGET)
                self.assertEqual(self.state()["course"]["phase"], "waiting")
                self.assertEqual(self.dispatch(RESUME, slot, current, run), WRONG_TIP if change_type else 0)
                self.assertEqual(self.dispatch(STOP, slot, current, run), 0)


if __name__ == "__main__":
    unittest.main()
