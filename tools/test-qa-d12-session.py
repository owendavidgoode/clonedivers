"""Synthetic regression cases for qa-d12-session.py. Run directly with Python 3."""
import json
from pathlib import Path
import runpy
import tempfile
import unittest

inspect = runpy.run_path(str(Path(__file__).with_name("qa-d12-session.py")))["inspect"]


class SmokeEvidence(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.chaos = self.root / "mod-clonedivers.chaos-invasions.log"
        self.cleanup = self.root / "mod-local.faster-corpse-cleanup.log"
        self.chaos.write_text(
            "CHAOS_BREACH_CLOSE: issued=55/58 reset=0\n"
            "CHAOS_SPAWN_SUMMARY: window_spawns=106 bots=30 squids=26 bugs=50 mission_spawned=106 "
            "via_transport=30 via_breach=55 via_dropzone_escort=26 via_outpost=0 "
            "via_occluded_defilade=0 visible_bare_ground=0\n"
            "CHAOS_TRACE_SUMMARY: birth=96 suppressed_birth=10\n")
        self.cleanup.write_text("CC_REMOVE_REQUEST: queue_age=20.000 requested=1\n"
                                "Cleanup templates: writes=142 restores=142 conflicts=0\n")
        self.guard = self.root / "mod-clonedivers.clean-exit.log"
        self.guard.write_text(
            "22:41:53.825 clean exit 0.3.8 loaded\n"
            "BIKESHED_POOL_GUARD: installed=1 pins=8 hooks=5 tm_present=1 initial_max_tasks=8192\n"
            "PoseOutput guard installed=1 pins=8 failed=none\n")
        (self.root / "result.json").write_text(json.dumps(dict(
            exitCode=0, gameExitCode="0x00000000", copyExeUnchanged=True,
            installedExeUnchanged=True, copyDllUnchanged=True, installedDllUnchanged=True)))

    def test_capped_trace_and_unconfirmed_dispatches(self):
        result = inspect(self.root)
        self.assertEqual((result["errors"], result["births"]), ([], 106))
        self.assertEqual(sum(result["dispatches"].values()), 111)

    def test_guard_pins_match_the_loaded_version(self):
        current = self.guard.read_text()
        prior_037 = current.replace("0.3.8", "0.3.7")
        self.guard.write_text(prior_037)
        self.assertEqual(inspect(self.root)["errors"], [])
        legacy_base = current.replace("PoseOutput guard installed=1 pins=8 failed=none\n", "")
        prior_036 = legacy_base.replace("0.3.8", "0.3.6")
        self.guard.write_text(prior_036)
        self.assertEqual(inspect(self.root)["errors"], [])
        prior_035 = legacy_base.replace("0.3.8", "0.3.5")
        self.guard.write_text(prior_035)
        self.assertEqual(inspect(self.root)["errors"], [])
        prior_034 = legacy_base.replace("0.3.8", "0.3.4")
        self.guard.write_text(prior_034)
        self.assertEqual(inspect(self.root)["errors"], [])
        previous = legacy_base.replace("0.3.8", "0.3.3").replace("pins=8", "pins=10")
        self.guard.write_text(previous)
        self.assertEqual(inspect(self.root)["errors"], [])
        for invalid in (current.replace("BIKESHED_POOL_GUARD: installed=1 pins=8", "BIKESHED_POOL_GUARD: installed=1 pins=10"),
                        previous.replace("pins=10", "pins=8"),
                        current.replace("hooks=5", "hooks=4"),
                        current.replace("BIKESHED_POOL_GUARD: installed=1", "BIKESHED_POOL_GUARD: installed=0"),
                        current.replace("0.3.8", "unknown"), current + previous):
            with self.subTest(log=invalid):
                self.guard.write_text(invalid)
                self.assertIn("Task pool guard was not fully active", inspect(self.root)["errors"])
        for bad_pose in (legacy_base,
                         current.replace("PoseOutput guard installed=1", "PoseOutput guard installed=0"),
                         current.replace("PoseOutput guard installed=1 pins=8", "PoseOutput guard installed=1 pins=7"),
                         current.replace("failed=none", "failed=PoseOutput"),
                         current + "PoseOutput guard installed=1 pins=8 failed=none\n"):
            with self.subTest(pose_log=bad_pose):
                self.guard.write_text(bad_pose)
                self.assertIn("PoseOutput guard was not active", inspect(self.root)["errors"])

    def test_reserved_cargo_is_not_a_birth(self):
        data = self.chaos.read_text().replace("mission_spawned=106", "mission_spawned=112")
        self.chaos.write_text(data)
        self.assertTrue(inspect(self.root)["errors"])
        active = "CHAOS_WAVE_DISPATCH: mode=transport count=6 queued=6\n"
        self.chaos.write_text(active + data)
        report = inspect(self.root)
        self.assertEqual(report["errors"], [])
        self.assertEqual(report["births"], 106)
        self.assertEqual(report["open_cargo_at_last_summary"], 6)
        self.chaos.write_text(active + "CHAOS_WAVE_COMPLETE: unloaded=6/6\n" + data)
        self.assertTrue(inspect(self.root)["errors"])

    def test_rejects_bad_session(self):
        for path, old, new in (
            (self.chaos, "issued=55/58", "issued=0/58"),
            (self.chaos, "bugs=50", "bugs=0"),
            (self.chaos, "bare_ground=0", "bare_ground=1"),
            (self.chaos, "suppressed_birth=10", "suppressed_birth=11"),
            (self.cleanup, "20.000", "19.999"),
            (self.cleanup, "20.000", "nan"),
            (self.cleanup, "restores=142", "restores=141"),
        ):
            with self.subTest(field=old):
                text = path.read_text()
                path.write_text(text.replace(old, new))
                self.assertTrue(inspect(self.root)["errors"])
                path.write_text(text)

    def test_rejects_incomplete_or_combined_logs(self):
        data = self.chaos.read_text()
        for evidence in ("", data + data):
            self.chaos.write_text(evidence)
            with self.assertRaises(ValueError):
                inspect(self.root)


if __name__ == "__main__":
    unittest.main()
