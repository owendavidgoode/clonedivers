import importlib.util
from pathlib import Path
import unittest


spec = importlib.util.spec_from_file_location("wwise_routes", Path(__file__).resolve().parents[1] / "wwise_routes.py")
routes = importlib.util.module_from_spec(spec)
spec.loader.exec_module(routes)


def bank(patch, action, event):
    return patch, {}, {}, {"objects_list": [(0, 3, 12, action), (20, 4, 12, event)]}


class CompetingHircTests(unittest.TestCase):
    def test_identical_aliases_and_separate_object_kinds(self):
        a = bank("p1", b"action", b"event")
        self.assertEqual(routes.competing_hirc({1: a, 2: a}), [])

    def test_same_event_different_action_target_and_vice_versa(self):
        a = bank("p1", b"target1", b"event")
        for kind, b in [("action", bank("p2", b"target2", b"event")),
                        ("event", bank("p2", b"target1", b"other"))]:
            with self.subTest(kind=kind):
                issue, = routes.competing_hirc({2: b, 1: a})
                self.assertEqual((issue["kind"], issue["id"]), (kind, "0000000c"))
                self.assertEqual([p["patch"] for p in issue["providers"]], ["p1", "p2"])
                self.assertEqual(len({p["sha256"] for p in issue["providers"]}), 2)

    def test_only_unchanged_native_play_bank_references_are_inherited(self):
        first = b"\x03\x04" + bytes(8) + b"bank" + bytes(4)
        second = first[:10] + b"next" + bytes(4)
        stock = {i: ({}, {}, {"kinds": {12: 3}, "payloads": {12: p}})
                 for i, p in enumerate((first, second), 1)}
        banks = {1: bank("p1", first, b"event"), 2: bank("p2", second, b"event")}
        self.assertTrue(routes.competing_hirc(banks, stock)[0]["nativePlayAlias"])
        self.assertFalse(routes.competing_hirc(banks)[0]["nativePlayAlias"])
        banks[2] = bank("p2", first[:10] + b"edit" + bytes(4), b"event")
        self.assertFalse(routes.competing_hirc(banks, stock)[0]["nativePlayAlias"])
        target = first[:2] + b"play" + first[6:]
        banks[2] = bank("p2", target, b"event")
        stock[2][2]["payloads"][12] = target
        self.assertFalse(routes.competing_hirc(banks, stock)[0]["nativePlayAlias"])
