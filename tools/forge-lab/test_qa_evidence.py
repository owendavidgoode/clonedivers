"""Negative controls for QA comparability, restore, bounded sessions and independent trials."""
from __future__ import annotations

from copy import deepcopy
from datetime import datetime, timezone
import json
from pathlib import Path
import tempfile
import unittest

import qa_attempt as attempts
import qa_cases as cases
import qa_manifest as qa
import qa_restore
import session_report


class Evidence(unittest.TestCase):
    def setUp(self) -> None:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.catalog = qa.read(qa.RESOURCES / "forge-gameplay-build25480438-r22.json")
        self.initial = qa.identity(self.catalog)

    def test_reference_and_future_match_identity(self) -> None:
        self.assertEqual(self.initial["match"], "r22-269a")
        for revision in [22, 23, 440]:
            new = deepcopy(self.catalog)
            new["Id"] = f"build25480438-r{revision}"
            ref = qa.identity(new)
            next(a for a in new["Artifacts"] if "chaos-invasions" in a["Id"])["ContentHash"] = "8"*64
            changed = qa.identity(new)
            self.assertNotEqual(changed["gameplay"], ref["gameplay"])
            if revision < 23:
                self.assertEqual(changed["match"], ref["match"])
            else:
                self.assertNotEqual(changed["match"], ref["match"])
                qa.check_identity(changed, [ref])
            # A forced short-code collision is invalid regardless of the format.
            with self.assertRaisesRegex(ValueError, "match code"):
                qa.check_identity(dict(changed, match=ref["match"]), [ref])
            new["Id"] += "a"
            qa.check_identity(qa.identity(new), [ref])
            cosmetic = deepcopy(new)
            next(a for a in cosmetic["Artifacts"] if "gameplay false" in a["Source"].lower())["ContentHash"] = "9"*64
            self.assertEqual(qa.identity(cosmetic), qa.identity(new))

    def test_disabled_extra_and_out_of_order(self) -> None:
        order = self.catalog["Order"] + [qa.PACKS["commandos"]]
        status = {"mods": [{"id": x, "enabled": True} for x in order]}
        settings = {"order": order, "share": False, "listPublic": False, "disabled": [], "strangers": "off"}
        self.assertEqual(qa.active_order(status, settings, self.catalog, "commandos")[0], order)
        for change in ({"disabled": [order[11]]}, {"order": order[::-1]}, {"share": True}):
            with self.assertRaises(ValueError):
                qa.active_order(status, settings | change, self.catalog, "commandos")
        status["mods"][12]["enabled"] = False
        with self.assertRaises(ValueError):
            qa.active_order(status, settings, self.catalog, "commandos")
        status["mods"].append({"id": "unknown", "enabled": True})
        with self.assertRaises(ValueError):
            qa.active_order(status, settings, self.catalog, "commandos")

    def test_stale_same_version_pack(self) -> None:
        folder, reference, manifest = self.root / "stage", self.root / "trusted", self.root / "pack.json"
        folder.mkdir()
        reference.mkdir()
        qa.save_once(manifest, {"pack": {"version": "test"}})
        blob = folder / "a.patch_0"
        blob.write_bytes(b"abc")
        selection = {"Mode": "empire", "Version": "test", "Texture": "full", "GameBuild": "25480438",
                     "ManifestSha256": qa.sha(manifest), "Options": {"empire": True}, "Files": [
                         {"Name": blob.name, "Size": 3, "Sha256": qa.sha(blob)}]}
        for path in (folder, reference):
            qa.save_once(path / "clonedivers-export.json", {"Selection": selection})
        qa.save_once(folder / "manifest.json", {"Guid": qa.PACKS["empire"][5:]})
        args = (folder, reference, manifest, "empire", "full", "25480438")
        self.assertEqual(qa.pack_files(*args)["version"], "test")
        blob.write_bytes(b"abc"[::-1])
        with self.assertRaisesRegex(ValueError, "damaged"):
            qa.pack_files(*args)
        selection["Files"][0]["Sha256"] = qa.sha(blob)
        (folder / "clonedivers-export.json").write_text(json.dumps({"Selection": selection}))
        with self.assertRaisesRegex(ValueError, "pack file"):
            qa.pack_files(*args)

    def test_policy_and_runtime_drift(self) -> None:
        rules = qa.policy()
        rules["population"]["placementFractionExclusive"] = .051
        path = self.root / "changed.json"
        qa.save_once(path, rules)
        with self.assertRaisesRegex(ValueError, "criteria"):
            qa.policy(path)
        sample = {"format": 1, "criteria": qa.POLICY_HASH, **self.initial, "runtime": {"sdk": 20}}
        with self.assertRaisesRegex(ValueError, "runtime drift"):
            qa.compare(sample, sample | {"runtime": {"sdk": 21}})

    def test_unknown_profile_refused(self) -> None:
        with self.assertRaises(ValueError):
            qa_restore.qa_root(self.root)

    def test_shutdown_even_if_supervisor_reports_success(self) -> None:
        session = self.root / ("1" * 32)
        session.mkdir()
        log = session / "clean-exit.log"
        result = dict(runId=session.name, exitCode=0, gameExitCode="0x00000000", gamePid=17,
                      gameExitedNaturally=True, backendStopped=True, jobEmpty=True,
                      startedUtc="2026-12-12T01:00:00Z", completedUtc="2026-12-12T01:00:20Z")
        qa.save_once(session / "result.json", result)
        self.assertFalse(session_report.shutdown(session)["clean"])
        loaded = ("2026-12-12T00:59:50Z pid=17 TerminateProcess(0)\n"
                  "2026-12-12T01:00:01Z pid=17 loaded v0.3\n"
                  "2026-12-12T01:00:02Z pid=18 TerminateProcess(0)\n"
                  "2026-12-12T01:00:12Z pid=17 quit committed: ok\n")
        log.write_text(loaded)
        self.assertTrue(session_report.shutdown(session)["clean"])
        self.assertEqual(session_report.shutdown(session, log, 0xb7520003)["reason"], "runner-intervention")
        self.assertEqual(session_report.shutdown(session, log, 0xc0000005)["reason"], "fault")
        journal = log.with_suffix(".journal")
        journal.write_text("2026-12-12T01:00:15Z pid=17 guard_intervention=1\n")
        self.assertEqual(session_report.shutdown(session, log, 0)["reason"], "guard-assisted")
        journal.unlink()
        log.write_text(loaded + "2026-12-12T01:00:15Z pid=17 clean exit: TerminateProcess(0)\n")
        self.assertEqual(session_report.shutdown(session)["reason"], "guard-assisted")
        log.write_text(loaded.rstrip())
        self.assertFalse(session_report.shutdown(session)["clean"])
        (session / "modloader.log").write_text("crash: c0000005 on thread 401 at game.dll+1042\n")
        self.assertEqual(session_report.shutdown(session)["reason"], "fault")

    def test_pressure_annotation_requires_its_own_terminal_signal(self) -> None:
        session = self.root / ("c" * 32)
        session.mkdir()
        first = datetime.fromisoformat("2026-12-12T01:00:00Z")
        born = first - datetime(1601, 1, 1, tzinfo=timezone.utc)
        created = (born.days * 86400 + born.seconds) * 10_000_000 + 1
        result = dict(runId=session.name, exitCode=0, gameExitCode="0x00000000", gamePid=17,
                      gameExitedNaturally=True, backendStopped=True, jobEmpty=True,
                      startedUtc=first.isoformat(), completedUtc="2026-12-12T01:00:20Z")
        qa.save_once(session / "result.json", result)
        log = session / "clean-exit.log"
        log.write_text("2026-12-12T01:00:02Z pid=17 loaded v0.3.2\n"
                       "2026-12-12T01:00:12Z pid=17 quit committed: ok\n")
        attached = dict(utc="2026-12-12T01:00:01Z", event="attached", code=None)
        active = dict(utc="2026-12-12T01:00:01.1Z", event="code", code=None)
        alarm = dict(utc="2026-12-12T01:00:15Z", event="pressure cutoff", code="host-commit-reserve")
        observed = dict(utc="2026-12-12T01:00:16Z", event="code", code=0)
        died = dict(utc="2026-12-12T01:00:18Z", event="terminated", code=0)
        events = [attached, active, alarm, observed, died]
        trace = dict(process=17, runId=session.name, created=created, events=events)
        for key in ("host-commit-reserve", "qa-private-limit", "rapid-private-growth"):
            rows = [attached, active, alarm | {"code": key}, observed, died]
            report = attempts.process_shutdown(session, log, result, trace | {"events": rows})
            self.assertFalse(report["clean"])
            self.assertTrue(report["processBound"])
            self.assertEqual(report["processCode"], 0)
            self.assertEqual(report["pressureCutoff"], key)
            self.assertEqual(report["reason"], "pressure-cutoff")
        for bad in (events[:-1], events[:3], [attached, alarm, died],
                    [attached, active, alarm, alarm, died], [attached, active, died, alarm],
                    [attached, active, observed, alarm, died], [attached, active, dict(alarm, code="other"), died],
                    [attached, active, dict(alarm, code=True), died],
                    [attached, active, dict(alarm, utc="2026-12-12T01:00:00Z"), died],
                    [attached, active, dict(alarm, event="monitor-error"), died],
                    [attached, active, dict(alarm, utc="2026-12-12T01:00:22Z"), died],
                    [attached, dict(active, code=0), alarm, died]):
            with self.subTest(rows=bad), self.assertRaises(ValueError):
                attempts.process_exit(result, trace | {"events": bad})
        for missing in ("created", "runId"):
            with self.subTest(key=missing), self.assertRaises(ValueError):
                attempts.process_exit(result, {k:v for k,v in trace.items() if k!=missing})
        (session/"modloader.log").write_text("crash: c0000005 on thread 401 at game.dll+1042\n")
        fault = attempts.process_shutdown(session, log, result, trace)
        self.assertFalse(fault["clean"])
        self.assertTrue(fault["fault"])
        self.assertEqual(fault["reason"], "fault")
        self.assertEqual(fault["pressureCutoff"], "host-commit-reserve")

    def test_bind_terminal_signal(self) -> None:
        result = dict(gamePid=17, startedUtc="2026-12-12T01:00:00Z", completedUtc="2026-12-12T01:00:20Z")
        events = [dict(utc="2026-12-12T01:00:01Z", event="attached", code=None),
                  dict(utc="2026-12-12T01:00:17Z", event="code", code=0),
                  dict(utc="2026-12-12T01:00:18Z", event="terminated", code=0xb7520003)]
        trace = dict(process=17, events=events)
        self.assertEqual(attempts.process_exit(result, trace), 0xb7520003)
        for change in (dict(process=18), dict(events=events[:2]), dict(events=events + [events[-1]]),
                       dict(events=events[:2] + [events[2] | {"code": False}]),
                       dict(events=events[:2] + [events[2] | {"utc": "2026-12-12T01:00:21Z"}])):
            with self.assertRaises(ValueError):
                attempts.process_exit(result, trace | change)

    def test_bound_process_and_guard_flags(self) -> None:
        session = self.root / ("b" * 32)
        session.mkdir()
        log = session / "clean-exit.log"
        journal = log.with_suffix(".journal")
        first = "2026-12-12T01:00:00Z"
        result = dict(runId=session.name, exitCode=0, gameExitCode="0x00000000", gamePid=17,
                      gameExitedNaturally=True, backendStopped=True, jobEmpty=True,
                      startedUtc=first, completedUtc="2026-12-12T01:00:20Z")
        qa.save_once(session / "result.json", result)
        stamp = datetime.fromisoformat(first) - datetime(1601, 1, 1, tzinfo=timezone.utc)
        created = (stamp.days * 86400 + stamp.seconds) * 10_000_000 + 1
        events = [dict(utc="2026-12-12T01:00:01Z", event="attached", code=None),
                  dict(utc="2026-12-12T01:00:17Z", event="code", code=0),
                  dict(utc="2026-12-12T01:00:18Z", event="terminated", code=0)]
        trace = dict(process=17, runId=session.name, created=created, events=events)
        log.write_text("2026-12-12T01:00:02Z pid=17 loaded v0.3.2\n"
                       "2026-12-12T01:00:12Z pid=17 quit committed: ok\n")
        report = attempts.process_shutdown(session, log, result, trace)
        self.assertTrue(report["processBound"] and report["clean"])
        for field in ("runId", "created"):
            old = trace.copy()
            del old[field]
            historical = attempts.process_shutdown(session, log, result, old)
            self.assertFalse(historical["clean"] or historical["processBound"])
            self.assertEqual(historical["processCode"], 0)
        for change in [dict(runId="a"*32), dict(runId=""), dict(created=True),
                       dict(created=created-100), dict(created=created+20_000_000),
                       dict(created=10**27)]:
            with self.assertRaises(ValueError):
                attempts.process_exit(result, trace | change)
        severe = "2026-12-12T01:00:13Z pid=17 passed on: severe fault occurred while gameplay ticks were still active; watchdog cancelled\n"
        journal.write_text(severe.replace("pid=17", "pid=18"))
        self.assertTrue(session_report.shutdown(session, log, 0)["clean"])
        journal.write_text(severe)
        severe_report = session_report.shutdown(session, log, 0)
        self.assertTrue(severe_report["fault"])
        self.assertFalse(severe_report["guardAssistedQuit"])
        journal.write_text("2026-12-12T01:00:13Z pid=17 guard_intervention=1 reason=committed teardown fault\n")
        combined = session_report.shutdown(session, log, 0xb7520003)
        self.assertEqual(combined["reason"], "fault")
        self.assertTrue(combined["fault"] and combined["guardAssistedQuit"] and combined["runnerIntervention"])
        log.unlink()
        self.assertTrue(session_report.shutdown(session, log, 0)["guardAssistedQuit"])
        journal.unlink()
        self.assertEqual(session_report.shutdown(session, log, 0)["reason"], "guard-evidence-missing")

    def test_process_unknown_never_confirms(self) -> None:
        session = self.root / ("2"*32)
        session.mkdir()
        log = session / "clean-exit.log"
        result = dict(runId=session.name, exitCode=0, gameExitCode="0x00000000", gamePid=17,
                      gameExitedNaturally=True, backendStopped=True, jobEmpty=True,
                      startedUtc="2026-12-12T01:00:00Z", completedUtc="2026-12-12T01:00:20Z")
        log.write_text("2026-12-12T01:00:01Z pid=17 loaded v0.3.2\n"
                       "2026-12-12T01:00:12Z pid=17 quit committed: ok\n")
        for change in (dict(gameExitCode=None), dict(exitCode=True), dict(jobEmpty=None),
                       dict(startedUtc="invalid"), dict(jobActiveAtStop=1)):
            (session / "result.json").write_text(json.dumps(result | change))
            report = session_report.shutdown(session, log)
            self.assertFalse(report["clean"] or report["fault"] or report["guardAssistedQuit"])

    def test_retry_does_not_replace_failure_or_cross_build(self) -> None:
        first = {"format": 1, "case": "ship", "attempt": 1, "verdict": "failed", "runId": "1"*32,
                 "artifact": "a"*64, "client": "W", "source": "2"*40, "criteria": qa.POLICY_HASH,
                 **self.initial}
        next_run = first | {"verdict": "observed", "attempt": 2, "runId": "2"*32}
        self.assertEqual(attempts.combine([first, next_run])["failed"], ["1"*32])
        for invalid in ([], [first, first], [first, next_run | {"artifact": "4"*64}]):
            with self.assertRaises(ValueError):
                attempts.combine(invalid)
        dest = self.root / "result.json"
        qa.save_once(dest, first)
        with self.assertRaises(FileExistsError):
            qa.save_once(dest, next_run)
        self.assertEqual(qa.read(dest), first)

    def test_missing_or_truncated_samples(self) -> None:
        path = self.root / "events.jsonl"
        for data in ("", '{"trigger": 1}', '{"trigger":1}\n{"end":'):
            path.write_text(data)
            with self.assertRaises(ValueError):
                attempts.validate_evidence({"attachments": [{"path": path, "kind": "trace", "sha256": qa.sha(path)}]})
        with self.assertRaises(ValueError):
            attempts.validate_evidence({"attachments": []})

    def test_intervals(self) -> None:
        self.assertEqual(cases.qualification(0, 19, 1)["state"], "more-controls")
        self.assertEqual(cases.qualification(0, 20, 1)["state"], "unreproduced")
        self.assertEqual(cases.qualification(1, 20, 1)["state"], "new-amplified-control")
        self.assertEqual(cases.qualification(1, 20, 1, amplified=True)["state"], "inconclusive")
        for k in range(1, 21):
            record = cases.qualification(k, 20, 96)
            p, n = record["lower"], record["statistical"]
            self.assertGreaterEqual(record["required"], 96)
            self.assertLess((1 - p) ** n, .05)
            self.assertGreaterEqual((1 - p) ** (n-1), .05)

    def test_distinct_platform_matrix(self) -> None:
        grid = cases.registry()
        self.assertEqual(grid["departures"], {"Q01": 96, "Q02": 96})
        self.assertEqual(len(grid["cases"]), 266)
        self.assertTrue(all(len(row["slots"]) == 1 and row["slots"][0]["platform"] == "Windows"
                            for row in grid["cases"] if row["status"] != "external"))


if __name__ == "__main__":
    unittest.main()
