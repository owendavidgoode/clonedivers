#!/usr/bin/env python3
"""Offline Wave 1 controls. Never create a game session, GUI, audio device or desktop input."""
from __future__ import annotations

from contextlib import contextmanager
import io
from pathlib import Path
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch
import wave

import numpy as np
from PIL import Image

import live_v255_deep_qa as qa

LEFT, RIGHT = (.1, .1, .35, .35), (.6, .1, .85, .35)
LOW, SKY = (.1, .6, .4, .8), (.6, .6, .9, .8)
PATRIOT = "79e4b3d2da5e45e3"
EMANCIPATOR = "c2d449ecf7facab1"
HUD_LOG = "titanfall-walker-hud v0.1.12: installed camera & telemetry pipeline\n"


def sample(n, resource=PATRIOT, handle=42):
    return (f"ECP_CAMERA AT-TE convergence walker=0x{handle:08X} nodes=198 weapons=2 "
            f"resource=0x{resource.upper()} frame={n}\n")


def journal():
    return """CHAOS_LANDING: native_faction=0 difficulty=12
CHAOS_D12_RATIO_TARGET: known=25,4,6
CHAOS_WAVE_DISPATCH: mode=transport count=1
CHAOS_LEDGER: start=0 count=2 dropped=0 rows=T,100,3,0,16,aabb,7,1,1|B,2400,3,0,12,cd86,1,0,0|
CHAOS_TRACE_BIRTH: entity=12 resource=cd86
CHAOS_WAVE_DISPATCH: mode=transport count=1
CHAOS_LEDGER: start=2 count=2 dropped=0 rows=T,81000,3,0,17,aabb,9,1,1|B,83100,3,0,14,db34,2,1,0|
CHAOS_TRACE_BIRTH: entity=14 resource=db34
CHAOS_SPAWN_SUMMARY: bots=2 squids=0 bugs=0 via_transport=2
CHAOS_TRACE_SUMMARY: birth=2 suppressed_birth=0
CHAOS_LEDGER_TOTAL: reason=reset seen=4 sent=4 queued=0 dropped=0 highwater=4 births=2,0,0 null_returns=0,0,0 alias=1 near=1 unlocated=0 unrelated_or_late=0
"""


class VisualTests(unittest.TestCase):
    def test_kit_both_parts_and_threshold(self):
        frame = Image.new("RGB", (100, 100), (28,)*3)
        self.assertAlmostEqual(qa.armory_light(frame, LEFT, RIGHT)["torso"]["mean"], 28, places=4)
        for box in [(10, 10, 35, 35), (60, 10, 85, 35)]:
            bad = frame.copy()
            bad.paste((27,)*3, box)
            with self.assertRaises(qa.Blocked):
                qa.armory_light(bad, LEFT, RIGHT)

    def test_backlight_and_highlight_do_not_hide_silhouette(self):
        frame = Image.new("RGB", (100, 100), "white")
        frame.paste((5,)*3, (10, 10, 31, 35))
        self.assertGreater(qa.luma(qa.roi(frame, LEFT)).mean(), 28)
        with self.assertRaises(qa.Blocked):
            qa.armory_light(frame, LEFT, RIGHT)

    def test_invalid_boxes(self):
        for box in ((0, 0, 0, 0), (-1, .1, .5, .5), (0, 0, 1, 1.1), (.3, .3, .31, .31)):
            with self.assertRaises(qa.Blocked):
                qa.roi(Image.new("RGB", (100, 100)), box)

    def test_two_different_hulls_and_background(self):
        frame = Image.new("RGB", (100, 100), (15,)*3)
        frame.paste((25,)*3, (10, 10, 35, 35))
        frame.paste((35,)*3, (60, 10, 85, 35))
        boxes = {"venator": (LEFT, LOW), "lucrehulk": (RIGHT, SKY)}
        self.assertEqual(set(qa.sky_light(frame, "clones", boxes)), set(boxes))
        self.assertIn("isd", qa.sky_light(frame, "empire", {"isd": (LEFT, LOW)}))
        for value in [5, 18]:
            bad = frame.copy()
            bad.paste((value,)*3, (10, 10, 35, 35))
            with self.assertRaises(qa.Blocked):
                qa.sky_light(bad, "clones", boxes)
        for wrong in ({"venator": (LEFT, LOW)}, dict(boxes, lucrehulk=(LEFT, SKY)),
                      dict(boxes, venator=(LEFT, RIGHT))):
            with self.assertRaises(qa.Blocked):
                qa.sky_light(frame, "clones", wrong)

    def test_green_bolts_not_blue_or_white(self):
        for color in ((90, 110, 250), (255, 255, 255)):
            with self.assertRaises(qa.Blocked):
                qa.emerald(Image.new("RGB", (100, 100), color), LOW)
        image = Image.new("RGB", (100, 100))
        image.paste((10, 220, 85), (17, 61, 38, 64))
        self.assertGreater(qa.emerald(image, LOW), 25)

    def test_wall_prefix_and_blue(self):
        panel = np.tile([40., 110., 200.], (18, 18, 1))
        qa.bridge_text("clones", "REPUBLIC FLEET\nCOMMAND", "RSD Endurance", panel)
        qa.bridge_text("empire", "IMPERIAL FLEET COMMAND", "ISD Executor", panel)
        for text, prefix, pixels in (("SUPER EARTH", "ISD", panel), ("Democracy", "ISD", panel),
                                     ("", "SES", panel), ("", "ISD", panel*0)):
            with self.assertRaises(qa.Blocked):
                qa.bridge_text("empire", "Imperial Fleet Command " + text, prefix, pixels)

    def test_permits(self):
        label = "AT-ST Assault Walker"
        qa.permit_text("AT ST\nAssault Walker", label)
        for text in (label + " [VaNiLLa: stuff]", label + "\n(Replaces EXO-49)", "AT-ST Scout Walker", ""):
            with self.assertRaises(qa.Blocked):
                qa.permit_text(text, label)

    def test_difficulty_strict(self):
        qa.difficulty(12, "L12 ULTRA-KILL")
        qa.difficulty(12, "12 Super Helldive")
        for level, text in ((1, "L12 ULTRAKILL"), (12, "SUPER HELLDIVE"), (12, "D1 L12 ULTRAKILL"),
                            (12, "ELIMINATE DEVASTATOR"), (12, "L12 ULTRAKILL ELIMINATE DEVASTATOR")):
            with self.assertRaises(qa.Blocked):
                qa.difficulty(level, text)


