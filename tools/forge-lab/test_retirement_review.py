"""Synthetic receipts for the offline system-memory readback."""

from datetime import datetime, timezone
import json
from pathlib import Path
import tempfile
import unittest

import retirement_review as r


class Lifetime(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        self.case = self.root / "case"
        self.idle = self.root / "idle"
        self.post = self.case / "post-memory"
        self.post.mkdir(parents=True)
        self.idle.mkdir()
        self.base = 1796859200
        self.info = dict(
            profile=r.PROFILE,
            pid=34,
            created=int((self.base + 11644473600) * 10000000),
            session="demo",
            hellforge_run=str(self.root / "test-run"),
        )
        self.process = dict(
            process=34,
            created=self.info["created"],
            runId="test-run",
            events=[
                dict(event="attached", utc=self.stamp(5)),
                dict(event="code", utc=self.stamp(91), code=0),
                dict(event="terminated", utc=self.stamp(92), code=0),
            ],
        )
        self.earlier = self.rows("idle", -60, 30)
        self.active = self.rows("active", 6, 84)
        self.later = self.rows("post", 92, 300)

    def stamp(self, offset):
        return datetime.fromtimestamp(self.base + offset, timezone.utc).isoformat()

    def rows(self, phase, origin, duration):
        result = []
        for t in range(0, duration + 1, 2):
            row = {k: 1073741824 for k in r.system.PAGE_FIELDS}
            row.update(
                phase=phase,
                t=t,
                utc=self.stamp(origin + t),
                available=60,
                commit=10,
                kernelNonpaged=100,
                kernelPaged=200,
            )
            result.append(row)
        return result

    def doc(self, p, data):
        p.write_text(json.dumps(data), encoding="utf8")
        return r.sha(p)

    def text(self, p, rows):
        p.write_text("".join(json.dumps(row) + "\n" for row in rows), encoding="utf8")
        return r.sha(p)

    def write(self):
        session = self.doc(self.case / "session.json", self.info)
        process = self.doc(self.case / "process.json", self.process)
        first = self.text(self.idle / "samples.jsonl", self.earlier)
        current = self.text(self.post / "samples.jsonl", self.active + self.later)
        x = r.system.summary(self.earlier, "idle")
        y = r.system.summary(self.later, "post")
        self.doc(self.idle / "summary.json", dict(idle=x, qualified=False, samplesSha256=first))
        self.summary = dict(
            session=session,
            processTrace=process,
            handleExited=True,
            qualified=False,
            exitedPid=34,
            post=y,
            comparison=r.system.compare(x, y),
            idleSamples=first,
            samplesSha256=current,
        )
        self.doc(self.post / "summary.json", self.summary)

    def check(self):
        return r.review(self.case, self.idle)

    def test_reference_and_counter_flags(self):
        mib = 2**20
        for row in self.later:
            row.update(kernelNonpaged=512 * mib + 100, commit=513 * mib)
        self.write()
        report = self.check()
        self.assertEqual(report["active"]["count"], 43)
        self.assertEqual(report["session"], "demo")
        self.assertEqual(report["idleToProcessSeconds"], 30)
        self.assertTrue(report["comparison"]["commitOver512MiB"])
        self.assertFalse(report["comparison"]["nonpagedOver512MiB"] or report["qualified"])

    def test_failed_exit_stays_a_failed_exit(self):
        self.process["events"][-1]["code"] = 123
        self.process["events"][-2]["code"] = 123
        self.write()
        self.assertEqual(self.check()["processExit"], 123)
        self.assertFalse(self.check()["qualified"])

    def test_windows_replay(self):
        self.info["hellforge_run"] = r"C:\test\sessions\test-run"
        self.process["events"].insert(1, dict(event="code", utc=self.stamp(6), code=None))
        self.write()
        self.assertEqual(self.check()["processExit"], 0)

    def test_terminal_contradictions(self):
        for code in (True, 123, None, 0.0, "0", 1 << 32):
            self.process["events"][-1]["code"] = code
            self.write()
            with self.subTest(code=code), self.assertRaisesRegex(ValueError, "terminal"):
                self.check()

    def test_reused_lifetime(self):
        self.process["created"] += 10000000
        self.write()
        with self.assertRaisesRegex(ValueError, "lifetime"):
            self.check()

    def test_idle_timing_and_coverage(self):
        for duration, offset in [(28, -70), (30, -20), (60, -400)]:
            self.earlier = self.rows("idle", offset, duration)
            self.write()
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                self.check()

    def test_wall_clock_and_step(self):
        for offset in (1, -2):
            self.later[12]["utc"] = self.stamp(92 + 24 + offset)
            self.write()
            with self.subTest(offset=offset), self.assertRaises(ValueError):
                self.check()

    def test_process_boundaries(self):
        for start, duration in ((20, 70), (6, 76), (6, 86), (6, 88)):
            self.active = self.rows("active", start, duration)
            self.write()
            with self.subTest(start=start, duration=duration), self.assertRaises(ValueError):
                self.check()

    def test_extraneous_phase(self):
        self.active[3]["phase"] = "other"
        self.write()
        with self.assertRaises(ValueError):
            self.check()

    def test_inconsistent_counter(self):
        self.active[13]["commit"] = 2**32
        self.write()
        with self.assertRaises(ValueError):
            self.check()

    def test_receipt_modified(self):
        self.write()
        for k, value in (
            ("session", "foreign"),
            ("processTrace", "unknown"),
            ("idleSamples", "changed"),
            ("samplesSha256", "old"),
            ("handleExited", False),
            ("comparison", {}),
            ("post", {}),
            ("qualified", True),
        ):
            self.doc(self.post / "summary.json", {**self.summary, k: value})
            with self.subTest(field=k), self.assertRaises(ValueError):
                self.check()

    def test_known_observer_must_see_exit(self):
        self.process["events"].insert(1, dict(event="monitor-error", utc=self.stamp(8)))
        self.write()
        with self.assertRaisesRegex(ValueError, "timeline"):
            self.check()


if __name__ == "__main__":
    unittest.main()
