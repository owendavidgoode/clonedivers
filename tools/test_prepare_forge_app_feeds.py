"""Feed preservation and refusal tests; no network, publication or real binary."""
from __future__ import annotations

import importlib.util
import json
import tempfile
import unittest
from pathlib import Path

spec = importlib.util.spec_from_file_location("feeds", Path(__file__).with_name("prepare-forge-app-feeds.py"))
assert spec and spec.loader
feeds = importlib.util.module_from_spec(spec)
spec.loader.exec_module(feeds)


class FeedPreparationTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.binary = self.root / "Clonedivers.exe"
        self.binary.write_bytes(b"synthetic test binary")
        self.digest = feeds.sha(self.binary.read_bytes())
        self.app = dict(channel="forge", version="2.3.1", url="old", size=3,
                        sha256="a" * 64, futureField="keep me")
        self.original: dict[str, bytes] = {}
        for index, name in enumerate(feeds.FEEDS):
            value = {"format": 2 if index == 0 else 3,
                     "pack": {"app": {"version": "nested"}, "files": ["α", {"n": index}]},
                     "app": self.app, "futureTopLevel": [True, None]}
            # Exercise raw whitespace, Unicode and LF/CRLF preservation.
            data = json.dumps(value, indent=3, ensure_ascii=False).replace("\n", "\r\n" if index else "\n").encode()
            (self.root / name).write_bytes(data)
            self.original[name] = data

    def prepare(self, **overrides: object) -> dict:
        args = dict(root=self.root, binary=self.binary, version="2.3.2", previous="2.3.1",
                    expected_sha=self.digest, expected_size=self.binary.stat().st_size,
                    output=self.root / "review")
        args.update(overrides)
        return feeds.prepare(**args)

    def test_preserves_non_app_bytes_and_all_source_files(self) -> None:
        receipt = self.prepare()
        for name, original in self.original.items():
            self.assertEqual((self.root / name).read_bytes(), original)
            candidate = (self.root / "review" / name).read_bytes()
            before = original.decode()
            after = candidate.decode()
            a, b = feeds.app_span(before)
            c, d = feeds.app_span(after)
            self.assertEqual(before[:a], after[:c])
            self.assertEqual(before[b:], after[d:])
            app = json.loads(candidate)["app"]
            self.assertEqual(app["channel"], "forge")
            self.assertEqual(app["futureField"], "keep me")
            self.assertEqual(app["sha256"], self.digest)
        self.assertFalse(receipt["published"])
        self.assertFalse(receipt["hostedDownloadProvenanceVerified"])

    def test_rejects_divergence_before_creating_output(self) -> None:
        path = self.root / feeds.FEEDS[-1]
        data = json.loads(path.read_bytes())
        data["app"]["size"] = 4
        path.write_text(json.dumps(data))
        with self.assertRaisesRegex(ValueError, "disagree"):
            self.prepare()
        self.assertFalse((self.root / "review").exists())

    def test_rejects_duplicate_keys(self) -> None:
        path = self.root / feeds.FEEDS[0]
        path.write_text(path.read_text().replace('"channel": "forge"', '"channel": "forge", "channel": "other"'))
        with self.assertRaisesRegex(ValueError, "Duplicate"):
            self.prepare()

    def test_rejects_hash_size_version_and_format(self) -> None:
        for override in ({"expected_sha": "b" * 64}, {"expected_size": 1},
                         {"previous": "2.3.0"}, {"version": "2.3.1"}):
            with self.subTest(override=override), self.assertRaises(ValueError):
                self.prepare(**override)
        path = self.root / feeds.FEEDS[-1]
        data = json.loads(path.read_bytes())
        data["format"] = 2
        path.write_text(json.dumps(data))
        with self.assertRaisesRegex(ValueError, "format"):
            self.prepare()

    def test_refuses_existing_review_directory(self) -> None:
        self.prepare()
        receipt = (self.root / "review" / "receipt.json").read_bytes()
        with self.assertRaises(FileExistsError):
            self.prepare()
        self.assertEqual((self.root / "review" / "receipt.json").read_bytes(), receipt)

    def test_rejects_non_object_root_before_writing(self) -> None:
        (self.root / feeds.FEEDS[0]).write_text("[]")
        with self.assertRaisesRegex(ValueError, "root object"):
            self.prepare()
        self.assertFalse((self.root / "review").exists())


if __name__ == "__main__":
    unittest.main()
