#!/usr/bin/env python3
"""Offline Wave 2C controls. Never create a game session, GUI, audio device or desktop input."""
from __future__ import annotations

from contextlib import contextmanager
from collections import Counter
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import struct
import tempfile
import threading
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch
import wave
import zlib

import numpy as np
from PIL import Image

if __package__:
    from . import live_v255_deep_qa as qa
else:
    import live_v255_deep_qa as qa

LEFT, RIGHT = (.1, .1, .35, .35), (.6, .1, .85, .35)
LOW, SKY = (.1, .6, .4, .8), (.6, .6, .9, .8)
PATRIOT = "79e4b3d2da5e45e3"
EMANCIPATOR = "c2d449ecf7facab1"
HUD_LOG = "titanfall-walker-hud v0.1.12: installed camera & telemetry pipeline\n"


def setUpModule():
    # Keep the real catalogue scanner and substitute only the archive reader.
    names = dict(enumerate(("Trooper", "Troopers", "Baneful Sentinel", "Baneful Sentinels")))
    reader = patch.object(qa.CATALOGUE, "native_tables", return_value=({0x62E20C40739E2DEC: names}, {}))
    reader.start()
    unittest.addModuleCleanup(reader.stop)
    qa.native_leaks.cache_clear()
    unittest.addModuleCleanup(qa.native_leaks.cache_clear)


def baseline_fixture():
    rows = []
    for folder, count in (*qa.BASELINE_PACKS.items(), ("other", 1126)):
        for index in range(count):
            name = f"{folder}/f{index}"
            rows.append(dict(path=name, size=len(name), sha256=hashlib.sha256(name.encode()).hexdigest()))
    return {"modsInventory": {"files": rows}}


@contextmanager
def scratch():
    # Python 3.13's 0700 TemporaryDirectory ACL can exclude a restricted Windows test runner.
    root = Path(tempfile.gettempdir()).resolve() / ("qa-" + qa.uuid.uuid4().hex[:12])
    root.mkdir()
    try:
        yield root
    finally:
        shutil.rmtree(root)


def mount_fixture(resource=PATRIOT, handle=42, offset=0, tick=1):
    variant = qa.EXOS[resource]
    source = sorted(qa.GUNS[variant])[0]
    def stamp(n):
        return offset+n*tick
    delivery = dict(entity=handle+300, unitRef=handle, resource=resource, ns=stamp(10))
    hatch = dict(delivery, key="E", prompt="[E] Enter AT-TE", png=f"hatch-{handle}.png",
                 startNs=stamp(20), endNs=stamp(25))
    trigger = dict(weapon="atte_"+variant[-2:], button="left", aimDownNs=stamp(50), downNs=stamp(60),
                   upNs=stamp(100), aimUpNs=stamp(110))
    def sample(frame, fov):
        return (f"ECP_CAMERA AT-TE convergence walker=0x{handle:08X} nodes=198 weapons=2 "
                f"resource=0x{resource.upper()} frame={frame} fov={fov} qpc_ns={stamp(frame)}\n")
    camera = ("ECP_CAMERA profile_change from=none to=walker bypass_reason=active\n" + sample(31, .91)
              + sample(72, .56) +
              f"ECP_CAMERA AT-TE shots walker=0x{handle:08X} source=0x{source} added=2 qpc_ns={stamp(75)}\n"
              + sample(120, .91))
    return camera, HUD_LOG, delivery, hatch, trigger


def mount_report(logs, report):
    report.update(mounts=[], frames={"before_board": []})
    for resource, handle, offset in ((PATRIOT, 42, 0), (EMANCIPATOR, 43, 200)):
        camera, hud, delivery, hatch, trigger = mount_fixture(resource, handle, offset)
        proof = qa.mounted(camera, hud, delivery, hatch, trigger)
        start = len(logs[qa.CAMERA])
        logs[qa.CAMERA] += camera
        proof.update(cameraStart=start, cameraEnd=len(logs[qa.CAMERA]), hudEnd=len(hud))
        report["mounts"].append(proof)
        report["frames"]["before_board"].append(dict(png=hatch["png"], world=True, startNs=offset+12, endNs=offset+14))
        key = trigger["weapon"]
        report["frames"][key] = report["frames"][key+"_muzzle"] = [
            dict(sha256=str(i), startNs=offset+i-1, ns=offset+i, endNs=offset+i+1, world=True) for i in (72, 89)]


def journal():
    return """CHAOS_LANDING: native_faction=0 difficulty=12
CHAOS_D12_RATIO_TARGET: known=25,4,6
CHAOS_WAVE_DISPATCH: event=droid_invasion mode=transport ship=db90077e76faa025 ships=1 q=0 count=1
CHAOS_LEDGER: start=0 count=3 dropped=0 rows=T,100,3,0,16,0,7,1,1|C,2400,3,0,12,0,7,16,1|B,2400,3,0,12,a6a68d8af177f3a1,0,1,7|
CHAOS_TRACE_BIRTH: entity=12 resource=a6a68d8af177f3a1
CHAOS_WAVE_DISPATCH: event=droid_invasion mode=transport ship=db90077e76faa025 ships=1 q=0 count=1
CHAOS_LEDGER: start=3 count=3 dropped=0 rows=T,81000,3,0,17,0,9,1,1|C,83100,3,0,14,0,9,17,1|B,83100,3,0,14,db34,0,1,9|
CHAOS_TRACE_BIRTH: entity=14 resource=db34
CHAOS_SPAWN_SUMMARY: bots=2 squids=0 bugs=0 via_transport=2
CHAOS_TRACE_SUMMARY: birth=2 suppressed_birth=0
CHAOS_LEDGER_TOTAL: reason=reset seen=6 sent=6 queued=0 dropped=0 highwater=6 births=2,0,0 null_returns=0,0,0 alias=0 near=2 unlocated=0 unrelated_or_late=0 passengers=0 entered=0 cancelled=0 open=0 ledger_version=2
"""


COPY = "d0bddb38ddb80d2b"
REGISTRATION = ("22:30:32.938 adding entity clonedivers/chaos/v34/owned_bots_4 ("+COPY+") "
                "as a copy of a6a68d8af177f3a1, 1 record(s) of its own\n")


def warp_journal():
    text = journal().replace("droid_invasion", "squid_ships").replace("db90077e76faa025", qa.WARP_SHIP)
    text = text.replace("a6a68d8af177f3a1", "453fe22c634eb30f").replace("db34", "78e1497571012c47")
    return REGISTRATION + (text.replace(",3,0,", ",3,1,").replace("bots=2 squids=0", "bots=0 squids=2")
                           .replace("births=2,0,0", "births=0,2,0"))


def combat_frame(ns, eid, resource, **info):
    enemy = dict(entity=eid, resource=resource, position=[2, 2, 2], firstSeenNs=ns-10,
                 health=dict(life=1, current=20, maximum=30))
    return dict(world=True, avatar=99, playerPosition=[0, 0, 0], observedNs=ns-3,
                startNs=ns-1, ns=ns, endNs=ns+1, located=[enemy], **info)


def filmed_passengers(evidence, offset=0):
    return [combat_frame(offset+p["ms"]*1_000_000, p["entity"], p["resource"],
                         shipPosition=[1, 2, 9], arrivalNs=offset+p["carrierMs"]*1_000_000,
                         **next(f for f in evidence["flights"] if f["ship"] == p["ship"]))
            for p in evidence["passengers"]]


def wave_report(evidence, one, two, berserker):
    return dict(dropships=evidence, frames={"wave_1": [one], "wave_2": [two], "berserker": [berserker]},
                combatStartNs=1, finishedNs=600_000_000_000, transportIds=[one["ship"], two["ship"]])


def textured_scene():
    y, x = np.indices((720, 1280), dtype=np.float32)
    light = 75 + 24*np.sin(x/41 + y/19) + 17*np.cos(y/7) + 9*np.sin(x/5)
    grain = np.random.default_rng(9).integers(-10, 11, light.shape)
    return Image.fromarray((light + grain).astype(np.uint8)).convert("RGB")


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
        for label in ("L12 ULTRA-KILL", "L12 ULTRAKILL", "12 ULTRAKILL", "12 - ULTRAKILL",
                      "12–Ultra Kill", "Difficulty 12 — ULTRAKILL", "12: ULTRA\nKILL"):
            with self.subTest(label=label):
                qa.difficulty(12, label)
        for level, text in ((1, "L12 ULTRAKILL"), (12, "SUPER HELLDIVE"), (12, "D1 L12 ULTRAKILL"),
                            (12, "12 Super Helldive"), (12, "112 ULTRAKILL"), (12, "L12 ULTRAKILL / TOTAL-WAR"),
                            (1, "12 - ULTRAKILL"), (12, "12 - ULTRAKILL L1"), (12, "ULTRAKILL"),
                            (12, "Difficulty 1 12 ULTRAKILL"), (12, "12 ULTRAKILL Eliminate The Devastator"),
                            (12, "L12 ULTRAKILL Super Helldive"), (12, "L12 TOTAL WAR"),
                            (12, "ELIMINATE DEVASTATOR"), (12, "L12 ULTRAKILL ELIMINATE DEVASTATOR")):
            with self.assertRaises(qa.Blocked):
                qa.difficulty(level, text)

    def test_level12_preset_removes_clone_wars_overrides(self):
        old = dict(chaosIntensity="total-war", theaterPreset="clone-wars", corpseDelaySeconds=0,
                   corpseTurboReaper=True, targetActiveUnits=820, virtualTheaterBudget=2050, seafWaveCeiling=78)
        for mode, active in (("empire", "empire"), ("clones", "commandos")):
            host = qa.ultrakill(old, mode)
            self.assertEqual((host["theaterPreset"], host["chaosIntensity"], host["activeMode"], host["heavySeaf"]),
                             ("level12-ultrakill", "ultrakill", active, "constant"))
            self.assertEqual([host[k] for k in ("targetActiveUnits", "virtualTheaterBudget", "seafWaveCeiling",
                                                 "spawnRadiusMinM", "spawnRadiusMaxM", "mapRadiusPermille")],
                             [720, 1650, 54, 55, 365, 920])
            self.assertFalse({"corpseDelaySeconds", "corpseTurboReaper"} & host.keys())

    def test_visible_pod_entry_before_map_and_drop(self):
        game = qa.Game.__new__(qa.Game)
        game.driver = Mock()
        game.driver.probe.board.return_value = {"sel_difficulty": 12}
        game.driver.view.side_effect = [{"drop": 0}, {"drop": 1}]
        game.report, game.check = {}, Mock()
        events = []
        game.ship_walk = lambda name: events.append(name)
        game.key = lambda key: events.append(key)
        game.driver.wait_for_briefing.side_effect = lambda: events.append("occupied")
        game.board_state = lambda: {"mission": 9}
        game.capture = lambda name: events.append(name)
        game.text = lambda _: "L12 ULTRAKILL"
        game.action_route = lambda name, actions: events.append(actions[0]["keys"][0])
        game.visible_briefing()
        self.assertEqual(events, ["pod", "E", "occupied", "RIGHT", "briefing", "ENTER"])
        game.driver.brief_and_seat.assert_not_called()
        game.driver.drop.assert_not_called()
        game.text = lambda _: "12 Super Helldive"
        with self.assertRaises(qa.Blocked):
            game.visible_briefing()
        self.assertEqual(events.count("ENTER"), 1)

    def test_shipped_table_kit_beam_and_squad_names(self):
        for mode, table, model, squad, other in (
                ("empire", "GALACTIC CIVIL WAR", "E-Web L", "Imperial Squad Reinforcement", "DC-15L"),
                ("clones", "CLONE WARS", "DC-15L", "Republic Clone Squad", "E-Web L")):
            game = qa.Game.__new__(qa.Game)
            game.mode, game.action_route, game.capture = mode, Mock(return_value=True), Mock()
            game.text = lambda _: table
            game.ship_walk("table")
            game.text = lambda _: "GALACTIC WAR"
            with self.assertRaises(qa.Blocked):
                game.ship_walk("table")
            for name in (model, "Sustained Beam Cannon"):
                self.assertRegex(qa.words(name), qa.BEAM[mode])
            self.assertRegex(qa.words(squad), qa.SQUAD[mode])
            self.assertNotRegex(qa.words("LAS-98 Laser Cannon " + other), qa.BEAM[mode])
            self.assertNotRegex(qa.words("SEAF Reinforcement LAAT Lambda"), qa.SQUAD[mode])
        for name in ("Snowtrooper", "Imperial Hoth Recon Scout"):
            self.assertEqual(qa.kit_label("snowtrooper", name+" Equipped"), name)
        self.assertIsNone(qa.kit_label("snowtrooper", "OT Snowtrooper (Hoth Recon)"))

    def test_clone_picker_requires_model_and_exact_type_in_slot(self):
        game = qa.Game.__new__(qa.Game)
        game.mode, game.ctrl, game.event = "clones", Mock(), Mock()
        game.key, game.act, game.action_route, game.capture = Mock(), Mock(), Mock(return_value=True), Mock()
        with patch.object(qa.time, "sleep"):
            for i, (name, label, description) in enumerate((
                    ("scout", "AT-TE Scout Walker", "AT-TE walker platform equipped with anti-armor ordnance"),
                    ("assault", "AT-TE Heavy Walker", "AT-TE walker with dual heavy mass-driver autocannons"))):
                game.ctrl.call.return_value = {"stratagems": [27, 10, 5, 8]}
                for text in (label, description):
                    game.text = Mock(return_value=text)
                    game.picker(i, name, qa.ATTE[name])
                for text in ("AT-TE", "EXO-45", "AT-TE Scout Walker Heavy Walker", "AT-TE Flame Walker"):
                    game.text = Mock(return_value=text)
                    with self.assertRaises(qa.Blocked):
                        game.picker(i, name, qa.ATTE[name])
                game.ctrl.call.return_value = {"stratagems": [10, 27, 5, 8]}
                game.text = Mock(return_value=label)
                with self.assertRaises(qa.Blocked):
                    game.picker(i, name, qa.ATTE[name])
            game.text = Mock(return_value="DC-15L Sustained Beam Cannon")
            game.ctrl.call.return_value = {"stratagems": [27, 10, 62]}
            with self.assertRaisesRegex(qa.Blocked, "wrong stratagem ID for las98"):
                game.picker(2, "las98", qa.BEAM["clones"])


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
            receipt = qa.mounted(*mount_fixture(resource))
            self.assertEqual(receipt["frames"], [31, 72, 120])
            self.assertEqual(receipt["shots"], 2)
            self.assertEqual(receipt["walker"], 42)
            self.assertEqual(receipt["fov"], [.91, .56, .91])

    def test_foot_stale_wrong_subject_or_camera(self):
        camera, hud, delivery, hatch, mark = mount_fixture()
        for bad in ("", *["\n".join(line for i,line in enumerate(camera.splitlines()) if i != remove)
                          for remove in range(5)], camera + "ECP_WATCHDOG FAIL-CLOSED",
                    camera+"ECP_CAMERA profile_change from=walker to=none\n",
                    camera.replace("frame=72", "frame=31"), camera.replace("198", "106", 1),
                    camera.replace("weapons=2", "weapons=1", 1), camera.replace("0000002A", "0000005B", 1),
                    camera.replace(PATRIOT.upper(), EMANCIPATOR.upper()), camera.replace("active", "optics"),
                    camera.replace("qpc_ns=72", "qpc_ns=59"), camera.replace("qpc_ns=72", "qpc_ns=101"),
                    camera.replace("qpc_ns=75", "qpc_ns=101"), camera.replace("added=2", "added=0"),
                    camera.replace("0x08f6089289c83d22", "0xe5f64dcc3bfe9dd1"),
                    camera.replace("fov=0.56", "fov=0.91"), camera.replace("fov=0.56", "fov=0.449"),
                    camera.replace("fov=0.91 qpc_ns=120", "fov=0.58 qpc_ns=120")):
            with self.subTest(camera=bad), self.assertRaises(qa.Blocked):
                qa.mounted(bad, hud, delivery, hatch, mark)
        for bad in ("", hud+"TFH_HUD dual_view_toggle mode=1p_canopy"):
            with self.assertRaises(qa.Blocked):
                qa.mounted(camera, bad, delivery, hatch, mark)
        for bad in (False, dict(hatch, prompt="E Reload"), dict(hatch, prompt="Enter AT-TE"),
                    dict(hatch, prompt="E Enter AT-ST"),
                    dict(hatch, entity=999), dict(hatch, unitRef=91), dict(hatch, key="Q")):
            with self.assertRaises(qa.Blocked):
                qa.mounted(camera, hud, delivery, bad, mark)
        for bad in (dict(mark, weapon="atte_49"), dict(mark, aimUpNs=95), dict(mark, aimDownNs=None),
                    dict(mark, aimDownNs=65), dict(mark, button="right")):
            with self.assertRaises(qa.Blocked):
                qa.mounted(camera, hud, delivery, hatch, bad)
        with self.assertRaises(qa.Blocked):
            qa.mounted(camera, hud, dict(delivery, unitRef=91), dict(hatch, unitRef=91), mark)

    def test_live_walker_unitref_resolves_only_delivered_descriptor(self):
        probe = Mock()
        layout = dict(records_offset=512, capacity=2048)
        vehicle = dict(entity=62, resource=PATRIOT)
        probe.g.return_value = 0x100000
        probe._hashed.return_value = 12
        probe.read.return_value = struct.pack("<QII", int(PATRIOT, 16), 62, 42)
        self.assertEqual(qa.walker_ref(probe, layout, vehicle), 42)
        probe.read.assert_called_with(0x100000+512+24*12, 16)
        for row in (dict(vehicle, unitRef=43), dict(vehicle, entity=63), dict(vehicle, resource=EMANCIPATOR)):
            with self.assertRaises(qa.Blocked):
                qa.walker_ref(probe, layout, row)
        for index in (None, 2048):
            probe._hashed.return_value = index
            with self.assertRaises(qa.Blocked):
                qa.walker_ref(probe, layout, vehicle)

    def test_populated_transports(self):
        result = qa.dropships(journal(), 12)
        self.assertEqual(result["berserkers"], [12])
        self.assertEqual(result["carriers"], [16, 17])
        self.assertEqual([(p["missionEpoch"], p["zone"], p["ship"], p["entity"], p["dispatch"])
                          for p in result["passengers"]], [(3, 7, 16, 12, 1), (3, 9, 17, 14, 2)])

    def test_two_ships_share_one_dispatch_even_across_ledger_flushes(self):
        dispatch = qa.bot_dispatches("CHAOS_WAVE_DISPATCH: event=droid_invasion mode=transport "
                                     "ship=db90077e76faa025 ships=2 q=0 count=10 queued=0 "
                                     "cargo_patched=1 anchor=(-37.7,-87.4,58.3)")
        first = "CHAOS_LEDGER: start=0 count=1 dropped=0 rows=T,26017,7,0,1282,0,3,5,1|\n"
        second = "CHAOS_LEDGER: start=1 count=1 dropped=0 rows=T,26017,7,0,1283,0,4,5,1|\n"
        self.assertEqual(qa.transports(qa.bot_ledger(first), dispatch, closed=False), {})
        with self.assertRaises(qa.Blocked):
            qa.transports(qa.bot_ledger(first), dispatch, closed=True)
        flights = qa.transports(qa.bot_ledger(first+second), dispatch, closed=True)
        self.assertEqual([(f["ship"], f["zone"], f["seats"], f["dispatch"]) for f in flights.values()],
                         [(1282, 3, 5, 1), (1283, 4, 5, 1)])

    def test_archive_preflight_requires_exact_native_identity_and_unit(self):
        self.assertEqual(qa.BERSERKER, 0xa6a68d8af177f3a1)
        with self.assertRaises(qa.Blocked):
            qa.verify_berserker(Path("offline"), 0xDEAD)
        native = qa.importlib.import_module("hd2-native-archives")
        with patch.object(native, "NativeSlim") as slim:
            fetch = slim.return_value.resource
            named = struct.pack("<QQ16x", 0x5F7203C8F280DAB8, qa.BERSERKER) + b"berserker/cha_berserker\0"
            for raw in (named.replace(b"cha_berserker", b"cha_berserker_iron"), named[1:], named):
                fetch.side_effect = [((), (raw, b"", b"")), ((), (b"wrong UNIT", b"", b""))]
                with self.assertRaises(qa.Blocked):
                    qa.verify_berserker(Path("offline"), qa.BERSERKER)
            self.assertEqual(fetch.call_args.args, ("62540171a97848cf", qa.BERSERKER, 0xE0A48D0BE9A7453F))
        with patch("sys.stderr", io.StringIO()), self.assertRaises(SystemExit):
            qa.arguments(["--phase", "whisper-audit", "--out", "offline", "--berserker", "cd86"])

    def test_solo_automaton_warp_ships_and_separate_berserker_registration(self):
        text = warp_journal()
        report = qa.dropships(text, 12, active_seconds=480)
        self.assertEqual(report["births"], [0, 2, 0])
        self.assertEqual(report["carriers"], [16, 17])
        self.assertEqual([r["faction"] for r in report["passengers"]], ["1", "1"])
        self.assertEqual(report["berserkers"], [])
        self.assertEqual(report["berserkerResources"], ["a6a68d8af177f3a1", COPY])
        for bad in (REGISTRATION.replace("a6a68d8af177f3a1", "a6a68d8af177f3a2"),
                    REGISTRATION.replace("owned_bots", "owned_bugs"),
                    REGISTRATION.replace("adding entity", "failed adding entity"), ""):
            self.assertEqual(qa.berserker_resources(bad), ["a6a68d8af177f3a1"])
        with self.assertRaisesRegex(qa.Blocked, "conflicting"):
            qa.berserker_resources(REGISTRATION + REGISTRATION.replace("a6a68d8af177f3a1", "a6a68d8af177f3a2"))
        for old, new in (("squid_ships", "droid_invasion"), (qa.WARP_SHIP, "db90077e76faa025"),
                         ("mode=transport", "mode=transport faction=0"), ("T,100,3,1", "T,100,3,0"),
                         ("C,2400,3,1", "C,2400,3,2"), ("C,2400", "A,2400"),
                         ("12,0,7,16,1", "12,0,7,16,0"), ("3,1,16,0,7,1,1", "3,1,16,0,7,1,0"),
                         ("TRACE_BIRTH: entity=12", "TRACE_BIRTH: entity=91"), ("via_transport=2", "via_transport=0"),
                         ("via_transport=2", "via_transport=1"), ("bots=0", "window_spawns=1 bots=0"),
                         ("known=25,4,6", "known=25,4"), ("native_faction=0", "host=0 native_faction=0"),
                         ("12,0,7,16,1", "12,db34,7,16,1"), ("native_faction=0", "native_faction=1")):
            with self.subTest(old=old, new=new), self.assertRaises(qa.Blocked):
                qa.dropships(text.replace(old, new, 1), 12, active_seconds=480)

    def test_short_journal_one_populated_wave_long_combat_two(self):
        text = warp_journal()
        # One ship has a T and no C or B. Seats alone cannot count as a second wave.
        text = (text.replace("start=3 count=3", "start=3 count=1")
                .replace("C,83100,3,1,14,0,9,17,1|B,83100,3,1,14,78e1497571012c47,0,1,9|", "")
                .replace("CHAOS_TRACE_BIRTH: entity=14 resource=78e1497571012c47\n", "")
                .replace("squids=2", "squids=1").replace("birth=2", "birth=1")
                .replace("seen=6 sent=6", "seen=4 sent=4").replace("births=0,2,0", "births=0,1,0")
                .replace("near=2", "near=1"))
        self.assertEqual(qa.dropships(text, 12, active_seconds=479.9)["carriers"], [16])
        with self.assertRaisesRegex(qa.Blocked, "populated"):
            qa.dropships(text, 12, active_seconds=480)
        with self.assertRaisesRegex(qa.Blocked, "populated"):
            qa.dropships(text.replace("T,81000", "T,480000"), 12)
        # No births after the second launch, so a valid last summary may predate it.
        summary = "CHAOS_SPAWN_SUMMARY: bots=0 squids=1 bugs=0 via_transport=2\n"
        prefix, dispatch, tail = text.replace(summary, "").rpartition("CHAOS_WAVE_DISPATCH:")
        late = prefix + summary.replace("via_transport=2", "via_transport=1") + dispatch + tail
        self.assertEqual(qa.dropships(late, 12)["carriers"], [16])
        for old, new in (("C,2400", "X,2400"), ("12,0,7,16,1", "12,0,7,16,0"),
                         ("12,0,7,16,1", "12,0,7,17,1"), ("T,100", "L,100")):
            with self.assertRaises(qa.Blocked):
                qa.dropships(text.replace(old, new), 12)

    def test_no_time_only_join_wrong_faction_or_multi_ship_double_count(self):
        for old, new in (("droid_invasion", "squid_ships"), ("db90077e76faa025", "75be82ed8592a6b3"),
                         ("C,2400", "X,2400"), ("C,2400,3,0", "C,2400,4,0"), ("C,2400,3,0", "C,2400,3,1"),
                         ("12,0,7,16,1", "13,0,7,16,1"), ("12,0,7,16,1", "12,0,7,17,1"),
                         ("12,0,7,16,1", "12,0,7,16,0"), ("12,0,7,16,1", "12,0,9,16,1"),
                         ("f3a1,0,1,7", "f3a1,0,1,9"), ("f3a1,0,1,7", "f3a1,1,1,7"),
                         ("7,1,1|", "7,1,0|"), ("a6a68d8af177f3a1,0", "cd86,0")):
            with self.subTest(old=old, new=new), self.assertRaises(qa.Blocked):
                qa.dropships(journal().replace(old, new, 1), 12)
        both = journal().replace("ships=1 q=0 count=1", "ships=2 q=0 count=2", 1)
        both = both.replace("event=droid_invasion mode=transport ship=db90077e76faa025 ships=1",
                            "event=squid_ships mode=transport ship=75be82ed8592a6b3 ships=1")
        with self.assertRaises(qa.Blocked):
            qa.dropships(both, 12)

    def test_ledger_negative_controls(self):
        for old, new in [("mode=transport", "mode=breach"), ("dropped=0", "dropped=1"),
                         ("reason=reset", "reason=pending"), ("start=3", "start=4"), ("D12_RATIO", "D1_RATIO"),
                         ("faction=0", "faction=2"), ("0,14,db34", "0,12,db34"),
                         ("B,83100", "Q,83100"), ("0,1,9|", "0,3,9|"), ("bots=2", "bots=1"),
                         ("0,1,7|", "0,1,7"), ("difficulty=12", "difficulty=1"), ("17,0,9", "16,0,9"),
                         ("81000", "810"), ("T,100", "L,100"), ("T,81000", "T,31001"),
                         ("suppressed_birth=0", "suppressed_birth=7")]:
            with self.subTest(old=old, new=new), self.assertRaises(qa.Blocked):
                qa.dropships(journal().replace(old, new), 12)
        with self.assertRaises(qa.Blocked):
            qa.dropships(journal(), 12, 0xdead)
        with self.assertRaises(qa.Blocked):
            qa.dropships(journal(), 1)
        with self.assertRaises(qa.Blocked):
            qa.dropships(journal()*2, 12)

    def test_retired_transport_cannot_claim_later_passengers(self):
        text = warp_journal().replace("count=3 dropped=0", "count=4 dropped=0", 1)
        text = (text.replace("|C,2400", "|L,2200,3,1,16,0,7,1,0|C,2400")
                .replace("start=3", "start=4").replace("seen=6 sent=6", "seen=7 sent=7"))
        with self.assertRaisesRegex(qa.Blocked, "located birth"):
            qa.dropships(text, 12)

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
                "PoseOutput guard installed=1 pins=8 failed=none\n"
                "BIKESHED_POOL_GUARD: installed=1 pins=8 hooks=5 tm_present=1\n"
                "SCENEGRAPH_BOUNDS_GUARD: total=1 parent=0xFFFF action=detach\n"
                "POSE_BOUNDS_GUARD: total=1 node=186 count=106 action=oob_bone_masked_clean")
        qa.clean_trace({qa.CLEAN: text})
        for reason in ["0x5b3345", "0x58eb98", "exe+0x58edfc", "exe+0x615714", "exe+005B3345", "+0xC948A",
                       "exe+0x626296", "guard_intervention=1", "PoseOutput guard installed=0",
                       "MAIN_THREAD_STALL_SAMPLE", "0xc0000005", "UNHANDLED EXCEPTION"]:
            with self.assertRaises(qa.Blocked):
                qa.clean_trace({qa.CLEAN: text, "modloader": reason})
        with self.assertRaises(qa.Blocked):
            qa.clean_trace({qa.CLEAN: text.replace("pins=19", "pins=18")})
        with self.assertRaises(qa.Blocked):
            qa.clean_trace({qa.CLEAN: text.replace("PoseOutput guard installed=1 pins=8 failed=none\n", "")})
        with self.assertRaises(qa.Blocked):
            qa.clean_trace({qa.CLEAN: text.replace("PoseOutput guard installed=1 pins=8", "PoseOutput guard installed=1 pins=7")})
        with self.assertRaises(qa.Blocked):
            qa.clean_trace({qa.CLEAN: text + "\nPoseOutput guard installed=1 pins=8 failed=none"})
        with self.assertRaises(qa.Blocked):
            qa.clean_trace({qa.CLEAN: text + "\nPoseOutput guard installed=1 pins=7 failed=PoseSqtBit"})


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
                       dict(start=134, end=135, text="bile"), dict(start=152, end=153, text="titan")))
        report = qa.speech_report(values, 0, 200)
        self.assertEqual(report["vanilla"], [])
        qa.check_speech(report, "clones")

    def test_full_leak_vocabulary_plurals_and_split_whisper_captions(self):
        for term in ("Devastator", "Devastators", "Automaton", "Automatons", "Factory Striders", "Hulks",
                     "Terminid", "Terminids", "Bile Titans", "Illuminate", "Voteless", "Harvesters",
                     "Ministry of Truth", "Ministry of Defense", "Ministry of Science", "Ministry of Prosperity",
                     "Super Destroyers", "Super Earth", "Hell divers", "SEAF", "S E A F", "Bot Outposts",
                     "Bug Breaches", "Hellpods", "Hell bombs", "Eagle-1", "Pelican-1", "Eagle One",
                     "Pelican one", "fires of their forges"):
            split = qa.words(term).split()
            values = self.segments() + [dict(start=71.+i, end=71.8+i, text=t) for i,t in enumerate(split)]
            report = qa.speech_report(values, 0., 68.)
            with self.subTest(term=term):
                self.assertEqual(report["vanilla"], [{"at": 71., "phrase": " ".join(split)}])
                for mode in qa.MODES:
                    with self.assertRaises(qa.Blocked):
                        qa.check_speech(report, mode)
        values = self.segments() + [dict(start=71., end=75., text="Eaglet 11 seafarer hulking harvesterly")]
        qa.check_speech(qa.speech_report(values, 0, 80), "empire")

    def test_catalogue_leaks_on_bridge_and_in_speech(self):
        panel = np.tile([40., 110., 200.], (18, 18, 1))
        self.assertEqual(qa.words("Ministry of Truth’s order"), "ministry of truth order")
        self.assertEqual(qa.words("Ministry of Truth's order"), "ministry of truth order")
        for phrase in ("Ministry of Truth’s", "Ministry of Truth's", "Ministry of Humanity",
                       "Ministry of Expansion", "Ministry of Unity", "Ministries of Defence",
                       "Super Helldive", "Charger Behemoth", "Charger Behemoths", "Spore Charger",
                       "Spore Chargers", "SES Executor", "S.E.S. Pride of Dawn", "SES <Name>",
                       "D.S.S.", "I.C.E.", "M.O.D.", "L-A-V", "F-R-V", "E-710", "C-01",
                       "Dive, dive again", "Strohmann", "Milky Way", "Quantum Staff", "Berserkers",
                       "Bot", "Eagle 11", "Jet Brigade", "Supercolonies", "Stratagem Jammer",
                       "Cyborgs", "Warp Ships", "Tactical video camera", "HEAVY FUSION REPEATER"):
            with self.subTest(phrase=phrase):
                first, _, tail = phrase.partition(" ")
                segments = [dict(start=1, end=2, text=first), dict(start=2.2, end=3, text=tail)]
                report = qa.speech_report(segments, 0, 4)
                self.assertTrue(report["vanilla"])
                self.assertEqual(report["vanilla"][0]["at"], 2.2 if phrase == "HEAVY FUSION REPEATER" else 1)
                for mode, title, prefix in (("clones", "Republic Fleet Command", "RSD Resolute"),
                                            ("empire", "Imperial Fleet Command", "ISD Executor")):
                    with self.assertRaisesRegex(qa.Blocked, "vanilla speech"):
                        qa.check_speech(report, mode)
                    with self.assertRaisesRegex(qa.Blocked, "vanilla bridge"):
                        qa.bridge_text(mode, title+" "+phrase, prefix, panel)
                    with self.assertRaisesRegex(qa.Blocked, "vanilla bridge"):
                        qa.bridge_text(mode, title, prefix+" "+phrase, panel)
        clean = "debug buggy robotics Bottom Botelho seafood dive to the ground"
        self.assertFalse(qa.speech_report([dict(start=0, end=1, text=clean)], 0, 2)["vanilla"])

    def test_full_native_name_pairs_are_used_on_both_surfaces(self):
        qa.native_leaks.cache_clear()
        qa.CATALOGUE.native_tables.reset_mock()
        line = "Baneful Sentinels"
        self.assertTrue(qa.speech_report([dict(start=0, end=1, text=line)], 0, 2)["vanilla"])
        with self.assertRaisesRegex(qa.Blocked, "vanilla bridge"):
            qa.bridge_text("clones", "Republic Fleet Command "+line, "RSD", None)
        qa.CATALOGUE.native_tables.assert_called_once_with(qa.HF / "game/data")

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
                for i, text in enumerate((name, cta, "Ready to play", "r34-dc5a · v2.9.0", "Active"))]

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
        for code in ("r34-0000 · v2.9.0", "r34-AAAA · v2.5.4", "r33-ab25 · v2.9.0", "v2.9.0"):
            rows = self.screen()
            rows[3]["name"] = code
            with self.assertRaises(qa.Blocked):
                qa.validate_gui(rows, "empire", "", image)

    def test_voice_mod_and_companions(self):
        versions = {qa.WRITER: "0.2.14", qa.CAMERA: "0.1.16", qa.HUD: "0.2.2"}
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
            inventory = baseline_fixture()
            gate.running_guarded_processes.return_value = []
            with (patch.object(qa, "verify_game", return_value={}) as check,
                  patch.object(qa, "read", return_value=inventory), patch.object(qa, "sha", return_value="pin"),
                  patch.object(qa, "journal"), patch.object(qa, "save") as save):
                with self.assertRaises(RuntimeError):
                    with qa.transaction(gate, Path("offline"), lambda: True):
                        raise RuntimeError("user input")
                self.assertEqual(check.call_count, 2)
                self.assertEqual(gate.rollback_transaction.call_count, int(not begin_fails))
                self.assertEqual(gate.verify_against_baseline.call_count, 1 + int(begin_fails or restore_fails))
                self.assertEqual(save.call_args.args[1]["restored"], not (restore_fails or begin_fails))
                self.assertEqual(gate.TX_SNAPSHOT_ITEMS, ("temp",))


