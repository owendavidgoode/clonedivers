"""Offline unit tests for tools/verify_embedded_pack_urls.py."""
from __future__ import annotations

import json
import tempfile
import unittest
import urllib.error
from pathlib import Path

from tools.verify_embedded_pack_urls import (
    collect_pack_entries,
    parse_github_release_url,
    verify_entries,
)


class VerifyEmbeddedPackUrlsTests(unittest.TestCase):
    def test_parse_github_release_url(self) -> None:
        parsed = parse_github_release_url(
            "https://github.com/owendavidgoode/clonedivers/releases/download/pack-2026.12.06-r57-files/blob.bin"
        )
        self.assertEqual(parsed, ("owendavidgoode", "clonedivers", "pack-2026.12.06-r57-files", "blob.bin"))
        self.assertIsNone(parse_github_release_url("https://example.com/file.bin"))

    def test_catches_unpublished_release_tag_like_r57(self) -> None:
        entries = [
            {
                "context": "hellforge-empire-r58.json [a.patch_1]",
                "url": "https://github.com/owendavidgoode/clonedivers/releases/download/pack-2026.12.06-r57-files/a.patch_1",
                "expected": 1234,
                "manifest": "hellforge-empire-r58.json",
            },
            {
                "context": "hellforge-empire-r58.json [b.patch_2]",
                "url": "https://github.com/owendavidgoode/clonedivers/releases/download/pack-2026.12.06-r58-files/b.patch_2",
                "expected": 5678,
                "manifest": "hellforge-empire-r58.json",
            },
        ]

        def fake_fetch(owner, repo, tag, token=None):
            if tag == "pack-2026.12.06-r57-files":
                return None  # Unpublished tag!
            return {"b.patch_2": 5678}

        res = verify_entries(entries, release_fetcher=fake_fetch)
        self.assertEqual(res["uniqueReleaseTags"], 2)
        self.assertEqual(res["releaseAssetsVerified"], 1)
        self.assertEqual(res["failureCount"], 1)
        self.assertIn("pack-2026.12.06-r57-files", res["failures"][0])

    def test_catches_missing_asset_and_size_mismatch(self) -> None:
        entries = [
            {
                "context": "pack.json [missing.bin]",
                "url": "https://github.com/o/r/releases/download/tag1/missing.bin",
                "expected": 100,
                "manifest": "pack.json",
            },
            {
                "context": "pack.json [wrong_size.bin]",
                "url": "https://github.com/o/r/releases/download/tag1/wrong_size.bin",
                "expected": 200,
                "manifest": "pack.json",
            },
            {
                "context": "pack.json [good.bin]",
                "url": "https://github.com/o/r/releases/download/tag1/good.bin",
                "expected": 300,
                "manifest": "pack.json",
            },
        ]

        def fake_fetch(owner, repo, tag, token=None):
            return {"wrong_size.bin": 999, "good.bin": 300}

        res = verify_entries(entries, release_fetcher=fake_fetch)
        self.assertEqual(res["releaseAssetsVerified"], 1)
        self.assertEqual(res["failureCount"], 2)
        joined = "\n".join(res["failures"])
        self.assertIn("missing.bin", joined)
        self.assertIn("size mismatch", joined)

    def test_falls_back_to_head_on_api_rate_limit(self) -> None:
        entries = [
            {
                "context": "pack.json [ok.bin]",
                "url": "https://github.com/o/r/releases/download/tag1/ok.bin",
                "expected": 42,
                "manifest": "pack.json",
            }
        ]

        def rate_limited(owner, repo, tag, token=None):
            raise urllib.error.HTTPError("https://api.github.com/...", 403, "rate limit", {}, None)

        def ok_head(url, expected):
            return True, f"HTTP 200 ({expected})"

        res = verify_entries(entries, release_fetcher=rate_limited, head_prober=ok_head)
        self.assertEqual(res["failureCount"], 0)
        self.assertEqual(res["headProbesVerified"], 1)

    def test_collect_rejects_hf_mod_and_non_https(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            manifest = root / "pack.json"
            manifest.write_text(
                json.dumps(
                    {
                        "pack": {
                            "files": [
                                {"name": "bad1", "url": "https://hf-mod.com/foo.zip", "size": 10},
                                {"name": "bad2", "url": "http://example.com/foo.zip", "size": 10},
                                {"name": "bad3", "url": "", "size": 10},
                                {"name": "empty.gpu_resources", "url": "", "size": 0},
                                {"name": "ok", "url": "https://github.com/o/r/releases/download/t/ok", "size": 10},
                            ]
                        }
                    }
                ),
                encoding="utf-8",
            )
            entries, failures = collect_pack_entries(root, ["pack.json"])
            self.assertEqual(len(entries), 1)
            self.assertEqual(len(failures), 3)


if __name__ == "__main__":
    unittest.main()
