#!/usr/bin/env python3
"""Comprehensive unit test suite for `coop_flight_analyzer.py` (Issues #49-#53)."""

from __future__ import annotations

import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.dont_write_bytecode = True
THIS_DIR = Path(__file__).resolve().parent
if str(THIS_DIR) not in sys.path:
    sys.path.insert(0, str(THIS_DIR))

import coop_flight_analyzer as cfa  # noqa: E402


REPO_ROOT = THIS_DIR.parent
WT_V28_ROOT = Path(r"C:\Users\goode\Clonedivers-QA\v26\wt-v28")


class TestDecodingAndControlByteSafety(unittest.TestCase):
    def test_utf8_bom_and_control_bytes_stripped(self) -> None:
        raw = b"\xef\xbb\xbf2026-12-26T10:00:00.000Z pid=42\x00\x07 clean-exit flight_recorder: trig=lobby_drop\r\n"
        decoded = cfa.decode_game_text(raw)
        self.assertEqual(
            decoded,
            "2026-12-26T10:00:00.000Z pid=42 clean-exit flight_recorder: trig=lobby_drop\n",
        )

    def test_utf16le_with_bom(self) -> None:
        text = '{"runId":"soak-utf16","exitCode":0,"flight_recorder_tag":"trig=lobby_drop"}'
        raw = b"\xff\xfe" + text.encode("utf-16-le")
        obj = cfa.load_json_payload(raw)
        self.assertEqual(obj["runId"], "soak-utf16")
        self.assertEqual(obj["flight_recorder_tag"], "trig=lobby_drop")

    def test_utf16le_without_bom_heuristic(self) -> None:
        line = "clean-exit flight_recorder: trig=watchdog_freeze(3120ms,+0x1060D6) ph=SH,J,p2 gt=100 t=200 g=0 bc=FZ(SH)-0ms@t200\n"
        raw = line.encode("utf-16-le")
        ev = cfa.parse_flight_recorder(cfa.decode_game_text(raw))
        self.assertIsNotNone(ev)
        assert ev is not None
        self.assertEqual(ev.trigger, "watchdog_freeze")
        self.assertEqual(ev.duration_ms, 3120)
        self.assertEqual(ev.code_rva, "+0x1060D6")

    def test_utf16be_with_bom(self) -> None:
        line = "trig=abnormal_teardown(render_wait,412ms,+0xFBF42)"
        raw = b"\xfe\xff" + line.encode("utf-16-be")
        ev = cfa.parse_flight_recorder(cfa.decode_game_text(raw))
        self.assertIsNotNone(ev)
        assert ev is not None
        self.assertEqual(ev.detail, "render_wait")
        self.assertEqual(ev.rva_symbol, "RENDER_CLOSE_RETURN")