class ReleaseInputTests(unittest.TestCase):
    @staticmethod
    def bundle(assembly):
        from verify_published import MARKER
        raw = bytearray(256)
        raw[:2] = b"MZ"
        struct.pack_into("<I", raw, 60, 80)
        raw[80:86] = b"PE\0\0\x64\x86"
        raw[128:160] = MARKER
        packed = zlib.compress(assembly, wbits=-15)
        raw.extend(packed)
        struct.pack_into("<Q", raw, 120, len(raw))
        raw.extend(struct.pack("<iii", 6, 0, 11) + b"\x03app" + bytes(40))
        for name in [b"Clonedivers.dll", *(f"item{i}".encode() for i in range(10))]:
            raw.extend(struct.pack("<qqqBB", 256, len(assembly), len(packed), 1, len(name)) + name)
        return bytes(raw)

    def test_only_named_embedded_resources_from_explicit_bundle(self):
        from package_pins import RES
        expected = {name: qa.sha(qa.RESOURCES / qa.CATALOGS[key]) for name, key in RES.items()}
        catalog = qa.RESOURCES / qa.CATALOGS["gameplay"]
        with scratch() as root, patch.object(qa, "embedded_catalogs", return_value=expected) as inspect:
            exe = root / "Clonedivers.exe"
            dll = b"synthetic assembly"*256
            exe.write_bytes(self.bundle(dll))
            receipt = qa.verify_launcher(exe, catalog)
            inspect.assert_called_once_with(dll)
            self.assertEqual(receipt["sha256"], qa.sha(exe))
            self.assertEqual(set(receipt["catalogs"]), set(qa.CATALOGS.values()))
            for logical in expected:
                inspect.return_value = dict(expected, **{logical: "0"*64})
                with self.assertRaisesRegex(qa.Blocked, "resource mismatch"):
                    qa.verify_launcher(exe, catalog)
            with self.assertRaisesRegex(qa.Blocked, "r31"):
                qa.verify_launcher(exe, qa.RESOURCES / qa.CATALOGS["empire"])
            exe.write_bytes(b"MZ" + b"".join((qa.RESOURCES / name).read_bytes() for name in qa.CATALOGS.values()))
            with self.assertRaises(qa.Blocked):
                qa.verify_launcher(exe, catalog)

    def test_launcher_argument_mandatory_for_all_live_phases(self):
        for phase in (*qa.PHASES[:3], "all"):
            flags = ["--phase", phase, "--out", "qa", "--catalog", "c", "--zips", "z",
                     "--empire-pack", "e", "--clones-pack", "c"]
            with patch("sys.stderr", io.StringIO()), self.assertRaises(SystemExit):
                qa.arguments(flags)
            self.assertEqual(qa.arguments(flags+["--launcher-exe", "rc/Clonedivers.exe"]).launcher_exe,
                             Path("rc/Clonedivers.exe"))

    def test_changed_candidate_or_pins_block_launch_after_staging(self):
        with scratch() as root, patch.object(qa, "RESOURCES", root):
            exe = root / "Clonedivers.exe"
            exe.write_bytes(b"verified candidate")
            for name in qa.CATALOGS.values():
                (root / name).write_bytes(name.encode())
            hashes = {name: qa.sha(root / name) for name in qa.CATALOGS.values()}
            qa.save(root / "prelaunch.json", {"sha256": hashes[qa.CATALOGS["gameplay"]],
                    "launcher": {"path": str(exe), "sha256": qa.sha(exe), "catalogs": hashes}})
            self.assertEqual(qa.staged_launcher(root), exe)
            for path in [*(root / name for name in hashes), exe]:
                expected = path.read_bytes()
                path.write_bytes(b"replacement")
                with self.subTest(changed=path.name), self.assertRaisesRegex(qa.Blocked, "replaced"):
                    qa.staged_launcher(root)
                path.write_bytes(expected)

    def test_preflight_rejects_rehosted_archives_before_local_lookup(self):
        catalog = qa.read(qa.RESOURCES / qa.CATALOGS["gameplay"])
        target = next(a for a in catalog["Artifacts"] if "Th3chef/" in a["Url"])
        prefix = next(a for a in catalog["Artifacts"] if a["Id"] == qa.CHAOS)["Url"].rsplit("/", 1)[0]
        target["Url"] = prefix + "/" + Path(target["Url"]).name
        with self.assertRaisesRegex(qa.Blocked, "changed retained download"):
            qa.artifacts(catalog, [])

    def test_preflight_rejects_stale_r34_archives(self):
        for mid, old in ((qa.SEAF, "1.2.0-clonedivers.48"), (qa.CLEAN, "0.3.9"), (qa.HUD, "0.2.1"),
                         ("clonedivers.starwars-localization", "0.2.25"),
                         ("clonedivers.empire-atst-writer", "0.2.13"), ("local.faster-corpse-cleanup", "1.0.6-clonedivers.21"),
                         (qa.CAMERA, "0.1.15"), (qa.CHAOS, "0.5.107")):
            for field, stale in (("Version", old), ("Sha256", "0"*64), ("ContentHash", "0"*64)):
                catalog = qa.read(qa.RESOURCES / qa.CATALOGS["gameplay"])
                next(row for row in catalog["Artifacts"] if row["Id"] == mid)[field] = stale
                with self.subTest(mod=mid, field=field), self.assertRaisesRegex(qa.Blocked, mid):
                    qa.artifacts(catalog, [])

    def test_pinned_export_rejects_self_consistent_replacements_and_missing_companions(self):
        for name, mode in (("empire", "empire"), ("clones", "commandos")):
            with self.subTest(mode=mode), scratch() as root, patch.object(qa, "RESOURCES", root):
                manifest = root / qa.CATALOGS[mode]
                folder = root / "export"
                folder.mkdir()
                entries, files = [], []
                for suffix in ("", ".stream", ".gpu_resources"):
                    leaf = "9ba626afa44a3aa3.patch_1000" + suffix
                    effective = leaf if name == "empire" else leaf.replace("1000", "0")
                    path = folder / effective
                    path.write_bytes(b"approved")
                    entries.append(dict(name=leaf, size=8, sha256=qa.sha(path), modes=[mode]))
                    files.append(dict(Name=effective, Size=8, Sha256=qa.sha(path)))
                qa.save(manifest, {"pack": dict(version="v", gameBuild=qa.BUILD, files=entries, options=[{"id":"droids"}])})
                qa.save(folder / "manifest.json", {"Guid": qa.PACK[name][0].removeprefix("pack.")})
                receipt = dict(Format=1, Selection=dict(Mode=mode, Texture="full", GameBuild=qa.BUILD,
                               ManifestSha256=qa.sha(manifest), Version="v", Files=files,
                               Options=dict(empire=name == "empire", commandos=name == "clones", droids=True)))
                meta = folder / "clonedivers-export.json"
                qa.save(meta, receipt)
                self.assertEqual(qa.pack_proof(folder, name)["files"], 3)
                del receipt["Selection"]["Options"]["droids"]
                qa.save(meta, receipt)
                with self.assertRaisesRegex(qa.Blocked, "invalid pack options"):
                    qa.pack_proof(folder, name)
                receipt["Selection"]["Options"]["droids"] = True
                qa.save(meta, receipt)
                for row in files:
                    path = folder / row["Name"]
                    path.write_bytes(b"replaced")
                    with self.assertRaisesRegex(qa.Blocked, "release bytes"):
                        qa.pack_proof(folder, name)
                    row["Sha256"] = qa.sha(path)
                    qa.save(meta, receipt)
                    with self.assertRaisesRegex(qa.Blocked, "pinned patch"):
                        qa.pack_proof(folder, name)
                    path.write_bytes(b"approved")
                    row["Sha256"] = qa.sha(path)
                    qa.save(meta, receipt)
                (folder / files.pop()["Name"]).unlink()
                qa.save(meta, receipt)
                with self.assertRaises(qa.Blocked):
                    qa.pack_proof(folder, name)

    def test_both_exports_checked_before_either_moves(self):
        with scratch() as root:
            export = Mock()
            export.resolve.return_value = Mock(drive="D:")
            export.resolve.return_value.iterdir.return_value = []
            args = SimpleNamespace(launcher_exe=Path("rc"), catalog=qa.RESOURCES / qa.CATALOGS["gameplay"],
                                   zips=[], empire_pack=export, clones_pack=export, berserker=qa.BERSERKER)
            with (patch.object(qa, "verify_launcher"), patch.object(qa, "verify_berserker"),
                  patch.object(qa, "artifacts", return_value=({}, {})),
                  patch.object(qa, "HF", Path("C:/qa")), patch.object(qa, "stage_pack") as move,
                  patch.object(qa, "pack_proof", side_effect=[{}, qa.Blocked("bad clones")]) as verify,
                  self.assertRaisesRegex(qa.Blocked, "bad clones")):
                qa.stage(Mock(), "tx", lambda: None, args, "regular", root)
            self.assertEqual(verify.call_count, 2)
            move.assert_not_called()

    def test_pack_export_location_allows_isolated_base_staging_and_rejects_qa_or_onedrive(self):
        base = Path(r"C:\Users\goode\Clonedivers-QA")
        gate = SimpleNamespace(TX_ROOT=base / "v25-work/staging/tx")
        out_dir = base / "wave3/v290-final-01/desktop-gui"
        with (patch.object(qa, "BASE", base),
              patch.object(qa, "HF", base / "qa/r22-24/HellForge"),
              patch.object(qa, "STAGING", base / "v25-work/staging")):
            self.assertTrue(qa.valid_pack_export_location(
                base / "v29-staging/wave3-exports/empire-r75-full", gate, out_dir))
            for bad in (
                base,
                base / "qa/r22-24/HellForge/mods/pack",
                base / "qa/exports",
                base / "v25-work/staging/exports",
                base / "wave3/exports",
                out_dir / "exports",
                Path(r"C:\Users\goode\OneDrive\Desktop\clonedivers\exports"),
                Path(r"C:\temp\exports"),
            ):
                with self.subTest(bad=str(bad)):
                    self.assertFalse(qa.valid_pack_export_location(bad, gate, out_dir))