class NativeTests(unittest.TestCase):
    def test_utf16_and_partial_logs(self):
        for enc in ("utf-8-sig", "utf-16", "utf-16-le", "utf-16-be"):
            text = journal()
            self.assertEqual(qa.decode_log(text.encode(enc)), text)
            self.assertEqual(qa.decode_log((text+"tail").encode(enc), final=False), text)
        for raw in [b"x\x01\n", b"alpha\0 beta\n", b"incomplete", b""]:
            with self.assertRaises(qa.Blocked):
                qa.decode_log(raw)

    def test_both_mounted_variants(self):
        for resource in (PATRIOT, EMANCIPATOR, "058e6dc1d55c0720"):
            before = "ECP_CAMERA profile_change from=none to=walker bypass_reason=active\n" + sample(21, resource)
            after = sample(44, resource)
            receipt = qa.mounted(before, after, HUD_LOG, resource, True)
            self.assertEqual(receipt["frames"], [21, 44])

    def test_foot_stale_wrong_subject_or_camera(self):
        cases = [
            ("", "", HUD_LOG, True), (sample(3), "", HUD_LOG, True), (sample(3), sample(4), HUD_LOG, False),
            (sample(3), sample(3), HUD_LOG, True), (sample(3), sample(5, handle=91), HUD_LOG, True),
            (sample(3), sample(4, EMANCIPATOR), HUD_LOG, True), (sample(1), sample(2), "", True),
            (sample(3), "ECP_CAMERA profile_change from=walker to=none\n"+sample(4), HUD_LOG, True),
            (sample(3), sample(5), HUD_LOG + "TFH_HUD dual_view_toggle mode=1p_canopy", True),
            (sample(3).replace("198", "106"), sample(4), HUD_LOG, True),
            (sample(3), sample(4).replace("weapons=2", "weapons=1"), HUD_LOG, True),
            (sample(3), sample(5)+"ECP_WATCHDOG FAIL-CLOSED", HUD_LOG, True)]
        for before, after, hud, interact in cases:
            before = "ECP_CAMERA profile_change from=none to=walker bypass_reason=active\n" + before
            with self.subTest(before=before, after=after), self.assertRaises(qa.Blocked):
                qa.mounted(before, after, hud, PATRIOT, interact)
        with self.assertRaises(qa.Blocked):
            qa.mounted(sample(2), sample(3), HUD_LOG, PATRIOT, True)

    def test_populated_transports(self):
        result = qa.dropships(journal(), 12, 0xcd86)
        self.assertEqual(result["berserkers"], [12])
        self.assertEqual(result["carriers"], [16, 17])

    def test_ledger_negative_controls(self):
        for old, new in [("mode=transport", "mode=breach"), ("dropped=0", "dropped=1"),
                         ("reason=reset", "reason=pending"), ("start=2", "start=3"), ("D12_RATIO", "D1_RATIO"),
                         ("faction=0", "faction=2"), ("0,14,db34", "0,12,db34"),
                         ("B,83100", "Q,83100"), ("2,1,0|", "2,3,0|"), ("bots=2", "bots=1"),
                         ("1,0,0|", "1,0,0"), ("difficulty=12", "difficulty=1"), ("17,aabb", "16,aabb"),
                         ("81000", "810"), ("T,100", "L,100"), ("T,81000", "T,31001"),
                         ("suppressed_birth=0", "suppressed_birth=7")]:
            with self.subTest(old=old, new=new), self.assertRaises(qa.Blocked):
                qa.dropships(journal().replace(old, new), 12, 0xcd86)
        with self.assertRaises(qa.Blocked):
            qa.dropships(journal(), 12, 0xdead)
        with self.assertRaises(qa.Blocked):
            qa.dropships(journal(), 1, 0xcd86)
        with self.assertRaises(qa.Blocked):
            qa.dropships(journal()*2, 12, 0xcd86)

    def test_combat_credit(self):
        records = [dict(startNs=i*2_000_000_000, endNs=(i+1)*2_000_000_000, target=13+i%3, alive=True, action="fire")
                   for i in range(1, 241)]
        self.assertEqual(qa.combat_seconds(records), 480.)
        for invalid in [records[1:], records*2, records[:-1] + [dict(records[-1], alive=False)],
                        [dict(item, target=1) for item in records], [dict(item, action="strafe") for item in records],
                        records[:-1] + [dict(records[-1], target=0)], [dict(records[0], endNs=600_000_000_000)]]:
            with self.assertRaises(qa.Blocked):
                qa.combat_seconds(invalid)

    def test_clean_exit_guard(self):
        text = ("SceneGraph guard installed=1 pins=19 failed=none\nRenderWait guard installed=1 pins=18 failed=none\n"
                "BIKESHED_POOL_GUARD: installed=1 pins=8 hooks=5 tm_present=1\n"
                "SCENEGRAPH_BOUNDS_GUARD: total=1 parent=0xFFFF action=detach")
        qa.clean_trace({qa.CLEAN: text})
        for reason in ["0x5b3345", "exe+0x615714", "exe+005B3345", "guard_intervention=1",
                       "MAIN_THREAD_STALL_SAMPLE", "0xc0000005", "UNHANDLED EXCEPTION"]:
            with self.assertRaises(qa.Blocked):
                qa.clean_trace({qa.CLEAN: text, "modloader": reason})
        with self.assertRaises(qa.Blocked):
            qa.clean_trace({qa.CLEAN: text.replace("pins=19", "pins=18")})


