"""Two distinct local package fixtures. No installer, game, or network."""
import hashlib
import io
import json
from pathlib import Path
import tarfile
import tempfile
import unittest

from prepare import BRIDGE, INPUTS, PORTABLE, compare, archive, prepare, digest


class Handoff(unittest.TestCase):
    def setUp(self):
        temp = self.enterContext(tempfile.TemporaryDirectory())
        self.root = Path(temp).resolve()
        self.a = self.root/"a"
        self.b = self.root/"b"
        self.dest = self.root/"kit"
        for base in (self.a, self.b):
            (base/"packages").mkdir(parents=True)
        self.p = self.a/"packages"/PORTABLE
        self.data = {k: k.encode() for k in INPUTS}
        self.data["forge/companion.json"] = json.dumps(dict(
            bridgeSha256=hashlib.sha256(self.data[BRIDGE]).hexdigest(), control="native-linux",
            gameBuild="25480438", engine="0.1.58")).encode()
        self.report = dict(git="d"*40, releaseAuthorized=False, linuxTested=False, protonTested=False,
                           trialNoticeFallback=False, sourceFilesCompared=32)
        self.pack()
        self.save()

    def pack(self):
        pins = {}
        with tarfile.open(self.p, "w:gz") as bundle:
            for key, data in self.data.items():
                item = tarfile.TarInfo(key)
                item.size = len(data)
                item.mode = 0o755 if key in ("clonedivers", BRIDGE) else 0o644
                bundle.addfile(item, io.BytesIO(data))
                pins[key] = dict(mode=oct(item.mode), bytes=item.size, sha256=hashlib.sha256(data).hexdigest())
        (self.b/"packages"/PORTABLE).write_bytes(self.p.read_bytes())
        self.report.update(staged=pins, products={PORTABLE: dict(sha256=digest(self.p), bytes=self.p.stat().st_size)})

    def save(self):
        (self.a/"report.json").write_text(json.dumps(self.report))
        delta = dict(previousReport=digest(self.a/"report.json"),
                     differences=dict(staged=[], debOnly=[], controls=[], products=[]),
                     sameCompanionValues=True, companionKeyOrderChanged=False)
        (self.b/"report.json").write_text(json.dumps(self.report | dict(comparison=delta)))

    def test_kit_has_only_review_material_and_is_exclusive(self):
        result = prepare(self.b, self.a, self.dest)
        self.assertEqual(set(x.name for x in self.dest.iterdir()),
                         {"README.md", "collect.py", "test_collect.py", "memory.py", "test_memory.py", "candidate.json"})
        self.assertEqual(result["tools"], {x.name: digest(x) for x in self.dest.iterdir() if x.name != "candidate.json"})
        self.assertFalse(result["releaseApproved"] or result["testedOnLinux"])
        self.assertIn(result["files"][BRIDGE]["sha256"], (self.dest/"README.md").read_text(encoding="utf-8"))
        with self.assertRaises(FileExistsError):
            prepare(self.a, self.b, self.dest)

    def test_base_and_binary_drift(self):
        with self.assertRaises(ValueError):
            compare(self.a, self.a)
        first = self.a/"report.json"
        raw = first.read_bytes()
        first.write_bytes(raw+b" ")
        with self.assertRaisesRegex(ValueError, "comparison"):
            compare(self.a, self.b)
        first.write_bytes(raw)
        self.p.write_bytes(b"other")
        with self.assertRaisesRegex(ValueError, "portable"):
            compare(self.a, self.b)

    def test_companion_from_other_build(self):
        self.data[BRIDGE] += b"x"
        self.pack()
        self.save()
        with self.assertRaisesRegex(ValueError, "companion"):
            prepare(self.a, self.b, self.dest)

    def test_missing_extra_and_damaged_members(self):
        del self.report["staged"]["preset.json"]
        with self.assertRaisesRegex(ValueError, "unexpected"):
            archive(self.p, self.report)
        self.pack()
        self.report["staged"][BRIDGE]["sha256"] = "a"*64
        with self.assertRaisesRegex(ValueError, "digest"):
            archive(self.p, self.report)
        self.pack()
        self.report["staged"]["absent"] = {}
        with self.assertRaisesRegex(ValueError, "incomplete"):
            archive(self.p, self.report)


if __name__ == "__main__":
    unittest.main()