class TransactionTests(unittest.TestCase):
    """Small real files, the same inventory cardinalities and the gate's rename/rollback contract."""
    def setUp(self):
        self.root = self.enterContext(scratch())
        self.hf = self.root / "qa"
        self.mods = self.hf / "mods"
        self.directory = self.root / "phase"
        self.directory.mkdir()
        self.enterContext(patch.object(qa, "HF", self.hf))
        self.enterContext(patch.object(qa, "BASELINE", self.root / "baseline.json"))
        self.inventory = baseline_fixture()
        qa.save(qa.BASELINE, self.inventory)
        self.expected = {f["path"]: f["sha256"] for f in self.inventory["modsInventory"]["files"]}
        self.assertEqual(len(self.expected), 1427)
        for leaf in self.expected:
            path = self.mods / leaf
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(leaf.encode())
        self.export = self.root / "export"
        self.export.mkdir()
        for name in ("manifest.json", "clonedivers-export.json", "x.patch_0"):
            (self.export / name).write_bytes(b"candidate")
        self.gate = Mock(QA_HELLFORGE=self.hf, TX_ROOT=self.root / "tx", TX_SNAPSHOT_ITEMS=("temp",))
        self.gate.assert_isolated_qa_root = Mock(return_value=self.hf)
        self.gate.running_guarded_processes.return_value = []
        self.gate.begin_transaction.side_effect = self.begin
        self.gate.verify_against_baseline.side_effect = self.verify
        self.gate.rollback_transaction.side_effect = self.rollback
        self.game = self.enterContext(patch.object(qa, "verify_game", return_value={"matches": 135, "files": 135}))

    def begin(self, identifier, manifest):
        self.tx = self.gate.TX_ROOT / identifier
        (self.tx / "snapshot").mkdir(parents=True)
        self.state = self.tx / "tx-state.json"
        qa.save(self.state, {"txId": identifier, "manifestPath": str(manifest), "displacedPackDirs": []})

    def verify(self, manifest, full_mods_hash):
        self.assertTrue(full_mods_hash)
        self.assertEqual(manifest, qa.BASELINE)
        actual = {p.relative_to(self.mods).as_posix(): qa.sha(p) for p in self.mods.rglob("*") if p.is_file()}
        self.assertEqual(actual, self.expected)
        return dict(passed=True, fullModsHash=True, activeProcesses=[], issues=[], steam={"ready": True})

    def rollback(self, identifier, full_verify):
        state = qa.read(self.state)
        self.assertEqual(state["txId"], identifier)
        self.assertTrue(full_verify)
        self.assertEqual(state["modsInventory"], self.inventory["modsInventory"])
        self.assertIn("mods/other", self.gate.TX_SNAPSHOT_ITEMS)
        for folder in reversed(state["displacedPackDirs"]):
            original = self.tx / "displaced_packs" / folder
            current = self.mods / folder
            if original.exists():
                if current.exists():
                    shutil.rmtree(current)
                original.rename(current)
        return {"verification": self.verify(qa.BASELINE, True)}

    def test_fault_at_each_displacement_boundary(self):
        # Interrupt after each real operation. A completed journal must precede the rename.
        real_sync, replace, rename, mkdir, copy = os.fsync, Path.replace, Path.rename, Path.mkdir, shutil.copy2
        for index, folder in enumerate(qa.BASELINE_PACKS):
            for boundary in ("fsync", "commit", "backup-parent", "rename", "mkdir", "copy1", "copy2", "copy3"):
                with self.subTest(pack=folder, stop=boundary):
                    seen = []

                    def step(name):
                        seen.append(name)
                        if name == boundary:
                            raise InterruptedError(boundary)

                    def synced(fd):
                        real_sync(fd)
                        step("fsync")

                    def committed(tmp, path):
                        result = replace(tmp, path)
                        self.assertEqual(path, self.state)
                        self.assertEqual(seen, ["fsync"])
                        step("commit")
                        return result

                    def moved(source, backup):
                        state = qa.read(self.state)
                        self.assertEqual(state["modsInventory"], self.inventory["modsInventory"])
                        self.assertEqual(state["displacements"][-1], {"source": str(source), "backup_path": str(backup)})
                        self.assertIn(folder, state["displacedPackDirs"])
                        self.assertEqual(seen, ["fsync", "commit", "backup-parent"])
                        result = rename(source, backup)
                        step("rename")
                        return result

                    def created(path, *args, **kwargs):
                        mkdir(path, *args, **kwargs)
                        step("mkdir" if path.name == folder else "backup-parent")

                    def copied(src, dst):
                        copy(src, dst)
                        step("copy" + str(sum(x.startswith("copy") for x in seen) + 1))

                    with self.assertRaisesRegex(InterruptedError, boundary):
                        with qa.transaction(self.gate, self.directory, lambda: None) as tx:
                            if index:
                                qa.stage_pack(self.gate, tx, self.export, next(iter(qa.BASELINE_PACKS)), lambda: None)
                            with (patch.object(os, "fsync", synced), patch.object(Path, "replace", committed),
                                  patch.object(Path, "rename", moved), patch.object(Path, "mkdir", created),
                                  patch.object(shutil, "copy2", copied)):
                                qa.stage_pack(self.gate, tx, self.export, folder, lambda: None)
                    status = qa.read(self.directory / "restore.json")
                    self.assertTrue(status["restored"])
                    self.assertEqual((status["after"]["matches"], status["verifyAfter"]["matches"]), (1427, 135))
                    self.assertEqual(self.gate.TX_SNAPSHOT_ITEMS, ("temp",))

    def test_restart_reconciles_unjournaled_backup_and_partial_rollback(self):
        baseline = qa.inventory(self.inventory)
        original = qa.sha(qa.BASELINE)
        for case in ("lost-intent", "torn-state", "missing-state", "candidate-removed", "part-restored"):
            with self.subTest(crash=case):
                identifier = "v255-" + qa.uuid.uuid4().hex
                self.begin(identifier, qa.BASELINE)
                qa.journal(self.gate, identifier, baseline, original)
                stale = self.state.read_bytes()
                for folder in qa.BASELINE_PACKS:
                    qa.stage_pack(self.gate, identifier, self.export, folder, lambda: None)
                if case == "lost-intent":
                    self.state.write_bytes(stale)
                elif case == "torn-state":
                    self.state.write_bytes(b'{"displaced')
                elif case == "missing-state":
                    self.state.unlink()
                else:
                    shutil.rmtree(self.mods / folder)
                    if case == "part-restored":
                        (self.tx / "displaced_packs" / folder).rename(self.mods / folder)
                qa.save(self.directory / "restore.json", dict(txId=identifier, armed=True,
                                                             baselineSha256=original, restored=False))
                qa.recover_transaction(self.gate, self.directory)
                self.assertTrue(qa.read(self.directory / "restore.json")["restored"])
                with self.assertRaises(qa.Blocked):
                    qa.recover_transaction(self.gate, self.directory)

    def test_interrupt_after_rollback_cannot_leave_a_pass_receipt(self):
        def interrupted(*args, **kwargs):
            self.rollback(*args, **kwargs)
            raise KeyboardInterrupt

        self.gate.rollback_transaction.side_effect = interrupted
        with self.assertRaises(KeyboardInterrupt):
            with qa.transaction(self.gate, self.directory, lambda: None) as tx:
                for folder in qa.BASELINE_PACKS:
                    qa.stage_pack(self.gate, tx, self.export, folder, lambda: None)
        receipt = qa.read(self.directory / "restore.json")
        self.assertFalse(receipt["restored"])
        self.assertEqual((receipt["after"]["matches"], receipt["verifyAfter"]["matches"]), (1427, 135))
        self.gate.rollback_transaction.side_effect = self.rollback
        qa.recover_transaction(self.gate, self.directory)
        self.assertTrue(qa.read(self.directory / "restore.json")["restored"])

    def test_launcher_failure_and_slow_termination_quiesce_before_rollback(self):
        timeline = []
        app, handle = Mock(pid=111), Mock()
        app.is_running.side_effect = lambda: "kill" not in timeline
        app.terminate.side_effect = lambda: timeline.append("terminate")
        app.kill.side_effect = lambda: timeline.append("kill")
        handle.Close.side_effect = lambda: timeline.append("closed")

        def wait(timeout):
            timeline.append("wait")
            if app.is_running():
                raise TimeoutError("still running")
            return 1

        def rollback(*args, **kwargs):
            self.assertFalse(app.is_running())
            timeline.append("rollback")
            return self.rollback(*args, **kwargs)

        app.wait.side_effect = wait
        self.gate.rollback_transaction.side_effect = rollback
        modules = {"win32gui": Mock(), "win32con": Mock(), "win32process": Mock()}
        with self.assertRaisesRegex(TimeoutError, "still running"):
            with qa.transaction(self.gate, self.directory, lambda: None) as tx:
                for folder in qa.BASELINE_PACKS:
                    qa.stage_pack(self.gate, tx, self.export, folder, lambda: None)
                with (patch.dict(qa.sys.modules, modules), patch.object(qa, "wmi", return_value=app),
                      patch.object(qa, "staged_launcher", return_value=Path("rc/Clonedivers.exe")),
                      patch.object(qa, "process_handle", return_value=handle),
                      patch.object(qa, "gui_window", side_effect=RuntimeError("UIA failed")),
                      patch.object(qa, "exit_code", side_effect=lambda *_: timeline.append("exited"))):
                    qa.gui_phase(lambda: None, Mock(), self.directory, {})
        self.assertEqual(timeline, ["terminate", "wait", "kill", "wait", "exited", "closed", "rollback"])
        receipt = qa.read(self.directory / "restore.json")
        self.assertTrue(receipt["restored"])
        self.assertEqual((receipt["after"]["matches"], receipt["verifyAfter"]["matches"]), (1427, 135))

    def test_readonly_staged_pack_shards_roll_back_cleanly(self):
        packs = tuple(qa.BASELINE_PACKS)
        displaced_pack, untouched_pack = packs[0], packs[1]
        untouched_shard = next(p for p in (self.mods / untouched_pack).iterdir() if p.is_file())
        os.chmod(untouched_shard, qa.stat.S_IREAD)
        for p in self.export.iterdir():
            os.chmod(p, qa.stat.S_IREAD)
        extra = self.mods / "untracked-readonly.patch_0"

        def rollback_with_untracked_unlink(*args, **kwargs):
            if extra.exists():
                extra.unlink()  # fails with PermissionError on Windows unless clear_rollback_readonly cleared ReadOnly
            return self.rollback(*args, **kwargs)

        self.gate.rollback_transaction.side_effect = rollback_with_untracked_unlink
        try:
            with qa.transaction(self.gate, self.directory, lambda: None) as tx:
                qa.stage_pack(self.gate, tx, self.export, displaced_pack, lambda: None)
                for staged in (self.mods / displaced_pack).iterdir():
                    os.chmod(staged, qa.stat.S_IREAD)
                extra.write_bytes(b"extra")
                os.chmod(extra, qa.stat.S_IREAD)
            receipt = qa.read(self.directory / "restore.json")
            self.assertTrue(receipt["restored"])
            self.assertFalse(extra.exists())
            self.assertEqual((receipt["after"]["matches"], receipt["verifyAfter"]["matches"]), (1427, 135))
            self.assertFalse(bool(untouched_shard.stat().st_mode & qa.stat.S_IWRITE))
        finally:
            self.gate.rollback_transaction.side_effect = self.rollback
            if extra.exists():
                os.chmod(extra, qa.stat.S_IREAD | qa.stat.S_IWRITE)
                extra.unlink()
            os.chmod(untouched_shard, qa.stat.S_IREAD | qa.stat.S_IWRITE)
            for p in self.export.iterdir():
                os.chmod(p, qa.stat.S_IREAD | qa.stat.S_IWRITE)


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
        frame = Image.new("RGB", (1280, 720), (58, 64, 74))
        frame.paste((220, 230, 240), (632, 326, 668, 334))
        with self.assertRaises(qa.Blocked):
            qa.check_scene("atte_45", "clones", frame, boxes, lambda _: "Mounted")
        frame.paste((78, 84, 97), (0, 0, 1280, 270))
        with self.assertRaises(qa.Blocked):
            qa.check_scene("atte_45", "clones", frame, boxes, lambda _: "Mounted")
        frame = textured_scene()
        frame.paste((220, 230, 240), (632, 326, 668, 334))
        result = qa.check_scene("atte_45", "clones", frame, boxes, lambda _: "Mounted")
        self.assertLess(result["reticleError"], .025)
        with self.assertRaises(qa.Blocked):
            qa.check_scene("atte_49", "clones", frame, boxes, lambda _: "Press to dive into prone")
        with self.assertRaises(qa.Blocked):
            qa.converge_geometry(boxes["reticle"], (.8, .66, .84, .68))

    def test_distinct_muzzle_bolt_and_impact_progression(self):
        first = textured_scene()
        last = first.copy()
        muzzle, bolt, impact = (.25, .55, .30, .6), (.36, .50, .39, .54), (.495, .44, .515, .48)
        first.paste((246, 203, 145), (335, 404, 355, 422))
        first.paste((120, 225, 251), (467, 366, 480, 372))
        last.paste((250, 245, 199), (640, 323, 656, 337))
        qa.check_scene("atte_49_muzzle", "clones", first, dict(muzzle=muzzle, bolt=bolt), lambda _: "Mounted")
        hot = qa.gun_progression(first, last, muzzle, bolt, impact)
        self.assertGreater(min(hot.values()), 6)
        for a, b, marker in ((last, first, bolt), (first, first, bolt), (first, last, impact),
                             (first, last, (.9, .4, .95, .45)), (first, last, (.43, .48, .46, .53))):
            with self.assertRaises(qa.Blocked):
                qa.gun_progression(a, b, muzzle, marker, impact)
        # A new hash from a changing corner cannot turn a static HUD into a shot.
        stale = first.copy()
        stale.paste((250, 245, 199), (0, 0, 180, 80))
        with self.assertRaises(qa.Blocked):
            qa.gun_progression(first, stale, muzzle, bolt, impact)

    def test_two_flat_bands_and_bright_cross_stamps_are_not_atte_shots(self):
        muzzle, bolt = (.25, .55, .30, .60), (.36, .50, .39, .54)
        reticle, impact = (.48, .44, .50, .48), (.50, .44, .52, .48)

        def cross(image, x, y):
            image.paste("white", (x-7, y-1, x+8, y+2))
            image.paste("white", (x-1, y-7, x+2, y+8))

        flat = Image.new("RGB", (1280, 720), (39, 37, 30))
        flat.paste((70, 90, 125), (0, 0, 1280, 240))
        for background in (flat, textured_scene()):
            first, last = background.copy(), background.copy()
            cross(first, 352, 414)
            cross(first, 480, 374)
            cross(last, 627, 331)
            cross(last, 653, 331)
            if background is flat:
                for image in (first, last):
                    with self.assertRaisesRegex(qa.Blocked, "world texture"):
                        qa.world_image(image)
            else:
                qa.world_image(first)
                qa.world_image(last)
            for exo in ("atte_45", "atte_49"):
                with self.assertRaises(qa.Blocked):
                    qa.check_scene(exo+"_muzzle", "clones", first, dict(muzzle=muzzle, bolt=bolt), lambda _: "")
                with self.assertRaises(qa.Blocked):
                    qa.check_scene(exo, "clones", last, dict(reticle=reticle, impact=impact), lambda _: "")
            with self.assertRaises(qa.Blocked):
                qa.gun_progression(first, last, muzzle, bolt, impact)
        # Texture elsewhere in the scene cannot excuse a flat pasted aim patch.
        last.paste((45, 45, 45), (590, 290, 700, 370))
        cross(last, 627, 331)
        last.paste("white", (646, 324, 662, 340))
        with self.assertRaisesRegex(qa.Blocked, "flat background"):
            qa.check_scene("atte_45", "clones", last, dict(reticle=reticle, impact=impact), lambda _: "")

    def test_hud_only_and_flat_gray_never_enter_capture(self):
        game = CombatTests.game()
        game.pid, game.dir, game.index, game.tracking = 123, Path("offline"), 0, None
        capture = Mock()
        image = Image.new("RGB", (1280, 720), "gray")
        with (patch.dict(qa.sys.modules, {"hd2h": SimpleNamespace(capture=capture)}),
              patch.object(qa.Image, "open") as opened, patch.object(qa, "sha", return_value="f"*64)):
            opened.return_value.__enter__.return_value = image
            capture.shoot.return_value = {"detail": 2., "world": False}
            with self.assertRaises(qa.Blocked):
                game.capture("atte_45")
            self.assertIsNone(game.capture("hellpod"))
            capture.shoot.return_value = {"detail": 5., "world": True}
            with self.assertRaises(qa.Blocked):
                game.capture("atte_49")
            self.assertEqual(game.report["frames"], {})
            image.paste((36, 54, 81), (0, 0, 640, 720))
            with self.assertRaises(qa.Blocked):
                game.capture("atte_49")
            opened.return_value.__enter__.return_value = textured_scene()
            game.capture("atte_49")
            self.assertIs(game.report["frames"]["atte_49"][0]["world"], True)

    def test_smoothed_terrain_retains_texture_but_one_axis_stripes_do_not(self):
        y, x = np.indices((720, 1280), dtype=np.float32)
        smooth = 95 + 9*np.sin(x/12) + 11*np.cos(y/12)
        qa.world_image(Image.fromarray(smooth.astype(np.uint8)).convert("RGB"))
        for axis in (x, y):
            stripes = 95 + 25*np.sin(axis/5)
            with self.assertRaisesRegex(qa.Blocked, "world texture"):
                qa.world_image(Image.fromarray(stripes.astype(np.uint8)).convert("RGB"))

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
        row = {"png": "frame.png", "sha256": "b"*64, "ns": 1000, "world": True}
        report = {"mode": "empire", "frames": {"officer": [row]}}
        proof = dict(row, observed="Visibly armored bridge officer", passed=True)
        with patch.object(qa, "sha", return_value="b"*64):
            self.assertEqual(qa.reviewed_frame(Path("offline"), report, "officer", proof)[1], 1000)
            for bad in [dict(proof, png="other.png"), dict(proof, observed=""), dict(proof, sha256="0"*64),
                        dict(proof, passed=False), dict(proof, passed=None), dict(proof, passed="true")]:
                with self.assertRaises(qa.Blocked):
                    qa.reviewed_frame(Path("offline"), report, "officer", bad)
            with self.assertRaises(qa.Blocked):
                qa.reviewed_frame(Path("offline"), {"mode": "empire", "frames": {"officer": [dict(row, world=False)]}},
                                  "officer", proof)
        with patch.object(qa, "sha", return_value="a"*64), self.assertRaises(qa.Blocked):
            qa.reviewed_frame(Path("offline"), report, "officer", proof)

    def test_two_physical_rows(self):
        empty = Image.new("L", (1280, 720), color=20)
        full = empty.copy()
        positions = [(x, 529) for x in (63, 120, 177, 234, 291)] + [(x, 586) for x in (63, 120, 177, 234)]
        for i, (x, y) in enumerate(positions):
            icon = Image.fromarray(np.random.default_rng(i).integers(0, 245, size=(38, 38), dtype=np.uint8))
            full.paste(icon, (x-19, y-19))
        self.assertEqual(len(qa.visible_slots(empty, full)), 9)
        for x, y in positions:
            missing = full.copy()
            missing.paste(20, (x-19, y-19, x+19, y+19))
            missing.paste(icon, (272, 567))  # A booster never substitutes for a stratagem.
            with self.subTest(position=(x, y)), self.assertRaises(qa.Blocked):
                qa.visible_slots(empty, missing)
        for broken in [empty, full.copy()]:
            if broken is not empty:
                broken.paste(broken.crop((44, 510, 82, 548)), (101, 510))
            with self.assertRaises(qa.Blocked):
                qa.visible_slots(empty, broken)
        for slots in (4, 8, 9):
            qa.briefing_slots([27, 10, 63, 18, 65, 116, 118, 4, 83][:slots])
        for values in ([27, 10, 1, 1], [27, 10, 2, 4], [27, 10, 63, 63], [27, 10, 63, 0],
                       [27, 2, 3, 4], [10, 27], [10, 27, 1, 0], [10, 27, 1, 3]):
            with self.assertRaises(qa.Blocked):
                qa.briefing_slots(values)

    def test_prep_never_clicks_a_slot_through_the_open_catalogue(self):
        for mode, fighter, exos, squad in (
                ("clones", "ARC-170", ["AT-TE Scout Walker", "AT-TE Heavy Walker"], "Republic Clone Squad"),
                ("empire", "TIE", ["AT-ST Scout Walker", "AT-ST Assault Walker"], "Imperial Squad Reinforcement")):
            with self.subTest(mode=mode), scratch() as folder, patch.object(qa.time, "sleep"):
                game = CombatTests.game()
                game.mode, game.driver, game.ctrl, game.route = mode, Mock(), Mock(), {}
                game.driver.probe.loadout.return_value = dict(screen=5, phase=0, host=1, exiting=0,
                                                              aborted=0, launching=0)
                labels = [*exos, "Sustained Beam Cannon", fighter+" Airstrike", fighter+" Cluster Bomb",
                          squad, "Turbolaser Precision Strike", "Turbolaser Gatling Barrage", "Flak Airburst Strike"]
                ids = [27, 10, 63, 18, 65, 150, 118, 4, 83]
                slots, clicks = [], []
                opened = False
                image = Image.new("L", (1280, 720), 20)

                def act(*, click):
                    nonlocal opened
                    self.assertFalse(opened, "slot click fell in the catalogue")
                    self.assertNotEqual(click, [291, 586])
                    clicks.append(click)
                    opened = True

                def key(key, *args):
                    nonlocal opened
                    self.assertTrue(opened, "sent picker input to the closed loadout")
                    if key == "SPACE":
                        x, y = clicks[-1]
                        icon = np.random.default_rng(len(slots)).integers(0, 245, (38, 38), dtype=np.uint8)
                        image.paste(Image.fromarray(icon), (x-19, y-19))
                        slots.append(ids[len(slots)])
                        opened = len(slots) not in (5, 9)
                    elif key == "ESC":
                        opened = False
                    else:
                        self.assertEqual(key, "Z")

                def capture(scene):
                    if scene in ("drop_empty", "drop_prep"):
                        self.assertFalse(opened)
                        path = folder / (scene+".png")
                        image.save(path)
                        return path
                    self.assertTrue(opened)
                    return labels[len(slots)]

                game.act, game.key, game.capture, game.text = act, key, capture, lambda text: text
                game.ctrl.call.side_effect = lambda _: dict(
                    stratagems=[s for s in slots if s <= 149], life=3, state=3, avatar=7)
                game.prep()
                self.assertEqual(game.report["slots"], [27, 10, 63, 18, 65, 118, 4, 83])
                self.assertEqual(qa.doubled_loadout(
                    "Drop Prep 5+4 peer=1\nmission build before=9 native=14 after=14 live_diff=12 first=5 "
                    "types=[124,145,33,123,128,27,10,63,18,65,150,118,4,83]\n",
                    game.report["slots"]), ids)
                self.assertEqual(clicks, [[63+57*i, 529] for i in range(5)]+[[63+57*i, 586] for i in range(4)])
                self.assertEqual(len(game.report["iconChanges"]), 9)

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
                 "PoseOutput guard installed=1 pins=8 failed=none\n"
                 "BIKESHED_POOL_GUARD: installed=1 pins=8 hooks=5\n")
        camera = "ready v0.1.16\nECP_LAMBDA wing pair active entity=22 height=48\n"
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
        with self.assertRaises(qa.Blocked):
            qa.native_observations(logs, report)
        mount_report(logs, report)
        qa.native_observations(logs, report)
        with self.assertRaises(qa.Blocked):
            qa.native_observations({**logs, qa.WRITER: writer}, report)
        with self.assertRaises(qa.Blocked):
            qa.native_observations({**logs, qa.CAMERA: logs[qa.CAMERA].replace("added=2", "added=3")}, report)
        report["frames"]["atte_45"][0]["startNs"] = 59
        with self.assertRaises(qa.Blocked):
            qa.native_observations(logs, report)

    def test_frame_binding_and_log_truncation(self):
        evidence = qa.dropships(journal(), 12)
        one, two = filmed_passengers(evidence)
        berserker = combat_frame(30_000_000_000, 312, "a6a68d8af177f3a1")
        report = wave_report(evidence, one, two, berserker)
        report["frames"]["wave_1"] += [two, {"ship": 18}]
        report["frames"]["berserker"] += [two, {"ship": 18}]
        qa.bind_waves(report)
        self.assertEqual(report["frames"]["berserker"], [berserker])
        self.assertEqual(report["frames"]["wave_1"], [one])
        passenger = one["located"][0]
        for bad in (two, dict(one, dispatch=2), dict(one, zone=9), dict(one, missionEpoch=4),
                    dict(one, ship=17), dict(one, shipResource="d84ffc32a6e640a8"),
                    dict(one, shipPosition=[0, 0, 3]), dict(one, playerPosition=[0, 0, 8]),
                    dict(one, located=[]), dict(one, located=two["located"]),
                    dict(one, located=[dict(passenger, position=None)]),
                    dict(one, located=[dict(passenger, position=[1., 2., float("nan")])]),
                    dict(one, located=[dict(passenger, position=[47, 2, 0])]),
                    dict(one, located=[dict(passenger, position=[1, 2, 10])]),
                    dict(one, located=[dict(passenger, resource="000000000000cd86")])):
            with self.subTest(bad=bad), self.assertRaises(qa.Blocked):
                qa.bind_waves(wave_report(evidence, bad, two, berserker))
        with self.assertRaises(qa.Blocked):
            qa.bind_waves(wave_report(evidence, one, one, berserker))
        with self.assertRaises(qa.Blocked):
            qa.fresh_text("old", "replacement\n")

    def test_native_unloads_need_fresh_nearby_ground_hostiles_and_separate_live_berserker(self):
        evidence = qa.dropships(warp_journal(), 12)
        one = combat_frame(10_000_000_000, 601, "1111111111111111", ship=60, shipResource="db90077e76faa025",
                           arrivalNs=8_000_000_000, shipPosition=[0, 0, 5])
        two = combat_frame(40_000_000_000, 602, "2222222222222222", ship=61, shipResource="d84ffc32a6e640a8",
                           arrivalNs=38_000_000_000, shipPosition=[0, 0, 5])
        one["located"][0]["position"] = [27, 36, 3]  # exactly 45m horizontally
        berserker = combat_frame(28_000_000_000, 603, COPY)
        qa.bind_waves(wave_report(evidence, one, two, berserker))
        passenger = one["located"][0]
        for row in (dict(passenger, firstSeenNs=one["arrivalNs"]), dict(passenger, firstSeenNs=1),
                    dict(passenger, position=[27.01, 36, 3]), dict(passenger, position=[2, 2, 3.1]),
                    dict(passenger, entity=60), dict(passenger, resource=qa.WARP_SHIP),
                    dict(passenger, health=dict(life=2, current=0, maximum=30))):
            with self.subTest(row=row), self.assertRaises(qa.Blocked):
                qa.bind_waves(wave_report(evidence, dict(one, located=[row]), two, berserker))
        for bad in (dict(two, ship=60), dict(two, arrivalNs=37_999_999_999), dict(two, ns=39_999_999_999),
                    dict(two, shipResource=qa.WARP_SHIP), dict(two, shipPosition=[0, 0, 3]), dict(two, dispatch=1),
                    dict(two, ship=two["avatar"]), dict(two, shipPosition=[2, 2, 95]),
                    dict(two, located=[dict(two["located"][0], entity=601)])):
            with self.assertRaises(qa.Blocked):
                qa.bind_waves(wave_report(evidence, one, bad, berserker))
        target = berserker["located"][0]
        for bad in (dict(berserker, ns=0), dict(berserker, observedNs=1), dict(berserker, world=False),
                    dict(berserker, located=[]), dict(berserker, located=[dict(target, position=None)]),
                    dict(berserker, located=[dict(target, resource="1234567812345678")]),
                    dict(berserker, located=[dict(target, health=dict(life=1, current=0, maximum=30))])):
            with self.assertRaises(qa.Blocked):
                qa.bind_waves(wave_report(evidence, one, two, bad))
        unverified = qa.dropships(warp_journal().replace(REGISTRATION, ""), 12)
        with self.assertRaises(qa.Blocked):
            qa.bind_waves(wave_report(unverified, one, two, berserker))
        with self.assertRaises(qa.Blocked):
            qa.bind_waves(wave_report(dict(evidence, otherSources=[601]), one, two, berserker))
        # The same passenger on an exact ledger chain does not need the fresh-arrival fallback.
        warp = filmed_passengers(evidence)[1]
        warp["located"][0]["firstSeenNs"] = 2
        qa.bind_waves(wave_report(evidence, one, warp, berserker))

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
        for contraction in ("Helldivers'll", "Cyborgs'll", "Helldivers're", "Ministry of Truth’s"):
            self.assertTrue(qa.speech_report([dict(start=1, end=2, text=contraction)], 0, 5)["vanilla"], contraction)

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

    def record_unloads(self, game, clock):
        """Use the separate tactical (health) and nearby (resource) readbacks from hd2h."""
        base = clock[0]
        game.report["combatStartNs"] = base
        tracked = {"first": {}, "arrivals": {}, "counts": Counter(), "seen": set()}
        game.log = Mock(return_value=warp_journal())
        game.view, game.nearby = Mock(), Mock()
        old = dict(entity=600, resource="1111111111111111", position=[3, 4, 0])
        new = dict(old, entity=601)
        native = dict(entity=60, resource="db90077e76faa025", position=[3, 4, 9])
        warp = dict(entity=17, resource=qa.WARP_SHIP, position=[2, 4, 12])
        squids = dict(old, entity=14, resource="78e1497571012c47")

        def sample(seconds, nearby, dead=()):
            clock[0] = base+seconds*1_000_000_000
            game.nearby.return_value = nearby
            targets = [dict(entity=r["entity"], position=r["position"], distance=5, mask=2,
                            health=dict(life=1, current=0 if r["entity"] in dead else 20, maximum=30))
                       for r in nearby if r["resource"] not in qa.CARRIER_SHIPS]
            state = dict(ready=True, state=4, life=3, avatar=91, position=[0, 0, 0],
                         health=dict(current=80, maximum=100), targets=targets)
            game.view.return_value = state
            game.waves(state, tracked)

        sample(1, [old])
        sample(2, [old, dict(native, position=[3, 4, 3])])
        sample(3, [old, native])
        self.assertFalse(tracked["seen"])
        sample(5, [old, native, new])
        self.assertEqual(tracked["seen"], {60})
        self.assertEqual([r["entity"] for r in game.report["frames"]["wave_1"][0]["located"]], [601])
        sample(8, [dict(old, entity=620, resource=COPY)], dead=(620,))
        self.assertNotIn("berserker", game.report["frames"])
        sample(10, [dict(old, entity=621, resource=COPY)])
        sample(37, [squids])
        sample(42, [warp, squids])
        self.assertEqual(tracked["seen"], {60, 17})
        self.assertIsNone(game.tracking)
        game.report.update(transportIds=sorted(tracked["seen"]), activeSeconds=480, finishedNs=base+490_000_000_000)
        game.report["combat"] = [dict(action="fight", startNs=base+i*10**9, endNs=base+(i+1)*10**9,
                                      target=100+i%3, alive=True) for i in range(480)]

    def test_board_251ms_input_through_events_and_capture_receipt(self):
        directory = self.enterContext(scratch()) / "clones-d12"
        (directory/"frames").mkdir(parents=True)
        (directory/"logs").mkdir()
        game = CombatTests.game()
        del game.event  # Exercise Game.event, Game.act, Game.board and Game.capture together.
        game.dir, game.events, game.lock = directory, directory/"events.jsonl", threading.Lock()
        game.pid, game.mode, game.index, game.tracking = 123, "clones", 0, None
        game.driver = Mock()
        game.ctrl = Mock(config={"entity_layout": {"capacity": 100, "records_offset": 256}})
        game.approach = game.aim = Mock(return_value=True)
        game.text = Mock(return_value="[E] Enter AT-TE")
        game.report.update(mounts=[], phase=directory.name, txId="offline", mode="clones", d3d12=True,
                           renderer=["dxgi.dll", "d3d12.dll", "d3d12core.dll"], difficulty=12,
                           briefing="12 - ULTRAKILL", slots=[27, 10, 63, 18, 65, 118, 4, 83],
                           exit=dict(shutdown="unassisted-quit", dumps=0, game=0, runner=0))
        clock, tick = [1], 50_200_000
        self.enterContext(patch.object(qa.time, "perf_counter_ns", side_effect=lambda: clock[0]))
        image = textured_scene()

        def shoot(pid, path):
            image.putpixel((0, 0), (game.index, 1, 2))
            image.save(path, compress_level=1)
            clock[0] += 2*tick
            return {"world": True, "detail": 1}

        self.enterContext(patch.dict(qa.sys.modules, {"hd2h": SimpleNamespace(capture=SimpleNamespace(shoot=shoot))}))
        empty = game.capture("drop_empty")
        for i, (x, y) in enumerate(qa.DROP_SLOTS):
            icon = np.random.default_rng(i).integers(0, 245, (38, 38), dtype=np.uint8)
            image.paste(Image.fromarray(icon), (x-19, y-19))
        full = game.capture("drop_prep")
        with Image.open(empty) as before, Image.open(full) as after:
            game.report["iconChanges"] = qa.visible_slots(before, after)

        def perform(*, keys, seconds, before_send):
            self.assertEqual((keys, seconds), (("E",), .1))
            before_send()
            clock[0] += 251_000_000

        game.input.perform.side_effect = perform
        logs = {
            qa.CLEAN: ("SceneGraph guard installed=1 pins=19 failed=none\n"
                       "RenderWait guard installed=1 pins=18 failed=none\n"
                       "PoseOutput guard installed=1 pins=8 failed=none\n"
                       "BIKESHED_POOL_GUARD: installed=1 pins=8 hooks=5\n"),
            qa.CAMERA: "",
            qa.HUD: HUD_LOG,
            qa.CHAOS: warp_journal(),
            qa.DOUBLED: ("Drop Prep 5+4 peer=1\n"
                         "mission build before=9 native=14 after=14 live_diff=12 first=5 "
                         "types=[124,145,33,123,128,27,10,63,18,65,150,118,4,83]\n"),
        }
        for handle, resource in enumerate((PATRIOT, EMANCIPATOR), 42):
            base = (handle-41)*10_000_000_000
            camera, hud, delivery, _, trigger = mount_fixture(resource, handle, base, tick)
            probe = game.driver.probe
            probe.g.return_value, probe._hashed.return_value = 65536, 3
            probe.read.return_value = struct.pack("<QII", int(resource, 16), delivery["entity"], handle)
            game.nearby = Mock(return_value=[dict(delivery, position=[2, 3, 4])])
            clock[0] = delivery["ns"]
            game.event("delivered", entity=delivery["entity"], resource=resource, unitRef=handle, deliveryNs=clock[0])
            prior = logs[qa.CAMERA]
            samples = iter([prior, prior+"".join(camera.splitlines(keepends=True)[:2])])

            def read_camera(_):
                clock[0] += tick
                return next(samples)

            game.log = read_camera
            clock[0] = base+17*tick
            start, hatch = game.board(delivery)
            self.assertEqual(hatch["endNs"]-hatch["startNs"], 251_000_000)
            for n in (72, 89):
                clock[0] = base+n*tick
                game.capture(trigger["weapon"], trigger["weapon"]+"_muzzle")
            game.event("trigger", **trigger)
            proof = qa.mounted(camera, hud, delivery, hatch, trigger)
            logs[qa.CAMERA] += camera
            proof.update(cameraStart=len(start), cameraEnd=len(logs[qa.CAMERA]), hudEnd=len(hud))
            game.report["mounts"].append(proof)
        self.record_unloads(game, clock)
        qa.save(directory/"actions.json", game.report)
        report = game.report
        report["dropships"] = qa.dropships(logs[qa.CHAOS], 12, active_seconds=480)
        qa.bind_waves(report)
        for mid, text in logs.items():
            (directory/"logs"/f"mod-{mid}.log").write_text(text, encoding="utf-8", newline="\n")
        report["logHashes"] = {p.name: qa.sha(p) for p in (directory/"logs").iterdir()}
        qa.save(directory/"restore.json", dict(txId="offline", restored=True,
                after=dict(matches=1427, files=1427, fullModsHash=True),
                verifyAfter=dict(matches=135, files=135, build=qa.BUILD)))
        qa.save(directory/"prelaunch.json", {})
        report["audio"] = {}
        for name in ("system-audio.wav", "system-audio.json"):
            (directory/name).write_bytes(b"offline receipt fixture")
            report["audio"][name] = qa.sha(directory/name)
        report.update(restore=qa.sha(directory/"restore.json"), prelaunch=qa.sha(directory/"prelaunch.json"),
                      eventsSha256=qa.sha(game.events), actionsSha256=qa.sha(directory/"actions.json"))
        qa.save(directory/"capture.json", report)
        receipt = qa.capture_receipt(directory)
        self.assertEqual(receipt["mounts"], report["mounts"])
        self.assertEqual(receipt["frames"]["wave_1"][0]["ship"], 60)
        self.assertEqual(receipt["frames"]["wave_2"][0]["ship"], 17)
        self.assertEqual(receipt["frames"]["berserker"][0]["located"][0]["resource"], COPY)
        qa.save(directory/"capture.json", dict(report, slots=report["slots"][:4]))
        with self.assertRaisesRegex(qa.Blocked, "Drop Prep IDs"):
            qa.capture_receipt(directory)
        qa.save(directory/"capture.json", dict(report, iconChanges=[1.0]*9))
        with self.assertRaisesRegex(qa.Blocked, "Drop Prep icons"):
            qa.capture_receipt(directory)
        # Wrong-faction Bug/Squid ledger births or loading flat frames cannot pass or crash background capture.
        bug_evidence = qa.carrier_evidence(
            warp_journal(), closed=True,
            events=[*qa.bot_ledger(warp_journal()), ("B", 99000, 1, "2", 601, 0x9999999999999999, 0, 1, 0)])
        self.assertIn(601, bug_evidence["otherSources"])
        self.assertIn("9999999999999999", bug_evidence["nonBotResources"])
        with self.assertRaises(qa.Blocked):
            qa.bind_waves(wave_report(bug_evidence, combat_frame(
                10_000_000_000, 601, "9999999999999999", ship=60, shipResource="db90077e76faa025",
                arrivalNs=8_000_000_000, shipPosition=[0, 0, 5]),
                filmed_passengers(bug_evidence)[1], combat_frame(28_000_000_000, 603, COPY)))
        flat = Image.new("RGB", (1280, 720), (15, 20, 30))
        with patch.dict(qa.sys.modules, {"hd2h": SimpleNamespace(capture=SimpleNamespace(
                shoot=lambda pid, path: (flat.save(path), {"world": True, "detail": 1})[1]))}):
            self.assertIsNone(game.capture("fleet"))
            with self.assertRaises(qa.Blocked):
                game.capture("bridge")
        events = qa.read_events(directory)
        # Even a rehashed event stream cannot promote a pre-existing passenger or shorten the E receipt.
        for kind, why in (("sightings", "changed first sighting"), ("input", "unbound input")):
            changed = [dict(e) for e in events]
            row = next(e for e in changed if e["event"] == kind)
            if kind == "input":
                row["endNs"] = row["startNs"]+100_000_000
            else:
                row["entities"] = [*row["entities"], 601]
            game.events.write_text("".join(json.dumps(e)+"\n" for e in changed), encoding="utf-8")
            qa.save(directory/"capture.json", dict(report, eventsSha256=qa.sha(game.events)))
            with self.assertRaisesRegex(qa.Blocked, why):
                qa.capture_receipt(directory)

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
        game = CombatTests.game()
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
        game.waves = lambda state, tracked: tracked["seen"].update([16, 17])
        game.log = Mock(side_effect=[journal().split("T,81000")[0].rsplit("CHAOS_LEDGER:", 1)[0], journal()])
        footage = filmed_passengers(qa.dropships(journal(), 12), offset=int(clock[0]*1e9))
        game.report["frames"] = {"wave_1": footage, "wave_2": footage,
                                "berserker": [combat_frame(1_060_000_000_000, 33, "a6a68d8af177f3a1")]}
        with patch.object(qa.time, "monotonic", side_effect=lambda: clock[0]), \
             patch.object(qa.time, "perf_counter_ns", side_effect=lambda: int(clock[0]*1e9)), \
             patch.object(qa.time, "sleep", side_effect=lambda seconds: clock.__setitem__(0, clock[0]+seconds)):
            game.fight()
        self.assertTrue({"V", "R", "A", "D", "S"} <= set(seen))
        self.assertNotIn("SHIFT", seen)
        self.assertGreater(clock[0]-1000., game.report["activeSeconds"]+90)
        self.assertTrue(540 <= game.report["activeSeconds"] < 544)
        self.assertEqual(game.log.call_count, 2)
        self.assertEqual(game.report["transportIds"], [16, 17])
        self.assertTrue(all(r["endNs"]-r["startNs"] <= 1_250_000_000 for r in game.report["combat"]))

    def test_trigger_holds_bound_original_frames(self):
        game = CombatTests.game()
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

    def test_hatch_through_aim_fire_and_dismount_requires_delivered_walker(self):
        for resource in (PATRIOT, EMANCIPATOR):
            camera, hud, vehicle, hatch, mark = mount_fixture(resource)
            profile, before, held, shots, after = camera.splitlines(keepends=True)
            mounted = profile + before
            pre = mounted + before.replace("31", "41")
            post = pre + held + shots
            final = post + after
            for fault in ("prompt", "unitRef", "boarding", "before fire", None):
                with self.subTest(resource=resource, fault=fault):
                    game = CombatTests.game()
                    game.mode = "clones"
                    game.report["mounts"] = []
                    game.driver = Mock()
                    game.ctrl = Mock(config={"entity_layout": {"capacity": 100, "records_offset": 256}})
                    probe = game.driver.probe
                    probe.g.return_value, probe._hashed.return_value = 65536, 3
                    probe.read.return_value = struct.pack("<QII", int(resource, 16), vehicle["entity"],
                                                          75 if fault == "unitRef" else vehicle["unitRef"])
                    game.nearby = Mock(return_value=[dict(vehicle, position=[2, 3, 4])])
                    game.approach = game.aim = game.target = Mock(return_value=True)
                    game.capture = Mock(return_value=Path(hatch["png"]))
                    game.text = Mock(return_value="E Reload" if fault == "prompt" else hatch["prompt"])
                    game.act, game.key = Mock(return_value=(20, 25)), Mock()
                    game.trigger = Mock(return_value=mark)
                    on_board = mounted.replace("0000002A", "0000004B") if fault == "boarding" else mounted
                    last_sample = (mounted + before.replace("0000002A", "0000004B")
                                   if fault == "before fire" else pre)
                    logs = iter(["", on_board, mounted, last_sample, post, final, final, final,
                                 final + "ECP_CAMERA profile_change from=walker to=none\n"])
                    game.log = lambda mod: hud if mod == qa.HUD else next(logs)
                    with patch.object(qa.time, "sleep"):
                        if fault:
                            with self.assertRaises(qa.Blocked):
                                game.fire_walker(vehicle)
                            game.trigger.assert_not_called()
                            if fault in ("prompt", "unitRef"):
                                game.act.assert_not_called()
                            continue
                        game.fire_walker(vehicle)
                    game.act.assert_called_once_with(keys=("E",))
                    game.trigger.assert_called_once_with(mark["weapon"], "left", 2.5, aimed=True)
                    game.key.assert_called_once_with("E", 1)
                    self.assertEqual(probe.read.call_count, 3)
                    self.assertEqual(game.report["mounts"][0]["walker"], vehicle["unitRef"])
                    self.assertEqual(game.report["mounts"][0]["shots"], 2)

    def test_trigger_drops_frame_spanning_release(self):
        game = CombatTests.game()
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

    def test_aimed_trigger_uses_guarded_rmb_and_restores_observer_on_abort(self):
        for abort, right in ((False, True), (True, True), (False, False)):
            game = CombatTests.game()
            original = game.input._send
            buttons = []
            def send(flags):
                game.input._send(SimpleNamespace(kind=0, payload=SimpleNamespace(mouse=SimpleNamespace(flags=flags))))
                buttons.append(flags)
            def fire(seconds, before_send):
                before_send()
                if right:
                    send(8)
                try:
                    send(2)
                    qa.time.sleep(seconds)
                finally:
                    send(4)
                    if right:
                        send(16)
            def capture(label):
                if abort:
                    raise qa.Blocked("interrupted capture")
                ns = qa.time.perf_counter_ns()
                game.report["frames"].setdefault(label, []).append(
                    dict(startNs=ns, ns=ns+1, endNs=ns+2, world=True, sha256=str(ns)))
            game.input.fire.side_effect = fire
            game.capture = capture
            if abort or not right:
                with self.assertRaises(qa.Blocked):
                    game.trigger("atte_45", "left", .27, aimed=True)
            else:
                mark = game.trigger("atte_45", "left", .27, aimed=True)
                self.assertLess(mark["aimDownNs"], mark["downNs"])
                self.assertLess(mark["upNs"], mark["aimUpNs"])
                self.assertGreaterEqual(len(game.report["frames"]["atte_45_muzzle"]), 2)
            self.assertEqual(buttons, [8, 2, 4, 16] if right else [2, 4])
            self.assertIs(game.input._send, original)
            game.input.perform.assert_not_called()

    def test_dual_registry_before_orbital(self):
        game = CombatTests.game()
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
        proc.exe.return_value, proc.cmdline.return_value = "Clonedivers.exe", []
        with self.assertRaises(qa.Blocked):
            qa.renderer(proc)

    def test_biker_swap_requires_same_kit_at_war_table(self):
        tk = dict(armor=0xF7E6F127, helmet=0x8D06EA5A)
        biker = dict(armor=0x55FD699B, helmet=0x289884F4)
        amber = dict(armor=0x16E1B9D3, helmet=0x9F3F8A17)
        worn = dict(tk_walkway=tk, biker_scout_walkway=biker, biker_scout_far_lod=biker)
        self.assertEqual(qa.compare_walkway({"worn": worn})["biker"], biker)
        for field in [dict(tk_walkway=biker), dict(biker_scout_far_lod=tk), dict(tk_walkway=dict(tk, helmet=4)),
                      dict(biker_scout_walkway=amber), dict(biker_scout_walkway=None),
                      dict(biker_scout_far_lod=dict(biker, helmet=amber["helmet"]))]:
            with self.assertRaises(qa.Blocked):
                qa.compare_walkway({"worn": worn | field})
        game = qa.Game.__new__(qa.Game)
        game.ctrl, game.burst, game.report = Mock(), Mock(), {}
        for key, kit in worn.items():
            game.ctrl.call.return_value = dict(state=3, avatar=88, outfit=kit, loadout={"armor": 1, "helmet": 2})
            game.equipped_view(key)
        self.assertEqual(game.report["worn"], worn)
        for bad in (None, tk, dict(armor=1, helmet=2), dict(armor=biker["armor"], helmet=amber["helmet"])):
            game.ctrl.call.return_value = dict(state=3, avatar=88, outfit=bad, loadout=biker)
            with self.assertRaises(qa.Blocked):
                game.equipped_view("biker_scout_walkway")
        self.assertEqual(game.burst.call_count, 3)


