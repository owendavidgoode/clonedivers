"""Fixture-only review of retirement and debrief boundaries. No sessions."""
from pathlib import Path
import json
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import Mock, patch
import time

import journey_coverage
import mission_driver
import operation_receipt as op
import ordinary_journey
from ordinary_actions import utc


class OperationBoundary(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.manifest = {"hellforge_run": temp.name}
        self.trace = Path(temp.name)/"backend"/"requests.jsonl"
        self.trace.parent.mkdir()
        self.trace.write_bytes(b"")
        self.cursor = mission_driver.MissionTrace(self.trace)
        self.append(op.START)
        self.assertIsNotNone(self.cursor.read())

    def append(self, route):
        entry = dict(path=route, status=200, method="POST", outcome=op.OUTCOMES[route],
                     mode="LocalSession", authorization="session_known", timeUtc=utc())
        with self.trace.open("ab") as file:
            file.write(json.dumps(entry).encode()+b"\n")

    def field(self):
        live = Mock(cursor=self.cursor)
        live.check.side_effect = lambda *args: self.cursor.read()
        case = dict(avatar=5, displayedSlots=[22, 66, 121, 8], mission={})
        return ordinary_journey.Field(live, case, None, self.trace.parent, time.monotonic()+10, {})

    def test_service_poll_during_avatar_review_is_validated(self):
        field = self.field()
        def stats():
            with self.trace.open("ab") as f:
                for path in ("/WarSeason/801/timeSinceStart", "/Stats/profile/summary",
                             "/Stats/profile/801/summary"):
                    f.write(json.dumps(dict(path=path, method="GET", timeUtc=utc())).encode()+b"\n")
        field.live.audit_controls.side_effect = stats
        field.check()
        self.assertEqual(self.cursor.prefix, self.trace.read_bytes())
        field.live.inputs.foreground.assert_called_once()

    def test_partial_suffix_during_check_blocks_input(self):
        field = self.field()
        def partial():
            with self.trace.open("ab") as f:
                f.write(b'{"path":')
        field.live.audit_controls.side_effect = partial
        with self.assertRaisesRegex(RuntimeError, "pending backend request"):
            field.check()
        field.live.inputs.foreground.assert_not_called()

    def test_terminal_event_racing_recheck_blocks_input(self):
        field = self.field()
        def late(*args):
            self.append(op.END)
            return False
        with patch.object(ordinary_journey, "end_seen", side_effect=late):
            with self.assertRaisesRegex(RuntimeError, "ended"):
                field.check()
        field.live.inputs.foreground.assert_not_called()
        with self.assertRaisesRegex(RuntimeError, "ended"):
            self.cursor.read()

    def test_abandon_stops_the_ordinary_cursor(self):
        self.append(op.ABANDON)
        for _ in range(2):
            with self.assertRaisesRegex(RuntimeError, "abandoned"):
                self.cursor.read()

    def test_abandon_cannot_be_a_natural_end(self):
        self.append(op.ABANDON)
        with self.assertRaisesRegex(RuntimeError, "abandoned"):
            mission_driver.mission_ended(self.manifest)
        self.append(op.START)
        self.assertFalse(mission_driver.mission_ended(self.manifest))

    def test_after_end_board_cleanup_is_not_an_abandonment(self):
        self.append(op.END)
        self.append(op.ABANDON)
        self.assertTrue(mission_driver.mission_ended(self.manifest))

    def test_terminal_boundaries_stay_closed_even_when_caught(self):
        self.append(op.END)
        for _ in range(2):
            with self.assertRaisesRegex(RuntimeError, "ended"):
                self.cursor.read()

    def test_duplicate_start_keeps_the_first_cursor_closed(self):
        self.append(op.START)
        for _ in range(2):
            with self.assertRaisesRegex(RuntimeError, "another"):
                self.cursor.read()

    def test_changed_board_faction(self):
        mission = dict(start=dict(timeUtc="T"), state="ended", planetIndex=7, territoryIndex=4,
                       race=2, difficulty=12, missionId="id", cap=True)
        case = dict(mission=dict(planet=7, mission=4, difficulty=12, race=3), missionStart=dict(timeUtc="T"))
        with self.assertRaisesRegex(RuntimeError, "faction"):
            ordinary_journey.terminal_report(dict(missions=[mission]), case)

    def test_retry_and_after_end_cleanup_preserve_reviewed_result(self):
        reviewed = dict(end=dict(sha256="abc"), missionId="A", retries=[], afterEnd=[], missionSuccess=False)
        later = dict(reviewed, retries=[dict(sha256="abc")], afterEnd=[dict(route=op.ABANDON)])
        self.assertTrue(ordinary_journey.stable_terminal(reviewed, later))
        for change in (dict(missionId="B"), dict(missionSuccess=True), dict(retries=[dict(sha256="bad")])):
            self.assertFalse(ordinary_journey.stable_terminal(reviewed, dict(later, **change)))
        self.assertFalse(ordinary_journey.stable_terminal(later, reviewed))

    def test_late_joiner_extraction_separate_from_starter(self):
        record = dict(session="x", declaredMode="empire", difficulty=12,
                      terminal=dict(missionSuccess=True, extracted=1, extractionOfStarters=0, sameRoster=False))
        with patch.object(journey_coverage, "read", return_value=record):
            matrix = journey_coverage.coverage(["x"])["matrix"]["empire-d12"]
            self.assertEqual(matrix["reportedSuccessfulWithExtraction"], 1)
            self.assertEqual(matrix["successfulWithStarterExtraction"], 0)
            record["terminal"].update(sameRoster=True, extractionOfStarters=1)
            self.assertEqual(journey_coverage.coverage(["x"])["matrix"]["empire-d12"][
                "successfulWithStarterExtraction"], 1)


if __name__ == "__main__":
    unittest.main()