class TestFlightRecorderGrammar(unittest.TestCase):
    def test_truncated_d1_tags(self) -> None:
        cases = [
            ("trig=lobby_drop", "lobby_drop", None, None, None, None),
            ("trig=watchdog_freeze(3102ms,+0x1060D6)", "watchdog_freeze", None, 3102, "+0x1060D6", "helldivers2.exe"),
            ("trig=abnormal_teardown(render_wait,412ms,+0xFBF42)", "abnormal_teardown", "render_wait", 412, "+0xFBF42", "helldivers2.exe"),
            ("trig=abnormal_teardown(pool_timeout,255ms)", "abnormal_teardown", "pool_timeout", 255, None, None),
            ("trig=abnormal_teardown(AV,+0x626296)", "abnormal_teardown", "AV", None, "+0x626296", "helldivers2.exe"),
            ("trig=fault(AV,g+0x684A70)", "fault", "AV", None, "g+0x684A70", "game.dll"),
            ("trig=fault(HEAP,ext)", "fault", "HEAP", None, "ext", "external"),
        ]
        for raw, trig, detail, dur, rva, mod in cases:
            with self.subTest(raw=raw):
                ev = cfa.parse_flight_recorder(raw)
                self.assertIsNotNone(ev)
                assert ev is not None
                self.assertTrue(ev.is_truncated_tag)
                self.assertEqual(ev.trigger, trig)
                self.assertEqual(ev.detail, detail)
                self.assertEqual(ev.duration_ms, dur)
                self.assertEqual(ev.code_rva, rva)
                self.assertEqual(ev.code_module, mod)

    def test_forward_compatible_enriched_lobby_drop_tag(self) -> None:
        # Matches proposed v2.8.1 64-char-safe tag `trig=lobby_drop(wA,MN,J,p1,bk2)`
        tag = "trig=lobby_drop(wA,MN,J,p1,bk2)"
        self.assertLessEqual(len(tag), 64)
        ev = cfa.parse_flight_recorder(tag)
        self.assertIsNotNone(ev)
        assert ev is not None
        self.assertEqual(ev.trigger, "lobby_drop")
        self.assertEqual(ev.enriched_tag_meta["why_mask"], 0x0A)
        self.assertIn("peers_collapsed", ev.enriched_tag_meta["reasons"])
        self.assertIn("remote_host_lost", ev.enriched_tag_meta["reasons"])
        self.assertEqual(ev.enriched_tag_meta["state_code"], "MN")
        self.assertEqual(ev.enriched_tag_meta["role_code"], "J")
        self.assertEqual(ev.enriched_tag_meta["peers"], 1)
        self.assertEqual(ev.enriched_tag_meta["bk"], 2)

    def test_full_journal_line_and_all_breadcrumb_tokens(self) -> None:
        line = (
            "2026-12-26T21:14:05.123Z pid=14820 clean-exit flight_recorder: "
            "trig=abnormal_teardown(render_wait,640ms,+0xFBE98) ph=SHw1,J,p3 gt=8100 t=9204 "
            "g=sg1,po2,cl1,bk4,td2 "
            "bc=BT-9000ms|LD(3F)-8500ms|ST(TL>SH)-7000ms|LB(1)-6100ms|SY(2)-6000ms|"
            "RL(S>J)-5900ms|HS(N>R)-5850ms|PR(1>3)-5800ms|WL(0>1)-5700ms|"
            "SG(1)-4000ms|PO(2)-3900ms|CL(1)-3800ms|BK(R4)-1200ms@t9988|"
            "HS(R>M)-900ms|DR(4)-890ms|RW(640)-5ms|FZ(SH)-2ms@t9204|QT(1)-1ms|TD(1)-0ms|FL(AV)-0ms@t9204"
        )
        ev = cfa.parse_flight_recorder(line)
        self.assertIsNotNone(ev)
        assert ev is not None
        self.assertFalse(ev.is_truncated_tag)
        self.assertEqual(ev.timestamp_utc, "2026-12-26T21:14:05.123Z")
        self.assertEqual(ev.pid, 14820)
        self.assertTrue(ev.off_game_thread)
        assert ev.phase is not None
        self.assertEqual(ev.phase.state_name, "SHIP")
        self.assertTrue(ev.phase.level_loaded)
        self.assertFalse(ev.phase.mission_active)
        self.assertEqual(ev.phase.role_name, "JOINER")
        self.assertEqual(ev.phase.peers, 3)
        self.assertEqual(ev.guards, {"sg": 1, "po": 2, "cl": 1, "bk": 4, "td": 2})

        by_code = {bc.code: bc for bc in ev.breadcrumbs}
        self.assertEqual(len(by_code["LD"].decoded["guards_installed"]), 6)
        self.assertEqual(by_code["ST"].decoded["to_state"], "SHIP")
        self.assertEqual(by_code["RL"].decoded["to_role"], "JOINER")
        self.assertEqual(by_code["HS"].decoded["to_host"], "MIGRATED")
        self.assertEqual(by_code["PR"].decoded["to_peers"], 3)
        self.assertEqual(by_code["DR"].decoded["reasons"], ["remote_host_migrated"])
        self.assertEqual(by_code["BK"].decoded["action"], "rescued")
        self.assertEqual(by_code["BK"].tid, 9988)
        self.assertEqual(by_code["QT"].decoded["quit_kind"], "lua_application_quit")
        self.assertEqual(by_code["TD"].decoded["teardown_kind"], "committed_quit_timeout_20s")
        self.assertEqual(by_code["FL"].decoded["exception"], "AV")