class SoakWindowTests(unittest.TestCase):
    """Run Game's first pointer move and the real foreground/dispatch guards offline."""

    def setUp(self):
        import ordinary_windows
        from idle_desktop import DesktopPause
        self.pause = DesktopPause
        self.root = self.enterContext(scratch())
        self.elapsed, self.sent = 0., []
        self.clock = SimpleNamespace(monotonic=lambda: self.elapsed, perf_counter_ns=lambda: int(self.elapsed*1e9),
                                     sleep=lambda seconds: setattr(self, "elapsed", self.elapsed+seconds))
        self.enterContext(patch.object(ordinary_windows, "time", self.clock))
        self.guard = Mock(receipts=None, interrupted=threading.Event(), return_value=True)
        self.focus = self.enterContext(patch.object(qa, "focus_window"))
        raw = self.raw = Mock()
        raw.GetForegroundWindow.return_value = raw.WindowFromPoint.return_value = 2
        raw.GetWindowThreadProcessId.side_effect = lambda hwnd, out: setattr(out._obj, "value", 17)
        raw.GetClientRect.side_effect = lambda hwnd, out: (setattr(out._obj, "right", 1280),
                                                          setattr(out._obj, "bottom", 720))
        raw.GetCursorPos.side_effect = lambda out: (setattr(out._obj, "x", 640), setattr(out._obj, "y", 360))
        self.proc = Mock()
        self.proc.creation_time.return_value = 77
        sent = self.sent

        class Player:
            def __init__(self, manifest):
                self.user, self.window = raw, 2

            def point(self, x, y):
                self._focus()
                self.user.SetCursorPos(x, y)

            def _send(self, event):
                sent.append(event.payload.mouse.flags)

            def perform(self, *, before_send, **action):
                before_send(.1)
                self._send(SoakWindowTests.mouse(2))
                try:
                    raw.GetForegroundWindow.return_value = 9
                    raise RuntimeError("Game lost focus during action")
                finally:
                    self._send(SoakWindowTests.mouse(4))

        self.enterContext(patch.dict(qa.sys.modules, {
            "hd2h": SimpleNamespace(controls=Mock(), winapi=SimpleNamespace(Process=lambda _: qa.nullcontext(self.proc))),
            "hd2h.player_input": SimpleNamespace(PlayerInput=Player)}))

    @staticmethod
    def mouse(flags):
        return SimpleNamespace(kind=0, payload=SimpleNamespace(mouse=SimpleNamespace(flags=flags)))

    def start(self):
        options = SimpleNamespace(route=None, phase="empire-soak", soak_focus_seconds=60)
        return qa.Game(dict(pid=17, created=77, hellforge_run=str(self.root)), Mock(), self.root, "empire",
                       self.guard, Mock(), Mock(), options)

    def test_first_input_waits_for_both_foreground_and_unobstructed_pointer(self):
        self.raw.GetForegroundWindow.return_value = 9
        self.raw.WindowFromPoint.side_effect = [9, 2, 9, 2, 2]

        def restore(pid, hwnd, *, retry):
            self.assertEqual((pid, hwnd, retry), (17, 2, True))
            self.raw.SetCursorPos.assert_not_called()
            self.raw.GetForegroundWindow.return_value = 2

        self.focus.side_effect = restore
        self.start()
        self.assertEqual(self.focus.call_count, 3)
        self.raw.SetCursorPos.assert_called_once_with(640, 360)

    def test_persistent_obstruction_interrupts_before_any_input(self):
        self.raw.WindowFromPoint.return_value = 9
        with self.assertRaisesRegex(self.pause, "pointer does not target"):
            self.start()
        self.assertEqual(self.elapsed, 60)
        self.assertTrue(self.guard.interrupted.is_set())
        self.raw.SetCursorPos.assert_not_called()
        self.assertFalse(self.sent)

    def test_dispatch_rechecks_pointer_and_stops_polling_on_operator_input(self):
        player = self.start().input
        self.raw.WindowFromPoint.side_effect = [9, 2]
        player._send(self.mouse(2))
        player._send(self.mouse(4))
        self.assertEqual(self.sent, [2, 4])
        self.raw.WindowFromPoint.side_effect = None
        self.raw.WindowFromPoint.return_value = 9
        self.focus.side_effect = lambda *a, **kw: setattr(self.guard, "side_effect", self.pause("operator"))
        with self.assertRaisesRegex(self.pause, "operator"):
            player._send(self.mouse(2))
        player._send(self.mouse(4))
        self.assertEqual(self.sent, [2, 4, 4])
        self.assertLess(self.elapsed, 2)

    def test_focus_loss_releases_before_wait_and_never_replays_a_press(self):
        player = self.start().input

        def restore(*args, **kwargs):
            self.assertEqual(self.sent, [2, 4])
            self.raw.GetForegroundWindow.return_value = 2

        self.focus.side_effect = restore
        player.perform(mouse="left")
        self.assertTrue(player.focus_lost)
        self.assertEqual(self.sent, [2, 4])
        self.focus.assert_called_once()

    def test_wrong_owner_is_never_refocused(self):
        self.raw.GetForegroundWindow.return_value = 9
        self.proc.creation_time.return_value = 88
        with self.assertRaisesRegex(RuntimeError, "PID reused"):
            self.start()
        self.focus.assert_not_called()
        self.raw.SetCursorPos.assert_not_called()


