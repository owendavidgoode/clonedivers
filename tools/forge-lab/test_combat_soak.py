"""Keep declared QA mission fixtures stable before any launch action."""
import unittest

import combat_soak


class MissionFixture(unittest.TestCase):
    def test_upload_fixture_does_not_follow_first_outdoor_flag_mission(self):
        # Run47 offered a flag mission first; it differed from run46's upload.
        opened = [(None, {'mission': 43, 'type': 85, 'difficulty': 1}),
                  (None, {'mission': 377, 'type': 85, 'difficulty': 1}),
                  (None, {'mission': 23, 'type': 89, 'difficulty': 1})]
        self.assertEqual(combat_soak.fixture_mission_index(opened, difficulty=1, mission_type=89), 2)

    def test_missing_and_ambiguous_fixtures_refuse(self):
        rows = [(None, {'mission': 23, 'type': 89, 'difficulty': 1}),
                (None, {'mission': 46, 'type': 89, 'difficulty': 1})]
        for opened, difficulty, kind in (([], 1, 89), (rows, 11, 89), (rows, 1, 85), (rows, 1, 89)):
            with self.subTest(opened=opened, difficulty=difficulty, kind=kind), self.assertRaises(RuntimeError):
                combat_soak.fixture_mission_index(opened, difficulty=difficulty, mission_type=kind)

    def test_explicit_mission_id_resolves_only_the_matching_fixture(self):
        rows = [(None, {'mission': 23, 'type': 89, 'difficulty': 1}),
                (None, {'mission': 46, 'type': 89, 'difficulty': 1})]
        self.assertEqual(combat_soak.fixture_mission_index(rows, difficulty=1, mission_type=89, mission_id=46), 1)
        with self.assertRaises(RuntimeError):
            combat_soak.fixture_mission_index(rows, difficulty=1, mission_type=89, mission_id=99)


if __name__ == '__main__':
    unittest.main()