class TestSignatureClassification(unittest.TestCase):
    def test_ship_join_package_stall_issue_49_52(self) -> None:
        log = "\n".join(
            [
                "clean-exit flight_recorder: trig=watchdog_freeze(3412ms,+0x626860) ph=SHw1,J,p2 gt=4100 t=5120 g=0 bc=ST(TL>SH)-18000ms|LB(1)-4200ms|RL(S>J)-3900ms|PR(1>2)-3850ms|FZ(SH)-0ms@t5120",
                "MAIN_THREAD_STALL_SAMPLE: gap_ms=3412 state=3 tid=4100 rip=exe+0x626860 stack=exe+0x1060D6 game+0x12FE350",
            ]
        )
        reports = cfa.analyze_any(log, source_label="issue-49")
        assert isinstance(reports, list)
        rep = reports[0]
        self.assertEqual(rep.primary_signature, "ship_join_package_stall")
        self.assertGreaterEqual(rep.primary_confidence, 0.90)
        self.assertIn("#49", rep.issue_refs)
        self.assertIn("#52", rep.issue_refs)
        fn_names = {cs.function for cs in rep.matches[0].call_sites}
        self.assertIn("WakeStalledWorkers", fn_names)
        self.assertIn("RenderWait", fn_names)
        self.assertIn("Worker", fn_names)

    def test_ship_render_flush_premature_250ms_pool_timeout_detected_as_ship_stall(self) -> None:
        # Proves detection of Hazard 1B: RenderWait in HF_STATE_SHIP sets renderCloseActive=1,
        # forcing 250ms quit drain budget in live ship gameplay without QT(...)
        line = (
            "clean-exit flight_recorder: trig=abnormal_teardown(pool_timeout,252ms) "
            "ph=SHw1,H,p3 gt=1100 t=1100 g=bk1 bc=PR(1>3)-900ms|BK(T4)-0ms"
        )
        reports = cfa.analyze_any(line, source_label="ship-renderflush-250ms")
        assert isinstance(reports, list)
        sigs = {m.signature: m for m in reports[0].matches}
        self.assertIn("ship_join_package_stall", sigs)
        self.assertIn("bikeshed_pool_exhaustion", sigs)
        self.assertGreaterEqual(sigs["ship_join_package_stall"].confidence, 0.80)

    def test_surviving_non_promoted_joiner_3p_authority_handoff_race_issue_50_53(self) -> None:
        # 3-player session: Host A leaves, Peer B becomes host, Peer C stays JOINER (ph=MNw3,J,p2 + HS(R>M)|DR(4))
        line = (
            "clean-exit flight_recorder: trig=lobby_drop "
            "ph=MNw3,J,p2 gt=3000 t=3000 g=bk2 bc=HS(R>M)-15ms|PR(3>2)-10ms|DR(4)-0ms"
        )
        reports = cfa.analyze_any(line, source_label="peer-c-3p-migration")
        assert isinstance(reports, list)
        rep = reports[0]
        self.assertEqual(rep.primary_signature, "authority_handoff_race")
        self.assertGreaterEqual(rep.primary_confidence, 0.90)
        self.assertTrue(
            any("non-promoted joiner" in e for e in rep.matches[0].evidence),
            msg=f"Expected non-promoted joiner evidence in {rep.matches[0].evidence}",
        )

    def test_renderer_teardown_wait_issue_51(self) -> None:
        log = "\n".join(
            [
                "RENDER_CLOSE_WAIT: ticket=884 elapsed_ms=518 idle_poll=1 shared_wakes=2 native_result=1 caller=+0xFBF42",
                "clean-exit flight_recorder: trig=abnormal_teardown(render_wait,518ms,+0xFBF42) ph=PS,J,p1 gt=400 t=400 g=td3 bc=QT(1)-900ms|RW(518)-2ms",
            ]
        )
        reports = cfa.analyze_any(log, source_label="render-wait-51")
        assert isinstance(reports, list)
        rep = reports[0]
        self.assertEqual(rep.primary_signature, "renderer_teardown_wait")
        self.assertGreaterEqual(rep.primary_confidence, 0.90)
        self.assertIn("#51", rep.issue_refs)

    def test_seat_escrow_leak_post_spawn_throw_and_ship_director_null(self) -> None:
        log = "\n".join(
            [
                "SQUAD_CALL_REFUSED: SEAF Tank Hunter Squad: entity has no network identity",
                "SUPPORT_SQUAD_REFUSED: SEAF Stealth Squad: custom squad limit reached (18 troops)",
                "SQUAD_ASSETS_REFUSED: invalid game pointer",
            ]
        )
        reports = cfa.analyze_any(log, source_label="seaf-escrow")
        assert isinstance(reports, list)
        rep = reports[0]
        self.assertEqual(rep.primary_signature, "seat_escrow_leak")
        self.assertGreaterEqual(rep.primary_confidence, 0.92)
        fns = {cs.function for cs in rep.matches[0].call_sites}
        self.assertIn("DispatchCalls", fns)
        self.assertIn("deliver", fns)
        self.assertIn("HeavyReconcileInflightSeaf", fns)

    def test_result_json_backend_mission_counting(self) -> None:
        result_json = {
            "runId": "r28-coop-drop",
            "exitCode": 0,
            "observedSeconds": 612.4,
            "squadSize": 3,
            "flight_recorder_tag": "trig=lobby_drop",
            "backendRequests": [
                {"path": "/Operation/Mission/Start"},
                {"path": "/Operation/Mission/end"},
                {"path": "/Operation/Mission/Start"},
            ],
        }
        reports = cfa.analyze_any(result_json)
        assert isinstance(reports, list)
        rep = reports[0]
        self.assertEqual(rep.primary_signature, "lobby_host_departure_drop")
        self.assertGreaterEqual(rep.primary_confidence, 0.80)
        self.assertEqual(len(rep.telemetry_blind_spots), 1)

    def test_clean_session_baseline(self) -> None:
        healthy = {
            "id": 99,
            "player": "CloneAlpha",
            "launcher_version": "2.8.0",
            "match_hash": "clones280-a1b2",
            "exit_code": 0,
            "missions_started": 2,
            "missions_completed": 2,
            "squad_size": 4,
            "flight_recorder_tag": "",
        }
        reports = cfa.analyze_any(healthy)
        assert isinstance(reports, list)
        self.assertEqual(reports[0].primary_signature, "clean_coop_or_solo_session")