class SoakTests(unittest.TestCase):
    def setUp(self):
        self.root = self.enterContext(scratch())
        self.ns = 10**12
        self.clock = SimpleNamespace(monotonic=lambda: self.ns/1e9, perf_counter_ns=lambda: self.ns,
                                     sleep=lambda seconds: setattr(self, "ns", self.ns+round(seconds*1e9)))
        self.enterContext(patch.object(qa, "time", self.clock))

    def game(self):
        game = object.__new__(qa.Game)
        game.soaking, game.mode, game.ui = True, "empire", True
        game.session = self.root
        game.opts = SimpleNamespace(combat_seconds=540, soak_budget_seconds=2700, max_missions=6, planet=114)
        game.input, game.recorder, game.lock = SimpleNamespace(foreground=lambda: None), Mock(), threading.Lock()
        game.guard = game.private = lambda: True
        game.event = lambda *a, **kw: None
        game.ctrl = SimpleNamespace(config={}, call=lambda _: self.frame(20+int(game.credited_ns/1e9) % 3))
        game.driver = SimpleNamespace(view=lambda: dict(state=3, menu=0, transition=0, mission_type=5), leave=Mock())
        game.cursor, game.credited_ns, game.living_avatar = None, 0, 10
        game.report = dict(combat=[], runtime=5, slots=[1, 2, 3, 4])
        game.mission = dict(number=1, deaths=0)
        game.aim = lambda *_: True

        def perform(*, before_send, seconds, **action):
            before_send(seconds+.15)
            self.clock.sleep(.03)
            game.input.pressed_ns = self.ns
            # End the last burst precisely at a mission boundary.
            remaining = getattr(game, "quota", 10**15) - game.credited_ns
            self.ns += min(remaining, round(seconds*1e9))
            game.input.released_ns = self.ns
            self.clock.sleep(.15)
        game.input.perform = perform
        return game

    @staticmethod
    def frame(entity=20, avatar=10, hp=30):
        target = dict(entity=entity, distance=17., position=[17., 0, 0], health=dict(current=hp, maximum=30, life=1))
        return dict(state=4, ready=True, life=3, avatar=avatar, health=dict(current=100, maximum=100),
                    stratagems=[1, 2, 3, 4], targets=[target])

    def simulate(self, quotas, *, target=540, budget=2700, natural=True):
        import operation_receipt as op
        game = self.game()
        game.opts.max_missions, game.opts.combat_seconds, game.opts.soak_budget_seconds = len(quotas), target, budget
        backend = self.root / "backend"
        bodies = backend / "mission-bodies"
        bodies.mkdir(parents=True)
        sequence = 0

        def post(route, body):
            nonlocal sequence
            sequence += 1
            stamp = f"00:00:{sequence:02}"
            event = dict(timeUtc=f"2026-12-20T{stamp}.999Z", path=route, method="POST", status=200,
                         outcome=op.OUTCOMES[route], authorization="session_known", mode="LocalSession")
            with (backend / "requests.jsonl").open("a") as stream:
                print(json.dumps(event), file=stream)
            qa.save(bodies / (stamp.replace(":", "")+"990-"+route[1:].replace("/", "_")+".json"), body)
            return event

        def deploy(walker):
            self.assertEqual(walker, "scout")
            n = game.mission["number"]
            game.quota = game.credited_ns + quotas[n-1]*10**9
            game.report.update(runtime=5, slots=[1, 2, 3, 4], briefing="12 ULTRAKILL", difficulty=12)
            game._last_alive_avatar = game.living_avatar = 10
            start = dict(planetIndex=114, operationId=n, missionIndex=0, territoryIndex=77)
            mid = str(qa.uuid.uuid4())
            post(op.CREATE, dict(operations=[dict(id=n, planetIndex=114, difficulty=12, missions=[dict(index=0)])]))
            cursor = game.cursor = SimpleNamespace(accepted=post(op.START, start), ended=False)
            post(op.CAP, dict(missionId=mid, maxRewards=12))

            def read():
                if not natural or game.credited_ns < game.quota:
                    return cursor.accepted
                if not cursor.ended:
                    post(op.END, dict(**start, difficultyType=12, missionId=mid, missionSuccess=False,
                                      objectives=[], participants=[dict(extracted=False)]))
                    post(op.ABANDON, dict(operationIds=[n]))
                    cursor.ended = True
                raise qa.MissionEnded(cursor)
            cursor.read = read

        game.deploy = deploy
        game.soak_missions()
        return game

    def test_three_losses_and_end_exactly_at_target(self):
        game = self.simulate([215, 190, 135])
        rows = game.report["missions"]
        self.assertEqual([m["creditedSeconds"] for m in rows], [215, 190, 135])
        self.assertTrue(all(m["returned"] and m["outcome"] == "lost" for m in rows))
        self.assertEqual(qa.combat_seconds(game.report["combat"], 540), 540)
        self.assertEqual(game.report["stop"], "target reached")
        self.assertGreater(self.clock.monotonic(), 1540)
        game.driver.leave.assert_not_called()

    def briefing_game(self, labels):
        game = self.game()
        game.ship_walk = game.key = Mock()
        game.driver.wait_for_briefing = game.driver.verify_current_fixture = Mock()
        game.driver.probe = Mock()
        game.driver.probe.board.return_value = dict(host=True, sel_difficulty=12, sel_planet=114,
                                                    sel_mission=60, sel_op=92)
        game.driver.catalogue = lambda *_: [dict(mission=60, operation_index=92, difficulty=12)]
        game.driver.view = lambda: dict(drop=int("confirm_drop" in game.routes))
        game.routes = []
        game.action_route = lambda name, _: game.routes.append(name)
        game.capture = Mock(side_effect=[self.root / f"{i}-briefing.png" for i in range(len(labels))])
        game.text = Mock(side_effect=labels)
        game.mission["number"] = 2
        game.manifest = {}
        return game

    def test_animated_briefing_retries_fresh_badges_without_replaying_input(self):
        game = self.briefing_game(["", "12 - ULTRAHILL"])
        start = self.ns
        game.visible_briefing()
        self.assertGreater(self.ns, start)
        self.assertEqual(game.routes, ["landing", "confirm_drop"])
        self.assertEqual([call.args[0].name for call in game.text.call_args_list],
                         ["0-briefing.png", "1-briefing.png"])
        self.assertEqual(game.mission["briefingOcr"], dict(confirmed=True, attempts=2, png="1-briefing.png"))
        self.assertNotIn("difficulty", game.report)

    def test_transient_briefing_frame_retried_but_never_confirm_a_blank_screen(self):
        game = self.briefing_game(["12 - ULTRAKILL"])
        game.capture.side_effect = [None, self.root / "settled.png"]
        game.visible_briefing()
        self.assertEqual(game.mission["briefingOcr"]["attempts"], 2)
        game.text.assert_called_once()
        blank = self.briefing_game([])
        blank.capture.side_effect = [None] * qa.SOAK_BRIEFING_TRIES
        with self.assertRaisesRegex(qa.Blocked, "usable briefing"):
            blank.visible_briefing()
        blank.text.assert_not_called()
        self.assertEqual(blank.routes, ["landing"])

    def test_unreadable_redeployment_still_needs_this_accepted_d12_start(self):
        # Replay the second Ready using the two real backend lifecycles from
        # the fake-clock loss simulator. Neither an earlier D12 nor OCR suffices.
        prior = self.simulate([2, 2]).report["missions"]
        game = self.briefing_game(["unreadable"] * qa.SOAK_BRIEFING_TRIES)
        game.visible_briefing()
        self.assertFalse(game.mission["briefingOcr"]["confirmed"])
        self.assertEqual(game.capture.call_count, qa.SOAK_BRIEFING_TRIES)
        self.assertEqual(game.routes, ["landing", "confirm_drop"])
        cursor = SimpleNamespace(accepted=prior[1]["start"], read=lambda: True)
        ready = Mock(return_value=[True, "accepted", cursor])
        with patch.dict(qa.sys.modules, holistic_qa=SimpleNamespace(ordinary_ready=ready)):
            game.ready()
            self.assertEqual(game.report["difficulty"], 12)
            self.assertEqual(game.mission["receipt"]["operationId"], 2)
            self.assertEqual(game.mission["receipt"]["state"], "started")
            cursor.accepted = prior[0]["start"]
            with self.assertRaisesRegex(qa.Blocked, "wrong D12"):
                game.ready()
            cursor.accepted = prior[1]["start"]
            second = self.briefing_game(["12 - ULTRAKILL"])
            second.visible_briefing()
            path = self.root / "backend/mission-bodies" / prior[1]["receipt"]["create"]["file"]
            body = qa.read(path)
            body["operations"][0]["difficulty"] = 11
            qa.save(path, body)
            with self.assertRaisesRegex(qa.Blocked, "wrong D12"):
                second.ready()
            self.assertNotIn("difficulty", second.report)

    def test_ocr_retry_never_bypasses_board_or_budget_checks(self):
        game = self.briefing_game(["unreadable", "12 ULTRAKILL"])
        def changed(*_):
            game.driver.probe.board.return_value["sel_difficulty"] = 11
            return ""
        game.text.side_effect = changed
        with self.assertRaisesRegex(qa.Blocked, "selection"):
            game.visible_briefing()
        self.assertEqual(game.routes, ["landing"])
        game = self.briefing_game(["", "12 ULTRAKILL"])
        game.soak_deadline = self.clock.monotonic()+.1
        with self.assertRaises(qa.SoakBudget):
            game.visible_briefing()
        self.assertEqual(game.routes, ["landing"])
        self.assertEqual(game.capture.call_count, 1)

    def test_feature_phase_still_requires_visible_ultrakill(self):
        game = self.briefing_game(["unreadable"])
        game.soaking = False
        with self.assertRaisesRegex(qa.Blocked, "ULTRAKILL"):
            game.visible_briefing()
        self.assertEqual(game.routes, ["landing"])

    def test_active_final_mission_leaves_at_requested_duration(self):
        game = self.simulate([560], target=560, natural=False)
        self.assertEqual(game.report["creditedSeconds"], 560)
        self.assertEqual(game.report["missions"][0]["outcome"], "left")
        game.driver.leave.assert_called_once()

    def test_mission_cap_and_480_seconds_cannot_pass(self):
        game = self.simulate([215, 190, 75])
        self.assertEqual(game.report["stop"], "mission limit")
        self.assertEqual(game.report["creditedSeconds"], 480)
        with self.assertRaisesRegex(qa.Blocked, "480"):
            qa.combat_seconds(game.report["combat"], 540)

    def test_wall_budget_retires_active_mission(self):
        game = self.simulate([120, 120], budget=5)
        self.assertEqual(game.report["stop"], "wall-clock budget")
        self.assertEqual(len(game.report["missions"]), 1)
        self.assertLess(game.report["creditedSeconds"], 5)
        game.driver.leave.assert_called_once()

    def test_mid_burst_death_and_missing_hostile_keep_earlier_credit(self):
        game = self.game()
        good = self.frame()
        dead = dict(good, health=dict(current=0, maximum=100))

        def burst(after):
            game.ctrl.call = Mock(side_effect=[good, after])
            return game.combat_action(good, good["targets"][0], "fight", mouse="left", seconds=1.)

        burst(good)
        first, = game.report["combat"]
        self.assertEqual(first["startNs"], 10**12+30_000_000)
        self.assertEqual(first["endNs"], 10**12+1_030_000_000)
        for after in (dead, self.frame(21), self.frame(hp=0), self.frame(avatar=11), self.frame(hp=float("nan"))):
            self.assertEqual(burst(after), (0, 0))
        self.assertEqual(game.credited_ns, 10**9)
        self.assertEqual(game.report["combat"], [first])
        self.assertGreaterEqual(game.mission["deaths"], 1)

    def test_absent_avatar_death_is_counted_once_and_respawn_can_earn_credit(self):
        game = self.game()
        dead = dict(state=4, ready=False, life=5, wait_reason="controls.lua:95: local player is not alive")
        after = self.frame(avatar=11)
        game.ctrl.call = Mock(side_effect=[dead, dead, after, after, after])
        self.assertIsNone(game.view())
        self.assertIsNone(game.view())
        state = game.view()
        game.combat_action(state, state["targets"][0], "fight", mouse="left", seconds=1.)
        self.assertEqual((game.mission["deaths"], game.credited_ns), (1, 10**9))
        self.assertEqual(game.report["combat"][0]["avatar"], 11)

    def test_recovered_focus_does_not_credit_a_partial_burst(self):
        game, state = self.game(), self.frame()
        game.input.focus_lost = True
        self.assertEqual(game.combat_action(state, state["targets"][0], "fight", mouse="left", seconds=1.), (0, 0))
        self.assertFalse(game.report["combat"])
        self.assertEqual(game.credited_ns, 0)

    def test_normal_nine_picks_without_walker_permit_or_icon_review(self):
        for mode, walker in (("empire", "scout"), ("clones", "assault")):
            game = self.game()
            game.mode = mode
            game.driver.probe = SimpleNamespace(loadout=lambda: dict(phase=0))
            game.ctrl.call = lambda _: dict(state=3, life=3, avatar=1, stratagems=[qa.PICK_IDS[walker], 63, 18, 65])
            game.act = game.input.point = Mock()
            game.picker = Mock()
            game.inspect_walker_in_catalogue = game.capture = Mock(side_effect=AssertionError("feature path"))
            game.prep(walker)
            labels = [call.args[1] for call in game.picker.call_args_list]
            self.assertEqual(labels, [walker, "las98", "air", "cluster", "walking", "seaf", "orbital", "strike", "barrage"])

    def test_stable_solo_debrief_before_escape(self):
        game = self.game()
        game.cursor = SimpleNamespace(accepted={"timeUtc": "stamp"}, read=lambda: True)
        menu = [13]
        start = self.ns
        game.driver.view = lambda: dict(state=3, menu=menu[0], transition=int(self.ns < start+10**9))
        keys = []

        def key(value):
            keys.append((value, self.ns-start))
            menu[0] = 0

        game.key = key
        mission = dict(start=game.cursor.accepted, planetIndex=114, difficulty=12, participants=1,
                       state="ended", missionSuccess=True)
        with patch.object(qa, "operation_receipt", return_value=dict(missions=[mission])):
            game.soak_return(True)
        self.assertEqual(keys, [("ESC", 3*10**9)])
        self.assertEqual(game.mission["outcome"], "won")
        game.driver.leave.assert_not_called()

    def test_backend_end_racing_a_leave_is_still_reconciled(self):
        game = self.game()
        game.cursor = SimpleNamespace(accepted={"timeUtc": "stamp"}, read=lambda: True)
        game.driver.leave.side_effect = RuntimeError("already in debrief")
        mission = dict(start=game.cursor.accepted, planetIndex=114, difficulty=12, participants=1,
                       state="ended", missionSuccess=False)
        with patch.object(qa, "operation_receipt", return_value=dict(missions=[mission])):
            game.soak_return(False)
        self.assertEqual(game.mission["outcome"], "lost")
        self.assertTrue(game.mission["returned"])

    def test_unreconciled_terminal_rejected(self):
        with patch.object(qa, "operation_receipt", return_value={"missions": [
                dict(difficulty=11, planetIndex=114, state="ended")]}):
            with self.assertRaisesRegex(qa.Blocked, "wrong D12"):
                self.simulate([1])

    def test_input_after_interruption_only_releases(self):
        import ordinary_windows
        from idle_desktop import DesktopPause
        sent = []

        class Player:
            def __init__(self, manifest):
                self.user = SimpleNamespace(WindowFromPoint=Mock(), SetCursorPos=Mock())

            def _send(self, event):
                sent.append(event)

        guard = Mock(side_effect=DesktopPause("operator"))
        modules = {"hd2h": SimpleNamespace(winapi=Mock()), "hd2h.player_input": SimpleNamespace(PlayerInput=Player)}
        with patch.dict(qa.sys.modules, modules):
            player = ordinary_windows.foreground_input({}, guard)
        for kind, flags in ((1, 8), (0, 1), (0, 2), (0, 8), (0, 0x800), (1, 10), (0, 4), (0, 16)):
            body = SimpleNamespace(flags=flags)
            event = SimpleNamespace(kind=kind, payload=SimpleNamespace(mouse=body, key=body))
            if flags in (10, 4, 16):
                player._send(event)
            else:
                with self.assertRaises(DesktopPause):
                    player._send(event)
        with self.assertRaises(DesktopPause):
            player.user.SetCursorPos(0, 0)
        player.user.raw.SetCursorPos.assert_not_called()
        self.assertEqual([e.payload.mouse.flags for e in sent], [10, 4, 16])

    def test_soak_cli_defaults_and_missing_presentmon_before_launch(self):
        import perf_capture
        for phase in qa.SOAK_PHASES:
            flags = ["--phase", phase, "--out", r"D:\v255-staging\wave3\mock", "--launcher-exe", "rc",
                     "--catalog", "c", "--zips", "z", "--empire-pack", "e", "--clones-pack", "p"]
            args = qa.arguments(flags)
            self.assertEqual((args.combat_seconds, args.soak_budget_seconds, args.max_missions), (540, 2700, 6))
            self.assertEqual(args.soak_focus_seconds, 60)
            self.assertEqual(qa.arguments(flags+["--soak-focus-seconds", "12"]).soak_focus_seconds, 12)
            with patch("sys.stderr", io.StringIO()), self.assertRaises(SystemExit):
                qa.arguments(flags+["--soak-focus-seconds", "0"])
            with patch("sys.stderr", io.StringIO()), self.assertRaises(SystemExit):
                qa.arguments(flags+["--combat-seconds", "480"])
            with patch.object(perf_capture, "PRESENTMON", self.root / "missing" / "PresentMon.exe"), \
                    patch.object(qa, "wmi") as launch, patch.object(qa, "stage") as stage, \
                    self.assertRaisesRegex(FileNotFoundError, r"missing.*PresentMon.exe"):
                qa.main(flags)
            launch.assert_not_called()
            stage.assert_not_called()
        self.assertEqual(qa.PHASES[:3], ("desktop-gui", "empire-d12", "clones-d12"))
        self.assertIsNone(qa.arguments(["--phase", "soak-verdict", "--out", "x"]).catalog)


    def report(self, phase="empire-soak", *, candidate=None, failures=()):
        return dict(phase=phase, attemptId=qa.uuid.uuid4().hex,
                    candidate=candidate or dict(launcherSha256="a"*64, catalogSha256="b"*64),
                    creditedSeconds=540, requestedSeconds=540, stop="target reached", restored=True,
                    missions=[{"returned": True}], candidateFailures=list(failures), errors=[],
                    exit=dict(game=0, runner=0, how="quit", runnerEnd="exited", harnessClean=True,
                              unassisted=True, validated=True),
                    audio=dict(complete=True), performance=dict(windows={"early": {}, "middle": {}, "late": {}},
                                                               failures=[], errors=[]))

    def publish(self, report):
        directory = self.root / report["phase"] / "attempts" / report["attemptId"]
        directory.mkdir(parents=True)
        qa.save(directory / "result.json", {"gamePid": 99})
        qa.publish_soak(self.root, directory, report)
        return directory

    def test_candidate_crash_on_attempt_three_blocks_four_until_human_removes_line(self):
        self.publish(self.report("clones-soak"))
        self.publish(self.report())
        self.assertEqual(qa.soak_verdict(self.root)["verdict"], "passed")
        self.publish(self.report(failures=["native crash"]))
        ledger = self.root / "soak-ledger.jsonl"
        previous = ledger.read_bytes()
        clean = self.report()
        self.publish(clean)
        self.assertTrue(ledger.read_bytes().startswith(previous))
        self.assertEqual((clean["attemptVerdict"], clean["verdict"]), ("passed", "failed"))
        self.assertEqual(qa.soak_verdict(self.root)["verdict"], "failed")
        lines = ledger.read_bytes().splitlines(keepends=True)
        self.assertEqual(len(lines), 4)
        ledger.write_bytes(b"".join(lines[:2] + lines[3:]))  # Human disposition in this scratch fixture.
        self.assertEqual(qa.soak_verdict(self.root)["verdict"], "passed")

    def test_candidate_isolation_missing_mode_and_changed_evidence(self):
        candidate = dict(launcherSha256="e"*64, catalogSha256="b"*64)
        self.publish(self.report(failures=["stall"]))
        self.publish(self.report(candidate=candidate))
        self.assertEqual(qa.soak_verdict(self.root)["verdict"], "incomplete")
        path = self.publish(self.report("clones-soak", candidate=candidate))
        self.assertEqual(qa.soak_verdict(self.root)["verdict"], "passed")
        qa.save(path / "result.json", {"gamePid": 1})
        self.assertEqual(qa.soak_verdict(self.root)["verdict"], "incomplete")
        self.assertIn("changed soak evidence", str(qa.read(self.root / "soak-verdict.json")["errors"]))

    def test_adjudication_cli_appends_without_qualifying_the_failed_run(self):
        self.publish(self.report("clones-soak"))
        failed = self.report(failures=["game process exit -1219362813", "runner-intervention"])
        folder = self.publish(failed)
        ledger, receipt = self.root / "soak-ledger.jsonl", folder / "attempt.json"
        before, original = ledger.read_bytes(), receipt.read_bytes()
        reason = "Reviewed job cleanup, no mission started"
        args = ["--phase", "soak-adjudicate", "--out", str(self.root), "--attempt", failed["attemptId"],
                "--reason", reason]
        # Substitute the CLI's allowed output root, never operate on real evidence.
        def fixture_path(value):
            return self.root.parent if value == r"D:\v255-staging\wave3" else Path(value)

        with patch.object(qa, "Path", fixture_path), patch.object(qa, "exclusive", qa.nullcontext), \
                patch.object(qa, "wmi") as launch, patch("sys.stdout", io.StringIO()) as output:
            self.assertEqual(qa.main(args), 0)
        launch.assert_not_called()
        decision = json.loads(output.getvalue())
        self.assertEqual((decision["type"], decision["reason"]), ("adjudication", reason))
        self.assertEqual(decision["receiptSha256"], qa.sha(receipt))
        self.assertEqual(decision["adjudicatedFailures"], failed["candidateFailures"])
        self.assertTrue(ledger.read_bytes().startswith(before))
        self.assertEqual(len(ledger.read_bytes().splitlines()), 3)
        self.assertEqual(receipt.read_bytes(), original)
        verdict = qa.soak_verdict(self.root)
        self.assertEqual(verdict["adjudications"], [decision])
        self.assertEqual(verdict["blockingFailures"], [])
        self.assertEqual(verdict["verdict"], "incomplete")
        retry = self.report()
        self.publish(retry)
        self.assertEqual(retry["verdict"], "passed")
        self.assertEqual(qa.soak_verdict(self.root)["verdict"], "passed")
        self.publish(self.report(failures=["different crash"]))
        self.assertEqual(qa.soak_verdict(self.root)["verdict"], "failed")

    def test_adjudication_of_older_failure_preserves_latest_receipts_and_candidate(self):
        previous = self.report(failures=["prior candidate"])
        self.publish(previous)
        new = dict(launcherSha256="f"*64, catalogSha256="b"*64)
        self.publish(self.report("clones-soak", candidate=new))
        bad = self.report(candidate=new, failures=["suspect exit"])
        self.publish(bad)
        self.publish(self.report(candidate=new))
        qa.soak_adjudicate(self.root, bad["attemptId"], "independent review")
        qa.soak_adjudicate(self.root, previous["attemptId"], "older candidate reviewed")
        verdict = qa.soak_verdict(self.root)
        self.assertEqual(verdict["candidate"], new)
        self.assertEqual(verdict["verdict"], "passed")
        self.assertEqual([r["attemptId"] for r in verdict["adjudications"]], [bad["attemptId"]])

    def test_invalid_or_forged_adjudication_never_clears_a_failure(self):
        good = self.report("clones-soak")
        bad = self.report(failures=["guard-assisted"])
        self.publish(good)
        self.publish(bad)
        ledger = self.root / "soak-ledger.jsonl"
        prefix = ledger.read_bytes()
        for attempt, reason in ((good["attemptId"], "ok"), ("9"*32, "ok"), (bad["attemptId"], " \t")):
            with self.assertRaises(qa.Blocked):
                qa.soak_adjudicate(self.root, attempt, reason)
        with self.assertRaises(SystemExit), patch("sys.stderr", io.StringIO()):
            qa.arguments(["--phase", "soak-adjudicate", "--out", "x", "--attempt", bad["attemptId"]])
        self.assertEqual(ledger.read_bytes(), prefix)
        decision = qa.soak_adjudicate(self.root, bad["attemptId"], "checked")
        with self.assertRaises(qa.Blocked):
            qa.soak_adjudicate(self.root, bad["attemptId"], "again")
        ledger.write_bytes(prefix + json.dumps(dict(decision, receiptSha256="e"*64)).encode()+b"\n")
        verdict = qa.soak_verdict(self.root)
        self.assertEqual(verdict["adjudications"], [])
        self.assertEqual(verdict["verdict"], "failed")
        self.assertTrue(verdict["errors"])

    def test_summary_is_one_line_and_includes_late_over_early_fps(self):
        report = self.report(failures=["bad\nexit"])
        report.update(verdict="failed", deaths=3, anomalies=[dict(codeHex="0xB7520003")])
        report["performance"]["fpsRatio"] = .825
        line = qa.soak_summary(report)
        self.assertEqual(len(line.splitlines()), 1)
        for field in ("FAILED", "credited=540.000s", "missions=1", "deaths=3", "bad exit",
                      "anomalies=[0xB7520003]", "late/early FPS=0.825"):
            self.assertIn(field, line)

    def test_slow_teardown_is_visible_but_does_not_block_a_later_clean_run(self):
        self.publish(self.report("clones-soak"))
        slow = self.report()
        slow.update(deaths=6, anomalies=[])
        slow["exit"].update(game=-1219362813, gameExitedNaturally=True, reportedGame=0, reportedRunner=0,
                            jobActiveAtStop=1, jobEmpty=True, backendStopped=True, missionAccepted=True,
                            stateAtQuit="ship", gameQuitRequested=True, unassisted=False, harnessClean=False,
                            startEpoch=100, quitRequestEpoch=1500.1, quitEpoch=1500.15, endEpoch=1507.405)
        qa.classify_soak_exit(slow, self.root)
        self.publish(slow)
        self.assertEqual(slow["verdict"], "incomplete")
        self.assertFalse(slow["candidateFailures"])
        self.assertIn("slow-teardown 0xB7520003 quit-to-job-stop<=7.305s session=1407.405s", qa.soak_summary(slow))
        first = qa.soak_verdict(self.root)
        self.assertEqual(first["modes"]["empire-soak"]["anomalies"], slow["anomalies"])
        self.assertEqual(first["verdict"], "incomplete")
        self.publish(self.report())
        later = qa.soak_verdict(self.root)
        self.assertEqual(later["verdict"], "passed")
        self.assertFalse(later["blockingFailures"])
        self.assertEqual(later["anomalies"], [dict(slow["anomalies"][0], phase="empire-soak",
                                                   attemptId=slow["attemptId"])])

    def test_incomplete_interrupted_and_performance_verdict(self):
        good = self.report()
        for changes in (dict(creditedSeconds=480), dict(requestedSeconds=541), dict(restored=False),
                        dict(exit={}), dict(audio={"complete": False}), dict(performance={"windows": {}})):
            self.assertEqual(qa.attempt_verdict(dict(good, **changes)), "incomplete")
        self.assertEqual(qa.attempt_verdict(dict(good, interrupted=True)), "interrupted")
        good["performance"]["failures"].append("late median FPS")
        self.assertEqual(qa.attempt_verdict(good), "failed")

    def test_malformed_ledger_or_replaced_catalog_never_passes(self):
        self.publish(self.report())
        self.publish(self.report("clones-soak", candidate=dict(launcherSha256="a"*64, catalogSha256="d"*64)))
        self.assertEqual(qa.soak_verdict(self.root)["verdict"], "incomplete")
        self.publish(self.report("clones-soak"))
        self.assertEqual(qa.soak_verdict(self.root)["verdict"], "passed")
        with (self.root / "soak-ledger.jsonl").open("ab") as ledger:
            ledger.write(b"{")
        self.assertEqual(qa.soak_verdict(self.root)["verdict"], "incomplete")
        self.publish(self.report(failures=["stall"]))
        self.assertEqual(qa.soak_verdict(self.root)["verdict"], "failed")

    def test_interruption_latched_during_finalization(self):
        report = self.report()
        directory = self.root / report["phase"] / "attempts" / report["attemptId"]
        directory.mkdir(parents=True)
        interrupted = threading.Event()
        interrupted.set()
        qa.publish_soak(self.root, directory, report, interrupted=interrupted)
        self.assertEqual(report["verdict"], "interrupted")
        self.assertFalse(qa.soak_ledger(self.root)[0]["candidateFailures"])

    def performance_trace(self, *, slow_late=False):
        import perf_capture
        ns = 10**9
        intervals = [dict(startNs=self.ns+i*ns, endNs=self.ns+(i+1)*ns) for i in (1, 3, 5)]
        meta = dict(pid=7, created=9, presentMonSha256=perf_capture.PIN, sessionName="Clonedivers-QA-"+"a"*32,
                    frameMode="presents", seconds=5400)
        qa.save(self.root / "capture.json", meta)
        meta.update(complete=True, untilExit=True, processExited=True, presentMonExit=0, stopRequested=False,
                    originNs=self.ns-2*ns, startedUtc="2026-12-23T23:59:57Z", sampledSeconds=10)
        qa.save(self.root / "summary.json", meta)
        with (self.root / "frames.csv").open("w") as frames:
            print("Application,ProcessID,SwapChainAddress,TimeInMs,MsBetweenPresents", file=frames)
            ms = 0
            while ms < 10000:
                step = 5 if not slow_late or ms < 5000 else 10 if ms < 7000 else 20
                ms += step
                print(f"helldivers2.exe,7,A,{ms},{step}", file=frames)
        self.assertGreater(perf_capture.frames(self.root / "frames.csv", 7)["A"]["fps"], 125)
        with (self.root / "memory.jsonl").open("w") as stream:
            for sec in (1, 2, 4, 6):
                print(json.dumps(dict(utc=f"2026-12-24T00:00:0{sec-1}Z", pid=7, ns=self.ns+sec*ns,
                                      privateBytes=100 if sec == 1 else 125, gpuDedicatedBytes=sec)), file=stream)
        lines = [f"00:00:0{i}.500 CHAOS_LEDGER_LIVE: epoch=7 age={i}.5 sampled={i}.5 "
                 f"known_live={30+i},0,0 unknown=0,0,0 health=1" for i in range(5)]
        lines += ["00:00:05.000 CHAOS_LEDGER: start=0 count=4 dropped=0 rows=" +
                  "".join(f"B,{t},7,0,{t},0,0,0,0|" for t in (500, 1500, 2500, 4500)),
                  "00:00:05.000 CHAOS_LEDGER_TOTAL: reason=reset seen=4 sent=4 queued=0 dropped=0 highwater=4 "
                  "births=4,0,0 null_returns=0,0,0 alias=4 near=0 unlocated=0 unrelated_or_late=0"]
        return intervals, lines

    def test_late_fps_collapse_despite_healthy_whole_trace_and_birth_batch_delay(self):
        import soak_performance
        intervals, lines = self.performance_trace(slow_late=True)
        result = soak_performance.analyze(self.root, 7, 9, intervals, "\n".join(lines))
        self.assertEqual(result["errors"], [])
        self.assertEqual(result["failures"], ["late median FPS", "late p95 frame time"])
        windows = list(result["windows"].values())
        self.assertEqual([w["birthsPerActiveMinute"] for w in windows], [60, 60, 60])
        self.assertEqual([w["livePopulation"] for w in windows], [30, 32, 34])
        self.assertEqual([w["gpuDedicatedBytes"] for w in windows], [2, 4, 6])
        self.assertEqual(result["privateGrowth"], .25)
        self.assertEqual(windows[2]["p99Ms"], 20)
        lost = soak_performance.analyze(self.root, 7, 9, intervals, "\n".join(lines[:-1]))
        self.assertIn("unclosed", str(lost["errors"]))
        self.assertIsNone(lost["windows"]["early"]["birthsPerActiveMinute"])
        self.assertEqual(lost["windows"]["early"]["births"], 1)
        with self.assertRaisesRegex(ValueError, "foreign"):
            soak_performance.analyze(self.root, 8, 9, intervals, "")

    def test_named_stop_after_exit_replays_old_and_new_summaries(self):
        import soak_performance
        intervals, lines = self.performance_trace()
        path = self.root / "summary.json"
        meta = dict(qa.read(path), waitTimedOut=True, stopRequested=True, stopExit=0)
        report = self.report()
        for complete in (False, True):
            with self.subTest(complete=complete):
                qa.save(path, dict(meta, complete=complete))
                perf = report["performance"] = soak_performance.analyze(self.root, 7, 9, intervals, "\n".join(lines))
                self.assertEqual(perf["recorderEnd"], "session-stop")
                self.assertEqual(perf["coverage"], dict(complete=True, marginSeconds=2, leadSeconds=2.995, tailSeconds=2))
                self.assertEqual(qa.attempt_verdict(report), "passed")
        qa.save(path, dict(meta, sessionName="Clonedivers-QA-"+"b"*32))
        with self.assertRaisesRegex(ValueError, "foreign"):
            soak_performance.analyze(self.root, 7, 9, intervals, "\n".join(lines))

    def test_stop_requires_observed_exit_and_both_success_codes(self):
        import perf_capture
        meta = dict(untilExit=True, processExited=True, waitTimedOut=True, stopRequested=True, stopExit=0,
                    presentMonExit=0)
        for changed in (dict(untilExit=False), dict(processExited=False), dict(stopExit=1), dict(stopExit=None),
                        dict(presentMonExit=1), dict(stopRequested=False), dict(waitTimedOut=False),
                        dict(cancelled=True), dict(interruption="error"), dict(recorderExitedAtSeconds=0.0),
                        dict(recorderForced=True), dict(stopError="timeout"), dict(retireError="timeout"),
                        dict(frameError="bad CSV")):
            with self.subTest(changed=changed):
                self.assertIsNone(perf_capture.recorder_end(meta | changed))

    def test_incomplete_summary_without_clean_stop_stays_incomplete(self):
        import soak_performance
        intervals, lines = self.performance_trace()
        path = self.root / "summary.json"
        meta = qa.read(path)
        for changed in (dict(complete=False), dict(waitTimedOut=True, stopRequested=True, stopExit=1),
                        dict(recorderExitedAtSeconds=8)):
            with self.subTest(changed=changed):
                qa.save(path, meta | changed)
                perf = soak_performance.analyze(self.root, 7, 9, intervals, "\n".join(lines))
                self.assertTrue(perf["coverage"]["complete"])
                self.assertIn("recorder", str(perf["errors"]))
                self.assertEqual(qa.attempt_verdict(dict(self.report(), performance=perf)), "incomplete")

    def test_missing_combat_or_margin_cannot_pass_with_healthy_thirds(self):
        import soak_performance
        intervals, lines = self.performance_trace()
        path = self.root / "frames.csv"
        text = path.read_text()
        header, *rows = text.splitlines(keepends=True)
        # Combat occurs at 3–4, 5–6 and 7–8 seconds. All three medians can
        # still look healthy when part of a burst or its margin is missing.
        for case, csv in (("start", header+"".join(rows[620:])), ("end", header+"".join(rows[:1580])),
                          ("lead margin", header+"".join(rows[200:])), ("tail margin", header+"".join(rows[:-1])),
                          ("missing at end", text.replace(",8000,5\n", ",8000,NA\n")),
                          ("dropped middle", text.replace("helldivers2.exe,7,A,5500,5\n", "")),
                          ("missing middle", text.replace(",5500,5\n", ",5500,NA\n"))):
            with self.subTest(case=case):
                path.write_text(csv)
                perf = soak_performance.analyze(self.root, 7, 9, intervals, "\n".join(lines))
                self.assertIn("frames:", str(perf["errors"]))
                self.assertEqual(qa.attempt_verdict(dict(self.report(), performance=perf)), "incomplete")

    def test_frame_coverage_allows_gaps_only_away_from_credited_holds(self):
        import soak_performance as perf
        ns = perf.NS
        timeline = perf.Timeline([dict(startNs=5*ns, endNs=6*ns), dict(startNs=21*ns, endNs=22*ns)])
        meta = dict(originNs=ns, sampledSeconds=30)
        spans = [(0, 1), (2, 7), (18, 23), (25, 30)]
        self.assertEqual(timeline.coverage(meta, spans),
                         dict(complete=True, marginSeconds=2, leadSeconds=2, tailSeconds=2))
        for missing in ([(2, 6.99), (18, 23)], [(2, 7), (18.01, 23)]):
            self.assertFalse(timeline.coverage(meta, missing)["complete"])
        # A CSV timestamp inside the parser's EOF tolerance cannot stand in
        # for the capture actually lasting until the second hold finished.
        self.assertFalse(timeline.coverage(dict(meta, sampledSeconds=20.5), spans)["complete"])

    def test_split_inside_holds_threshold_equality_and_nonfinite(self):
        import soak_performance as perf
        timeline = perf.Timeline([dict(startNs=10, endNs=15), dict(startNs=100, endNs=107)])
        self.assertEqual([timeline.end(i) for i in range(3)], [14, 103, 107])
        self.assertEqual([timeline.window(n) for n in (10, 14, 20, 103, 107)],
                         ["early", "middle", "other", "late", "other"])
        early = dict(medianFps=100, p95Ms=20, p99Ms=36, privateBytes=100)
        late = dict(early, medianFps=85, p95Ms=25, privateBytes=125)
        data = dict(early=early, middle=early, late=late)
        self.assertFalse(perf.gate(data, 100)["failures"])
        late["privateBytes"] = 126
        self.assertEqual(perf.gate(data, 100)["failures"], ["private bytes growth"])
        late["p95Ms"] = float("nan")
        with self.assertRaisesRegex(ValueError, "invalid"):
            perf.gate(data, 100)

    def test_slow_frame_counts_are_strict_and_gaps_excluded(self):
        import mission_performance
        path = self.root / "frames.csv"
        values, t = [], 0
        for interval in (50, 51, 100, 101, 250, 251, 600):
            t += interval
            values.append(f"helldivers2.exe,7,A,{t},{interval}\n")
        path.write_text("Application,ProcessID,SwapChainAddress,TimeInMs,MsBetweenPresents\n" + "".join(values))
        data = mission_performance.field_frames(path, 7, 0, [], 2, window_at=lambda end: "early" if end < 1 else "other")
        row = data["groups"]["early"]["A"]
        self.assertEqual((row["over50Ms"], row["over100Ms"], row["over250Ms"]), (5, 3, 1))

    def test_performance_recorder_tracks_process_exit_in_soak_mode_only(self):
        import perf_capture as perf
        process, gpu, child = Mock(), Mock(), Mock()
        process.exited.side_effect = [False, True]
        process.sample.return_value = dict(privateBytes=123)
        gpu.sample.return_value = {}
        child.poll.return_value = None
        child.wait.return_value = 0
        (self.root / "frames.csv").write_text(
            "Application,ProcessID,SwapChainAddress,MsBetweenPresents\nhelldivers2.exe,7,A,10\n")
        with patch.object(perf.subprocess, "Popen", return_value=child) as popen, patch.object(perf, "time", self.clock):
            meta = perf.record(process, gpu, 7, 9, self.root, 5400, presents_only=True, until_exit=True)
        self.assertTrue(meta["complete"] and meta["processExited"])
        command = popen.call_args.args[0]
        self.assertIn("--terminate_on_proc_exit", command)
        self.assertEqual(command[command.index("--process_id")+1], "7")
        process.check.assert_called_once_with(9)

    def test_presentmon_missed_pid_exit_flushes_own_session_without_capture_error(self):
        import perf_capture as perf
        process, gpu, child = Mock(), Mock(), Mock()
        process.exited.side_effect = [False, True]
        process.sample.return_value = dict(privateBytes=123)
        gpu.sample.return_value = {}
        child.poll.return_value = None
        child.wait.side_effect = [perf.subprocess.TimeoutExpired("record", 10), 0]

        def stop(command, **kwargs):
            self.assertEqual(process.exited.call_count, 2)
            # CSV becomes readable only when the recorder flushes.
            (self.root / "frames.csv").write_text(
                "Application,ProcessID,SwapChainAddress,MsBetweenPresents\nhelldivers2.exe,7,A,10\n")
            return SimpleNamespace(returncode=0)

        report = self.report()
        with patch.object(perf.subprocess, "Popen", return_value=child) as start, \
                patch.object(perf.subprocess, "run", side_effect=stop) as retire, \
                patch.object(perf, "time", self.clock), qa.soak_step(report, "PresentMon"):
            perf.record(process, gpu, 7, 9, self.root, 5400, presents_only=True, until_exit=True)
        self.assertEqual(report["errors"], [])
        meta = qa.read(self.root / "summary.json")
        self.assertTrue(meta["complete"] and meta["waitTimedOut"] and meta["processExited"])
        self.assertEqual(perf.recorder_end(meta), "session-stop")
        cmd = start.call_args.args[0]
        name = cmd[cmd.index("--session_name")+1]
        self.assertEqual(retire.call_args.args[0], [str(perf.PRESENTMON), "--session_name", name,
                                                   "--terminate_existing_session"])
        child.kill.assert_not_called()


