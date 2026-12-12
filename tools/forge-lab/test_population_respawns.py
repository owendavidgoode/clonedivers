import json
from pathlib import Path
import tempfile
import unittest

from population_respawns import archived_kills, observed_kills, review


class Respawns(unittest.TestCase):
    rows=[dict(event='status',utc='2026-12-11T23:59:59Z',state=4,life=2),
          dict(event='reinforcement-denied',utc='2026-12-11T23:59:59.3Z'),
          dict(event='status',utc='2026-12-12T00:00:03Z',state=4,life=3)]
    shield=['23:59:50.000 Found your Helldiver (avatar 3, inventory row 0)',
            '00:00:00.000 Found your Helldiver (avatar 5, inventory row 0)']
    melee=['23:59:42.000 mission start: preloaded',
           '23:59:59.800 staying armed for next respawn']

    def test_midnight(self):
        event,=review(self.rows,self.shield,self.melee)['events']
        self.assertEqual('new avatar and secondary',event['status'])
        self.assertEqual(4,event['poll_gap_s'])
        self.assertEqual([5],event['observations'])
        self.assertEqual(['reinforcement-denied'],event['harness'])

    def test_ambiguous(self):
        for shield,melee in [(self.shield,[]),(self.shield*2,self.melee),
                             (self.shield,self.melee[1:]),(self.shield[:1],self.melee),
                             (self.shield,self.melee+self.melee[1:])]:
            event,=review(self.rows,shield,melee)['events']
            self.assertEqual('status only',event['status'])

    def test_cannot_bridge_ship(self):
        rows=self.rows[:2]+[dict(self.rows[2],state=3)]+self.rows[2:]
        event,=review(rows,self.shield,self.melee)['events']
        self.assertEqual('unresolved',event['status'])

    def test_cannot_join_across_unpolled_mission_boundary(self):
        for kind in ('landing','actor-retired','state-change','return-intent','return','finished'):
            rows=self.rows[:2]+[dict(self.rows[2],event=kind)]+self.rows[2:]
            event,=review(rows,self.shield,self.melee)['events']
            self.assertEqual('unresolved',event['status'])
            self.assertEqual(kind,event['closedBy'])
        melee=self.melee+['00:00:00.123 mission start: preloaded']
        event,=review(self.rows,self.shield,melee)['events']
        self.assertEqual('new mission preload',event['closedBy'])

    def test_align_both_avatar_ids(self):
        for a,b in ((3,5),(3,42),(1,5),(3,None),(3,True)):
            rows=[dict(self.rows[0],event='landing',round=2),dict(self.rows[0],avatar=a),
                  dict(self.rows[2],avatar=b)]
            event,=review(rows,self.shield,self.melee)['events']
            self.assertEqual(2,event['mission'])
            self.assertEqual('new avatar and secondary' if (a,b)==(3,5) else 'status only',event['status'])

    def test_reversed_history(self):
        with self.assertRaises(ValueError):
            review([],self.shield,self.melee)
        with self.assertRaises(ValueError):
            review([self.rows[0],self.rows[2],self.rows[1]],self.shield,self.melee)