class TestAdminSquadExportCorrelator(unittest.TestCase):
    def test_correlates_session_crash_and_cross_peer_host_departure(self) -> None:
        payload = {
            "lobby": [
                {
                    "presence_id": "0123456789abcdef",
                    "player": "HostRex",
                    "mode": "clone-wars",
                    "match_hash": "cw280-11aa",
                    "optional_mask": "0000001f",
                    "director_mode": "campaign-arc",
                    "status": "playing",
                },
                {
                    "presence_id": "fedcba9876543210",
                    "player": "JoinerFives",
                    "mode": "clone-wars",
                    "match_hash": "cw280-22bb",
                    "optional_mask": "0000000f",
                    "director_mode": "campaign-arc",
                    "status": "playing",
                },
            ],
            "sessions": [
                {
                    "id": 101,
                    "received_utc": "2026-12-26T20:10:00Z",
                    "player": "HostRex",
                    "host_label": "HostRex",
                    "launcher_version": "2.8.0",
                    "match_hash": "cw280-11aa",
                    "exit_code": -1073741819,
                    "missions_started": 1,
                    "missions_completed": 0,
                    "squad_size": 3,
                    "flight_recorder_tag": "trig=fault(AV,g+0x684A70)",
                },
                {
                    "id": 102,
                    "received_utc": "2026-12-26T20:10:12Z",
                    "player": "JoinerEcho",
                    "host_label": "HostRex",
                    "launcher_version": "2.8.0",
                    "match_hash": "cw280-11aa",
                    "exit_code": 0,
                    "missions_started": 1,
                    "missions_completed": 0,
                    "squad_size": 3,
                    "flight_recorder_tag": "trig=lobby_drop",
                },
            ],
            "crashes": [
                {
                    "id": 55,
                    "received_utc": "2026-12-26T20:10:02Z",
                    "player": "HostRex",
                    "launcher_version": "2.8.0",
                    "match_hash": "cw280-11aa",
                    "exit_code": -1073741819,
                    "crash_class": "InPlayAccessViolation",
                    "summary": "Fault in game.dll+0x684A70",
                    "log_tail": "clean-exit flight_recorder: trig=fault(AV,g+0x684A70) ph=MNw3,H,p3 gt=1200 t=1288 g=po2 bc=PR(1>3)-90000ms|PO(1)-200ms|FL(AV)-0ms@t1288",
                }
            ],
            "launcher_events": [
                {
                    "id": 12,
                    "player": "JoinerFives",
                    "operation": "pack_apply",
                    "outcome": "failed",
                    "error_class": "HashMismatch",
                    "summary": "optional pack hash mismatch",
                }
            ],
        }
        report = cfa.analyze_admin_squad_export(payload)
        self.assertEqual(report.total_sessions, 2)
        self.assertEqual(report.total_crashes, 1)
        self.assertEqual(len(report.incidents), 2)  # Crash #55 merged into HostRex session #101!
        self.assertEqual(len(report.lobby_mismatches), 1)
        self.assertEqual(len(report.launcher_failures), 1)

        by_player = {inc.player: inc for inc in report.incidents}
        rex = by_player["HostRex"]
        self.assertEqual(rex.primary_signature, "native_guard_fault_or_oob")
        self.assertFalse(rex.flight_events[0].is_truncated_tag)  # Full log_tail replaced truncated tag

        echo = by_player["JoinerEcho"]
        echo_sigs = {m.signature: m for m in echo.matches}
        self.assertIn("authority_handoff_race", echo_sigs)
        self.assertIn("lobby_host_departure_drop", echo_sigs)
        self.assertGreaterEqual(echo_sigs["authority_handoff_race"].confidence, 0.85)

    def test_merges_recent_abnormal_sessions_without_hiding_behind_later_clean_run(self) -> None:
        payload = {
            "lobby": [],
            "sessions": [
                {
                    "id": 205,
                    "received_utc": "2026-12-26T20:15:00Z",
                    "player": "HostRex",
                    "launcher_version": "2.9.0",
                    "match_hash": "r34-dc5a",
                    "exit_code": 0,
                    "missions_started": 1,
                    "missions_completed": 1,
                    "squad_size": 2,
                    "flight_recorder_tag": "",
                },
                {
                    "id": 199,
                    "received_utc": "2026-12-26T20:10:12Z",
                    "player": "JoinerEcho",
                    "host_label": "HostRex",
                    "launcher_version": "2.9.0",
                    "match_hash": "r34-dc5a",
                    "exit_code": 0,
                    "missions_started": 1,
                    "missions_completed": 0,
                    "squad_size": 2,
                    "flight_recorder_tag": "trig=lobby_drop(w4,MN,J,p1,bk0)",
                },
            ],
            "recent_abnormal_sessions": [
                {
                    "id": 199,  # duplicate ID already in `sessions` -> must deduplicate!
                    "received_utc": "2026-12-26T20:10:12Z",
                    "player": "JoinerEcho",
                    "host_label": "HostRex",
                    "launcher_version": "2.9.0",
                    "match_hash": "r34-dc5a",
                    "exit_code": 0,
                    "missions_started": 1,
                    "missions_completed": 0,
                    "squad_size": 2,
                    "flight_recorder_tag": "trig=lobby_drop(w4,MN,J,p1,bk0)",
                },
                {
                    "id": 198,  # earlier abnormal session for HostRex superseded in `sessions` by clean #205!
                    "received_utc": "2026-12-26T20:10:00Z",
                    "player": "HostRex",
                    "host_label": "HostRex",
                    "launcher_version": "2.9.0",
                    "match_hash": "r34-dc5a",
                    "exit_code": -1073741819,
                    "missions_started": 1,
                    "missions_completed": 0,
                    "squad_size": 2,
                    "flight_recorder_tag": "trig=fault(AV,g+0x684A70)",
                },
            ],
            "crashes": [
                {
                    "id": 77,
                    "received_utc": "2026-12-26T20:10:02Z",
                    "player": "HostRex",
                    "launcher_version": "2.9.0",
                    "match_hash": "r34-dc5a",
                    "exit_code": -1073741819,
                    "crash_class": "InPlayAccessViolation",
                    "summary": "Fault in game.dll+0x684A70",
                    "log_tail": "clean-exit flight_recorder: trig=fault(AV,g+0x684A70) ph=MNw3,H,p2 gt=900 t=910 g=po1 bc=PO(1)-50ms|FL(AV)-0ms@t910",
                }
            ],
            "launcher_events": [],
        }
        report = cfa.analyze_any(payload)
        assert isinstance(report, cfa.SquadExportReport)
        self.assertEqual(report.total_sessions, 3)  # #205, #199 (deduped), #198!
        by_id = {inc.incident_id: inc for inc in report.incidents}
        self.assertIn("205", by_id)
        self.assertIn("199", by_id)
        self.assertIn("198", by_id)
        self.assertEqual(by_id["205"].primary_signature, "clean_coop_or_solo_session")
        self.assertEqual(by_id["198"].primary_signature, "native_guard_fault_or_oob")
        self.assertFalse(by_id["198"].flight_events[0].is_truncated_tag)

    def test_same_player_multiple_sessions_never_self_correlate_as_departing_squadmate(self) -> None:
        payload = {
            "lobby": [],
            "sessions": [
                {
                    "id": 310,
                    "received_utc": "2026-12-26T21:05:00Z",
                    "player": "SoloRex",
                    "launcher_version": "2.9.0",
                    "match_hash": "r34-dc5a",
                    "exit_code": 1,
                    "missions_started": 1,
                    "missions_completed": 0,
                    "squad_size": 1,
                    "flight_recorder_tag": "",
                }
            ],
            "recent_abnormal_sessions": [
                {
                    "id": 309,
                    "received_utc": "2026-12-26T21:00:00Z",
                    "player": "SoloRex",
                    "launcher_version": "2.9.0",
                    "match_hash": "r34-dc5a",
                    "exit_code": 1,
                    "missions_started": 1,
                    "missions_completed": 0,
                    "squad_size": 1,
                    "flight_recorder_tag": "",
                }
            ],
            "crashes": [],
            "launcher_events": [],
        }
        report = cfa.analyze_any(payload)
        assert isinstance(report, cfa.SquadExportReport)
        self.assertEqual(report.total_sessions, 2)
        for inc in report.incidents:
            sigs = {m.signature for m in inc.matches}
            self.assertNotIn("authority_handoff_race", sigs)


