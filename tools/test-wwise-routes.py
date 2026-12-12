"""Portable negative controls for effective Wwise selection and launcher verification."""
import importlib
import json
from pathlib import Path
import struct
import tempfile
import unittest

V = importlib.import_module("verify-wwise-audibility")
T = importlib.import_module("test-hd2-bank-rebase")
R = V.R


class RoutingCases(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory()))

    def test_introduced_silent_branch_cannot_hide_behind_stock_silence(self):
        def layer(first, second):
            return T.build_graph_bank([
                T.make_container_node(9, 11, child_ids=(12, 13)),
                T.make_sound_node(12, 2, len(first), parent_id=11, plugin=T.B.PLUGIN_PCM),
                T.make_sound_node(13, 3, len(second), parent_id=11, plugin=T.B.PLUGIN_PCM),
                T.make_play_action_node(20, 11), T.make_event_node(30, [20])], {2: first, 3: second})
        silent = T.silent_wem(pcm=True)
        native = layer(T.wem(pcm=True), silent)
        broken = layer(silent, silent)
        result = T.AudibilityGateTests().audit(native, broken)
        self.assertFalse(result["passed"])
        self.assertEqual(result["counts"]["deadEvents"], 1)

    def test_missing_or_muted_event_cannot_pass(self):
        sample = T.wem(pcm=True)
        native = T.AudibilityGateTests.voice(sample)
        for corrupt in (T.AudibilityGateTests.voice(sample, False),
                        T.AudibilityGateTests.voice(T.silent_wem(pcm=True))):
            result = T.AudibilityGateTests().audit(native, corrupt)
            self.assertFalse(result["passed"])
            self.assertGreater(result["counts"]["deadEvents"], 0)

    def test_substituted_audible_media_fails_frozen_expectation(self):
        original = T.AudibilityGateTests.voice(T.wem(pcm=True))
        changed = T.AudibilityGateTests.voice(T.wem(pcm=True, payload=b"ABCD"))
        fixture = T.AudibilityGateTests()
        before = fixture.audit(original, original)
        after = fixture.audit(original, changed)
        self.assertTrue(after["passed"])  # Static audibility alone misses the wrong sample.
        self.assertTrue(R.compare_routes({"selector": before["routing"]["sha256"]},
                                         {"selector": after["routing"]["sha256"]}))

    def test_conflicting_or_reordered_providers_do_not_pass(self):
        def signature(order):
            routes = R.Routing()
            for owner in order:
                routes.owner("bank", 42, owner, owner.encode())
            return routes.report(None)["sha256"]
        reference = signature(["patch_0", "patch_1"])
        for order in (["patch_1", "patch_0"], ["patch_0"], ["patch_0", "patch_1", "patch_2"]):
            self.assertTrue(R.compare_routes({"full": reference}, {"full": signature(order)}))
        self.assertTrue(R.compare_routes({"full": reference}, {}))
        with self.assertRaisesRegex(ValueError, "Two providers"):
            signature(["patch_1", "patch_1"])

    def test_inherited_bus_external_owner_and_parent_cycle(self):
        graph = dict(payloads={1: b"", 2: b""}, parent_of={1: 2}, buses={1: 0, 2: 17})
        self.assertEqual(R.bus_route(graph, 1), {"override": 17, "owner": 2})
        graph["buses"][2] = 0
        graph["parent_of"][2] = 123
        self.assertEqual(R.bus_route(graph, 1), {"externalParent": 123})
        graph["parent_of"][2] = 1
        with self.assertRaisesRegex(ValueError, "Cyclic"):
            R.bus_route(graph, 1)

    def test_overlapping_empty_or_missing_didx_extent_rejected(self):
        for row in ((2, 1, 2), (2, 2, 0), (2, 3, 2), (1, 2, 2)):
            with self.assertRaises(ValueError):
                R.check_media_ranges({b"DIDX": struct.pack("<6I", 1, 0, 2, *row), b"DATA": b"ABCD"})

    def test_no_longer_assume_empire_compacts_slots(self):
        files = [{"name": f"9ba626afa44a3aa3.patch_{num}{suffix}", "modes": ["empire", "commandos"]}
                 for num in (1000, 1048) for suffix in ("", ".stream", ".gpu_resources")]
        self.assertEqual(V.selection_entries({"files": files}, "full", "empire", set()), files)
        commandos = V.selection_entries({"files": files}, "full", "commandos", {"commandos"})
        self.assertTrue(commandos[-1]["name"].endswith("patch_1.gpu_resources"))

    def test_attached_stream_and_catalog_pin_verified(self):
        cat, folder = self.root / "catalog.json", self.root / "pack"
        folder.mkdir()
        entries = []
        for suffix in ("", ".gpu_resources", ".stream"):
            name = "9ba626afa44a3aa3.patch_1000" + suffix
            (folder/name).write_bytes(b"candidate")
            entries.append(dict(name=name, size=9, modes=["empire"], sha256=V.sha256_bytes(b"candidate")))
        cat.write_text(json.dumps({"pack": {"version": "test", "files": entries}}))
        selection = dict(Version="test", Mode="empire", Texture="full", GameBuild="25480438",
                         ManifestSha256=V.sha256_bytes(cat.read_bytes()), Options={"empire": True},
                         Files=[{"Name": e["name"], "Size": e["size"], "Sha256": e["sha256"]} for e in entries])
        (folder/"clonedivers-export.json").write_text(json.dumps({"Format": 1, "Selection": selection}))
        verify = lambda: R.verify_launcher_export(cat, folder, V.selection_entries)
        self.assertEqual(verify()["files"], 3)
        stream = folder / entries[-1]["name"]
        stream.write_bytes(b"wrong-wem")
        with self.assertRaisesRegex(ValueError, "hash"):
            verify()
        stream.unlink()
        with self.assertRaisesRegex(ValueError, "attached"):
            verify()
        cat.write_text(cat.read_text()+"\n")
        with self.assertRaisesRegex(ValueError, "catalog"):
            verify()


if __name__ == "__main__":
    unittest.main()