class SpeechTests(unittest.TestCase):
    def segments(self):
        return [dict(start=i*4., end=i*4.+1, text=f"Command signal {i}") for i in range(15)]

    def test_vanilla_across_segment_boundary(self):
        for phrase in ["SuPeR—EARTH", "FREEDOM!", "Managed Democracy", "hell-divers",
                       "Bot outpost destroyed.", "fires of their forges", "Helldiver's"]:
            values = self.segments()
            first, _, tail = phrase.partition(" ")
            values += [dict(start=71., end=72., text=first), dict(start=72.5, end=74., text=tail)]
            # Check ship speech too, outside the combat histogram.
            report = qa.speech_report(values, 0., 68.)
            with self.subTest(phrase=phrase), self.assertRaises(qa.Blocked):
                qa.check_speech(report, "empire")

    def test_no_word_substring_or_arbitrary_time_join(self):
        values = self.segments()
        values.extend((dict(start=88, end=89, text="Super"), dict(start=130, end=131, text="Earthquake"),
                       dict(start=134, end=135, text="bot"), dict(start=152, end=153, text="outpost")))
        report = qa.speech_report(values, 0, 200)
        self.assertEqual(report["vanilla"], [])
        qa.check_speech(report, "clones")

    def test_spam_within_line_and_across_segments(self):
        for line in qa.DROID:
            for text in (f"{line.upper()}... {line}", f"{line}!"):
                values = self.segments() + [dict(start=70, end=73, text=text), dict(start=85, end=86, text=line)]
                report = qa.speech_report(values, 0, 500)
                self.assertGreaterEqual(len(report["phrases"][line]), 2)
                with self.subTest(line=line), self.assertRaises(qa.Blocked):
                    qa.check_speech(report, "clones")
            values[-1]["start"], values[-1]["end"] = 220, 221
            qa.check_speech(qa.speech_report(values, 0, 500), "clones")

    def test_empty_or_low_diversity_cannot_pass(self):
        for values in ([], self.segments()[:1], [dict(s, text="roger roger") for s in self.segments()]):
            with self.assertRaises(qa.Blocked):
                qa.check_speech(qa.speech_report(values, 0, 500), "clones")

    def test_cuda_lazy_failure_retries_whole_file(self):
        def bad_stream():
            yield Mock(text="partial", start=1., end=2.)
            raise RuntimeError("CUDA inference unavailable")
        first, second = Mock(), Mock()
        first.transcribe.return_value = (bad_stream(), None)
        second.transcribe.return_value = ([Mock(start=0., end=1., text="Line")], None)
        factory = Mock(side_effect=[first, second])
        with patch("builtins.print"), patch.object(qa, "speech_samples", return_value=np.zeros(16000)):
            device, rows = qa.transcribe(Path("offline.wav"), factory)
        self.assertEqual(device, "cpu")
        self.assertEqual([r["text"] for r in rows], ["Line"])
        self.assertEqual(factory.call_args.kwargs["compute_type"], "int8")
        self.assertTrue(factory.call_args.kwargs["local_files_only"])


@contextmanager
def sound(level=.12, quiet=.004, rate=qa.HZ, frequency=440, *, impulse=False, channels=2):
    raw = io.BytesIO()
    samples = np.sin(2 * np.pi * frequency * np.arange(rate * 3) / rate)
    samples[:rate] *= quiet
    samples[rate:] *= level
    if impulse:
        samples[rate+2000:] = 0.
    with wave.open(raw, "wb") as wav:
        wav.setparams((channels, 2, rate, 0, "NONE", ""))
        wav.writeframes(np.repeat((samples * 32767).astype("<i2"), channels).tobytes())
    raw.seek(0)
    with wave.open(raw, "rb") as wav:
        yield wav


class AudioTests(unittest.TestCase):
    meta = {"startNs": 32_000_000_000, "frames": 3*qa.HZ, "timestampErrors": 0, "discontinuities": [], "gaps": []}
    beam = {"weapon": "las98", "downNs": 33_000_000_000, "upNs": 35_000_000_000}

    def test_stereo_qpc_mapping_and_spectrum(self):
        with sound() as wav:
            shot = qa.weapon_audio(wav, self.meta, self.beam)
            self.assertEqual(shot["seconds"], [1., 3.])
            self.assertAlmostEqual(shot["shot"]["centroidHz"], 440., delta=.2)
            self.assertAlmostEqual(shot["shot"]["dbfs"], -21.43, delta=.1)
            qa.weapon_audio(wav, self.meta, dict(self.beam, weapon="missile", upNs=33_350_000_000))

    def test_reject_silence_ambient_impulse_and_bad_format(self):
        for kwargs in (dict(level=0.), dict(level=.035), dict(level=.1, quiet=.11),
                       dict(level=.75, impulse=True), dict(frequency=20000), dict(rate=44100), dict(channels=1)):
            with self.subTest(kwargs=kwargs), sound(**kwargs) as wav, self.assertRaises(qa.Blocked):
                qa.weapon_audio(wav, self.meta, self.beam)

    def test_bad_timestamps_gap_or_truncation(self):
        with sound() as wav:
            for meta in (dict(gaps=[[250, 251]]), dict(timestampErrors=1), dict(frames=qa.HZ),
                         dict(discontinuities=[qa.HZ+30])):
                with self.assertRaises(qa.Blocked):
                    qa.weapon_audio(wav, dict(self.meta, **meta), self.beam)
            for change in (dict(downNs=32_000_000_001), dict(upNs=36_000_000_000),
                           dict(upNs=33_001_000_000), dict(weapon="random")):
                with self.assertRaises(qa.Blocked):
                    qa.weapon_audio(wav, self.meta, dict(self.beam, **change))