class TestVerifiedCallSitesAgainstWorktree(unittest.TestCase):
    @unittest.skipUnless((REPO_ROOT / "forge-mods").exists(), "repository primary sources not present")
    def test_all_registered_call_sites_match_primary_sources(self) -> None:
        for key, cs in cfa.CALL_SITES.items():
            with self.subTest(call_site=key):
                src_path = REPO_ROOT / Path(cs.file)
                self.assertTrue(src_path.exists(), f"Missing primary file: {src_path}")
                text = cfa.read_game_text_file(src_path)
                lines = text.splitlines()
                self.assertGreaterEqual(len(lines), cs.line, f"Line {cs.line} out of bounds in {cs.file}")
                fn_token = "/admin/squad" if "(/admin/squad)" in cs.function else cs.function.split(" ", 1)[0]
                lo = max(0, cs.line - 3)
                hi = min(len(lines), cs.line + 2)
                window = "\n".join(lines[lo:hi])
                self.assertIn(
                    fn_token,
                    window,
                    f"Expected `{fn_token}` at {cs.file}:{cs.line}, got window:\n{window}",
                )

    def test_v29_r34_version_gating_avoids_superseded_pre_v29_diagnoses(self) -> None:
        v29_migration = {
            "runId": "r34-3p-handoff",
            "launcher_version": "2.9.0",
            "match_hash": "r34-abcd",
            "exitCode": 0,
            "log_tail": (
                "clean-exit flight_recorder: trig=lobby_drop(w4,MN,J,p2,bk0) "
                "ph=MNw3,J,p2 gt=3000 t=3000 g=0 bc=HS(R>M)-15ms|PR(3>2)-10ms|DR(4)-0ms"
            ),
        }
        reports = cfa.analyze_any(v29_migration)
        assert isinstance(reports, list)
        ev_join = " ".join(reports[0].matches[0].evidence)
        self.assertIn("CHAOS_UPSTREAM_HOST_CHANGED", ev_join)
        self.assertNotIn("HandleHostMigration` never ran", ev_join)

        v29_ship = {
            "runId": "r34-ship-pool",
            "launcher_version": "2.9.0",
            "match_hash": "r34-abcd",
            "exitCode": 0,
            "log_tail": (
                "clean-exit flight_recorder: trig=abnormal_teardown(pool_timeout,252ms) "
                "ph=SHw1,H,p3 gt=1100 t=1100 g=bk1 bc=PR(1>3)-900ms|BK(T4)-0ms"
            ),
        }
        ship_rep = cfa.analyze_any(v29_ship)
        assert isinstance(ship_rep, list)
        ship_match = {m.signature: m for m in ship_rep[0].matches}["ship_join_package_stall"]
        self.assertNotIn("renderCloseActive=1", " ".join(ship_match.evidence))
        self.assertNotIn("without HF_STATE_SHIP worker wakes", ship_match.summary)

        v29_seaf = {
            "runId": "r34-seaf-refusal",
            "launcher_version": "2.9.0",
            "match_hash": "r34-dc5a",
            "exitCode": 0,
            "log_tail": "\n".join(
                [
                    "SQUAD_CALL_REFUSED: SEAF Tank Hunter Squad: entity has no network identity",
                    "SUPPORT_SQUAD_REFUSED: SEAF Stealth Squad: custom squad limit reached (18 troops)",
                    "SQUAD_ASSETS_REFUSED: invalid game pointer",
                ]
            ),
        }
        seaf_rep = cfa.analyze_any(v29_seaf)
        assert isinstance(seaf_rep, list)
        seaf_match = {m.signature: m for m in seaf_rep[0].matches}["seat_escrow_leak"]
        seaf_ev = " ".join(seaf_match.evidence)
        self.assertIn("unverified_shuttles", seaf_ev)
        self.assertNotIn("permanently leaks 6 seats", seaf_ev)
        self.assertNotIn("seaf_squads.cpp:162", seaf_ev)
        self.assertNotIn("permanently latched", seaf_match.summary)

        # Conflicting version metadata (e.g. launcher 2.8.0 + catalog r34-dc5a) must emit an explicit
        # uncertain-era diagnosis + blind-spot warning rather than a false legacy seat-leak claim!
        conflicting = {
            "runId": "conflict-280-r34",
            "launcher_version": "2.8.0",
            "match_hash": "r34-dc5a",
            "exitCode": 0,
            "log_tail": "SUPPORT_SQUAD_REFUSED: SEAF Stealth Squad: custom squad limit reached (18 troops)",
        }
        conflict_rep = cfa.analyze_any(conflicting)
        assert isinstance(conflict_rep, list)
        c_inc = conflict_rep[0]
        self.assertTrue(any("Conflicting version/catalog signals" in b for b in c_inc.telemetry_blind_spots))
        c_match = {m.signature: m for m in c_inc.matches}["seat_escrow_leak"]
        self.assertIn("Uncertain version era", c_match.summary)
        self.assertNotIn("leaked custom 6-seat escrow", c_match.summary)

        # Unversioned log (no launcher_version and no rNN-xxxx match_hash) MUST NOT default to legacy
        # or claim a definite pre-v2.9.0 6-seat leak; it must report an unverified version era + blind spot!
        unversioned_cap = cfa.analyze_any(
            "SUPPORT_SQUAD_REFUSED: SEAF Stealth Squad: custom squad limit reached (18 troops)",
            source_label="unversioned-cap-only",
        )
        assert isinstance(unversioned_cap, list)
        u_inc = unversioned_cap[0]
        self.assertTrue(any("No launcher_version or rNN-xxxx match_hash" in b for b in u_inc.telemetry_blind_spots))
        u_match = {m.signature: m for m in u_inc.matches}["seat_escrow_leak"]
        self.assertIn("Unverified version era", u_match.summary)
        self.assertNotIn("Pre-v2.9.0", u_match.summary)
        self.assertNotIn("leaked 6 seats", " ".join(u_match.evidence))
        self.assertEqual(u_match.severity, "medium")

        # Explicit pre-v2.9.0 metadata (launcher 2.8.0 / r33-ab25) still attributes legacy <= r33 behavior:
        legacy_cap = cfa.analyze_any(
            {
                "runId": "r33-legacy-cap",
                "launcher_version": "2.8.0",
                "match_hash": "r33-ab25",
                "exitCode": 0,
                "log_tail": "SUPPORT_SQUAD_REFUSED: SEAF Stealth Squad: custom squad limit reached (18 troops)",
            }
        )
        assert isinstance(legacy_cap, list)
        l_match = {m.signature: m for m in legacy_cap[0].matches}["seat_escrow_leak"]
        self.assertIn("Pre-v2.9.0", l_match.summary)
        self.assertEqual(l_match.severity, "high")

        # Generic JSON `version` fields (e.g. `"version": "1.0"` or numeric `"version": 1`) or non-string /
        # unsupported `launcher_version` values MUST NOT crash with TypeError or trigger false legacy diagnoses!
        for generic_payload in (
            {"version": "1.0", "log_tail": "SUPPORT_SQUAD_REFUSED: SEAF Stealth Squad: custom squad limit reached (18 troops)"},
            {"version": 1, "log_tail": "SUPPORT_SQUAD_REFUSED: SEAF Stealth Squad: custom squad limit reached (18 troops)"},
            {"launcher_version": 1, "log_tail": "SUPPORT_SQUAD_REFUSED: SEAF Stealth Squad: custom squad limit reached (18 troops)"},
            {"launcher_version": "1.0", "log_tail": "SUPPORT_SQUAD_REFUSED: SEAF Stealth Squad: custom squad limit reached (18 troops)"},
        ):
            gen_rep = cfa.analyze_any(generic_payload)
            assert isinstance(gen_rep, list)
            gen_inc = gen_rep[0]
            self.assertTrue(any("unverified" in b.lower() for b in gen_inc.telemetry_blind_spots))
            gen_match = {m.signature: m for m in gen_inc.matches}["seat_escrow_leak"]
            self.assertIn("Unverified version era", gen_match.summary)
            self.assertNotIn("Pre-v2.9.0", gen_match.summary)

    @unittest.skipUnless(WT_V28_ROOT.exists(), "wt-v28 read-only reference worktree not present")
    def test_exact_interior_hazard_lines_match_wt_v28(self) -> None:
        exact_witnesses = [
            ("forge-mods/clean-exit/src/clean_exit.c", 828, "if (renderCloseActive) return TRUE;"),
            ("forge-mods/clean-exit/src/clean_exit.c", 1471, "lastState!=HF_STATE_MISSION && lastState!=HF_STATE_PREPARE_SHIP"),
            ("forge-mods/clean-exit/src/clean_exit.c", 2856, "renderCloseActive = 1;"),
            ("forge-mods/clean-exit/src/clean_exit.c", 3827, "if (renderCloseActive || SuspendThread(hThread)"),
            ("forge-mods/clean-exit/src/clean_exit.c", 4247, 'FormatFlightRecorderSummary(fr_line, sizeof(fr_line), "lobby_drop"'),
            ("forge-mods/chaos-invasions/src/chaos_invasions.c", 2094, "static void ReleaseChaosOwnedPackages(uintptr_t gbase)"),
            ("forge-mods/chaos-invasions/src/chaos_invasions.c", 12631, "unsigned host = (unsigned)Host();"),
            ("forge-mods/chaos-invasions/src/chaos_invasions.c", 12715, "g_d12_sync_poll = (now < HF_STATE_SHIP) ? 0.0f : 0.10f;"),
            ("forge-mods/heavy-seaf-presence/src/seaf_squads/seaf_squads.cpp", 131, "if(entered)unverified_troops+=6;"),
            ("forge-mods/heavy-seaf-presence/src/seaf_squads/seaf_squads.cpp", 160, "if(now!=HF_STATE_SHIP&&now!=HF_STATE_MISSION)return;"),
            ("forge-mods/heavy-seaf-presence/src/seaf_squads/seaf_squads.cpp", 162, "if(resident)population();"),
            ("forge-mods/heavy-seaf-presence/src/seaf_squads/delivery.h", 50, "auto m=ptr(game+53636368);"),
            ("forge-mods/heavy-seaf-presence/src/seaf_squads/delivery.h", 96, "0xFD9710"),
            ("Clonedivers/SquadReportClient.cs", 274, "SafeFlightRecorderTagRegex"),
            ("telemetry/src/index.ts", 279, "path === '/admin/squad'"),
        ]
        for rel_file, line_no, expected_snippet in exact_witnesses:
            with self.subTest(file=rel_file, line=line_no):
                lines = cfa.read_game_text_file(WT_V28_ROOT / Path(rel_file)).splitlines()
                actual_line = lines[line_no - 1]
                self.assertIn(expected_snippet, actual_line)


