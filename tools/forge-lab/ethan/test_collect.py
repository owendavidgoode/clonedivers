"""Local fake installs only. No game, account, audio, launcher or network calls."""
import contextlib
from datetime import datetime, timedelta, timezone
import hashlib
from io import StringIO
import json
import os
from pathlib import Path
import tempfile
import unittest

import collect as C


class CollectionTests(unittest.TestCase):
    def setUp(self):
        self.tmp = self.enterContext(tempfile.TemporaryDirectory())
        self.work = Path(self.tmp).resolve()
        self.enterContext(contextlib.chdir(self.work))
        self.app = self.work / "private-name"
        self.forge = self.work / "test-prefix/pfx/drive_c/HellForge"
        self.run = "f" * 32
        self.record = self.forge / "logs/sessions" / self.run / "result.json"
        elf = b"\x7fELF\x02\x01"+bytes(12)+b">\x00"
        self.sha = hashlib.sha256(elf).hexdigest()
        for name in ("clonedivers", C.BRIDGE):
            self.put(self.app/name, elf)
        self.put(self.app/"forge/companion.json", dict(format=1, gameBuild="25480438", engine="0.1.58",
                 hellforge="0.5.0-beta", control="native-linux", bridgeVersion="2.7.0", modSdk=20, bridgeSha256=self.sha))
        self.put(self.forge/"app/app-build.json", dict(version="0.5.0-beta (1234567)", engine="0.1.58"))
        self.put(self.forge/"hellforge-install.json", dict(schemaVersion=1, buildId="25480438"))
        for name in (*C.HELPERS, "game/bin/helldivers2.exe", "app/catalogue-default/progression-data.json",
                     C.PROFILE+"profile.json", C.PROFILE+"clonedivers-account-import.json"):
            self.put(self.forge/name, b"DO-NOT-COPY")
        self.start = ["--app", str(self.app), "--forge", str(self.forge), "--launcher-sha256", self.sha,
                      "--bridge-sha256", self.sha, "--out", "install.json"]
        self.follow = self.start[:-1]+["run.json", "--baseline", "install.json", "--mode", "empire",
                                      "--tier", "lighter", "--session", self.run, "--owned", "16", "--progression", "sync"]
        for key in C.CHECKS:
            self.follow.extend(["--"+key, "yes"])
        base = self.read(self.start)
        self.now = datetime.now(timezone.utc)
        base["recordedUtc"] = (self.now-timedelta(hours=1)).isoformat()
        C.save(base, Path("install.json"))
        self.good = {key: True for key in C.SESSION}
        self.good.update(status="observed", gameExitCode="0x00000000", runId=self.run,
                         startedUtc=(self.now-timedelta(minutes=15)).isoformat(),
                         completedUtc=self.now.isoformat(), account="DO-NOT-COPY",
                         path=str(self.work), messages=["join code", "credentials"])
        self.put(self.record, self.good)

    def put(self, path, data):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data if isinstance(data, bytes) else json.dumps(data).encode())
        path.chmod(0o700)

    def read(self, argv):
        return C.collect(C.parser().parse_args(argv))

    def test_minimal_result_with_no_identifiers_or_raw_text(self):
        result = self.read(self.follow)
        self.assertTrue(result["checksPassed"])
        self.assertFalse(result["releaseAccepted"])
        self.assertEqual(result["session"]["elapsedMinutes"], 15)
        for value in ("private-name", self.run, "credentials", "join code", "DO-NOT-COPY", "HellForge"):
            self.assertNotIn(value, json.dumps(result))

    def test_missing_flags_and_failed_game_are_not_a_pass(self):
        for key in C.SESSION:
            self.put(self.record, self.good | {key: "true"})
            self.assertFalse(self.read(self.follow)["checksPassed"])
        for override in (dict(status="failed"), dict(gameExitCode="0x00000001"), dict(backendStopped=False)):
            self.put(self.record, self.good | override)
            self.assertFalse(self.read(self.follow)["checksPassed"])

    def test_earlier_incomplete_wrong_or_future_session(self):
        for override in (dict(startedUtc=(self.now-timedelta(hours=2)).isoformat()), dict(runId="b"*32),
                         dict(completedUtc=None), dict(completedUtc=(self.now+timedelta(hours=2)).isoformat())):
            self.put(self.record, self.good | override)
            with self.assertRaises(ValueError):
                self.read(self.follow)

    def test_wrong_install_executable_bridge_and_pending_sync(self):
        self.put(self.forge/C.PROFILE/"clonedivers-account-import.pending.json", b"DO-NOT-COPY")
        self.assertFalse(self.read(self.follow)["checksPassed"])
        self.put(self.app/C.BRIDGE, (self.app/C.BRIDGE).read_bytes()+b"x")
        self.assertFalse(self.read(self.start)["installation"]["candidatePair"])
        self.put(self.forge/"hellforge-install.json", dict(schemaVersion=1, buildId="other"))
        self.assertFalse(self.read(self.start)["installation"]["build"])

    def test_different_bridge_and_matching_companion_are_not_the_same_candidate(self):
        altered = (self.app/C.BRIDGE).read_bytes()+b"new bridge"
        new_sha = hashlib.sha256(altered).hexdigest()
        self.put(self.app/C.BRIDGE, altered)
        companion = self.app/"forge/companion.json"
        self.put(companion, json.loads(companion.read_text()) | dict(bridgeSha256=new_sha))
        wrong = self.read(self.start)
        self.assertFalse(wrong["checksPassed"])
        self.assertIsNone(wrong["bridgeSha256"])
        self.assertTrue(self.read(self.start+["--bridge-sha256", new_sha])["checksPassed"])
        with self.assertRaises(ValueError):
            self.read(self.follow+["--bridge-sha256", new_sha])

    def test_old_baseline_missing_bridge_is_incomplete(self):
        before = Path("install.json")
        baseline = json.loads(before.read_text())
        baseline.pop("bridgeSha256")
        before.write_text(json.dumps(baseline))
        with self.assertRaises(ValueError):
            self.read(self.follow)

    def test_empty_pending_flag_and_unsafe_result_directories(self):
        self.put(self.forge/C.PROFILE/"clonedivers-account-import.pending.json", b"")
        self.assertFalse(self.read(self.start)["checksPassed"])
        for folder in (self.app, self.app/"forge", self.forge, self.forge/C.PROFILE):
            with contextlib.chdir(folder), self.assertRaises(ValueError):
                self.read(self.start)
        if os.name == "posix":
            self.work.chmod(0o750)
            with self.assertRaises(ValueError):
                self.read(self.start)

    def test_empty_or_unverified_profile_never_confirms_progression(self):
        (self.forge/C.PROFILE/"clonedivers-account-import.json").unlink()
        self.assertFalse(self.read(self.follow)["checksPassed"])
        self.assertFalse(self.read(self.follow+["--locked", "no"])["checksPassed"])

    def test_bounded_json_and_duplicate_key(self):
        for value in (b" "*(C.MAX_JSON + 1), b'{"a":1,"a":2}'):
            self.put(self.record, value)
            with self.assertRaises(ValueError):
                self.read(self.follow)

    def test_exclusive_and_local_output(self):
        original = Path("install.json").read_bytes()
        with self.assertRaises(FileExistsError):
            C.save({}, Path("install.json"))
        self.assertEqual(Path("install.json").read_bytes(), original)
        with self.assertRaises(ValueError):
            C.save({}, Path("../secret.json"))
        if os.name == "posix":
            self.assertEqual(Path("install.json").stat().st_mode & 0o777, 0o600)

    def test_no_echo_of_arbitrary_user_input(self):
        with contextlib.redirect_stderr(StringIO()) as err, self.assertRaises(SystemExit):
            C.parser().parse_args(self.start+["--mode", "DO-NOT-COPY"])
        self.assertNotIn("DO-NOT-COPY", err.getvalue())
        with self.assertRaises(ValueError):
            self.read(self.follow+["--session", "../unrelated"])

    @unittest.skipUnless(os.name == "posix", "POSIX file semantics")
    def test_link_and_fifo_blocked(self):
        self.record.unlink()
        self.record.symlink_to(self.app/"clonedivers")
        with self.assertRaises(OSError):
            self.read(self.follow)
        self.record.unlink()
        os.mkfifo(self.record)
        with self.assertRaises(ValueError):
            self.read(self.follow)


if __name__ == "__main__":
    unittest.main()
