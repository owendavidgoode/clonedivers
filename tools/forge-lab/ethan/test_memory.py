"""Synthetic tests. Run python3 -B -m unittest -v test_memory in the reader directory."""
from __future__ import annotations

import json
import io
import os
import stat
import sys
import tempfile
import unittest
import warnings
import zipfile
from contextlib import chdir, redirect_stderr, redirect_stdout
from pathlib import Path
from types import SimpleNamespace
from typing import Any
from unittest.mock import patch

import memory

TOKEN = "NEVER_PRINT_OPERATORS_PRIVATE_DATA"
IDLE = "2026-12-12T00:00:00.0000000Z"
END = "2026-12-12T00:02:00.0000001+00:00"
LATER = "2026-12-12T01:07:00.0000001+01:00"


def sample(second: int, segment: int | None, value: int | None = None) -> memory.Object:
    return {
        "CapturedUtc": f"2026-12-12T00:{second//60:02}:{second%60:02}+00:00",
        "GamesObserved": int(segment is not None), "Segment": segment,
        "WorkingSetBytes": value, "AnonymousResidentBytes": None,
        "DrmTotalVramBytes": 100, "DrmResidentVramBytes": 11,
        "DrmTotalGttBytes": 200, "DrmResidentGttBytes": 13,
        "Label": TOKEN, "Pid": 987654321,
    }


def report(at: str, samples: list[memory.Object]) -> memory.Object:
    return {"CapturedAtReportUtc": {
        "CapturedUtc": at,
        "Processes": [{"Name": TOKEN}, {"Name": "helldivers2.exe-helper"}],
        "System": {"AvailableRamObserved": True, "AvailableRamBytes": 0,
                   "SwapObserved": False, "SwapUsedBytes": 99, "LinuxUnattributedBytes": None}},
        "History": {"Format": 1, "SampleCount": len(samples), "Omitted": 0, "Samples": samples}}


def pack(path: str, obj: Any) -> None:
    data = obj if isinstance(obj, bytes) else json.dumps(obj).encode()
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr(TOKEN + ".log", b"not json")
        z.writestr(memory.MEMBER, data)


