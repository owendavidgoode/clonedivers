import json
from pathlib import Path
import tempfile
import unittest

from diagnostic_transition import DiagnosticField, await_ship
from operation_receipt import ABANDON, END, OUTCOMES, START


class Transition(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name)/"requests.jsonl"
        self.path.write_bytes(b"")
        self.log(END)
        self.reader = DiagnosticField(self.path)
        self.log(START)

    def log(self, path, **kw):
        with self.path.open("ab") as output:
            entry = dict(path=path, method="POST", status=200, outcome=OUTCOMES[path])
            print_bytes = json.dumps(entry | kw).encode()+b"\n"
            output.write(print_bytes)

    def read(self, lookup):
        return self.reader.inspect(lookup, lambda _: None, RuntimeError)

    def test_natural_end_before_scene_switch(self):
        self.log(END, status=503)
        self.assertEqual(self.read(lambda: "actor"), "actor")
        self.log(END)
        self.log(ABANDON)
        self.assertIsNone(self.read(lambda: self.fail("retired read")))
        self.assertEqual(self.reader.terminal, "ended")

    def test_race_during_observation(self):
        def actor():
            self.log(END)
            raise RuntimeError("session is transitioning")
        self.assertIsNone(self.read(actor))

    def test_response_after_abandon_is_not_a_valid_field_read(self):
        def actor():
            self.log(ABANDON)
            return "stale"
        self.assertIsNone(self.read(actor))
        self.assertEqual(self.reader.terminal, "abandoned")

    def test_errors_cannot_be_silenced_without_corroboration(self):
        for reason in ("session is transitioning", "unexpected"):
            with self.subTest(reason=reason), self.assertRaises(RuntimeError):
                self.read(lambda: (_ for _ in ()).throw(RuntimeError(reason)))

    def test_duplicate_and_drift_are_not_a_return(self):
        self.reader.poll()
        self.log(START)
        with self.assertRaises(ValueError):
            self.read(lambda: None)
        self.path.write_bytes(b"")
        with self.assertRaises(ValueError):
            self.reader.poll()

    def test_incomplete_and_unexpected_lifecycle(self):
        original = self.path.read_bytes()
        self.path.write_bytes(original+b"{")
        with self.assertRaisesRegex(ValueError, "partial"):
            self.read(lambda: self.fail("incomplete"))
        self.path.write_bytes(original)
        self.log(END, outcome="different")
        with self.assertRaisesRegex(ValueError, "unknown"):
            self.read(lambda: self.fail("unexpected"))

    def test_debrief_and_transient_ship(self):
        now = [0.]
        def hold(seconds):
            now[0] += seconds
        states = iter([4, 3, 4, 6, 3, 3, 3])
        await_ship(lambda: next(states), hold, clock=lambda: now[0])
        self.assertEqual(now[0], 3)
        with self.assertRaises(TimeoutError):
            await_ship(lambda: 4, hold, timeout=2, clock=lambda: now[0])


if __name__ == "__main__":
    unittest.main()