class DesktopTests(unittest.TestCase):
    def screen(self, name="Empire", cta="LAUNCH EMPIREDIVERS"):
        return [dict(name=text, id="HeroPrimaryButton" if i == 1 else str(i),
                     status="Selected" if i == 0 else "", enabled=True)
                for i, text in enumerate((name, cta, "Ready to play", "r30-AF45 · v2.5.5", "Active"))]

    def test_gui_states(self):
        for name, cta, palette in [("Empire", "LAUNCH EMPIREDIVERS", "#ef4444"),
                                    ("Regular", "LAUNCH REGULAR HELLFORGE", "#f59e0b"),
                                    ("Clones", "LAUNCH CLONEDIVERS", "#f59e0b"),
                                    ("Clones", "PLAY", "#22c55e")]:
            self.assertEqual(qa.validate_gui(self.screen(name, cta), name.lower(), "",
                                             Image.new("RGB", (90, 50), palette))["warnings"], 0)

    def test_not_ready_wrong_footer_or_conflict(self):
        image = Image.new("RGB", (90, 50), "#ef4444")
        for change in [dict(name="APPLY & LAUNCH"), dict(enabled=False), dict(name="Launch Clonedivers")]:
            rows = self.screen()
            rows[1].update(change)
            with self.assertRaises(qa.Blocked):
                qa.validate_gui(rows, "empire", "", image)
        for warning in ("Review duplicate or custom mods", "HellForge flagged mod conflicts"):
            with self.assertRaises(qa.Blocked):
                qa.validate_gui(self.screen(), "empire", warning, image)
        for code in ("r30-0000 · v2.5.5", "r30-AAAA · v2.5.4", "v2.5.5"):
            rows = self.screen()
            rows[3]["name"] = code
            with self.assertRaises(qa.Blocked):
                qa.validate_gui(rows, "empire", "", image)

    def test_voice_mod_and_companions(self):
        versions = {qa.WRITER: "0.2.14", qa.CAMERA: "0.1.15", qa.HUD: "0.1.12"}
        for mode in ("empire", "clones", "regular"):
            mods = [dict(id=mid, version=version, enabled=qa.enabled(mid, mode)) for mid, version in versions.items()]
            mods += [dict(id=mid, enabled=mode == k) for k, (mid, _) in qa.PACK.items()]
            mods.append(dict(id="test-overlay", enabled=mode == "empire", folder="mods/" + qa.VOICE_FOLDER))
            data = {"mods": mods, "problems": []}
            self.assertEqual(qa.mod_state(data, mode, versions, voice=True)["writer"], mode == "empire")
            for mod in mods:
                mod["enabled"] = not mod["enabled"]
                with self.assertRaises(qa.Blocked):
                    qa.mod_state(data, mode, versions, voice=True)
                mod["enabled"] = not mod["enabled"]
            mods.pop()
            with self.assertRaises(qa.Blocked):
                qa.mod_state(data, mode, versions, voice=True)

    def test_baseline_and_verify(self):
        for report in [dict(buildId=qa.BUILD, files=134, matches=True, problems=[]),
                       dict(buildId="0", files=135, matches=True, problems=[]),
                       dict(buildId=qa.BUILD, files=135, matches=True, problems=["a"])]:
            with patch.object(qa, "cli", return_value=report), self.assertRaises(qa.Blocked):
                qa.verify_game(Path(), "after")
        with self.assertRaises(qa.Blocked):
            qa.inventory({"modsInventory": {"files": [{"path": "repeat", "sha256": "a"*64}]*1427}})

    def test_rollback_even_on_abort_and_verify_even_on_failed_rollback(self):
        good = dict(passed=True, fullModsHash=True, activeProcesses=[], issues=[], steam={"ready": True})
        for begin_fails, restore_fails in ((False, False), (True, False), (False, True)):
            gate = Mock(QA_HELLFORGE=qa.HF, TX_SNAPSHOT_ITEMS=("temp",))
            gate.assert_isolated_qa_root = Mock(return_value=qa.HF)
            gate.verify_against_baseline.return_value = good
            if begin_fails:
                gate.begin_transaction.side_effect = RuntimeError("could not snapshot")
            gate.rollback_transaction.return_value = {"verification": good}
            if restore_fails:
                gate.rollback_transaction.side_effect = RuntimeError("rollback failed")
            inventory = {"modsInventory": {"files": [
                {"path": f"folder/f{i}", "sha256": "0"*64} for i in range(1427)]}}
            with (patch.object(qa, "verify_game", return_value={}) as check,
                  patch.object(qa, "read", return_value=inventory), patch.object(qa, "sha", return_value="pin"),
                  patch.object(qa, "save") as save):
                with self.assertRaises(RuntimeError):
                    with qa.transaction(gate, Path("offline"), lambda: True):
                        raise RuntimeError("user input")
                self.assertEqual(check.call_count, 2)
                self.assertEqual(gate.rollback_transaction.call_count, int(not begin_fails))
                self.assertEqual(save.call_args.args[1]["restored"], not (restore_fails or begin_fails))
                self.assertEqual(gate.TX_SNAPSHOT_ITEMS, ("temp",))