class SoakFinalization(unittest.TestCase):
    """Exercise the real launch/finally/receipt path with no Windows or game calls."""

    def simulate(self, *, interrupted=False, crash=False, missing=False, assisted=False, handshake=False,
                 early_exit=False, forced=False, restore_failed=False, game_exit=0, result_fields=None,
                 accepted=False, obstructed=False, signalled=False, how="quit", teardown_seconds=None):
        import perf_capture
        import soak_performance
        from idle_desktop import DesktopPause
        root = self.enterContext(scratch())
        hf = root / "lab"
        run = hf / "logs" / "sessions" / ("c"*32)
        run.parent.mkdir(parents=True)
        qa.save(hf / "launcher-settings.json", {"selectedProfile": qa.PROFILE})
        args = SimpleNamespace(phase="clones-soak", out=root, launcher_exe=root / "candidate", catalog=root / "catalog",
                               combat_seconds=540, soak_budget_seconds=2700, max_missions=6)
        args.launcher_exe.write_bytes(b"candidate")
        args.catalog.write_bytes(b"catalog")
        active, calls = {}, []
        exit_time = Mock(return_value=None)
        manifest = dict(session="ours", target="hellforge", pid=17, created=77, runner_pid=19, profile=qa.PROFILE,
                        preset="private", privacy="invite", run=str(root), hellforge_run=str(run), condition="mods",
                        facts=dict(build=qa.BUILD), agent=True)
        state, session, paths, psutil = Mock(), Mock(), Mock(), Mock()
        state.return_value.load.side_effect = lambda: dict(active) if active else None
        session._session_identity.side_effect = lambda m: (m["session"], m["pid"])
        paths.for_hellforge.return_value.exe.resolve.return_value = qa.GAME
        psutil.Process.return_value.exe.return_value = str(qa.GAME)
        psutil.Process.return_value.create_time.side_effect = qa.time.time
        modules = {"hd2h": SimpleNamespace(session=session, hellforge=SimpleNamespace(copy_games=lambda _: [17])),
                   "psutil": psutil, "hd2h.paths": SimpleNamespace(Paths=paths),
                   "hd2h.state": SimpleNamespace(State=state), "qa_baseline_and_gate": Mock()}
        guard = Mock(return_value=True)

        @contextmanager
        def transaction(gate, directory, guard, *, verify_preflight_abort):
            self.assertFalse(verify_preflight_abort)
            try:
                yield "tx"
            finally:
                calls.append("restore")
                qa.save(directory / "restore.json", dict(txId="tx", restored=not restore_failed,
                        after=dict(matches=1427, files=1427, fullModsHash=True),
                        verifyAfter=dict(matches=135, files=135, build=qa.BUILD)))
                if restore_failed:
                    raise qa.Blocked("restore failed")

        def stage(*a):
            qa.save(a[-1] / "prelaunch.json", dict(launcher=dict(sha256=qa.sha(args.launcher_exe)),
                                                   sha256=qa.sha(args.catalog)))
            return {}

        def start(paths, *, note, **kwargs):
            run.mkdir()
            active.update(manifest, pid=None)
            note("runner started")
            if early_exit:
                raise RuntimeError("game exited before handle opened")
            active.update(manifest)
            note("game running")
            if handshake:
                raise TimeoutError("hello failed")
            return manifest

        def stop(paths, **kwargs):
            self.assertEqual(kwargs["expected_manifest"], active)
            if forced and not kwargs["kill"]:
                raise TimeoutError("quit timed out")
            calls.append("quit")
            stamp = qa.now()
            commit = qa.datetime.fromisoformat(stamp).timestamp()+33.401
            quit_at = qa.datetime.fromtimestamp(commit, qa.timezone.utc).isoformat()
            if how == "quit" and not forced and not early_exit:
                kwargs["note"]("already on the ship")
                with patch.object(qa.time, "time", return_value=commit-.05):
                    kwargs["note"]("asked the game to quit")
            if signalled:
                kwargs["note"]("the session runner is still running; asking it to stop")
            (run / "backend").mkdir()
            request = dict(path="/Operation/Mission/Start" if accepted else "/other", status=200,
                           method="POST", outcome="mission_started" if accepted else "acknowledged",
                           mode="LocalSession", authorization="session_known")
            (run / "backend/requests.jsonl").write_text(json.dumps(request)+"\n")
            (run / "modloader.log").write_text("loaded\n")
            (run / f"mod-{qa.CLEAN}.log").write_text(
                "SceneGraph guard installed=1 pins=19 failed=none\nRenderWait guard installed=1 pins=18 failed=none\n"
                "PoseOutput guard installed=1 pins=8 failed=none\nBIKESHED_POOL_GUARD: installed=1 pins=8 hooks=5\n")
            (run / "engine-logs").mkdir()
            marker = f"{stamp} pid=17 guard_intervention=1\n" if assisted else ""
            (run / "engine-logs/Clonedivers-clean-exit.log").write_text(
                "2000-01-01T00:00:00Z pid=17 TerminateProcess(0)\n" +
                f"{stamp} pid=17 loaded v1\n{quit_at} pid=17 quit committed: ok\n" + marker)
            if crash:
                (run / "game").mkdir()
                (run / "game/modloader.log").write_text("crash: c0000005 on thread 1 at game.dll", encoding="utf-16")
                (run / "device.log").write_text("DXGI_ERROR_DEVICE_HUNG\nMAIN_THREAD_STALL_SAMPLE\n")
            if not missing:
                result = dict(runId=run.name, gamePid=17, gameLaunched=True,
                              exitCode=0, gameExitCode=1 if early_exit else 0,
                              startedUtc=stamp, completedUtc=quit_at,
                              jobEmpty=True, backendStopped=True, gameExitedNaturally=True)
                if teardown_seconds is not None:
                    exit_time.return_value = commit + teardown_seconds
                    # Backend/file cleanup can finish well after the game is gone.
                    result.update(jobActiveAtStop=1, completedUtc=qa.datetime.fromtimestamp(
                        exit_time.return_value + 30, qa.timezone.utc).isoformat())
                qa.save(run / "result.json", {**result, **(result_fields or {})})
            active.clear()
            return dict(exit={"how": "kill" if forced else how},
                        hellforge={"runner_end": "signalled" if signalled else "exited"},
                        clean=not forced and not game_exit, outcome="clean-quit" if not forced else "ended-by-harness-kill")

        @contextmanager
        def record(pid, created, directory, *, status):
            status.update(started=True)
            try:
                yield Mock()
            finally:
                calls.append("audio")
                status.update(complete=True, exitCode=0)
                qa.save(directory / "system-audio.json", dict(pid=pid, created=created, image=str(qa.GAME),
                                                               packets=10, frames=1))

        def bot():
            if interrupted:
                guard.side_effect = DesktopPause("operator input")
                guard()
            raise qa.Blocked("bot lost terrain")

        def wait(check, predicate, seconds, what, *rest):
            self.assertIsNot(check, guard)
            check()
            qa.require(predicate(), what)

        session.start.side_effect, session.stop.side_effect = start, stop
        self.enterContext(patch.dict(qa.sys.modules, modules))
        game = Mock()
        game.run.side_effect = bot
        game.report = dict(combat=[], missions=[], deaths=2, creditedSeconds=0)
        create_game = Mock(return_value=game)
        if obstructed:
            create_game.side_effect = DesktopPause("QA window obstructed for 60s")
        self.enterContext(patch.multiple(qa, HF=hf, Game=create_game, record=record, stage=stage,
                          transaction=transaction, cli=Mock(return_value={"mods": []}), mod_state=Mock(),
                          require_desktop=Mock(), live_environment=Mock(), staged_launcher=Mock(),
                          dump_inventory=Mock(side_effect=[{}, {"new.dmp": (1, 2)} if crash else {}]),
                          validate_result=Mock(), switches_off=Mock(return_value=True), wait_for=wait,
                          process_handle=Mock(side_effect=lambda pid: Mock(pid=pid)), game_exit_epoch=exit_time,
                          exit_code=lambda handle, _: game_exit if handle.pid == 17 else 0))
        recorder = self.enterContext(patch.object(perf_capture, "capture"))
        self.enterContext(patch.object(soak_performance, "analyze", return_value=dict(windows={}, errors=[])))
        with patch("sys.stdout", io.StringIO()) as output:
            qa.run_soak(args, guard, Mock())
        if early_exit:
            recorder.assert_not_called()
        else:
            recorder.assert_called_once()
            self.assertTrue(recorder.call_args.kwargs["until_exit"])
            self.assertEqual(qa.read(recorder.call_args.args[0]), dict(pid=17, created=77))
        self.assertEqual(calls, ["quit", "restore"] if handshake or early_exit else ["audio", "quit", "restore"])
        result = qa.read(root / "clones-soak/soak.json")
        self.assertEqual(output.getvalue().splitlines(), [qa.soak_summary(result)])
        self.assertEqual(result["restored"], not restore_failed)
        self.assertEqual(result["exit"]["runner"], 0)
        if not early_exit:
            self.assertEqual(result["exit"]["game"], game_exit)
        self.assertEqual(qa.soak_ledger(root)[0]["candidateFailures"], result["candidateFailures"])
        self.assertEqual(qa.soak_ledger(root)[0]["anomalies"], result["anomalies"])
        return result

    def test_bot_exception_finalizes_without_blame(self):
        result = self.simulate()
        self.assertEqual(result["verdict"], "incomplete")
        self.assertFalse(result["candidateFailures"])
        self.assertIn("bot lost terrain", str(result["errors"]))
        self.assertTrue(result["exit"]["validated"] and result["exit"]["unassisted"])
        self.assertEqual(result["deaths"], 2)
        self.assertIn("result.json", result["evidence"])
        self.assertIn("restore.json", result["evidence"])

    def test_obstruction_during_boot_with_natural_exit_and_job_cleanup_is_nonsticky(self):
        result = self.simulate(obstructed=True, game_exit=-1219362813,
                               result_fields=dict(gameExitCode="0x00000000", jobActiveAtStop=1))
        self.assertEqual(result["verdict"], "interrupted")
        self.assertEqual(result["candidateFailures"], [])
        status = result["exit"]
        self.assertTrue(status["gameQuitRequested"] and status["gameExitedNaturally"])
        self.assertFalse(status["runnerStopRequested"] or status.get("runnerForcedStop"))
        self.assertEqual(status["runnerJobStopCode"], "0xB7520003")
        self.assertEqual(result["anomalies"], [dict(codeHex="0xB7520003", secondsSinceLoad=33.401,
                                                    stateAtQuit="ship", sources=["game"])])
        self.assertTrue(result["restored"])

    def test_harness_abort_before_ready_keeps_matching_nonzero_codes_as_one_anomaly(self):
        result = self.simulate(game_exit=7, result_fields=dict(gameExitCode="0x00000007"))
        self.assertEqual(result["verdict"], "incomplete")
        self.assertEqual(result["candidateFailures"], [])
        self.assertEqual([a["codeHex"] for a in result["anomalies"]], ["0x00000007"])
        self.assertFalse(result["exit"]["missionAccepted"])

    def test_job_stop_inside_grace_after_ready_uses_game_exit_time(self):
        result = self.simulate(accepted=True, game_exit=-1219362813, teardown_seconds=6.1)
        self.assertEqual(result["verdict"], "incomplete")
        self.assertFalse(result["candidateFailures"] or result["exit"]["unassisted"])
        self.assertTrue(result["exit"]["missionAccepted"])
        self.assertEqual(result["anomalies"], [dict(kind="slow-teardown", codeHex="0xB7520003", sources=["game"],
                                                      stateAtQuit="ship", secondsSinceLoad=33.401, quitToJobStopSeconds=6.15,
                                                      timingSource="game-exit", sessionSeconds=69.501)])
        self.assertIn("slow-teardown 0xB7520003 quit-to-job-stop=6.150s session=69.501s", qa.soak_summary(result))

    def test_game_alive_at_grace_deadline_is_sticky_even_with_zero_exit(self):
        for code in (0, 0xB7520003):
            with self.subTest(code=code):
                result = self.simulate(accepted=True, game_exit=code, teardown_seconds=20.)
                self.assertEqual(result["verdict"], "failed")
                self.assertIn("20 s grace", str(result["candidateFailures"]))
                self.assertFalse(result["anomalies"])

    def test_short_teardown_does_not_excuse_any_other_failure(self):
        for options in (dict(crash=True), dict(assisted=True), dict(forced=True), dict(signalled=True),
                        dict(result_fields={"gameHung": {}}), dict(result_fields={"stuckQuitting": {}}),
                        dict(result_fields={"jobActiveAtStop": 0}), dict(result_fields={"gameExitCode": 1}),
                        dict(result_fields={"gameExitedNaturally": False, "gameClose": {"outcome": "ClosedByItself"}})):
            with self.subTest(options=options):
                result = self.simulate(accepted=True, game_exit=0xB7520003, teardown_seconds=5., **options)
                self.assertTrue(result["candidateFailures"])
                self.assertFalse(result["anomalies"])
        unnatural = self.simulate(result_fields={"gameExitedNaturally": False,
                                                 "gameClose": {"outcome": "AlreadyExited"}})
        self.assertIn("game did not exit naturally", unnatural["candidateFailures"])

    def test_accepted_ready_before_telemetry_is_sticky_even_with_no_credit(self):
        result = self.simulate(accepted=True, game_exit=0xB7520003)
        self.assertTrue(result["exit"]["missionAccepted"])
        self.assertFalse(result["missions"] or result["creditedSeconds"] or result["anomalies"])
        self.assertEqual(result["verdict"], "failed")
        self.assertIn("game process exit", str(result["candidateFailures"]))

    def test_early_unrequested_exit_is_sticky(self):
        result = self.simulate(game_exit=7, how=None)
        self.assertEqual(result["verdict"], "failed")
        self.assertFalse(result["anomalies"])

    def test_watchdog_and_interrupted_crash_still_block_the_candidate(self):
        watchdog = self.simulate(game_exit=0xB7520001)
        self.assertEqual(watchdog["verdict"], "failed")
        self.assertFalse(watchdog["anomalies"])
        interrupted = self.simulate(interrupted=True, crash=True)
        self.assertEqual(interrupted["verdict"], "interrupted")
        self.assertEqual(interrupted["blockingFailures"][0]["attemptId"], interrupted["attemptId"])
        self.assertTrue(interrupted["candidateFailures"])

    def test_guard_or_fault_evidence_overrides_early_quit(self):
        for options in (dict(assisted=True), dict(crash=True), dict(forced=True),
                        dict(result_fields={"stuckQuitting": {}}), dict(result_fields={"gameHung": {}}),
                        dict(result_fields={"windowsCrash": {"code": "0xC0000005"}}),
                        dict(result_fields={"gameClose": {"outcome": "TimedOut"}}),
                        dict(result_fields={"gameExitedNaturally": False, "gameExitCode": "0xB7520003"})):
            with self.subTest(options=options):
                result = self.simulate(game_exit=-1219362813, **options)
                self.assertEqual(result["verdict"], "failed")
                self.assertTrue(result["candidateFailures"])
                self.assertFalse(result["anomalies"])

    def test_runner_request_distinct_from_forcing_live_process_to_stop(self):
        signalled = self.simulate(signalled=True)
        self.assertTrue(signalled["exit"]["runnerStopRequested"])
        self.assertEqual(signalled["verdict"], "incomplete")
        self.assertFalse(signalled["candidateFailures"])
        killed = self.simulate(result_fields=dict(gameClose=dict(outcome="EndedAtOnce")))
        self.assertTrue(killed["exit"]["runnerForcedStop"])
        self.assertEqual(killed["verdict"], "failed")

    def abort_during_setup(self, guard):
        with scratch() as root:
            args = SimpleNamespace(out=root, phase="clones-soak", launcher_exe=root / "rc", catalog=root / "cat",
                                   combat_seconds=540, soak_budget_seconds=2700, max_missions=6)
            args.launcher_exe.write_bytes(b"rc")
            args.catalog.write_bytes(b"catalog")
            qa.save(root / "baseline.json", baseline_fixture())
            gate = Mock(QA_HELLFORGE=qa.HF, TX_SNAPSHOT_ITEMS=())
            gate.assert_isolated_qa_root = Mock(return_value=qa.HF)
            gate.running_guarded_processes.return_value = []
            good = dict(passed=True, fullModsHash=True, issues=[], activeProcesses=[], steam={"ready": True})
            gate.verify_against_baseline.return_value = good
            gate.rollback_transaction.return_value = {"verification": good}
            with patch.dict(qa.sys.modules, {"qa_baseline_and_gate": gate}), \
                    patch.multiple(qa, BASELINE=root / "baseline.json", live_environment=Mock(), require_desktop=Mock(),
                                   verify_game=Mock(return_value=dict(build=qa.BUILD, files=135, matches=135)),
                                   journal=Mock(side_effect=[qa.Blocked("journal failed"), None])), \
                    patch.object(qa, "stage") as stage, patch("sys.stdout", io.StringIO()) as output:
                qa.run_soak(args, guard, Mock())
            stage.assert_not_called()
            result = qa.read(root / "clones-soak/soak.json")
            self.assertEqual(output.getvalue().splitlines(), [qa.soak_summary(result)])
            return gate, result

    def test_interruption_before_transaction_has_nothing_to_restore(self):
        from idle_desktop import DesktopPause
        for at_preflight in (True, False):
            with self.subTest(at_preflight=at_preflight):
                guard = Mock(side_effect=([True, True] if at_preflight else []) + [DesktopPause("operator input")])
                gate, result = self.abort_during_setup(guard)
                gate.begin_transaction.assert_not_called()
                gate.rollback_transaction.assert_not_called()
                self.assertEqual(gate.verify_against_baseline.call_count, int(at_preflight))
                self.assertEqual(result["errors"], ["transaction: DesktopPause operator input"])
                self.assertNotIn("restore.json", result["evidence"])
                self.assertNotIn("txId", result)
                self.assertFalse(result["restoreRequired"] or result["restored"])
                self.assertEqual(result["verdict"], "interrupted")

    def test_armed_snapshot_that_fails_before_yield_still_rolls_back(self):
        gate, result = self.abort_during_setup(Mock())
        self.assertEqual(result["verdict"], "incomplete")
        self.assertTrue(result["restoreRequired"] and result["restored"])
        gate.rollback_transaction.assert_called_once_with(result["txId"], full_verify=True)

    def test_operator_interruption_does_not_block_cleanup(self):
        result = self.simulate(interrupted=True)
        self.assertEqual(result["verdict"], "interrupted")
        self.assertFalse(result["candidateFailures"])
        self.assertTrue(result["audio"]["complete"] and result["exit"]["unassisted"])

    def test_faults_survive_missing_result_and_bot_exception(self):
        result = self.simulate(crash=True, missing=True)
        self.assertEqual(result["verdict"], "failed")
        self.assertIn("new.dmp", result["exit"]["dumpDelta"])
        self.assertIn("crash:", str(result["candidateFailures"]))
        self.assertIn("DXGI_ERROR_DEVICE_HUNG", str(result["candidateFailures"]))

    def test_guard_assistance_is_sticky_even_with_zero_exit_codes(self):
        result = self.simulate(assisted=True)
        self.assertEqual(result["verdict"], "failed")
        self.assertIn("guard_intervention=1", str(result["candidateFailures"]))

    def test_owned_launch_finalized_even_if_agent_hello_raises(self):
        result = self.simulate(handshake=True)
        self.assertEqual(result["verdict"], "incomplete")
        self.assertIn("hello failed", str(result["errors"]))
        self.assertFalse(result["audio"]["started"])
        self.assertTrue(result["exit"]["unassisted"])

    def test_partial_launch_records_early_exit_without_attaching_to_stale_pid(self):
        result = self.simulate(early_exit=True)
        self.assertEqual(result["verdict"], "failed")
        self.assertEqual(result["exit"]["reportedGame"], 1)

    def test_failed_restoration_cannot_hide_forced_stop(self):
        result = self.simulate(forced=True, restore_failed=True)
        self.assertEqual(result["verdict"], "failed")
        self.assertIn("assisted termination", result["candidateFailures"])
        self.assertIn("restore failed", str(result["errors"]))