class DirectNotifications(unittest.TestCase):
    start = dict(event="landing", round=1, utc="2026-12-11T23:59:50Z")
    active = dict(event="status", state=4, life=3, avatar=55, utc="2026-12-11T23:59:59Z")
    gone = dict(active, life=2, utc="2026-12-12T00:00:04Z")
    fresh = dict(active, avatar=65, utc="2026-12-12T00:00:09Z")
    terminal = "2026-12-12T00:00:50Z"
    kill = "00:00:00.123 qa_kill victim=55 dealer=999"
    last = "00:00:09.503 qa_kill victim=65 dealer=998"
    before = [start, active]
    stages = [start, active, gone, fresh]

    def run_case(self, rows, lines):
        polls = review(rows, [], [])["events"]
        return observed_kills(rows, polls, lines, self.terminal)

    def test_unpolled_terminal_event_and_midnight(self):
        value = self.run_case(self.stages, [self.kill, self.last])
        self.assertEqual((1, 1), (value["matchedPolls"], value["localWithoutPoll"]))
        first, final = value["records"]
        self.assertEqual(0, first["statusIndex"])
        self.assertTrue(first["utc"].startswith("2026-12-12T00:00:00.123"))
        self.assertAlmostEqual(0.503, final["sincePollSeconds"])
        self.assertEqual((65, 1, "no following poll"), (final["avatar"], final["mission"], final["observation"]))
        self.assertIsNone(final["statusIndex"])

    def test_selection_tracks_identity_and_state(self):
        for replacement in (None, True, 0, 66):
            with self.subTest(replacement=replacement):
                result = self.run_case([self.start, dict(self.active, avatar=replacement)], [self.kill])
                self.assertFalse(result["records"][0]["local"])
        report = self.run_case([self.start, self.active, self.fresh], [self.kill])
        self.assertEqual("death state not confirmed by next poll", report["records"][0]["observation"])
        row = self.run_case(self.before, ["00:00:09.001 qa_kill victim=55"])["records"][0]
        self.assertFalse(row["local"])

    def test_cross_mission_or_late_observation(self):
        for kind in ("landing", "return", "return-intent", "actor-retired", "state-change", "finished"):
            transition = dict(self.gone, event=kind, round=2, utc="2026-12-12T00:00:01Z")
            results = self.run_case([*self.before, transition, self.gone], [self.kill])
            self.assertEqual("field ended before next poll", results["records"][0]["observation"])
            after = self.run_case([*self.before, transition], ["00:00:02.000 qa_kill victim=55"])
            self.assertFalse(after["records"][0]["local"])
        row = self.run_case([*self.before, dict(self.gone, utc="2026-12-12T00:00:12Z")], [self.kill])
        self.assertEqual("next poll too late", row["records"][0]["observation"])

    def test_duplicate_notifications_are_never_counted_as_replacements(self):
        result = self.run_case(self.stages, [self.kill, self.kill])
        self.assertEqual(0, result["matchedPolls"])
        self.assertTrue(all(r["observation"].startswith("repeated") for r in result["records"]))
        self.assertEqual(1, len(review(self.stages, [], [])["events"]))

    def test_reject_malformed_or_ambiguous_clocks(self):
        for items in (["00:00:60.000 qa_kill victim=1"], [self.last, self.kill],
                      ["00:00:10.123 qa_kill victim=0"], ["99:99:00.999 qa_kill victim=55"]):
            with self.assertRaises(ValueError):
                self.run_case(self.stages, items)
        with self.assertRaises(ValueError):
            observed_kills(self.before, [], [], self.start["utc"])
        with self.assertRaises(ValueError):
            observed_kills(self.stages, [], [], "2026-12-12T11:59:50Z")
        self.assertEqual([], self.run_case(self.stages, ["00:00:04.000 qa_damage target=55"])["records"])

    def test_death_archive_requires_corresponding_process(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            session = folder/"fixture"
            session.mkdir()
            root = folder/"stages.jsonl"
            record = folder/"process.json"
            self.assertFalse(archived_kills(root, session, self.stages, [])["available"])
            (session/"mod-harness.lab-controls.log").write_text(self.kill)
            details = dict(pid=42, created=830, profile="clonedivers-armory", hellforge_run=str(session))
            (folder/"session.json").write_text(json.dumps(details))
            process = dict(runId="fixture", process=42, created=830,
                           events=[dict(event="attached", utc=self.start["utc"]),
                                   dict(event="terminated", utc=self.terminal)])
            record.write_text(json.dumps(process))
            result = archived_kills(root, session, self.stages, review(self.stages, [], [])["events"])
            self.assertTrue(result["available"])
            self.assertEqual(1, result["matchedPolls"])
            for key, other in (("created", 829), ("process", 4), ("runId", "other"), ("events", [])):
                record.write_text(json.dumps(process | {key: other}))
                with self.assertRaises(ValueError):
                    archived_kills(root, session, self.stages, [])