class TestCliInterface(unittest.TestCase):
    def test_cli_tag_json_and_table_and_file_markdown(self) -> None:
        buf = io.StringIO()
        with patch("sys.stdout", buf):
            rc = cfa.main(["--tag", "trig=watchdog_freeze(3500ms,+0x1060D6)", "--format", "json"])
        self.assertEqual(rc, 0)
        parsed = json.loads(buf.getvalue())
        self.assertEqual(parsed[0]["primary_signature"], "ship_join_package_stall")

        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "sample_export.json"
            p.write_text(
                json.dumps(
                    {
                        "lobby": [],
                        "sessions": [
                            {
                                "id": 1,
                                "player": "Tester",
                                "launcher_version": "2.8.0",
                                "exit_code": 0,
                                "missions_started": 1,
                                "missions_completed": 0,
                                "flight_recorder_tag": "trig=lobby_drop",
                            }
                        ],
                        "crashes": [],
                        "launcher_events": [],
                    }
                ),
                encoding="utf-8",
            )
            md_buf = io.StringIO()
            with patch("sys.stdout", md_buf):
                rc_md = cfa.main(["--input", str(p), "--format", "markdown"])
            self.assertEqual(rc_md, 0)
            self.assertIn("lobby_host_departure_drop", md_buf.getvalue())

            tbl_buf = io.StringIO()
            with patch("sys.stdout", tbl_buf):
                rc_tbl = cfa.main(["--input", str(p), "--format", "table"])
            self.assertEqual(rc_tbl, 0)
            self.assertIn("Tester", tbl_buf.getvalue())


if __name__ == "__main__":
    unittest.main()