class SessionSafety(unittest.TestCase):
    def test_game_exit_time_uses_the_owned_process_filetime(self):
        def times(handle, created, exited, *_):
            self.assertEqual(handle.value, 91)
            created._obj.value = 116444736000000000
            exited._obj.value = 116444736061250000
            return True
        dll = SimpleNamespace(kernel32=SimpleNamespace(GetProcessTimes=times))
        with patch.object(qa.ctypes, "windll", dll, create=True):
            self.assertEqual(qa.game_exit_epoch(91, 116444736000000000), 6.125)
            with self.assertRaisesRegex(qa.Blocked, "foreign"):
                qa.game_exit_epoch(91, 116444736000000001)

    def test_stop_first_then_exit_wait_without_game_window_message(self):
        manifest = {"pid": 7, "session": "owned"}
        state, session, windows = Mock(), Mock(), Mock()
        state.return_value.load.return_value = manifest
        session._session_identity.side_effect = lambda row: row["session"]
        calls = []
        session.stop.side_effect = lambda *a, **kw: calls.append(("stop", kw["expected_manifest"]))
        modules = {"hd2h": SimpleNamespace(session=session), "win32gui": windows,
                   "hd2h.state": SimpleNamespace(State=state)}
        with patch.dict(qa.sys.modules, modules), patch.object(qa, "exit_code", side_effect=lambda *a: calls.append("wait")):
            qa.close_game(Mock(), manifest, Mock())
        self.assertEqual(calls, [("stop", manifest), "wait"])
        windows.PostMessage.assert_not_called()

    def test_session_replacement_blocks_stop_retry(self):
        state, session = Mock(), Mock()
        session._session_identity.side_effect = lambda row: row["pid"]
        state.return_value.load.side_effect = [{"pid": 7}, {"pid": 8}]
        session.stop.side_effect = RuntimeError("failed stop")
        modules = {"hd2h": SimpleNamespace(session=session), "hd2h.state": SimpleNamespace(State=state)}
        with patch.dict(qa.sys.modules, modules), self.assertRaisesRegex(RuntimeError, "failed stop"):
            qa.close_game(Mock(), {"pid": 7}, Mock())
        self.assertEqual(session.stop.call_count, 1)

    def test_failed_stop_revalidates_before_forced_session_cleanup(self):
        state, session = Mock(), Mock()
        manifest = {"pid": 7, "created": 12345, "hellforge_run": "owned"}
        session._session_identity.side_effect = lambda row: tuple(row.values())
        state.return_value.load.return_value = manifest
        session.stop.side_effect = [TimeoutError("no session quit"), None]
        modules = {"hd2h": SimpleNamespace(session=session), "hd2h.state": SimpleNamespace(State=state)}
        with patch.dict(qa.sys.modules, modules), self.assertRaisesRegex(TimeoutError, "no session quit"):
            qa.close_game(Mock(), manifest, Mock())
        self.assertEqual(state.return_value.load.call_count, 2)
        self.assertEqual([call.kwargs.get("kill", False) for call in session.stop.call_args_list], [False, True])
        self.assertTrue(all(call.kwargs["expected_manifest"] is manifest for call in session.stop.call_args_list))

    def test_launcher_ui_errors_or_timeout_still_terminate_and_wait(self):
        for problem in ("no window", "post failed", "timeout", "handle failed", "wrong owner"):
            with self.subTest(problem=problem):
                windows, process, handle = Mock(), Mock(), Mock()
                app = Mock(pid=47)
                app.is_running.side_effect = [True, True, False]
                process.GetWindowThreadProcessId.return_value = (0, 12 if problem == "wrong owner" else 47)
                if problem == "post failed":
                    windows.PostMessage.side_effect = RuntimeError("UIA")
                if problem == "handle failed":
                    handle = None
                modules = {"win32gui": windows, "win32con": Mock(), "win32process": process}
                with (patch.dict(qa.sys.modules, modules), patch.object(qa, "gui_window", return_value=None),
                      patch.object(qa, "exit_code", side_effect=[qa.Blocked("timeout"), 1] if problem == "timeout"
                                   else [1]) as wait, self.assertRaises(RuntimeError)):
                    qa.close_launcher(app, handle, None if problem in ("no window", "handle failed") else 81)
                app.terminate.assert_called_once()
                app.wait.assert_called_once()
                if handle:
                    handle.Close.assert_called_once()
                    self.assertEqual(wait.call_count, 2 if problem == "timeout" else 1)
                if problem == "wrong owner":
                    windows.PostMessage.assert_not_called()

    def test_handle_open_failure_is_inside_launcher_cleanup(self):
        app = Mock(pid=41)
        with (patch.object(qa, "save"), patch.object(qa, "staged_launcher", return_value=Path("rc/Clonedivers.exe")),
              patch.object(qa, "wmi", return_value=app),
              patch.object(qa, "process_handle", side_effect=OSError("open handle")),
              patch.object(qa, "close_launcher", return_value=0) as close, self.assertRaises(OSError)):
            qa.gui_phase(Mock(), Mock(), Path(), {})
        close.assert_called_once_with(app, None, None)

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
                patch.object(qa, "staged_launcher") as verified, \
                patch.object(qa, "read", return_value={"selectedProfile": qa.PROFILE}):
            with self.assertRaisesRegex(TimeoutError, "handshake"):
                qa.live_game(Mock(), Mock(), Path("offline"), "empire", {}, Mock())
        self.assertEqual(owned.call_count, 1)
        verified.assert_called_once_with(Path("offline"))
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
                "--launcher-exe", "Clonedivers.exe", "--catalog", "m.json", "--zips", "z", "--clones-pack", "p"]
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

    def test_single_exo_9slot_cooldown_dual_and_exo45_subrun_merge(self):
        for walker_id in (27, 10):
            slots_9 = [walker_id, 63, 18, 65, 3, 150, 118, 4, 83]
            slots_8 = [s for s in slots_9 if s <= 149]
            self.assertEqual(qa.briefing_slots(slots_8), slots_8)
            self.assertEqual(qa.briefing_slots(slots_9), slots_9)
            log_text = (
                "Drop Prep 5+4 peer=1\nmission build before=9 native=14 after=14 live_diff=12 first=5 "
                f"types=[124,145,33,123,128,{','.join(map(str, slots_9))}]\n"
            )
            self.assertEqual(qa.doubled_loadout(log_text, slots_8), slots_9)
            self.assertEqual(qa.doubled_loadout(log_text, slots_9), slots_9)
        game = CombatTests.game()
        game.mode, game.ui = "empire", Mock()
        game.view = Mock(return_value={"avatar": 1, "position": [0., 0., 0.]})
        game.report["slots"] = [27, 63, 18, 65, 3, 118, 4, 83]
        s1 = dict(entity=41, resource=PATRIOT, position=[0., 3., 1.])
        s2 = dict(entity=59, resource=PATRIOT, position=[0., 7., 1.])
        game.empire_first_scout, game.empire_first_scout_t, game.empire_dual_pending = s1, 100., True
        game.approach, game.aim, game.act, game.burst, game.throw = (
            Mock(return_value=True), Mock(return_value=True), Mock(), Mock(), Mock())
        game.nearby = Mock(return_value=[s1, s2])
        game.deliver = Mock(return_value=s2)
        game.during = contextmanager(lambda *a, **kw: iter([None]))
        w_before = "ATST_WRITER health walkers=1 wrecks=0\n"
        w_after = w_before + "ATST_WRITER health walkers=2 wrecks=1\n"
        game.log = Mock(side_effect=[w_before, w_after, w_after, w_after])
        with patch.object(qa.time, "monotonic", return_value=500.):
            self.assertFalse(game.empire_finish_dual())
            self.assertTrue(game.empire_dual_pending)
        with patch.object(qa.time, "monotonic", return_value=620.), patch.object(qa.time, "sleep"):
            self.assertTrue(game.empire_finish_dual())
            self.assertFalse(game.empire_dual_pending)
            self.assertEqual(game.report["dual"], [41, 59])
        for prompt in ("[E] SCOUT WALKER", "E SCOUT WALHER", "[E] AT-TE", "[E] HEAVY WALKER", "E HEAVY WALHER", "[E] Enter AT-TE"):
            qa.hatch_prompt(prompt)
        qa.any_walker_hatch_prompt("[E] SCOUT WALKER", "empire")
        qa.any_walker_hatch_prompt("[E] AT-ST", "empire")
        with self.assertRaises(qa.Blocked):
            qa.any_walker_hatch_prompt("[E] AT-ST", "clones")

    def test_wilderness_mission_filter_and_respawn_safe_nearby(self):
        game = CombatTests.game()
        game.ctrl = Mock()
        game.ctrl.call.side_effect = RuntimeError("run error: local player is not alive")
        with self.assertRaises(RuntimeError):
            game.nearby()
        game.ui = Mock()
        self.assertEqual(game.nearby(), [])
        game.ctrl.call.side_effect = RuntimeError("run error: avatar is still spawning")
        self.assertEqual(game.nearby(), [])
        game.ctrl.call.side_effect = RuntimeError("unrelated mailbox breakdown")
        with self.assertRaises(RuntimeError):
            game.nearby()
        views = iter([None, None, {"avatar": 77, "position": [1., 2., 0.]}])
        game.view = Mock(side_effect=lambda: next(views))
        game.act = Mock()
        game._last_alive_avatar = 42
        with patch.object(qa.time, "sleep"):
            st = game.wait_alive(timeout=5)
        self.assertEqual(st["avatar"], 77)
        self.assertEqual(game._last_alive_avatar, 77)
        game.act.assert_called_once_with(keys=("W", "SHIFT"), seconds=1.1)

        # Megacity mission types (35-40 / tag [3]) and stealth commando types (41-45) are skipped in favor of tag [1].
        game2 = CombatTests.game()
        game2.ui = Mock()
        game2.opts = SimpleNamespace(planet=114, mission_pick=0)
        game2.driver = Mock()
        game2.driver.probe.board.return_value = {"active_op": False}
        game2.driver.probe.operations.return_value = [1]
        game2.driver.probe.mission_record = Mock()
        game2.driver.probe.mission_tags = Mock(return_value=[1])
        game2.driver.probe.base = 0x1000
        game2.driver.probe.offsets = SimpleNamespace(tables={"mission_definitions": (0x200, 16)})
        records = {
            38: struct.pack("<4I", 0x86D0F227, 0, 0, 0),  # Megacity Destroy Command Bunkers (must skip)
            44: struct.pack("<4I", 0x86D0F227, 0, 0, 0),  # Stealth Commando (must skip)
            12: struct.pack("<4I", 0x26640928, 0, 0, 0),  # Wilderness Launch ICBM (must choose)
        }
        game2.driver.probe.read.side_effect = lambda addr, size: records[(addr - 0x1200) // 16]
        fixtures = [
            {"type": 38, "mission_type": 38, "region_tags": [3], "slot": 0},
            {"type": 44, "mission_type": 44, "region_tags": [1], "slot": 1},
            {"type": 12, "mission_type": 12, "region_tags": [1], "slot": 2},
        ]
        fake_mission = SimpleNamespace(
            open_missions=lambda *a: [(0, f) for f in fixtures],
            mission_fixture=lambda op, rec, tags: rec,
        )
        with patch.dict(qa.sys.modules, {"hd2h": SimpleNamespace(mission=fake_mission), "hd2h.mission": fake_mission}):
            game2.select_standard_d12_mission()
        game2.driver.select.assert_called_once_with(
            12, planet=114, faction="automaton", fixture=fixtures[2]
        )

        # Colliding with a Hellpod cylinder at ~2.05m stops approach() instead of grinding W for 45s.
        game3 = CombatTests.game()
        game3.ui = Mock()
        game3.ctrl = Mock()
        game3.act = Mock()
        game3.view = Mock(return_value={"avatar": 9, "position": [0.0, 0.0, 0.0]})
        with patch.dict(qa.sys.modules, {"mission_driver": SimpleNamespace(face_waypoint=lambda *a: True)}):
            self.assertTrue(game3.approach({"position": [2.05, 0.0, 0.0]}, 1.85, steps=14))
            self.assertLessEqual(game3.act.call_count, 4)
            game3.act.reset_mock()
            self.assertFalse(game3.approach({"position": [12.0, 0.0, 0.0]}, 1.85, steps=14))

        # beam_shuttle holds shoulder-aim (RMB) + beam (LMB) and always releases both on crash dive.
        game4 = CombatTests.game()
        game4.ui = Mock()
        game4.mode = "empire"
        sent_flags = []
        game4.input = SimpleNamespace(
            manifest={},
            window=101,
            user=SimpleNamespace(GetForegroundWindow=lambda: 101),
            _focus=Mock(),
            _key=Mock(),
            _send=lambda inp: sent_flags.append((inp.kind, inp.payload.mouse.flags)),
        )
        game4.view = Mock(return_value={
            "avatar": 1, "position": [0.0, 0.0, 0.0],
            "camera": {"position": [0.0, 0.0, 1.5], "forward": [0.0, 1.0, 0.5]},
        })
        shuttle_res = next(iter(qa.SHUTTLES))
        game4.nearby = Mock(return_value=[{"entity": 777, "resource": shuttle_res, "position": [2.0, 40.0, 30.0], "distance": 50.0}])
        game4.capture = Mock()
        game4.log = Mock(side_effect=lambda mid: "ECP_LAMBDA crash dive entity=777 source=heavy_seaf\n" if mid == qa.CAMERA else "")
        fake_pi = SimpleNamespace(
            Input=lambda kind, payload: SimpleNamespace(kind=kind, payload=payload),
            Payload=lambda mouse=None, key=None: SimpleNamespace(mouse=mouse, key=key),
            Mouse=lambda dx, dy, data, flags, t, extra: SimpleNamespace(dx=dx, dy=dy, flags=flags, extra=extra),
        )
        with patch.dict(qa.sys.modules, {"hd2h": SimpleNamespace(player_input=fake_pi), "hd2h.player_input": fake_pi}), \
                patch.object(qa.time, "sleep"):
            self.assertTrue(game4.beam_shuttle(777, "", "", {}))
        self.assertEqual([f for _, f in sent_flags], [8, 2, 4, 16])

        # Fallback AP2 Service Rifle reloads mid-pass by wall-clock fire duration (~4.05s) even at ~0.6s/tick
        # and resumes magazine #2 inside the extended 11.6s pass budget before crash dive.
        game5 = CombatTests.game()
        game5.ui = Mock()
        game5.mode = "empire"
        game5._las98_avatar = 1864
        rifle_flags = []
        rifle_keys = []
        posted = qa.qa_input_receipts.Posted() if hasattr(qa, "qa_input_receipts") else __import__("qa_input_receipts").Posted()

        def stamp_and_record(inp):
            posted.stamp(inp)
            rifle_flags.append(inp.payload.mouse.flags)

        game5.input = SimpleNamespace(
            manifest={},
            window=101,
            user=SimpleNamespace(GetForegroundWindow=lambda: 101),
            _focus=Mock(),
            _key=Mock(),
            _send=stamp_and_record,
        )
        game5.key = lambda k, *a: rifle_keys.append(k)
        game5.view = Mock(return_value={
            "avatar": 4194453, "position": [0.0, 0.0, 0.0],
            "camera": {"position": [0.0, 0.0, 1.5], "forward": [0.0, 1.0, 0.5]},
        })
        clock = [100.0]

        def advance_clock(dt=0.62):
            clock[0] += dt
            return clock[0]

        game5.nearby_shuttles = Mock(side_effect=lambda *_: [
            {"entity": 778, "resource": shuttle_res, "position": [2.0, 40.0 + (clock[0] - 100.0) * 12.0, 35.0], "distance": 52.0}
        ])
        game5.capture = Mock()
        game5.log = Mock(side_effect=lambda mid: (
            "ECP_LAMBDA crash dive entity=778 source=heavy_seaf\n"
            if mid == qa.CAMERA and clock[0] >= 108.5 else ""
        ))
        with patch.dict(qa.sys.modules, {"hd2h": SimpleNamespace(player_input=fake_pi), "hd2h.player_input": fake_pi}), \
                patch.object(qa.time, "monotonic", side_effect=lambda: advance_clock(0.18)), \
                patch.object(qa.time, "sleep"):
            self.assertTrue(game5.beam_shuttle(778, "", "", {}))
        self.assertEqual(rifle_keys, ["R"])
        # Initial RMB(8)+LMB(2) -> mid-pass LMB_UP(4)+RMB_UP(16) -> magazine #2 RMB(8)+LMB(2) -> finally LMB_UP(4)+RMB_UP(16)
        btn_events = [f for f in rifle_flags if f != 1]
        self.assertEqual(btn_events, [8, 2, 4, 16, 8, 2, 4, 16])
        aat_log = (
            "19:06:06.977 adding entity clonedivers/chaos/v34/owned_bots_9 "
            "(43e16349762ae8e8) as a copy of d37e8d120d2836e3, 1 record(s) of its own\n"
        )
        self.assertIn("43e16349762ae8e8", qa.aat_resources(aat_log))
        self.assertIn("d37e8d120d2836e3", qa.aat_resources(aat_log))
        unjammed = Image.new("RGB", (1280, 720), (20, 20, 20))
        for xx in range(30, 100):
            for yy in range(30, 40):
                unjammed.putpixel((xx, yy), (210, 210, 210))
        self.assertFalse(qa.stratagems_jammed_image(unjammed))
        jammed = Image.new("RGB", (1280, 720), (20, 20, 20))
        for xx in range(30, 100):
            for yy in range(30, 40):
                jammed.putpixel((xx, yy), (200, 35, 35))
        self.assertTrue(qa.stratagems_jammed_image(jammed))

        # Exercise recover_dropped_beam through real validate_route bounds.
        game5 = CombatTests.game()
        game5.ui = Mock()
        game5._las98_avatar = 10
        game5._las98_pos = [1.0, 2.0, 0.0]
        game5.view = Mock(return_value={"avatar": 11, "position": [1.0, 2.0, 0.0]})
        game5.approach = Mock(return_value=True)
        game5.verify_beam_equipped = Mock(side_effect=[False, True])
        game5.input.perform = Mock()
        with patch.object(qa.time, "sleep"):
            game5.recover_dropped_beam()
        self.assertEqual(game5._las98_avatar, 11)

        dispatch_log = (
            "01:59:24.835 CHAOS_WAVE_DISPATCH: event=squid_ships mode=transport ship=74e2285c01da4f71 "
            "ships=1 q=0 count=6 queued=0 cargo_patched=1 anchor=(31.4,94.3,10.8)\n"
            "01:59:40.000 CHAOS_WAVE_DISPATCH: event=bug_breach mode=breach anchor=(1.0,2.0,3.0)\n"
            "01:59:55.078 CHAOS_WAVE_DISPATCH: event=squid_ships mode=transport ship=74e2285c01da4f71 "
            "ships=1 q=0 count=6 queued=0 cargo_patched=1 anchor=(-71.0,-3.8,13.1)\n"
        )
        self.assertEqual(
            qa.transport_dispatch_anchors(dispatch_log),
            [(1, [31.4, 94.3, 10.8]), (2, [-71.0, -3.8, 13.1])],
        )
        self.assertEqual(
            qa.transport_dispatch_anchors(
                dispatch_log,
                max_age_seconds=7.5,
                now_utc=qa.datetime(2026, 12, 23, 2, 0, 1, 0, tzinfo=qa.timezone.utc),
            ),
            [(2, [-71.0, -3.8, 13.1])],
        )
        self.assertEqual(
            qa.transport_dispatch_anchors(
                dispatch_log,
                max_age_seconds=7.5,
                now_utc=qa.datetime(2026, 12, 23, 2, 0, 10, 0, tzinfo=qa.timezone.utc),
            ),
            [],
        )
        game6 = CombatTests.game()
        game6.ui = Mock()
        game6.ctrl = SimpleNamespace(
            call=Mock(return_value=[{"entity": 100, "resource": "14765c8f42e37dd0", "position": [5.0, 0.0, 0.0], "distance": 5.0}]),
            config={"game": 1, "engine": 2, "pins": {"unit": ["engine", 0, "00"]}, "entity_layout": {"capacity": 8, "records_offset": 0}},
            mailbox=SimpleNamespace(call=Mock(return_value=[[{"entity": 4195237, "resource": qa.WARP_SHIP, "position": [12.0, 0.0, 22.0], "distance": 25.0}]])),
        )
        fake_controls = SimpleNamespace(lua_value=lambda v: repr(v))
        with patch.dict(qa.sys.modules, {"hd2h": SimpleNamespace(controls=fake_controls), "hd2h.controls": fake_controls}):
            merged = game6.nearby()
        self.assertEqual([r["entity"] for r in merged], [100, 4195237])
        tracked_cache = {}
        game6.log = Mock(return_value=dispatch_log)
        with patch.object(qa.time, "monotonic", side_effect=[10.0, 12.2, 13.0]):
            game6._refresh_chaos_cache(tracked_cache, max_age=1.8)
            game6._refresh_chaos_cache(tracked_cache, max_age=1.8)
            game6._refresh_chaos_cache(tracked_cache, max_age=1.8)
        self.assertEqual(game6.log.call_count, 2)

        # get_laser() updates origin after throw("las98") sprints out of a Stratagem Jammer (~74m away).
        game7 = CombatTests.game()
        game7.ui = Mock()
        game7.ctrl = Mock()
        game7.mode = "empire"
        pos = [[-9.67, 55.32, 0.0]]
        game7.view = Mock(side_effect=lambda: {"avatar": 1864, "position": list(pos[0]), "health": 1.0, "max_health": 1.0})
        game7.wait_alive = Mock(side_effect=lambda *a, **kw: {"avatar": 1864, "position": list(pos[0]), "health": 1.0, "max_health": 1.0})
        game7.auto_stim = Mock()
        game7.act = Mock()
        game7.key = Mock()
        game7.select_support_weapon = Mock()
        game7.capture = Mock(return_value=None)
        game7.text = Mock(return_value="LAS-98")
        game7.white_hud_text = Mock(return_value="LAS-98")
        game7.aim = Mock(return_value=True)
        game7.verify_beam_equipped = Mock(return_value=True)

        def jammer_clearing_throw(key):
            self.assertEqual(key, "las98")
            pos[0] = [-5.63, -18.79, 0.0]
            return {100}

        game7.throw = Mock(side_effect=jammer_clearing_throw)
        pod_weapon = {"entity": 555, "resource": "deadbeef00000001", "position": [-4.5, -17.9, 0.0], "distance": 1.4}
        nearby_calls = [0]

        def fake_nearby():
            nearby_calls[0] += 1
            if nearby_calls[0] == 1:
                return []  # initial near_walker check before throw
            return [pod_weapon]

        game7.nearby = Mock(side_effect=fake_nearby)
        approached_targets = []

        def record_approach(target, tol, steps=14):
            approached_targets.append(list(target["position"][:2]))
            return True

        game7.approach = Mock(side_effect=record_approach)
        clock7 = [200.0]

        def tick7():
            clock7[0] += 2.6
            return clock7[0]

        with patch.dict(qa.sys.modules, {"mission_driver": SimpleNamespace(face_waypoint=lambda *a: True)}), \
                patch.object(qa.time, "monotonic", side_effect=tick7), \
                patch.object(qa.time, "sleep"):
            game7.get_laser()
        self.assertEqual(game7._las98_avatar, 1864)
        self.assertEqual(approached_targets, [[-4.5, -17.9]])

        # empire_finish_dual() with live ctrl/input throws ONE strike and sprints clear immediately (never dials twice at 4.8m).
        game8 = CombatTests.game()
        game8.mode, game8.ui, game8.ctrl, game8.input = "empire", Mock(), Mock(), Mock()
        game8.view = Mock(return_value={"avatar": 77, "position": [0.0, 0.0, 0.0], "health": {"current": 100.0, "maximum": 100.0}})
        game8.wait_alive = Mock(return_value={"avatar": 77, "position": [0.0, 0.0, 0.0], "health": {"current": 100.0, "maximum": 100.0}})
        game8.auto_stim, game8.key, game8.aim, game8.burst = Mock(), Mock(), Mock(return_value=True), Mock()
        s1 = dict(entity=41, resource=PATRIOT, position=[0.0, 4.5, 0.0], distance=4.5)
        s2 = dict(entity=59, resource=PATRIOT, position=[0.0, 11.0, 0.0], distance=11.0)
        game8.empire_first_scout, game8.empire_first_scout_t, game8.empire_dual_pending = s1, 100.0, True
        game8.approach = Mock(return_value=True)
        game8.nearby = Mock(return_value=[s1, s2])
        game8.deliver = Mock(return_value=s2)
        game8.during = contextmanager(lambda *a, **kw: iter([None]))
        seq8 = []
        game8.throw = Mock(side_effect=lambda k: seq8.append(("throw", k)))
        game8.act = Mock(side_effect=lambda **kw: seq8.append(("act", kw.get("keys"), kw.get("dx"))))
        w0 = "ATST_WRITER health walkers=1 wrecks=0\n"
        w2 = w0 + "ATST_WRITER health walkers=2 wrecks=0\n"
        ww = w2 + "ATST_WRITER health walkers=1 wrecks=1\n"
        log_idx = [0]

        def fake_writer_log(_name):
            log_idx[0] += 1
            return w0 if log_idx[0] == 1 else (w2 if log_idx[0] <= 11 else ww)

        game8.log = Mock(side_effect=fake_writer_log)
        with patch.dict(qa.sys.modules, {"mission_driver": SimpleNamespace(face_waypoint=lambda *a: True)}), \
                patch.object(qa.time, "monotonic", return_value=620.0), \
                patch.object(qa.time, "sleep"):
            self.assertTrue(game8.empire_finish_dual())
        orbital_i = seq8.index(("throw", "orbital"))
        first_sprint_after_orbital = next(
            i for i in range(orbital_i + 1, len(seq8)) if seq8[i][:2] == ("act", ("W", "SHIFT"))
        )
        air_indices = [i for i, x in enumerate(seq8) if x == ("throw", "air")]
        self.assertEqual(len(air_indices), 1)
        self.assertGreater(air_indices[0], first_sprint_after_orbital + 2)

        # get_laser() blacklists non-weapon stationary corpses so retried_throw fires when a boulder bounces throw #1.
        game9 = CombatTests.game()
        game9.ui, game9.ctrl, game9.input, game9.mode = Mock(), Mock(), Mock(), "empire"
        game9.view = Mock(return_value={"avatar": 91, "position": [0.0, 0.0, 0.0], "health": {"current": 100.0, "maximum": 100.0}})
        game9.wait_alive = Mock(return_value={"avatar": 91, "position": [0.0, 0.0, 0.0], "health": {"current": 100.0, "maximum": 100.0}})
        game9.auto_stim, game9.act, game9.key, game9.select_support_weapon = Mock(), Mock(), Mock(), Mock()
        game9.capture, game9.text, game9.white_hud_text = Mock(return_value=None), Mock(return_value=""), Mock(return_value="")
        game9.aim, game9.approach = Mock(return_value=True), Mock(return_value=True)
        corpse = {"entity": 901, "resource": "corpse0000000001", "position": [1.5, 0.0, 0.0], "distance": 1.5}
        real_las = {"entity": 902, "resource": "las9800000000001", "position": [2.0, 0.5, 0.0], "distance": 2.1}
        throws9 = [0]

        def fake_throw9(key):
            self.assertEqual(key, "las98")
            throws9[0] += 1
            return {100} if throws9[0] == 1 else {100, 901}

        game9.throw = Mock(side_effect=fake_throw9)
        game9.nearby = Mock(side_effect=lambda: [corpse] if throws9[0] <= 1 else [corpse, real_las])
        game9.verify_beam_equipped = Mock(side_effect=lambda: throws9[0] >= 2)
        clock9 = [500.0]

        def tick9():
            clock9[0] += 3.5
            return clock9[0]

        with patch.dict(qa.sys.modules, {"mission_driver": SimpleNamespace(face_waypoint=lambda *a: True)}), \
                patch.object(qa.time, "monotonic", side_effect=tick9), \
                patch.object(qa.time, "sleep"):
            game9.get_laser()
        self.assertEqual(throws9[0], 2)
        self.assertEqual(game9._las98_resource, "las9800000000001")

        # board() skips a dark canyon-shadow probe angle where capture("before_board") raises Blocked and uses the next lit angle.
        game10 = CombatTests.game()
        game10.mode, game10.ui, game10.ctrl, game10.input = "empire", Mock(), Mock(), Mock()
        walker10 = {"entity": 701, "resource": PATRIOT, "position": [4.0, 0.0, 0.0], "distance": 2.4}
        game10.check = Mock()
        game10.nearby = Mock(return_value=[walker10])
        game10.approach = Mock(return_value=True)
        game10.view = Mock(return_value={"avatar": 12, "position": [1.8, 0.0, 0.0], "health": {"current": 100.0, "maximum": 100.0}})
        game10.wait_alive = Mock(return_value={"avatar": 12, "position": [1.8, 0.0, 0.0], "health": {"current": 100.0, "maximum": 100.0}})
        lit_frame = Path("00557-before_board.png")
        mounted_frame = Path("00558-mounted.png")
        cap_calls10 = [0]

        def fake_capture10(label):
            if label == "mounted":
                return mounted_frame
            cap_calls10[0] += 1
            if cap_calls10[0] == 1:
                raise qa.Blocked("insufficient two-dimensional world texture behind HUD")
            return lit_frame

        game10.capture = Mock(side_effect=fake_capture10)
        game10.text = Mock(return_value="[E] SCOUT WALKER")
        game10.white_hud_text = Mock(return_value="")
        game10.act = Mock(return_value=(100, 200))
        game10.event = Mock()
        log_calls10 = [0]

        def fake_cam_log10(_ident):
            log_calls10[0] += 1
            return "" if log_calls10[0] == 1 else "ECP_CAMERA profile_change from=foot to=walker_atst_scaled bypass_reason=active\n"

        game10.log = Mock(side_effect=fake_cam_log10)
        with patch.dict(qa.sys.modules, {"mission_driver": SimpleNamespace(face_waypoint=lambda *a: True)}), \
                patch.object(qa.time, "sleep"):
            _, hatch10 = game10.board(walker10)
        self.assertEqual(cap_calls10[0], 2)
        self.assertEqual(hatch10["png"], "00557-before_board.png")

        # seek_target(mounted_walker=True) marches straight toward distant hostiles (>60m) and sidesteps boulders when stuck.
        game11 = CombatTests.game()
        game11.mode, game11.ui, game11.ctrl, game11.input = "empire", Mock(), Mock(), Mock()
        views11 = [
            {"avatar": 33, "position": [10.0, 10.0, 0.0], "targets": []},
            {"avatar": 33, "position": [10.1, 10.1, 0.0], "targets": []},  # stuck (<0.85m) -> back up & sidestep
            {"avatar": 33, "position": [55.0, 10.0, 0.0], "targets": [
                {"entity": 801, "position": [80.0, 10.0, 0.0], "distance": 25.0,
                 "health": {"current": 120, "maximum": 120, "life": 0}}
            ]},
        ]
        game11.view = Mock(side_effect=views11)
        game11._locate_distant_hostiles = Mock(return_value=[{"entity": 801, "position": [80.0, 10.0, 0.0], "distance": 70.0}])
        acts11 = []
        game11.act = Mock(side_effect=lambda **kw: acts11.append((kw.get("keys"), kw.get("dx"))))
        game11.aim = Mock(return_value=True)
        faced11 = []
        with patch.dict(qa.sys.modules, {"mission_driver": SimpleNamespace(
                face_waypoint=lambda _c, _i, x, y: (faced11.append((round(x, 1), round(y, 1))), True)[1])}):
            self.assertIsNone(game11.seek_target(mounted_walker=True))
            self.assertIsNone(game11.seek_target(mounted_walker=True))
            hit11 = game11.seek_target(mounted_walker=True)
        self.assertEqual(hit11["entity"], 801)
        self.assertEqual(faced11[0], (80.0, 10.0))
        self.assertIn((("S",), None), acts11)

        # _retreat_from_strike chains two face_waypoint attempts (180 deg turn) without ever spinning dx=1800,
        # vaults around boulders if stalled in live mode, and empire_finish_dual skips backup air once wreck_eid is dead.
        game12 = CombatTests.game()
        game12.mode, game12.ui = "empire", Mock()
        game12.ctrl = SimpleNamespace(call=Mock(), config={"game": 1})
        game12.input = Mock()
        views12 = iter([
            {"avatar": 50, "position": [0.0, 0.0, 0.0]},
            {"avatar": 50, "position": [0.2, -0.3, 0.0]},  # blocked by boulder (<1.8m) -> detour + vault
            {"avatar": 50, "position": [7.5, -8.0, 0.0]},  # cleared boulder
        ])
        game12.view = Mock(side_effect=lambda: next(views12))
        acts12 = []
        game12.act = Mock(side_effect=lambda **kw: acts12.append((kw.get("keys"), kw.get("dx"))))
        fw_calls12 = [0]

        def two_pass_face(_c, _i, _x, _y):
            fw_calls12[0] += 1
            return fw_calls12[0] % 2 == 0

        with patch.dict(qa.sys.modules, {"mission_driver": SimpleNamespace(face_waypoint=two_pass_face)}):
            game12._retreat_from_strike(0.0, 5.0, distance=26.0, bursts=3)
        self.assertTrue(all(dx is None for _, dx in acts12))
        self.assertIn((("W", "SPACE"), None), acts12)
        self.assertEqual(sum(1 for keys, _ in acts12 if keys == ("W", "SHIFT")), 3)

        game13 = CombatTests.game()
        game13.mode, game13.ui = "empire", Mock()
        game13.ctrl = SimpleNamespace(call=Mock(), config={"game": 1})
        game13.input = Mock()
        game13.view = Mock(return_value={"avatar": 77, "position": [0.0, 0.0, 0.0], "health": {"current": 100.0, "maximum": 100.0}})
        game13.wait_alive = Mock(return_value={"avatar": 77, "position": [0.0, 0.0, 0.0], "health": {"current": 100.0, "maximum": 100.0}})
        game13.auto_stim, game13.key, game13.aim, game13.burst = Mock(), Mock(), Mock(return_value=True), Mock()
        game13.empire_first_scout, game13.empire_first_scout_t, game13.empire_dual_pending = s1, 100.0, True
        game13.approach, game13.nearby, game13.deliver = Mock(return_value=True), Mock(return_value=[s1, s2]), Mock(return_value=s2)
        game13.during = contextmanager(lambda *a, **kw: iter([None]))
        game13._locate_entity_resources = Mock(return_value=[s2])  # s1 (wreck_eid=41) already dead in HfHealthManager!
        throws13 = []
        game13.throw = Mock(side_effect=lambda k: throws13.append(k))
        game13.act = Mock()
        lidx13 = [0]
        game13.log = Mock(side_effect=lambda _n: (lidx13.__setitem__(0, lidx13[0] + 1), w0 if lidx13[0] == 1 else (w2 if lidx13[0] <= 18 else ww))[1])
        with patch.dict(qa.sys.modules, {"mission_driver": SimpleNamespace(face_waypoint=lambda *a: True)}), \
                patch.object(qa.time, "monotonic", return_value=620.0), \
                patch.object(qa.time, "sleep"):
            self.assertTrue(game13.empire_finish_dual())
        self.assertEqual(throws13, ["orbital"])

        # beam_core_pixels rejects dim green acid-planet sky/moss (which satisfies emerald >= 12) while accepting ignited LAS-98 beam core.
        acid_sky = Image.new("RGB", (320, 180), (20, 35, 25))
        for xx in range(120, 200):
            for yy in range(70, 110):
                acid_sky.putpixel((xx, yy), (45, 155, 85))
        self.assertGreater(qa.emerald(acid_sky, (0.34, 0.28, 0.72, 0.68)), 200)
        self.assertEqual(qa.beam_core_pixels(acid_sky), 0)
        ignited_beam = acid_sky.copy()
        for xx in range(145, 156):
            for yy in range(82, 92):
                ignited_beam.putpixel((xx, yy), (95, 248, 150))
        self.assertGreaterEqual(qa.beam_core_pixels(ignited_beam), 100)

        # beam_shuttle with LAS-98 (not using_rifle) caps bursts below overheat (~5.3s) and NEVER presses R (which ejects spare heatsinks).
        game14 = CombatTests.game()
        game14.ui = Mock()
        game14.mode = "empire"
        game14._las98_avatar = 1
        las_keys14 = []
        game14.key = lambda k, *a: las_keys14.append(k)
        game14.input = SimpleNamespace(
            manifest={},
            window=101,
            user=SimpleNamespace(GetForegroundWindow=lambda: 101),
            _focus=Mock(),
            _key=Mock(),
            _send=lambda _inp: None,
        )
        game14.view = Mock(return_value={
            "avatar": 1, "position": [0.0, 0.0, 0.0],
            "camera": {"position": [0.0, 0.0, 1.5], "forward": [0.0, 1.0, 0.5]},
        })
        clock14 = [300.0]
        game14.nearby_shuttles = Mock(side_effect=lambda *_: [
            {"entity": 799, "resource": shuttle_res, "position": [2.0, 45.0 + (clock14[0] - 300.0) * 8.0, 32.0], "distance": 60.0}
        ])
        game14.capture = Mock()
        game14.log = Mock(return_value="")
        with patch.dict(qa.sys.modules, {"hd2h": SimpleNamespace(player_input=fake_pi), "hd2h.player_input": fake_pi}), \
                patch.object(qa.time, "monotonic", side_effect=lambda: (clock14.__setitem__(0, clock14[0] + 0.45), clock14[0])[1]), \
                patch.object(qa.time, "sleep"):
            self.assertFalse(game14.beam_shuttle(799, "", "", {}))
        self.assertEqual(las_keys14, [])

        # _sample_carrier_unload samples waves() BEFORE moving and hops in 2-step increments to ~44m (<60m tactical sphere).
        game15 = CombatTests.game()
        game15.ui = Mock()
        carrier15 = {"entity": 4196410, "resource": qa.WARP_SHIP, "position": [-42.8, 159.0, 59.1], "distance": 76.0}
        pos15 = [[-59.7, 84.9, 35.5]]
        game15.view = Mock(side_effect=lambda: {"avatar": 1, "position": list(pos15[0]), "health": {"current": 100, "maximum": 100}, "targets": []})
        game15.auto_stim = Mock()
        events15 = []

        def fake_waves15(_st, tr):
            events15.append(("waves", round(qa.math.dist(carrier15["position"][:2], pos15[0][:2]), 1)))
            game15._last_nearby = [carrier15]
            if qa.math.dist(carrier15["position"][:2], pos15[0][:2]) < 58.0:
                tr["seen"].add(4196410)

        def fake_approach15(_row, radius, steps=26):
            events15.append(("approach", radius, steps))
            pos15[0] = [-48.0, 114.0, 35.5]
            return True

        game15.waves = fake_waves15
        game15.approach = fake_approach15
        tracked15 = {"seen": set()}
        with patch.object(qa.time, "sleep"):
            self.assertTrue(game15._sample_carrier_unload(carrier15, tracked15))
        self.assertEqual(events15[0][0], "waves")
        self.assertEqual(events15[1], ("approach", 44.0, 2))
        self.assertEqual(events15[2][0], "waves")

        # Long-range approach (radius >= 18m) aborts on >=2 close (<12m) ambushers after step >= 2, while short-range (4.8m) continues.
        game16 = CombatTests.game()
        game16.ui = Mock()
        game16.ctrl = SimpleNamespace(call=Mock(), config={"game": 1})
        game16.input = Mock()
        game16.auto_stim = Mock()
        game16.act = Mock()
        ambush_foes = [
            {"entity": 1, "position": [4.0, 0.0, 0.0], "distance": 6.5, "health": {"current": 100, "maximum": 100, "life": 0}},
            {"entity": 2, "position": [5.0, 2.0, 0.0], "distance": 8.0, "health": {"current": 100, "maximum": 100, "life": 0}},
        ]
        step16 = [0]
        game16.view = Mock(side_effect=lambda: (
            step16.__setitem__(0, step16[0] + 1),
            {"avatar": 9, "position": [float(step16[0]), 0.0, 0.0], "targets": ambush_foes},
        )[1])
        with patch.dict(qa.sys.modules, {"mission_driver": SimpleNamespace(face_waypoint=lambda *a: True)}):
            self.assertFalse(game16.approach({"position": [120.0, 0.0, 0.0]}, 24.0, steps=10))
            self.assertLessEqual(game16.act.call_count, 3)

        # ensure_unjammed marches straight out of a 150m-radius (300m chord) Stratagem Jammer without looping in a 9-step +125deg triangle.
        game17 = CombatTests.game()
        game17.ui, game17.ctrl, game17.input = Mock(), Mock(), Mock()
        jam_center = (120.0, 0.0)
        p17 = [0.0, 0.0, 0.0]
        aim_dir17 = [1.0, 0.0]
        clock17 = [500.0]
        game17.wait_alive = Mock(side_effect=lambda: {"avatar": 1, "position": list(p17), "health": {"current": 100, "maximum": 100}, "targets": []})
        game17.auto_stim = Mock()
        game17.stratagems_jammed = Mock(side_effect=lambda: qa.math.hypot(p17[0] - jam_center[0], p17[1] - jam_center[1]) < 150.0)

        def face17(_c, _i, tx, ty):
            d = qa.math.hypot(tx - p17[0], ty - p17[1]) or 1.0
            aim_dir17[0], aim_dir17[1] = (tx - p17[0]) / d, (ty - p17[1]) / d
            return True

        def act17(**kw):
            s = kw.get("seconds", 0.2)
            clock17[0] += s
            if "W" in (kw.get("keys") or ()):
                p17[0] += aim_dir17[0] * 10.5
                p17[1] += aim_dir17[1] * 10.5

        game17.act = Mock(side_effect=act17)
        with patch.dict(qa.sys.modules, {"mission_driver": SimpleNamespace(face_waypoint=face17)}), \
                patch.object(qa.time, "monotonic", side_effect=lambda: clock17[0]):
            game17.ensure_unjammed()
        self.assertGreaterEqual(qa.math.hypot(p17[0] - jam_center[0], p17[1] - jam_center[1]), 150.0)

        # beam_shuttle stamps landed_z and stops immediately on SEAF_LAAT_ARRIVAL (420 HP ramp-protection gate)
        # so heat is conserved for the +15.2m climb-out exit gate.
        game18 = CombatTests.game()
        game18.ui = Mock()
        game18.mode = "empire"
        game18._las98_avatar = 1
        game18.input = SimpleNamespace(
            manifest={},
            window=101,
            user=SimpleNamespace(GetForegroundWindow=lambda: 101),
            _focus=Mock(),
            _key=Mock(),
            _send=lambda _inp: None,
        )
        game18.view = Mock(return_value={
            "avatar": 1, "position": [0.0, 0.0, 0.0],
            "camera": {"position": [0.0, 0.0, 1.5], "forward": [0.0, 1.0, 0.3]},
            "targets": [],
        })
        game18.nearby_shuttles = Mock(return_value=[
            {"entity": 4194402, "resource": shuttle_res, "position": [4.0, 38.0, 19.5], "distance": 42.0}
        ])
        game18.capture = Mock()
        game18.log = Mock(side_effect=lambda mid: (
            "03:18:17.965 SEAF_LAAT_ARRIVAL: shuttle=4194402 outcome=cargo_released age=15.0s hp=420 bolts=0\n"
            if mid == qa.SEAF else ""
        ))
        landed18 = {}
        sleeps18 = []
        with patch.dict(qa.sys.modules, {"hd2h": SimpleNamespace(player_input=fake_pi), "hd2h.player_input": fake_pi}), \
                patch.object(qa.time, "sleep", side_effect=lambda s: sleeps18.append(round(s, 2))):
            self.assertFalse(game18.beam_shuttle(4194402, "", "", {}, landed18))
        self.assertEqual(landed18.get(4194402), 19.5)
        self.assertNotIn(1.65, sleeps18)

        # _aim_stratagem_point aims above ridge-top z (accounting for elevation + ballistic gravity drop)
        # instead of pitching downward into the cliff base below an elevated AT-ST / CIS AAT.
        game19 = CombatTests.game()
        game19.view = Mock(return_value={"avatar": 1, "position": [0.0, 0.0, 10.0]})
        aimed_pts19 = []
        game19.aim = Mock(side_effect=lambda pt: (aimed_pts19.append(pt), True)[1])
        self.assertTrue(game19._aim_stratagem_point([0.0, 11.0, 16.0], base_lift=0.25))
        self.assertGreater(aimed_pts19[0][2], 16.8)
        self.assertTrue(game19._aim_stratagem_point([0.0, 23.0, 14.0], base_lift=0.85))
        self.assertGreater(aimed_pts19[1][2], 19.5)

        # tank() records tank_start_av at entry, preserves target resource across identified_targets refresh,
        # and aborts before throwing orbital if a mid-approach death respawns the player far away.
        game20 = CombatTests.game()
        game20.ui = Mock()
        game20.ctrl = SimpleNamespace(call=Mock(), config={"game": 1})
        game20.input = Mock()
        game20.auto_stim = Mock()
        game20.aim = Mock(return_value=True)
        game20.approach = Mock(return_value=True)
        game20.capture = Mock()
        game20.throw = Mock()
        events20 = []
        game20.event = lambda kind, **kw: events20.append((kind, kw))
        aat_res = "1122334455667788"
        views20 = iter([
            {"avatar": 100, "position": [0.0, 0.0, 0.0], "targets": []},
            {"avatar": 100, "position": [0.0, 5.0, 0.0], "targets": [
                {"entity": 555, "position": [0.0, 30.0, 0.0], "distance": 26.5,
                 "health": {"current": 1500, "maximum": 1500, "life": 0}},
            ]},
            {"avatar": 201, "position": [90.0, 90.0, 0.0], "targets": []},
        ])
        game20.view = Mock(side_effect=lambda: next(views20))
        self.assertFalse(game20.tank({"entity": 555, "resource": aat_res, "position": [0.0, 30.0, 0.0], "distance": 30.0}))
        game20.throw.assert_not_called()
        self.assertEqual(events20[0][0], "aat_target")
        self.assertEqual(events20[0][1]["resource"], aat_res)

        # _is_walker_mounted, _try_mount_combat_walker, and _dismount_combat_walker track ECP_CAMERA profile transitions
        # and respect empire_dual_pending before Walker #2 is photographed.
        game21 = CombatTests.game()
        game21.ui = Mock()
        game21.mode = "empire"
        game21.ctrl = SimpleNamespace(call=Mock(), config={"game": 1})
        game21.input = Mock()
        cam_lines21 = ["01:00:00.000 ECP_CAMERA profile_change: from=walker_atst_scaled to=on_foot bypass_reason=active\n"]
        game21.log = Mock(side_effect=lambda mid: "".join(cam_lines21) if mid == qa.CAMERA else "")
        self.assertFalse(game21._is_walker_mounted(force=True))
        game21.empire_dual_pending = True
        game21._locate_entity_resources = Mock(return_value=[])
        game21._last_walker_call_t = 0.0
        game21.deliver = Mock()
        self.assertFalse(game21._try_mount_combat_walker())
        game21.deliver.assert_not_called()
        game21._last_mount_try_t = 0.0
        game21._combat_walker_eid = 777
        exo_row21 = {"entity": 777, "resource": "79e4b3d2da5e45e3", "position": [4.0, 0.0, 0.0], "distance": 3.0}
        game21._locate_entity_resources = Mock(return_value=[exo_row21])
        game21.approach = Mock(return_value=True)
        game21.view = Mock(return_value={"avatar": 10, "position": [1.5, 0.0, 0.0], "targets": []})

        def act21(**kw):
            if "E" in (kw.get("keys") or ()):
                cam_lines21.append("01:00:02.000 ECP_CAMERA profile_change: from=on_foot to=walker_atst_scaled bypass_reason=active\n")
            return (1, 2)

        game21.act = Mock(side_effect=act21)
        game21.key = Mock(side_effect=lambda k, *_a: cam_lines21.append(
            "01:00:10.000 ECP_CAMERA profile_change: from=walker_atst_scaled to=on_foot bypass_reason=active\n"
        ) if k == "E" else None)
        with patch.dict(qa.sys.modules, {"mission_driver": SimpleNamespace(face_waypoint=lambda *_a: True)}), \
                patch.object(qa.time, "sleep"):
            self.assertTrue(game21._try_mount_combat_walker())
            self.assertTrue(game21._is_walker_mounted(force=True))
            game21._dismount_combat_walker()
            self.assertFalse(game21._is_walker_mounted(force=True))

        # deliver(..., capture_lambda=True) defends against close (<9.5m) rushers on iteration 0 before candidates is populated.
        game22 = CombatTests.game()
        game22.ui = Mock()
        game22.mode = "empire"
        game22.ctrl = SimpleNamespace(call=Mock(), config={"game": 1})
        game22.input = Mock()
        game22.auto_stim = Mock()
        game22._pitch_flat_drop_ground = Mock(return_value=(True, {"avatar": 1, "position": [0.0, 0.0, 0.0], "targets": []}))
        game22.throw = Mock(return_value={10})
        game22.capture = Mock()
        game22.key = Mock()
        game22.aim = Mock(return_value=True)
        game22.act = Mock(return_value=(1, 2))
        game22.burst = Mock()
        game22.event = Mock()
        game22.wait_alive = Mock(return_value={"avatar": 1, "position": [0.0, 0.0, 0.0], "targets": []})
        game22.view = Mock(return_value={
            "avatar": 1, "position": [0.0, 0.0, 0.0],
            "targets": [{"entity": 91, "position": [0.0, 7.0, 0.0], "distance": 7.0,
                         "health": {"current": 100, "maximum": 100, "life": 0}}],
        })
        game22.nearby = Mock(return_value=[
            {"entity": 500, "resource": "79e4b3d2da5e45e3", "position": [0.0, 8.0, 0.0], "distance": 8.0}
        ])
        with patch.object(qa.time, "sleep"):
            delivered22 = game22.deliver("scout", capture_lambda=True)
        self.assertEqual(delivered22["entity"], 500)

        # shuttle() in empire mode never overwrites landed_z with a mid-climb-out altitude or abandons a 420-HP
        # wounded Lambda for recover_dropped_beam() before finishing the takeoff shootdown.
        game23 = CombatTests.game()
        game23.ui = Mock()
        game23.mode = "empire"
        game23.ctrl = SimpleNamespace(call=Mock(), config={"game": 1})
        game23.input = Mock()
        game23._las98_avatar = 1
        game23._las98_pos = [90.0, 90.0, 0.0]
        game23._las98_resource = "hellpod_rack_res"
        game23.auto_stim = Mock()
        game23.throw = Mock(return_value={1})
        game23._retreat_from_strike = Mock()
        game23.recover_dropped_beam = Mock()
        game23.aim_aerial = Mock(return_value=True)
        game23.act = Mock(return_value=(1, 2))
        game23.key = Mock()
        game23.burst = Mock()
        game23.capture = Mock(side_effect=lambda *lbls: game23.report["frames"].setdefault(lbls[0], []).append({"png": "001-dive.png"}))
        seaf_lines23 = []
        game23.log = Mock(side_effect=lambda mid: "".join(seaf_lines23) if mid == qa.SEAF else "")
        sh_alts23 = [36.0, 4.0, 22.0]
        sh_idx23 = [0]

        def fake_shuttles23(_max_d=245.0):
            z = sh_alts23[min(sh_idx23[0], len(sh_alts23) - 1)]
            return [{"entity": 4194602, "resource": shuttle_res, "position": [0.0, 35.0, z], "distance": 38.0}]

        game23.nearby_shuttles = Mock(side_effect=fake_shuttles23)
        av23 = [1]
        game23.view = Mock(side_effect=lambda: {
            "avatar": av23[0], "position": [0.0, 0.0, 0.0],
            "camera": {"position": [0.0, 0.0, 1.5], "forward": [0.0, 1.0, 0.3]},
            "targets": [],
        })
        game23.wait_alive = game23.view
        beam_calls23 = []

        def fake_beam23(eid, _prev, _cam, _mot, _lz, mz=None):
            beam_calls23.append(eid)
            if len(beam_calls23) == 1:
                if mz is not None:
                    mz[eid] = 4.0
                # Simulate arrival firing right after Pass 1 + player respawning as avatar 2 before takeoff pass.
                seaf_lines23.append("12:54:46.432 SEAF_LAAT_ARRIVAL: shuttle=4194602 outcome=cargo_released age=11.7s hp=420 bolts=21\n")
                av23[0] = 2
                sh_idx23[0] = 2
                return False
            seaf_lines23.append("12:54:51.100 SEAF_LAAT_SHOTDOWN: shuttle=4194602 res=0x3ec790806d0b0540 phase=takeoff descent=2.4s\n")
            return True

        game23.beam_shuttle = Mock(side_effect=fake_beam23)
        t23 = [100.0]

        def mono23():
            t23[0] += 2.2
            return t23[0]

        with patch.dict(qa.sys.modules, {"mission_driver": SimpleNamespace(face_waypoint=lambda *_a: True)}), \
                patch.object(qa.time, "monotonic", side_effect=mono23), \
                patch.object(qa.time, "sleep"):
            game23.shuttle()
        self.assertEqual(beam_calls23, [4194602, 4194602])
        # Initial pre-loop recover_dropped_beam() ran once (while avatar==1), and NEVER ran after avatar=2 respawn while 4194602 was wounded!
        self.assertEqual(game23.recover_dropped_beam.call_count, 1)

        # safe_orbit recovers when an Armory loadout rebuild leaves a transient NaN (nil) non-camera unit matrix in find_camera.
        game24 = CombatTests.game()
        game24.ui = Mock()
        game24.input = None
        orbit_calls24 = [0]

        def fake_orbit24(*_a):
            orbit_calls24[0] += 1
            if orbit_calls24[0] == 1:
                raise RuntimeError("run error: controls.lua:425: attempt to perform arithmetic on a nil value")
            return {"active": True, "frames": 5}

        mailbox_calls24 = []
        game24.ctrl = SimpleNamespace(
            orbit=Mock(side_effect=fake_orbit24),
            call=Mock(return_value={"status": "restored"}),
            config={"game": 1},
            root=qa.HD2H,
            mailbox=SimpleNamespace(call=Mock(side_effect=lambda s: (mailbox_calls24.append(s), [True])[1])),
        )
        fake_ctrl_mod24 = SimpleNamespace(lua_value=lambda v: repr(v))
        with patch.dict(qa.sys.modules, {"hd2h": SimpleNamespace(controls=fake_ctrl_mod24), "hd2h.controls": fake_ctrl_mod24}), \
                patch.object(qa.time, "sleep"):
            res24 = game24.safe_orbit(162, 4, 1.95, 12)
        self.assertEqual(res24["frames"], 5)
        self.assertEqual(len(mailbox_calls24), 1)
        self.assertIn("ok_v and v[9] and v[10] and v[11]", mailbox_calls24[0])

        # beam_shuttle() in live mode (has_real_cfg) performs 26 Hz predictive sub-step velocity slewing
        # along a fast-climbing takeoff vector and stops once a departing shuttle exceeds 196m LAS-98 range.
        game25 = CombatTests.game()
        game25.ui = Mock()
        game25.mode = "empire"
        game25._las98_avatar = 1
        game25.ctrl = SimpleNamespace(call=Mock(), config={"game": 1})
        sent_moves25 = []
        game25.input = SimpleNamespace(
            manifest={},
            window=101,
            user=SimpleNamespace(GetForegroundWindow=lambda: 101),
            _focus=Mock(),
            _key=Mock(),
            _send=lambda inp: sent_moves25.append(inp),
        )
        game25.view = Mock(return_value={
            "avatar": 1, "position": [0.0, 0.0, 0.0],
            "camera": {"position": [0.0, 0.0, 1.5], "forward": [0.0, 1.0, 0.25]},
            "targets": [],
        })
        locate_idx25 = [0]
        locate_rows25 = [
            [{"entity": 4195173, "resource": shuttle_res, "position": [-8.0, 45.0, 26.0], "distance": 52.0}],
            [{"entity": 4195173, "resource": shuttle_res, "position": [-90.0, 178.0, 75.0], "distance": 212.0}],
        ]

        def fake_locate25(*_a, **_kw):
            r = locate_rows25[min(locate_idx25[0], len(locate_rows25) - 1)]
            locate_idx25[0] += 1
            return r

        game25._locate_entity_resources = Mock(side_effect=fake_locate25)
        game25.capture = Mock()
        game25.log = Mock(return_value="")
        motion25 = {4195173: ([0.0, 45.0, 18.0], 99.6, 25.0, [-20.0, 0.0, 20.0])}
        t25 = [100.0]

        def mono25():
            t25[0] += 0.25
            return t25[0]

        with patch.dict(qa.sys.modules, {"hd2h": SimpleNamespace(player_input=fake_pi), "hd2h.player_input": fake_pi}), \
                patch.object(qa.time, "monotonic", side_effect=mono25), \
                patch.object(qa.time, "sleep"):
            self.assertFalse(game25.beam_shuttle(4195173, "", "", motion25))
        # RMB down + LMB down + 4 smooth predictive mouse moves on tick 0 + LMB up + RMB up >= 8 sends!
        self.assertGreaterEqual(len(sent_moves25), 8)
        self.assertEqual(len(motion25[4195173]), 4)

        # _try_mount_combat_walker skips _preserve_dual_walker_eid while empire_dual_pending is True
        # so an injured (~42% HP) Walker #1 parked for the 508s dual-AT-ST gate is never re-boarded and destroyed,
        # and immediately boards Walker #2 once empire_dual_pending clears.
        game26 = CombatTests.game()
        game26.ui = Mock()
        game26.mode = "empire"
        game26.ctrl = SimpleNamespace(call=Mock(), config={"game": 1})
        game26.input = Mock()
        game26.log = Mock(return_value="")
        game26.empire_dual_pending = True
        game26._preserve_dual_walker_eid = 777
        game26._combat_walker_eid = 777
        game26._locate_entity_resources = Mock(return_value=[
            {"entity": 777, "resource": "79e4b3d2da5e45e3", "position": [4.0, 0.0, 0.0], "distance": 4.0, "hp": 1100, "max_hp": 3000}
        ])
        self.assertFalse(game26._try_mount_combat_walker())

        # _try_mount_combat_walker blacklists a boulder-perched walker in _spent_walkers after 2 close-range
        # boarding failures so fight() never burns 200+ uncredited seconds marching back to an unreachable hatch.
        game27 = CombatTests.game()
        game27.ui = Mock()
        game27.mode = "empire"
        game27.ctrl = SimpleNamespace(call=Mock(), config={"game": 1})
        game27.input = Mock()
        game27.log = Mock(return_value="")
        game27.approach = Mock(return_value=True)
        game27.act = Mock(return_value=(1, 2))
        game27.view = Mock(return_value={"avatar": 10, "position": [1.5, 0.0, 0.0], "targets": []})
        boulder_exo = {"entity": 8390416, "resource": "79e4b3d2da5e45e3", "position": [3.5, 0.0, 2.2], "distance": 3.5, "hp": 3000, "max_hp": 3000}
        game27._locate_entity_resources = Mock(return_value=[boulder_exo])
        with patch.dict(qa.sys.modules, {"mission_driver": SimpleNamespace(face_waypoint=lambda *_a: True)}), \
                patch.object(qa.time, "sleep"):
            game27._last_mount_try_t = -999.0
            self.assertFalse(game27._try_mount_combat_walker())
            self.assertNotIn(8390416, game27._spent_walkers)
            game27._last_mount_try_t = -999.0
            self.assertFalse(game27._try_mount_combat_walker())
            self.assertIn(8390416, game27._spent_walkers)

        # Verify _ENTITY_LOCATOR_LUA and _HOSTILE_LOCATOR_LUA guard non-finite nil pos[1..3] coordinates.
        self.assertIn("ppos[1] and ppos[2] and ppos[3]", qa.Game._ENTITY_LOCATOR_LUA)
        self.assertIn("pos and pos[1] and pos[2] and pos[3]", qa.Game._ENTITY_LOCATOR_LUA)
        self.assertIn("pos and pos[1] and pos[2] and pos[3]", qa.Game._HOSTILE_LOCATOR_LUA)

        # shuttle() de-prioritizes a cliff-occluded shuttle (beamed >=5.2s with no arrival HP drop) behind a
        # high-elevation overhead shuttle and traverses out of the rock pocket instead of shooting granite 3x.
        game28 = CombatTests.game()
        game28.ui = Mock()
        game28.mode = "empire"
        game28.ctrl = SimpleNamespace(call=Mock(), config={"game": 1})
        game28.input = Mock()
        game28._las98_avatar = 1
        game28.auto_stim = Mock()
        game28.throw = Mock(return_value={1})
        game28._retreat_from_strike = Mock()
        game28.recover_dropped_beam = Mock()
        game28.aim_aerial = Mock(return_value=True)
        acts28 = []
        game28.act = Mock(side_effect=lambda **kw: (acts28.append(kw), (1, 2))[1])
        game28.key = Mock()
        game28.burst = Mock()
        game28.capture = Mock(side_effect=lambda *lbls: game28.report["frames"].setdefault(lbls[0], []).append({"png": "001-dive.png"}))
        seaf28 = []
        game28.log = Mock(side_effect=lambda mid: "".join(seaf28) if mid == qa.SEAF else "")
        game28.nearby_shuttles = Mock(return_value=[
            {"entity": 9001, "resource": shuttle_res, "position": [0.0, 45.0, 16.5], "distance": 47.0},
            {"entity": 9002, "resource": shuttle_res, "position": [0.0, 55.0, 45.0], "distance": 71.0},
        ])
        game28.view = Mock(return_value={
            "avatar": 1, "position": [0.0, 5.0, 0.0],
            "camera": {"position": [0.0, 5.0, 1.5], "forward": [0.0, 1.0, 0.3]},
            "targets": [],
        })
        game28.wait_alive = game28.view
        beamed28 = []
        t28 = [100.0]

        def mono28():
            t28[0] += 0.2
            return t28[0]

        def fake_beam28(eid, *_a, **_kw):
            beamed28.append(eid)
            t28[0] += 6.2
            if eid == 9002 and beamed28.count(9002) >= 2:
                seaf28.append("16:00:00.000 SEAF_LAAT_SHOTDOWN: shuttle=9002 res=0x3ec790806d0b0540 phase=approach descent=1.2s\n")
                return True
            return False

        game28.beam_shuttle = Mock(side_effect=fake_beam28)
        with patch.dict(qa.sys.modules, {"mission_driver": SimpleNamespace(face_waypoint=lambda *_a: True)}), \
                patch.object(qa.time, "monotonic", side_effect=mono28), \
                patch.object(qa.time, "sleep"):
            game28.shuttle()
        # High-elevation 9002 (>=25 deg) is chosen first; after 1 occluded pass (>=5.2s), shuttle() switches to 9001,
        # then back to 9002 once 9001 is also marked occluded — never beaming an occluded craft twice in a row!
        self.assertEqual(beamed28[:2], [9002, 9001])


if __name__ == "__main__":
    unittest.main()