class Observations(unittest.TestCase):
    def test_biker_sequence_not_tk_or_unconfirmed_equip(self):
        masks = {"tk": np.zeros((64, 64)), "biker_scout": np.ones((64, 64))}
        caption = "Imperial Biker Scout · Equipped"
        close, far = (.1, .1, .45, .9), (.5, .3, .7, .6)
        args = (caption, True, close, far, [1, 2, 3, 4, 5], masks)
        self.assertGreater(qa.confirm_biker(*args), .12)
        for index, bad in [(0, "TK Stormtrooper · Equipped"), (0, "Imperial Biker Scout"),
                           (3, close), (4, [1, 2, 3, 3, 4]), (5, dict(masks, biker_scout=masks["tk"]))]:
            with self.assertRaises(qa.Blocked):
                qa.confirm_biker(*args[:index], bad, *args[index+1:])

    def test_aim_rejects_misses_and_on_foot(self):
        boxes = {"reticle": (.49, .45, .51, .47), "impact": (.5, .44, .53, .48)}
        frame = Image.new("RGB", (1280, 720))
        result = qa.check_scene("atte_45", "clones", frame, boxes, lambda _: "Mounted")
        self.assertLess(result["reticleError"], .025)
        with self.assertRaises(qa.Blocked):
            qa.check_scene("atte_49", "clones", frame, boxes, lambda _: "Press to dive into prone")
        with self.assertRaises(qa.Blocked):
            qa.converge_geometry(boxes["reticle"], (.8, .66, .84, .68))

    def test_launcher_review_scope(self):
        self.assertEqual(len(qa.KITS), 11)
        self.assertTrue(set(qa.KITS) <= qa.scenes("empire").keys())
        self.assertTrue({"atte_45", "atte_49", "laat", "hellpod"} <= qa.scenes("clones").keys())
        for mode in qa.MODES:
            frames = {name: [{"png": f"{name}.png", "sha256": "a"*64}] for name in qa.scenes(mode)}
            report = {"mode": mode, "runId": "a"*32, "frames": frames}
            form = qa.review_form(report)
            self.assertEqual(set(form["scenes"]), set(frames))
            self.assertTrue(all(not row["png"] and not row["observed"] for row in form["scenes"].values()))
            with patch.object(qa, "save"), patch.object(Path, "write_text") as write:
                qa.make_review(Path("offline"), report)
                self.assertIn("frames/", write.call_args.args[0])
                self.assertNotIn("PAYLOAD", write.call_args.args[0])
            frames.pop("bridge")
            with self.assertRaises(qa.Blocked):
                qa.review_form(report)

    def test_reviews_bind_hash_and_subject(self):
        row = {"png": "frame.png", "sha256": "b"*64, "ns": 1000}
        report = {"mode": "empire", "frames": {"officer": [row]}}
        proof = dict(row, observed="Visibly armored bridge officer", passed=True)
        with patch.object(qa, "sha", return_value="b"*64):
            self.assertEqual(qa.reviewed_frame(Path("offline"), report, "officer", proof)[1], 1000)
            for bad in [dict(proof, png="other.png"), dict(proof, observed=""), dict(proof, sha256="0"*64),
                        dict(proof, passed=False), dict(proof, passed=None), dict(proof, passed="true")]:
                with self.assertRaises(qa.Blocked):
                    qa.reviewed_frame(Path("offline"), report, "officer", bad)
        with patch.object(qa, "sha", return_value="a"*64), self.assertRaises(qa.Blocked):
            qa.reviewed_frame(Path("offline"), report, "officer", proof)

    def test_two_physical_rows(self):
        empty = Image.new("L", (1280, 720), color=20)
        full = empty.copy()
        for i in range(8):
            icon = Image.fromarray(np.random.default_rng(i).integers(0, 245, size=(38, 38), dtype=np.uint8))
            full.paste(icon, (44+57*(i % 4), 510+57*(i//4)))
        self.assertEqual(len(qa.visible_slots(empty, full)), 8)
        for broken in [empty, full.copy()]:
            if broken is not empty:
                broken.paste(broken.crop((44, 510, 82, 548)), (101, 510))
            with self.assertRaises(qa.Blocked):
                qa.visible_slots(empty, broken)
        qa.briefing_slots([27, 10, 2, 4, 5, 6, 7, 8])
        for values in ([27, 10, 1, 1], [27, 2, 3, 4], [10, 27], [10, 27, 1, 0]):
            with self.assertRaises(qa.Blocked):
                qa.briefing_slots(values)

    def test_route_bounded(self):
        qa.validate_route({"keys": ["W", "SHIFT"], "seconds": 1.6})
        qa.validate_route({"click": [640, 360]})
        for action in [{"keys": ["ALT", "F4"]}, {"seconds": 60}, {"click": [-1, 0]},
                       {"keys": ["SHIFT", "TAB"]}, {"keys": "W"}, {"keys": ["W", "W"]}, {"seconds": .2},
                       {"dx": 5000}, {"click": [1280, 719]}, {"launch": True}]:
            with self.assertRaises(qa.Blocked):
                qa.validate_route(action)

    def test_armor_and_shuttle_native_receipts(self):
        clean = ("SceneGraph guard installed=1 pins=19 failed=none\nRenderWait guard installed=1 pins=18 failed=none\n"
                 "BIKESHED_POOL_GUARD: installed=1 pins=8 hooks=5\n")
        camera = "ready v0.1.15\nECP_LAMBDA wing pair active entity=22 height=48\n"
        writer = "ATST_WRITER health walkers=2 pilot_lifts=40 weapon_lifts=10 converged=7 wrecks=1 grounded_feet=80\n"
        seaf = "SEAF_LAAT_SHOTDOWN: shuttle=22 phase=takeoff descent=2.5s\n"
        logs = {qa.CLEAN: clean, qa.CAMERA: camera + "ECP_LAMBDA crash dive entity=22 source=heavy_seaf\n",
                qa.WRITER: writer, qa.HUD: HUD_LOG, qa.SEAF: seaf}
        report = {"mode": "empire", "shuttle": qa.fields(seaf)}
        qa.native_observations(logs, report)
        for key, bad in [(qa.CAMERA, camera), (qa.CAMERA, logs[qa.CAMERA].replace("entity=22", "entity=52")),
                         (qa.WRITER, writer.replace("wrecks=1", "wrecks=0")),
                         (qa.WRITER, writer.replace("walkers=2", "walkers=1")),
                         (qa.SEAF, seaf+"green bolt unavailable"), (qa.HUD, "")]:
            with self.assertRaises(qa.Blocked):
                qa.native_observations({**logs, key: bad}, report)
        logs.pop(qa.WRITER)
        logs[qa.SEAF] = "SEAF_LAAT_CAS: shuttle=12 target=92 type=1 altitude=50\n"
        report = dict(mode="clones", shuttle=qa.fields(logs[qa.SEAF]), mounts=[{"exo": "EXO-45"}, {"exo": "EXO-49"}])
        qa.native_observations(logs, report)
        with self.assertRaises(qa.Blocked):
            qa.native_observations({**logs, qa.WRITER: writer}, report)

    def test_frame_binding_and_log_truncation(self):
        evidence = qa.dropships(journal(), 12, 0xcd86)
        frames = {label: [{"ship": 16}, {"ship": 17}, {"ship": 18}] for label in ("wave_1", "wave_2", "berserker")}
        qa.bind_waves(dict(dropships=evidence, frames=frames))
        self.assertEqual(frames["berserker"], [{"ship": 16}])
        frames["berserker"] = [{"ship": 17}]
        with self.assertRaises(qa.Blocked):
            qa.bind_waves(dict(dropships=evidence, frames=frames))
        with self.assertRaises(qa.Blocked):
            qa.fresh_text("old", "replacement\n")

    def test_mixed_or_wrong_exit_owner(self):
        versions = {k: "test" for k in (qa.CHAOS, qa.CLEAN, qa.CAMERA, qa.HUD, qa.SEAF,
                                         "clonedivers.doubled-stratagems")}
        loaded = [mid+" test" for mid in versions] + [qa.PACK["clones"][0]]
        result = dict(runId="a"*32, gameLaunched=True, gamePid=5, profile=qa.PROFILE,
                      gameExitCode="0x0", exitCode=0, copyExeUnchanged=True, copyDllUnchanged=True,
                      installedExeUnchanged=True, installedDllUnchanged=True,
                      mods=dict(digest="yes", problems=[], loaded=loaded))
        activation = [s.split(" ")[0] for s in reversed(loaded)]
        qa.validate_result(result, "a"*32, 5, "clones", versions, activation)
        for changed in [dict(gamePid=4), dict(runId="b"*32), dict(installedDllUnchanged=False),
                        dict(exitCode=1), dict(gameExitCode="0xc0000005"), dict(profile="live"),
                        dict(mods=dict(result["mods"], loaded=loaded + [qa.WRITER])),
                        dict(mods=dict(result["mods"], loaded=loaded[::-1])),
                        dict(mods=dict(result["mods"], loaded=loaded + ["unexpected"])),
                        dict(mods=dict(result["mods"], loaded=loaded[1:])),
                        dict(mods=dict(result["mods"], problems=["conflict"]))]:
            with self.assertRaises(qa.Blocked):
                qa.validate_result({**result, **changed}, "a"*32, 5, "clones", versions, activation)

    def test_actual_fir_shape_levels_and_alias_rejection(self):
        for hz, expected in ((440, "pass"), (15000, "stop")):
            with sound(frequency=hz) as wav, patch.object(qa.wave, "open", return_value=wav):
                mono = qa.speech_samples("offline.wav")
            self.assertEqual(len(mono), 48000)
            self.assertEqual(mono.dtype, np.float32)
            if expected == "pass":
                self.assertAlmostEqual(float(np.max(mono)), .12, delta=.003)
            else:
                self.assertLess(float(np.max(np.abs(mono[17300:-1500]))), .001)

    def test_audio_leaks_anywhere_but_only_combat_for_diversity(self):
        segments = [dict(start=1, end=2, text="Republic ready"), dict(start=5, end=7, text="Nearby threats"),
                    dict(start=18, end=19, text="Managed Democracy")]
        report = qa.speech_report(segments, 0, 15, [(3, 8)])
        self.assertEqual(report["histogram"], {"nearby threats": 1})
        self.assertEqual(report["vanilla"][0]["at"], 18)

    def test_cli_offline_dispatch_and_invalid_shortcuts(self):
        root = r"D:\v255-staging\wave3\synthetic"
        flags = ["--out", root]
        with (patch.object(qa, "wmi", side_effect=AssertionError("no launch")),
              patch.object(qa, "whisper_audit") as audit, patch.object(qa, "finish_review") as review,
              patch("builtins.print")):
            self.assertEqual(qa.main(flags+["--phase", "whisper-audit"]), 0)
            self.assertEqual(qa.main(flags+["--phase", "all", "--review"]), 0)
            audit.assert_called_once()
            review.assert_called_once()
            with self.assertRaises(qa.Blocked):
                qa.main(["--out", r"D:\v255-staging\release-assets", "--phase", "whisper-audit"])
            for parts in (["--phase", "all"], ["--phase", "desktop-gui"], ["--phase", "clones-d12"],
                          ["--phase", "empire-d12", "--combat-seconds", "60"], ["--phase", "fake"]):
                with patch("sys.stderr", io.StringIO()), self.assertRaises(SystemExit):
                    qa.arguments(flags+parts)


class CombatTests(unittest.TestCase):
    @staticmethod
    def game():
        game = object.__new__(qa.Game)
        game.input, game.guard, game.event, game.check = Mock(), Mock(), Mock(), Mock()
        game.report = {"frames": {}, "combat": [], "weapons": []}
        game.opts = SimpleNamespace(combat_seconds=540)
        return game

    def test_tactical_identity_and_respawn(self):
        enemy = dict(position=[3., 12., 0], distance=12., health=dict(life=1, current=25, maximum=30))
        view = dict(ready=True, life=3, state=4, health=dict(current=10, maximum=100), avatar=9,
                    targets=[enemy, dict(enemy, distance=150), dict(enemy, health=dict(life=2, current=0, maximum=30))])
        self.assertTrue(qa.active_view(view))
        for field in (dict(state=3), dict(life=2), dict(health={}), dict(avatar=0), dict(ready=False)):
            self.assertFalse(qa.active_view(view | field))
        self.assertEqual(qa.live_targets(view), [enemy])
        close = dict(position=[3., 11., 0], entity=45, resource="abcd")
        result = list(qa.identified_targets([enemy], lambda: [close]))
        self.assertEqual(result[0]["entity"], 45)
        for nearby in ([], [close, dict(close, entity=46)], [dict(close, position=[99., 0, 0])]):
            self.assertFalse(list(qa.identified_targets([enemy], lambda: nearby)))
        self.assertFalse(list(qa.identified_targets([dict(enemy, entity=0xffffffff)], lambda: [close])))

    def test_simulated_combat_credits_only_active_controls(self):
        game = self.game()
        clock, seen = [1000.], []
        enemy = dict(entity=11, distance=12., position=[12., 0, 0], health=dict(life=1, current=1100, maximum=1400))
        avatar = dict(avatar=12, health=dict(current=40, maximum=100))
        polls = [0]

        def view():
            polls[0] += 1
            # During two separate observations the avatar disappears before input.
            if polls[0] in {2, 3}:
                return None
            return dict(avatar, targets=[dict(enemy, entity=11+polls[0] % 7)])

        def send(**action):
            seen.extend(action.get("keys", ()))
            # Simulate slow mailbox and SendInput overhead, excluded from credit.
            clock[0] += action["seconds"]+.25

        game.view = view
        game.input.perform.side_effect = send
        game.private, game.capture = Mock(), Mock()
        game.aim, game.tank = Mock(return_value=True), Mock(return_value=True)
        game.waves = lambda state, tracked: tracked["seen"].update([55, 67])
        with patch.object(qa.time, "monotonic", side_effect=lambda: clock[0]), \
             patch.object(qa.time, "perf_counter_ns", side_effect=lambda: int(clock[0]*1e9)), \
             patch.object(qa.time, "sleep", side_effect=lambda seconds: clock.__setitem__(0, clock[0]+seconds)):
            game.fight()
        self.assertTrue({"V", "R", "A", "D", "S"} <= set(seen))
        self.assertNotIn("SHIFT", seen)
        self.assertGreater(clock[0]-1000., game.report["activeSeconds"]+90)
        self.assertTrue(540 <= game.report["activeSeconds"] < 542)
        self.assertEqual(game.report["transportIds"], [55, 67])
        self.assertTrue(all(r["endNs"]-r["startNs"] <= 1_250_000_000 for r in game.report["combat"]))

    def test_trigger_holds_bound_original_frames(self):
        game = self.game()
        send = game.input._send

        def press(flags):
            game.input._send(SimpleNamespace(kind=0, payload=SimpleNamespace(mouse=SimpleNamespace(flags=flags))))

        def perform(mouse, seconds):
            press(2)
            qa.time.sleep(seconds)
            press(4)

        def capture(label):
            ns = qa.time.perf_counter_ns()
            game.report["frames"].setdefault(label, []).append(dict(startNs=ns, endNs=ns+1))

        game.input.perform.side_effect = perform
        game.capture = capture
        game.report["frames"]["laser"] = [dict(startNs=1, endNs=2)]
        mark = game.trigger("las98", "left", .22)
        self.assertIs(game.input._send, send)
        self.assertEqual(game.report["weapons"], [mark])
        self.assertGreater(mark["upNs"], mark["downNs"])
        self.assertTrue(game.report["frames"]["laser"])
        for frame in game.report["frames"]["laser"]:
            self.assertTrue(mark["downNs"] <= frame["startNs"] < frame["endNs"] <= mark["upNs"])

    def test_trigger_drops_frame_spanning_release(self):
        game = self.game()
        send = game.input._send

        def perform(mouse, seconds):
            for flag in (8, 16):
                game.input._send(SimpleNamespace(kind=0, payload=SimpleNamespace(mouse=SimpleNamespace(flags=flag))))
                qa.time.sleep(.065)

        game.input.perform.side_effect = perform
        game.capture = lambda name: game.report["frames"].update({name: [dict(startNs=1, endNs=10**20)]})
        with self.assertRaisesRegex(qa.Blocked, "no in-trigger frame"):
            game.trigger("chin", "right", .1)
        self.assertIs(game.input._send, send)
        self.assertFalse(game.report["weapons"])

    def test_dual_registry_before_orbital(self):
        game = self.game()
        game.mode = "empire"
        scout = dict(entity=77, resource=PATRIOT, position=[0, 3, 1])
        assault = dict(entity=87, resource=EMANCIPATOR, position=[0, 7, 1])
        for fresh in (True, False):
            game.deliver = Mock(side_effect=[scout, assault])
            game.fire_walker, game.nearby = Mock(), Mock(return_value=[scout, assault])
            game.aim, game.act, game.burst, game.target = Mock(), Mock(), Mock(), Mock()
            game.get_laser, game.trigger, game.throw = Mock(), Mock(), Mock()
            game.during = contextmanager(lambda *a, **kw: iter([None]))
            old = "ATST_WRITER health row=1 walkers=2\n"
            game.log = Mock(side_effect=[old, old + ("ATST_WRITER health row=2 walkers=2\n" if fresh else "")])

            def poll(guard, callback, seconds, name):
                qa.require(callback(), name)

            with patch.object(qa, "wait_for", side_effect=poll), patch.object(qa.time, "sleep"):
                if fresh:
                    game.empire_walkers()
                    game.throw.assert_called_once_with("orbital")
                else:
                    with self.assertRaisesRegex(qa.Blocked, "dual AT-ST"):
                        game.empire_walkers()
                    game.throw.assert_not_called()

    def test_renderer_needs_live_runtime_and_correct_process(self):
        proc = Mock()
        proc.exe.return_value, proc.cmdline.return_value = str(qa.GAME), [str(qa.GAME)]
        def modules(*names):
            proc.memory_maps.return_value = [SimpleNamespace(path=p) for p in names]
        modules("d3d12.dll")
        with self.assertRaises(qa.Blocked):
            qa.renderer(proc)
        modules("DXGI.dll", "D3D12.dll", "d3d12core.dll")
        self.assertEqual(len(qa.renderer(proc)), 3)
        proc.cmdline.return_value.append("--use-d3d11")
        with self.assertRaises(qa.Blocked):
            qa.renderer(proc)
        proc.exe.return_value, proc.cmdline.return_value = str(qa.APP), []
        with self.assertRaises(qa.Blocked):
            qa.renderer(proc)

    def test_biker_swap_requires_same_kit_at_war_table(self):
        tk, biker = dict(armor=1, helmet=2), dict(armor=3, helmet=4)
        worn = dict(tk_walkway=tk, biker_scout_walkway=biker, biker_scout_far_lod=biker)
        self.assertEqual(qa.compare_walkway({"worn": worn}, {})["biker"], biker)
        for field in [dict(tk_walkway=biker), dict(biker_scout_far_lod=tk), dict(tk_walkway=dict(tk, helmet=4))]:
            with self.assertRaises(qa.Blocked):
                qa.compare_walkway({"worn": worn | field}, {})
        mask = np.zeros((20, 20), dtype=bool)
        alternative = mask.copy()
        alternative[:8] = True
        subjects = dict(tk_walkway=mask, biker_scout_walkway=alternative, biker_scout_far_lod=alternative)
        self.assertEqual(qa.compare_walkway({}, subjects)["distanceToBiker"], 0.)
        with self.assertRaises(qa.Blocked):
            qa.compare_walkway({}, dict(subjects, biker_scout_far_lod=mask))


class SessionSafety(unittest.TestCase):
    def test_interrupted_start_recovers_only_owned_manifest(self):
        # session.start can time out after publishing a session. Exercise only
        # synthetic modules, with an empty preflight state and a late manifest.
        state, paths, session = Mock(), Mock(), Mock()
        state.return_value.load.side_effect = [None, {"pid": 51, "hellforge_run": "simulated"}]
        paths.for_hellforge.return_value.exe.resolve.return_value = qa.GAME
        session.start.side_effect = TimeoutError("lost handshake")
        modules = {"hd2h": SimpleNamespace(session=session, hellforge=Mock()), "psutil": Mock(),
                   "hd2h.paths": SimpleNamespace(Paths=paths), "hd2h.state": SimpleNamespace(State=state)}
        with patch.dict(qa.sys.modules, modules), patch.object(qa, "owned") as owned, \
                patch.object(qa, "close_game") as close, patch.object(qa, "dump_inventory"), \
                patch.object(qa, "switches_off", return_value=True), patch.object(qa, "mod_state"), \
                patch.object(qa, "cli", return_value=dict(mods=[])), patch.object(Path, "iterdir", return_value=[]), \
                patch.object(qa, "read", return_value={"selectedProfile": qa.PROFILE}):
            with self.assertRaisesRegex(TimeoutError, "handshake"):
                qa.live_game(Mock(), Mock(), Path("offline"), "empire", {}, Mock())
        self.assertEqual(owned.call_count, 1)
        self.assertEqual(close.call_count, 1)
        self.assertEqual(close.call_args.args[1]["pid"], 51)
        self.assertFalse(session.start.call_args.kwargs["take_over"])
        self.assertEqual(session.start.call_args.kwargs["privacy"], "invite")

    def test_no_close_of_different_session(self):
        state, session = Mock(), Mock()
        session._session_identity.side_effect = ["other", "requested"]
        windows = Mock()
        modules = {"hd2h": SimpleNamespace(session=session, capture=Mock()), "win32gui": windows,
                   "win32con": Mock(), "win32process": Mock(), "hd2h.state": SimpleNamespace(State=state)}
        with patch.dict(qa.sys.modules, modules), self.assertRaisesRegex(qa.Blocked, "another session"):
            qa.close_game(Mock(), {"pid": 7}, Mock())
        windows.PostMessage.assert_not_called()
        session.stop.assert_not_called()

    def test_click_is_bound_and_released_on_abort(self):
        game = CombatTests.game()
        def press(**action):
            self.assertEqual(game.input.expected_click, [112, 580])
            self.assertEqual(action["mouse"], "left")
            raise qa.Blocked("operator input")
        game.input.perform.side_effect = press
        with self.assertRaisesRegex(qa.Blocked, "operator input"):
            game.act(click=[112, 580])
        game.input.point.assert_called_once_with(112, 580)
        self.assertIsNone(game.input.expected_click)

    def test_detached_controller_does_not_turn_capture_into_live_pass(self):
        args = ["--phase", "clones-d12", "--out", r"D:\v255-staging\wave3\mock",
                "--catalog", "m.json", "--zips", "z", "--clones-pack", "p"]
        with patch.object(qa, "wmi", return_value=SimpleNamespace(pid=16)) as launch, \
                patch.object(qa, "process_handle") as handle, patch.object(qa, "exit_code", return_value=0), \
                patch.object(Path, "mkdir"), patch.object(Path, "resolve", lambda path: path), \
                patch.object(Path, "exists", return_value=False), patch.object(qa, "capture_receipt") as capture, \
                self.assertRaisesRegex(qa.Blocked, "awaiting frame review"):
            qa.main(args)
        self.assertEqual(launch.call_args.args[0][-2:], ["--owner", str(qa.os.getpid())])
        self.assertEqual(launch.call_args.args[0][0], qa.sys.executable)
        handle.return_value.Close.assert_called_once()
        capture.assert_called_once()

    def test_start_after_stale_receipt_is_rejected(self):
        run = "a"*32
        path = qa.HF / "logs/sessions" / run
        manifest = {"pid": 9, "hellforge_run": path}
        with patch.object(Path, "resolve", lambda p, **kw: p), \
                patch.object(Path, "stat", return_value=SimpleNamespace(st_ctime=12.)):
            self.assertEqual(qa.owned(manifest, set(), 12), path)
            for old, clock in [({run}, 12), (set(), 14)]:
                with self.assertRaises(qa.Blocked):
                    qa.owned(manifest, old, clock)
            with self.assertRaises(qa.Blocked):
                qa.owned(dict(manifest, hellforge_run=qa.HF / run), set(), 12)


if __name__ == "__main__":
    unittest.main()