class ReaderTests(unittest.TestCase):
    def setUp(self) -> None:
        temp = self.enterContext(tempfile.TemporaryDirectory())
        self.enterContext(chdir(temp))
        if sys.platform.startswith("linux"):
            os.chmod(".", 0o700)
        self.idle = report(IDLE, [])
        self.rows = [sample(1, None), sample(16, 7, 10), sample(31, 7, 60),
                     sample(46, 7, 0), sample(61, None)]
        self.ended = report(END, self.rows)
        self.after = report(LATER, self.rows)
        self.out = Path("summary-01.json")
        self.args = ["--idle", TOKEN+".zip", "--ended", "b.zip", "--after", "c.zip",
                     "--out", str(self.out)]
        self.write_reports()

    def write_reports(self) -> None:
        for i, item in zip((1, 3, 5), (self.idle, self.ended, self.after)):
            pack(self.args[i], item)

    def invoke(self, code: int, args: list[str] | None = None) -> memory.Object:
        log = io.StringIO()
        with redirect_stderr(log), redirect_stdout(log):
            result = memory.main(self.args if args is None else args)
        self.assertEqual(result, code)
        self.assertNotIn(TOKEN, log.getvalue())
        self.assertNotIn(str(Path.cwd()), log.getvalue())
        if code == 2:
            return {}
        content = self.out.read_text(encoding="ascii")
        for private in (TOKEN, "987654321", "helldivers2", "2026-12-12", ".zip", "Pid"):
            self.assertNotIn(private, content)
        if sys.platform.startswith("linux"):
            self.assertEqual(stat.S_IMODE(self.out.stat().st_mode), 0o600)
        data = json.loads(content)
        self.assertEqual(data["observationsCoherent"], code == 0)
        self.out.unlink()
        return data

    def test_normal_and_privacy(self) -> None:
        z = self.invoke(0)
        self.assertEqual(z["endedToAfterReportSeconds"], 300)
        self.assertEqual(z["idle"]["systemBytes"]["AvailableRamBytes"], 0)
        self.assertIsNone(z["after"]["systemBytes"]["SwapUsedBytes"])
        self.assertEqual(z["ended"]["lastSampleGames"], 0)
        b = z["ended"]["segments"][0]["bytes"]
        self.assertEqual(b["WorkingSetBytes"], dict(observed=3, first=10, last=0, peak=60, delta=-10))
        self.assertIsNone(b["AnonymousResidentBytes"]["peak"])
        self.assertEqual([b[k]["last"] for k in ("DrmTotalVramBytes", "DrmResidentVramBytes",
                                                "DrmTotalGttBytes", "DrmResidentGttBytes")], [100, 11, 200, 13])

    def test_deltas_preserve_unknowns_and_require_matching_history(self) -> None:
        self.idle["CapturedAtReportUtc"]["System"]["AvailableRamBytes"] = 42
        self.after["CapturedAtReportUtc"]["System"].update(SwapObserved=True, SwapUsedBytes=55)
        self.write_reports()
        delta = self.invoke(0)["afterMinusIdleSystemBytes"]
        self.assertEqual(delta, {"AvailableRamBytes": -42, "SwapUsedBytes": None, "LinuxUnattributedBytes": None})
        self.after["CapturedAtReportUtc"]["CapturedUtc"] = END
        self.write_reports()
        self.assertTrue(all(value is None for value in self.invoke(1)["afterMinusIdleSystemBytes"].values()))

    def test_segment_zero_is_refused(self) -> None:
        self.rows[1]["Segment"] = 0
        self.write_reports()
        self.invoke(2)

    def test_optional_and_forced_last_game(self) -> None:
        self.rows[-1] = sample(61, 7, None)
        self.rows[1]["WorkingSetBytes"] = 2**64-1
        self.write_reports()
        s = self.invoke(0)["ended"]
        self.assertEqual((s["lastSampleGames"], s["gamesAtReport"]), (1, 0))
        value = s["segments"][0]["bytes"]["WorkingSetBytes"]
        self.assertIsNone(value["last"])
        self.assertIsNone(value["delta"])
        self.assertEqual(value["peak"], 2**64-1)

    def test_idle_may_have_prior_history(self) -> None:
        self.idle = report(IDLE, [dict(sample(0, 1, 1000), CapturedUtc="2026-12-11T23:50:00Z")])
        self.write_reports()
        self.assertEqual(self.invoke(0)["ended"]["segments"][0]["bytes"]["WorkingSetBytes"]["peak"], 60)

    def test_timestamp_precision_and_report_order(self) -> None:
        for stamp in ("2026-12-12T00:07:00Z", END, IDLE):
            self.after["CapturedAtReportUtc"]["CapturedUtc"] = stamp
            self.write_reports()
            self.assertFalse(self.invoke(1)["checks"]["fiveMinutesBetweenReports"])
        self.after["CapturedAtReportUtc"]["CapturedUtc"] = LATER
        self.rows[0]["CapturedUtc"] = IDLE
        self.write_reports()
        self.assertFalse(self.invoke(1)["checks"]["newHistory"])

    def test_same_segment_breaks_and_relaunch(self) -> None:
        self.rows[2] = sample(31, None)
        self.rows[3] = sample(46, 8, 999)
        self.write_reports()
        parts = self.invoke(1)["ended"]["segments"]
        self.assertEqual(len(parts), 2)
        self.assertTrue(all(s["bytes"]["WorkingSetBytes"]["delta"] is None for s in parts))
        self.rows[2]["GamesObserved"] = 2
        self.rows[3]["Segment"] = 7
        self.write_reports()
        s = self.invoke(1)["ended"]
        self.assertEqual(s["multipleGameSamples"], 1)
        self.assertFalse(s["segmentsIncreasing"])
        self.assertEqual(len(s["segments"]), 2)

    def test_change_during_single_game(self) -> None:
        self.rows[3]["Segment"] = 8
        self.write_reports()
        z = self.invoke(1)
        self.assertEqual(len(z["ended"]["segments"]), 2)

    def test_gap_and_order(self) -> None:
        self.rows[3] = sample(62, 7)
        self.rows[4] = sample(70, None)
        self.write_reports()
        self.assertFalse(self.invoke(1)["checks"]["noLongGameIntervals"])
        self.rows[3] = sample(20, 7)
        self.write_reports()
        self.assertFalse(self.invoke(1)["checks"]["orderedSamples"])

    def test_history_change_missing_and_empty(self) -> None:
        self.after["History"]["Samples"] = [*self.rows[:-1], sample(62, None)]
        self.write_reports()
        self.assertFalse(self.invoke(1)["checks"]["unchangedHistory"])
        self.ended["History"] = None
        self.after.pop("History")
        self.write_reports()
        self.assertFalse(self.invoke(1)["checks"]["historySupported"])
        self.ended, self.after = report(END, []), report(LATER, [])
        self.write_reports()
        self.assertFalse(self.invoke(1)["checks"]["enoughGameSamples"])

    def test_truncation(self) -> None:
        for r in (self.ended, self.after):
            r["History"].update(SampleCount=12, Omitted=7)
        self.write_reports()
        self.assertEqual(self.invoke(1)["ended"]["omitted"], 7)

    def test_exact_process_count(self) -> None:
        self.after["CapturedAtReportUtc"]["Processes"] += [
            {"Name": "HeLlDiVeRs2.EXE"}, {"Name": "HELLDIVERS2"},
            {"Name": "/bin/helldivers2"}, {"Name": " helldivers2"}]
        self.write_reports()
        self.assertEqual(self.invoke(1)["after"]["gamesAtReport"], 2)

    def test_bad_data(self) -> None:
        for key, value in [("WorkingSetBytes", -1), ("WorkingSetBytes", True),
                           ("WorkingSetBytes", 2**64), ("WorkingSetBytes", 1.0),
                           ("GamesObserved", -1), ("Segment", False),
                           ("CapturedUtc", "2026-12-12T00:00:16"),
                           ("CapturedUtc", "2026-12-12T00:00:16+00:60"),
                           ("CapturedUtc", "2026-02-30T00:00:16Z"),
                           ("CapturedUtc", TOKEN)]:
            with self.subTest(key=key, value=value):
                self.rows[1] = dict(sample(16, 7, 10), **{key: value})
                self.write_reports()
                self.invoke(2)
                self.assertFalse(self.out.exists())
        for item in (report(END, [sample(16, 7)]*513), {"History": None}, b"\xff",
                     b'{"a":0,"a":1}', b"[]", b"not-json"):
            pack("b.zip", item)
            self.invoke(2)

    def test_nonfinite_and_bad_counts(self) -> None:
        for value in ("NaN", "Infinity", "-Infinity", "1e999"):
            wire = json.dumps(self.ended)[:-1] + ',"other":' + value + '}'
            pack("b.zip", wire.encode())
            self.invoke(2)
        self.ended["History"]["SampleCount"] += 1
        self.write_reports()
        self.invoke(2)

    def test_exact_member_and_limit(self) -> None:
        with warnings.catch_warnings():
            warnings.simplefilter("ignore", UserWarning)
            with zipfile.ZipFile("c.zip", "a") as z:
                z.writestr(memory.MEMBER, json.dumps(self.after))
        self.invoke(2)
        with zipfile.ZipFile("c.zip", "w") as z:
            z.writestr("nested/"+memory.MEMBER, json.dumps(self.after))
        self.invoke(2)
        payload = json.dumps(self.after).encode()
        pack("c.zip", payload.ljust(memory.LIMIT))
        self.invoke(2)
        pack("c.zip", payload.ljust(memory.LIMIT-1))
        self.invoke(0)
        Path("c.zip").write_bytes(b"not a ZIP")
        self.invoke(2)

    def test_only_opens_named_member(self) -> None:
        seen: list[str] = []
        original = zipfile.ZipFile.open
        def watch(z: zipfile.ZipFile, member: zipfile.ZipInfo, *a: Any, **kw: Any) -> Any:
            seen.append(member.filename)
            return original(z, member, *a, **kw)
        with patch.object(zipfile.ZipFile, "open", watch):
            self.invoke(0)
        self.assertEqual(seen, [memory.MEMBER]*3)

    def test_no_overwrite_or_untrusted_output(self) -> None:
        self.out.write_text(TOKEN, encoding="ascii")
        self.invoke(2)
        self.assertEqual(self.out.read_text(encoding="ascii"), TOKEN)
        self.out.unlink()
        for bad in ("./a.json", "nested/a.json", r"..\a.json", str(Path.cwd()/"a.json"), "a.txt"):
            self.invoke(2, self.args[:-1]+[bad])
        self.invoke(2, self.args+["--out", TOKEN+".json"])
        self.invoke(2, self.args+["--"+TOKEN])
        self.invoke(2, self.args[:-2])

    def test_linux_output_policy(self) -> None:
        # Exercise both checks even when the host is Windows.
        directory = SimpleNamespace(st_uid=500, st_mode=stat.S_IFDIR | 0o700)
        system = SimpleNamespace(name="posix", stat=lambda _: directory, geteuid=lambda: 500)
        with patch.object(memory, "os", system), patch.object(memory, "sys", SimpleNamespace(platform="linux")):
            memory.check_output("a.json")
            directory.st_uid = 501
            with self.assertRaises(memory.Refused):
                memory.check_output("a.json")
            directory.st_uid = 500
            for mode in (0o777, 0o750, 0o705, 0o1700):
                directory.st_mode = stat.S_IFDIR | mode
                with self.assertRaises(memory.Refused):
                    memory.check_output("a.json")

    def test_output_aliases(self) -> None:
        with patch.object(memory, "os", SimpleNamespace(name="nt")), patch.object(
            memory, "sys", SimpleNamespace(platform="win32")
        ):
            for name in ("con.json", "nul.a.json", "cOm1.json", "LPT2.json"):
                with self.assertRaises(memory.Refused):
                    memory.check_output(name)

    @unittest.skipUnless(sys.platform.startswith("linux"), "Linux directory permissions")
    def test_private_directory(self) -> None:
        os.chmod(".", 0o750)
        self.invoke(2)
        self.assertFalse(self.out.exists())


if __name__ == "__main__":
    unittest.main()
