"""Synthetic and negative controls for the private two-slot pack builder."""

from __future__ import annotations

from copy import deepcopy
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch
import rebuild_comparison as rc


def tiny(slot: int, count: int = 3) -> bytes:
    resource, kind = rc.KEYS[slot]
    start = 72 + 32
    end = start + rc.ROW.size * count
    main = bytearray(end + count * 40)
    struct.pack_into("<III", main, 0, 0xF0000011, 1, count)
    struct.pack_into("<QQI", main, 72, 0xCAFE, kind, count)
    for i in range(count):
        value = resource if i == count // 2 else i
        pos = end + i * 40
        rc.ROW.pack_into(main, start + i * rc.ROW.size, value, kind, pos, 0, 0, 0, 0, 40, 0, 0, 16, 64, i)
        main[pos : pos + 40] = bytes([i + 23]) * 40
    return bytes(main)


def mutate(data: bytes, offset: int, value: int, fmt: str = "<I") -> bytes:
    out = bytearray(data)
    struct.pack_into(fmt, out, offset, value)
    return bytes(out)


class RetireTests(unittest.TestCase):
    def test_neighbors_and_ordinals(self) -> None:
        for slot in rc.KEYS:
            for count in (2, 3, 4, 15):
                with self.subTest(slot=slot, count=count):
                    source = tiny(slot, count)
                    candidate = rc.retire(source, slot)
                    self.assertEqual(len(candidate), len(source))
                    for pos in (8, 88):
                        self.assertEqual(struct.unpack_from("<I", candidate, pos)[0], count - 1)
                    end = 104 + count * 80
                    old = list(rc.ROW.iter_unpack(source[104:end]))
                    new = list(rc.ROW.iter_unpack(candidate[104 : end - 80]))
                    old.pop(count // 2)
                    self.assertEqual(new, [(*r[:-1], i) for i, r in enumerate(old)])
                    self.assertEqual(candidate[end - 80 : end], bytes(80))
                    self.assertEqual(candidate[end:], source[end:])

    def test_refuse_malformed_directories(self) -> None:
        data = tiny(13)
        for name, invalid in {
            "tiny": data[:10],
            "truncated": data[:322],
            "missing member": tiny(13, 1),
            "wrong type": tiny(21),
            "count": mutate(data, 88, 4),
            "magic": mutate(data, 0, 0),
            "ordinal": mutate(data, 104 + 76, 12),
            "duplicate": mutate(data, 104, rc.KEYS[13][0], "<Q"),
            "missing": mutate(data, 184, 72, "<Q"),
            "out of bounds": mutate(data, 120, len(data) - 1, "<Q"),
            "inside directory": mutate(data, 120, 320, "<Q"),
        }.items():
            with self.subTest(name=name), self.assertRaises(ValueError):
                rc.retire(invalid, 13)

    def test_refuse_second_removal(self) -> None:
        with self.assertRaises(ValueError):
            rc.retire(rc.retire(tiny(21), 21), 21)

    def test_review_scope(self) -> None:
        self.assertEqual(rc.SLOTS, {36: (21,), 38: (13,), 40: (13, 21)})
        self.assertEqual(len(rc.REVIEWED), 10)
        self.assertEqual(len({h for pair in rc.REVIEWED.values() for h in pair}), 20)

    def test_wrong_pack_does_not_create_any_output(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            root = Path(d).resolve()
            catalog = root / "manifest"
            catalog.write_bytes(b"{}")
            with self.assertRaisesRegex(ValueError, "r31"):
                rc.build(catalog, [root], root / "new", 40)
            self.assertFalse((root / "new").exists())

    def test_fresh_directory_only(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            root = Path(d).resolve()
            with self.assertRaisesRegex(ValueError, "new directory"):
                rc.build(root / "absent", [root], root, 40)

    def test_all_recipes_have_pinned_catalogs(self) -> None:
        self.assertEqual(set(rc.SLOTS), set(rc.EXPECTED))
        self.assertEqual(len(set(rc.EXPECTED.values())), 3)
        self.assertEqual(rc.EXPECTED[40], "8762faee0bc85b50e819db4695a2f62183553604898226f6ef0f7c0621183b66")
        for h in rc.EXPECTED.values():
            self.assertRegex(h, r"^[0-9a-f]{64}$")

    def test_build_and_changed_content_controls(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            root = Path(d).resolve()
            keys = {}
            rows = []
            for slot in (13, 21):
                data = tiny(slot)
                h = rc.sha(data)
                (root / h).write_bytes(data)
                after = rc.sha(rc.retire(data, slot))
                keys[slot, "demo"] = (h, after)
                rows.append(
                    dict(name=rc.PREFIX + str(slot), textureProfiles=["demo"], size=len(data), sha256=h)
                )
            untouched = dict(name=rc.PREFIX + "13.stream", size=56, sha256="a" * 64)
            rows.append(untouched)
            original = {"pack": {"files": rows, "notes": "Existing notes."}}
            catalog = root / "source.json"
            raw = rc.encode(original)
            catalog.write_bytes(raw)
            expected = deepcopy(original)
            pack = expected["pack"]
            pack["version"] = "2026.12.12-r40"
            pack["notes"] += (
                " 2026.12.12-r40 restores the native twenty-second departure warning in Clones and Commandos."
                " Uses the installed game model for the medic backpack to address long frame stalls."
            )
            pack["statusNotes"] = (
                "Private comparison only. Verify departure audio, medic appearance and frame pacing in game."
            )
            for i, slot in enumerate((13, 21)):
                h = keys[slot, "demo"][1]
                path = "https://github.com/owendavidgoode/clonedivers/releases/download/pack-2026.12.12-r40-files/"
                pack["files"][i].update(sha256=h, url=path + h)
            manifest = rc.sha(rc.encode(expected))
            with patch.multiple(
                rc, SOURCE=rc.sha(raw), TIERS=("demo",), REVIEWED=keys, EXPECTED={40: manifest}
            ):
                output = root / "first"
                proof = rc.build(catalog, [root], output, 40)
                doc = json.loads((output / "hellforge-clones-r40.json").read_bytes())
                self.assertEqual(doc, expected)
                self.assertEqual(proof["catalog"], manifest)
                self.assertEqual(doc["pack"]["files"][-1], untouched)
                with (
                    patch.object(rc, "EXPECTED", {40: "0" * 64}),
                    self.assertRaisesRegex(ValueError, "manifest disagrees"),
                ):
                    rc.build(catalog, [root], root / "wrong-manifest", 40)
                self.assertFalse((root / "wrong-manifest").exists())
                self.assertEqual(len(proof["changes"]), 2)
                self.assertFalse(proof["runtimeAccepted"] or proof["qualified"])
                self.assertTrue(proof["privateOnly"])
                self.assertEqual(catalog.read_bytes(), raw)
                corrupt = deepcopy(keys)
                corrupt[21, "demo"] = (keys[21, "demo"][0], "b" * 64)
                with (
                    patch.object(rc, "REVIEWED", corrupt),
                    self.assertRaisesRegex(ValueError, "unexpected MAIN"),
                ):
                    rc.build(catalog, [root], root / "second", 40)
                self.assertFalse((root / "second").exists())
                (root / keys[13, "demo"][0]).write_bytes(tiny(21))
                with self.assertRaisesRegex(ValueError, "wrong MAIN"):
                    rc.build(catalog, [root], root / "third", 40)
                self.assertFalse((root / "third").exists())
                with self.assertRaises(FileNotFoundError):
                    rc.build(catalog, [], root / "fourth", 40)


if __name__ == "__main__":
    unittest.main()
