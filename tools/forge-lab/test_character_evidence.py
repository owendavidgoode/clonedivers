import hashlib
import io
import json
import unittest
from unittest.mock import patch
import wave
import zipfile

import character_evidence as c


class CharacterEvidenceTest(unittest.TestCase):
    ARM = b"armed: version=0.2.4 yoda=1 (LEGO torso variants=14/30) salute=0 (57678 B)\n"
    ATTEMPT = b"yoda attempt slot=0 avatar=888 kit=0123ABCD body=1 result=started route=sdk-down\n"

    def test_observation(self):
        self.assertEqual(c.observation(self.ARM)["deathRequestsStarted"], 0)
        result = c.observation(self.ARM.replace(b"14/", b"16/") + self.ATTEMPT +
                               self.ATTEMPT.replace(b"started", b"refused").replace(b"sdk-down", b"local-poll"))
        self.assertEqual(result, dict(eligibleVariants=16, deathRequestsStarted=1,
                                      deathRequestsRefused=1, greetingAttempts=0))

    def test_rejects_conflicting_diagnostics(self):
        for bad in [b"", b"respond_to_emote", self.ARM * 2, self.ARM + b"salute attempt result=started",
                    self.ARM.replace(b"salute=0", b"salute=1"), self.ARM + self.ATTEMPT[:-9],
                    self.ATTEMPT + self.ARM]:
            with self.subTest(case=bad), self.assertRaises(ValueError):
                c.observation(bad)

    def test_enabled_greeting(self):
        """Only the reviewed 0.3.1 Empire registry may arm or request the greeting."""
        arm = self.ARM.replace(b"0.2.4", b"0.3.1").replace(b"14/30", b"14/26").replace(b"salute=0", b"salute=1")
        greeting = b"salute attempt avatars=710,738 result=started\n"
        result = c.observation(arm + greeting + greeting.replace(b"started", b"refused") + self.ATTEMPT,
                               c.GREETING_SOURCE)
        self.assertEqual(result, dict(eligibleVariants=14, deathRequestsStarted=1,
                                      deathRequestsRefused=0, greetingAttempts=2))
        clones = arm.replace(b"14/26", b"12/26").replace(b"salute=1", b"salute=0")
        self.assertEqual(c.observation(clones, c.GREETING_SOURCE)["greetingAttempts"], 0)
        ready = b"eligible local slot=2 avatar=888 network=7 kit=B513FD54 body=1 visual=1\n"
        call = self.ATTEMPT.replace(b"0123ABCD", b"B513FD54")
        torsos = [dict(kit=f"{i:08X}", body=1) for i in range(8, 30)]
        bound = c.bound_observation(arm + ready + greeting + call, c.GREETING_SOURCE, "empire", torsos)
        self.assertEqual((bound["boundAttempts"], bound["greetingAttempts"]), (1, 1))
        for log, source in [(arm, c.SOURCE), (arm.replace(b"0.3.1", b"0.2.5"), c.SOURCE),
                            (clones.replace(b"salute=0", b"salute=1"), c.GREETING_SOURCE),
                            (clones + greeting, c.GREETING_SOURCE), (greeting + arm, c.GREETING_SOURCE),
                            (arm + greeting[:-9], c.GREETING_SOURCE),
                            (arm + b"salute attempt result=started\n", c.GREETING_SOURCE)]:
            with self.subTest(case=log), self.assertRaises(ValueError):
                c.observation(log, source)

    def test_compact_only_and_history(self):
        current = self.ARM.replace(b"0.2.4", b"0.2.5").replace(b"14/30", b"12/26")
        empire = current.replace(b"12/26", b"14/26")
        for kit in (b"B513FD54", b"E9ADD047"):
            call = self.ATTEMPT.replace(b"0123ABCD", kit)
            self.assertEqual(c.observation(empire + call, c.SOURCE)["deathRequestsStarted"], 1)
            self.assertEqual(c.observation(self.ARM + call, c.LEGACY_SOURCE)["eligibleVariants"], 14)
            with self.assertRaises(ValueError):
                c.observation(current + call)
        self.assertEqual(c.observation(current, c.SOURCE)["eligibleVariants"], 12)
        for arm, source in [(self.ARM, c.SOURCE), (current, c.LEGACY_SOURCE),
                            (current.replace(b"/26", b"/30"), c.SOURCE),
                            (current.replace(b"12/", b"16/"), c.SOURCE)]:
            with self.assertRaises(ValueError):
                c.observation(arm, source)

    def test_bound_observation(self):
        arm = self.ARM.replace(b"0.2.4", b"0.2.5").replace(b"/30", b"/26")
        ready = b"eligible local slot=2 avatar=888 network=7 kit=B513FD54 body=1 visual=1\n"
        call = self.ATTEMPT.replace(b"0123ABCD", b"B513FD54")
        torsos = [dict(kit=f"{i:08X}", body=1) for i in range(8, 30)]

        def bound(log, mode="empire"):
            return c.bound_observation(log, c.SOURCE, mode, torsos)

        self.assertEqual(bound(arm + ready + call)["boundAttempts"], 1)
        refused = call.replace(b"started", b"refused")
        self.assertEqual(bound(arm + ready + refused)["deathRequestsRefused"], 1)
        for log in (arm + call, ready + arm + call, arm + ready + refused + call,
                    arm + ready + call + ready + call, arm + ready.replace(b"visual=1", b"visual=5") + call,
                    arm + ready.replace(b"body=1", b"body=0") + call,
                    arm + ready + call.replace(b"avatar=888", b"avatar=887"),
                    arm + ready + call + b"salute attempt", self.ARM + ready + call):
            with self.assertRaises(ValueError):
                bound(log)
        clone = arm.replace(b"14/26", b"12/26") + ready + call
        for mode in ("commandos", "clonedivers"):
            with self.assertRaises(ValueError):
                bound(clone, mode)
            matched = clone.replace(b"B513FD54", b"00000008").replace(b"visual=1", b"visual=8")
            self.assertEqual(bound(matched, mode)["boundAttempts"], 1)

    def test_wave(self):
        stream = io.BytesIO()
        with wave.open(stream, "wb") as wav:
            wav.setparams((1, 2, 24000, 32, "NONE", "NONE"))
            wav.writeframes(b"\x01\x10" * 32)
        data = stream.getvalue()
        sha = hashlib.sha256(data).hexdigest()
        c.verify_wave(data, sha, 24000, 32)
        for sample, rate in [(data, 11025), (data[:-1], 24000)]:
            with self.assertRaises(ValueError):
                c.verify_wave(sample, sha, rate, 32)

    def test_package(self):
        files = dict.fromkeys(c.MEMBERS, b"fixture\n")
        files[c.ORIGIN] = json.dumps(dict(sha256=c.SALUTE, sourceSha256=c.ORIGINAL, runtimeEnabled=False,
                                          startSeconds=40.64, durationSeconds=1.2)).encode()
        pin = hashlib.sha256(b"".join(name.encode() + b"\0" + hashlib.sha256(data).digest()
                                       for name, data in sorted(files.items())
                                       if name.endswith((".h", ".c", ".json")))).hexdigest()

        def read(blob):
            with zipfile.ZipFile(io.BytesIO(), mode="w") as z:
                for name, data in blob.items():
                    z.writestr(name, data)
                return c.verify_package(z)

        def receipt(enabled):
            return json.dumps(dict(sha256=c.SALUTE, sourceSha256=c.ORIGINAL, runtimeEnabled=enabled,
                                   startSeconds=40.64, durationSeconds=1.2)).encode()

        def source_pin(blob):
            return hashlib.sha256(b"".join(name.encode() + b"\0" + hashlib.sha256(data).digest()
                                           for name, data in sorted(blob.items())
                                           if name.endswith((".h", ".c", ".json")))).hexdigest()

        with patch.object(c, "verify_wave") as check, patch.object(c, "SOURCE", pin):
            evidence = read(files)
            self.assertEqual(check.call_count, 2)
            self.assertFalse(evidence["reciprocalSaluteVerified"])
            self.assertFalse(evidence["runtimeGreetingEnabled"])
            self.assertFalse(evidence["livePlaybackVerified"])
            for bad in [files | {c.ORIGIN: b"{}"}, files | {c.CUE.upper(): b"alias"},
                        files | {c.PREFIX + "src/empire_lego_yoda.c": b"changed"},
                        {k: v for k, v in files.items() if k != c.GREETING}]:
                with self.assertRaises(ValueError):
                    read(bad)
            # 0.3.1 ships the pair detector and plays the clip. Its receipt must say so,
            # and a package without the detector must not claim it.
            current = files | {c.DETECTOR: b"fixture\n", c.ORIGIN: receipt(True)}
            stale = current | {c.ORIGIN: receipt(False)}
            claimed = files | {c.ORIGIN: receipt(True)}
            with patch.object(c, "GREETING_SOURCE", source_pin(current)):
                evidence = read(current)
                self.assertTrue(evidence["runtimeGreetingEnabled"])
                self.assertFalse(evidence["reciprocalSaluteVerified"])
                self.assertFalse(evidence["livePlaybackVerified"])
            for bad, name in [(stale, "GREETING_SOURCE"), (claimed, "SOURCE"), (current, "SOURCE")]:
                with self.subTest(case=name), patch.object(c, name, source_pin(bad)), self.assertRaises(ValueError):
                    read(bad)


if __name__ == "__main__":
    unittest.main()
