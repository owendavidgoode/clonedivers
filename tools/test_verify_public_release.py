#!/usr/bin/env python3
"""Unit and mock-network integration tests for verify_public_release.py."""
from __future__ import annotations

import base64
import hashlib
import io
import json
import os
import subprocess
import struct
import sys
import tempfile
import unittest
import urllib.error
import zipfile
from pathlib import Path
from typing import Any
from unittest import mock

sys.dont_write_bytecode = True
THIS_DIR = Path(__file__).resolve().parent
if str(THIS_DIR) not in sys.path:
    sys.path.insert(0, str(THIS_DIR))

import verify_public_release as v280  # noqa: E402


class FakeHttpResponse:
    def __init__(self, body: bytes, status: int = 200, headers: dict[str, str] | None = None) -> None:
        self._stream = io.BytesIO(body)
        self.status = status
        hdrs = {"Content-Length": str(len(body))}
        if headers:
            hdrs.update(headers)
        self.headers = hdrs

    def read(self, amt: int | None = None) -> bytes:
        return self._stream.read() if amt is None else self._stream.read(amt)

    def __enter__(self) -> "FakeHttpResponse":
        return self

    def __exit__(self, exc_type: Any, exc: Any, tb: Any) -> None:
        self._stream.close()


def _pure_python_ecdsa_sign_for_test(priv_d: int, message: bytes, nonce_k: int) -> tuple[str, str]:
    """Build (spki_b64, sig_p1363_b64) using pure-Python P-256 scalar multiplication for unit tests."""
    pub_pt = v280._p256_mul(priv_d, v280.P256_G)
    assert pub_pt is not None
    spki_der = v280.P256_SPKI_PREFIX + pub_pt[0].to_bytes(32, "big") + pub_pt[1].to_bytes(32, "big")
    spki_b64 = base64.b64encode(spki_der).decode("ascii")

    r_pt = v280._p256_mul(nonce_k, v280.P256_G)
    assert r_pt is not None
    r = r_pt[0] % v280.P256_N
    e = int.from_bytes(hashlib.sha256(message).digest(), "big") % v280.P256_N
    s = (pow(nonce_k, -1, v280.P256_N) * (e + r * priv_d)) % v280.P256_N
    sig_bytes = r.to_bytes(32, "big") + s.to_bytes(32, "big")
    return spki_b64, base64.b64encode(sig_bytes).decode("ascii")


def _build_cdelta1_header(
    base_size: int,
    target_size: int,
    base_sha256: str,
    target_sha256: str,
    codec: int = 1,
    flags: bytes = b"\x00\x00\x00",
    op_count: int = 42,
    magic: bytes = b"CDELTA1\x00",
) -> bytes:
    return (
        magic
        + bytes([codec])
        + flags
        + struct.pack("<Iqq", op_count, base_size, target_size)
        + bytes.fromhex(base_sha256)
        + bytes.fromhex(target_sha256)
    )


class EcdsaAndCanonicalPayloadTests(unittest.TestCase):
    def test_ephemeral_p256_sign_and_tamper_rejection(self) -> None:
        msg = b"clonedivers-release-v1|forge|2.8.0|https://github.com/owendavidgoode/clonedivers/releases/download/v2.8.0/Clonedivers.exe|76872174|" + (
            b"a" * 64
        )
        spki_b64, sig_b64 = _pure_python_ecdsa_sign_for_test(
            priv_d=0x1A2B3C4D5E6F77889900AABBCCDDEEFF112233445566778899AABBCCDDEEFF01,
            message=msg,
            nonce_k=0x33445566778899AABBCCDDEEFF00112233445566778899AABBCCDDEEFF001123,
        )
        self.assertTrue(v280.verify_p256_p1363_signature(msg, sig_b64, spki_b64=spki_b64))
        self.assertFalse(v280.verify_p256_p1363_signature(msg + b"!", sig_b64, spki_b64=spki_b64))

        raw_sig = bytearray(base64.b64decode(sig_b64))
        raw_sig[15] ^= 0x01
        flipped_r = base64.b64encode(bytes(raw_sig)).decode("ascii")
        self.assertFalse(v280.verify_p256_p1363_signature(msg, flipped_r, spki_b64=spki_b64))

        zero_r = base64.b64encode(b"\x00" * 32 + bytes(raw_sig[32:])).decode("ascii")
        self.assertFalse(v280.verify_p256_p1363_signature(msg, zero_r, spki_b64=spki_b64))

        n_bytes = v280.P256_N.to_bytes(32, "big")
        out_of_range_s = base64.b64encode(bytes(raw_sig[:32]) + n_bytes).decode("ascii")
        self.assertFalse(v280.verify_p256_p1363_signature(msg, out_of_range_s, spki_b64=spki_b64))
        self.assertFalse(v280.verify_p256_p1363_signature(msg, base64.b64encode(b"short").decode("ascii"), spki_b64=spki_b64))

    def test_invalid_spki_off_curve_point_rejected(self) -> None:
        bad_der = v280.P256_SPKI_PREFIX + (1).to_bytes(32, "big") + (1).to_bytes(32, "big")
        bad_spki = base64.b64encode(bad_der).decode("ascii")
        with self.assertRaises(ValueError):
            v280.parse_p256_spki_public_key(bad_spki)

    def test_production_staged_signatures_verify(self) -> None:
        if not v280.V280_STAGING_FEEDS.exists() or not v280.V280_STAGING_CI.exists():
            self.skipTest("Local v28-staging feeds directory not present")
        for feed_name in v280.FEEDS:
            obj = v280.parse_json_strict((v280.V280_STAGING_FEEDS / feed_name).read_text(encoding="utf-8"))
            app = obj["app"]
            self.assertTrue(
                v280.verify_release_signature(
                    app["channel"], app["version"], app["url"], app["size"], app["sha256"], app["signature"]
                ),
                f"Expected valid production signature on {feed_name}",
            )
        ch_path = v280.V280_STAGING_CI / "linux" / "clonedivers-forge-channel.json"
        ok, errs, _ = v280.verify_forge_channel_metadata(
            ch_path.read_text(encoding="utf-8"),
            expected_tag="linux-v2.8.0",
            expected_version="2.8.0",
        )
        self.assertTrue(ok, f"Expected valid Linux forge channel signature, got {errs}")

    def test_canonical_url_pinning_rejects_untrusted_urls(self) -> None:
        good = "https://github.com/owendavidgoode/clonedivers/releases/download/v2.8.0/Clonedivers.exe"
        self.assertTrue(v280.is_pinned_clonedivers_release_url(good))
        bad_urls = [
            "http://github.com/owendavidgoode/clonedivers/releases/download/v2.8.0/Clonedivers.exe",
            "https://hf-mod.com/releases/download/v2.8.0/Clonedivers.exe",
            "https://github.com/evil/clonedivers/releases/download/v2.8.0/Clonedivers.exe",
            "https://github.com/owendavidgoode/clonedivers/releases/download/v2.8.0/Clonedivers.exe?raw=1",
            "https://github.com/owendavidgoode/clonedivers/releases/download/v2.8.0/Clonedivers.exe#frag",
            "https://github.com/owendavidgoode/clonedivers/releases/download/..%2fv2.8.0/Clonedivers.exe",
            "https://github.com/owendavidgoode/clonedivers/releases/download/v2.8.0/sub/Clonedivers.exe",
            "https://github.com/owendavidgoode/clonedivers/releases/download/v2.8.0/Clonedivers|exe",
        ]
        for u in bad_urls:
            self.assertFalse(v280.is_pinned_clonedivers_release_url(u), f"Should reject {u}")
            with self.assertRaises(ValueError):
                v280.build_canonical_release_payload("forge", "2.8.0", u, 100, "a" * 64)


class CdeltaAndSha256SumsTests(unittest.TestCase):
    def test_cdelta1_header_validation(self) -> None:
        b_sha = "11" * 32
        t_sha = "22" * 32
        hdr = _build_cdelta1_header(156400, 173744, b_sha, t_sha, op_count=19)
        parsed = v280.parse_and_verify_cdelta1_header(
            hdr,
            expected_base_size=156400,
            expected_base_sha256=b_sha,
            expected_target_size=173744,
            expected_target_sha256=t_sha,
        )
        self.assertEqual(parsed["opCount"], 19)
        self.assertEqual(parsed["codec"], 1)

        with self.assertRaisesRegex(ValueError, "magic"):
            v280.parse_and_verify_cdelta1_header(_build_cdelta1_header(10, 20, b_sha, t_sha, magic=b"CDELTA2\x00"))
        with self.assertRaisesRegex(ValueError, "codec"):
            v280.parse_and_verify_cdelta1_header(_build_cdelta1_header(10, 20, b_sha, t_sha, codec=2))
        with self.assertRaisesRegex(ValueError, "flags"):
            v280.parse_and_verify_cdelta1_header(_build_cdelta1_header(10, 20, b_sha, t_sha, flags=b"\x01\x00\x00"))
        with self.assertRaisesRegex(ValueError, "baseSize"):
            v280.parse_and_verify_cdelta1_header(hdr, expected_base_size=999)
        with self.assertRaisesRegex(ValueError, "targetSha256"):
            v280.parse_and_verify_cdelta1_header(hdr, expected_target_sha256="ff" * 32)

    def test_parse_sha256sums_handles_bom_crlf_and_rejects_duplicates(self) -> None:
        h1 = "a" * 64
        h2 = "b" * 64
        txt = f"\ufeff{h1}  Clonedivers.exe\r\n{h2} *Clonedivers-windows-2.8.0.zip\r\n"
        rows = v280.parse_sha256sums(txt)
        self.assertEqual(rows, {"Clonedivers.exe": h1, "Clonedivers-windows-2.8.0.zip": h2})

        with self.assertRaises(ValueError):
            v280.parse_sha256sums(f"{h1}  foo.bin\n{h2}  ./foo.bin\n")
        with self.assertRaises(ValueError):
            v280.parse_sha256sums("not-a-valid-line\n")

    def test_duplicate_json_keys_rejected_and_feed_comparison(self) -> None:
        with self.assertRaises(ValueError):
            v280.parse_json_strict('{"a": 1, "a": 2}')

        spki_b64, sig_b64 = _pure_python_ecdsa_sign_for_test(
            priv_d=123456789,
            message=v280.build_canonical_release_payload(
                "forge",
                "2.8.0",
                v280.PINNED_WIN_APP["url"],
                v280.PINNED_WIN_APP["size"],
                v280.PINNED_WIN_APP["sha256"],
            ).encode("utf-8"),
            nonce_k=987654321,
        )
        base_doc = (
            '{\n'
            '  "format": 2,\n'
            '  "pack": {\n'
            '    "version": "2026.09.12-r8",\n'
            '    "files": [\n'
            '      {"name": "a.patch_0", "url": "https://github.com/owendavidgoode/clonedivers/releases/download/t/a", "size": 10}\n'
            '    ]\n'
            '  },\n'
            '  "app": {\n'
            '    "channel": "forge",\n'
            '    "version": "2.7.0",\n'
            '    "url": "https://github.com/owendavidgoode/clonedivers/releases/download/v2.7.0/Clonedivers.exe",\n'
            '    "size": 100,\n'
            '    "sha256": "' + ("0" * 64) + '"\n'
            '  }\n'
            '}\n'
        )
        new_app = dict(v280.PINNED_WIN_APP, signature=sig_b64)
        s, e = v280.app_span(base_doc)
        surgical = (base_doc[:s] + json.dumps(new_app, indent=2).replace("\n", "\n  ") + base_doc[e:]).encode("utf-8")
        res = v280.compare_feed_against_baseline(base_doc.encode("utf-8"), surgical, "manifest.json", spki_b64=spki_b64)
        self.assertEqual(res["errors"], [])
        self.assertTrue(res["jsonNonAppEqual"])
        self.assertTrue(res["rawOutsideAppBytesUnchanged"])

        reformatted = json.dumps(json.loads(surgical.decode("utf-8")), indent=4).encode("utf-8")
        res_reformatted = v280.compare_feed_against_baseline(
            base_doc.encode("utf-8"), reformatted, "manifest.json", spki_b64=spki_b64
        )
        self.assertEqual(res_reformatted["errors"], [])
        self.assertTrue(res_reformatted["jsonNonAppEqual"])
        self.assertFalse(res_reformatted["rawOutsideAppBytesUnchanged"])


class StreamAndPostPublishTests(unittest.TestCase):
    def test_anonymous_streaming_omits_auth_header_and_retries_transient_502(self) -> None:
        payload = b"Clonedivers-stream-test-" * 4096
        expected_sha = hashlib.sha256(payload).hexdigest()
        seen_headers: list[dict[str, str]] = []
        calls = {"n": 0}

        def fake_opener(req: Any, timeout: float = 30.0) -> FakeHttpResponse:
            calls["n"] += 1
            seen_headers.append(dict(req.header_items()))
            if calls["n"] == 1:
                raise urllib.error.HTTPError(req.full_url, 502, "Bad Gateway", hdrs=None, fp=None)  # type: ignore[arg-type]
            return FakeHttpResponse(payload, status=200)

        with mock.patch.dict(os.environ, {"GITHUB_TOKEN": "ghp_secret_should_never_leak"}, clear=False):
            with mock.patch("time.sleep"):
                res = v280.stream_verify_https_url(
                    url="https://github.com/owendavidgoode/clonedivers/releases/download/v2.8.0/test.bin",
                    expected_bytes=len(payload),
                    expected_sha256=expected_sha,
                    context="unit:test.bin",
                    opener=fake_opener,
                )
        self.assertTrue(res["ok"])
        self.assertEqual(res["attempts"], 2)
        for hdr_map in seen_headers:
            lowered = {k.lower(): v for k, v in hdr_map.items()}
            self.assertNotIn("authorization", lowered)

    def test_stream_rejects_hf_mod_and_hash_mismatch(self) -> None:
        r_hf = v280.stream_verify_https_url(
            "https://cdn.hf-mod.com/mod.zip", 10, "a" * 64, "hf-check"
        )
        self.assertFalse(r_hf["ok"])
        self.assertIn("hf-mod.com", r_hf["error"])

        r_bad = v280.stream_verify_https_url(
            "https://github.com/owendavidgoode/clonedivers/releases/download/v2.8.0/x.bin",
            5,
            "f" * 64,
            "mismatch-check",
            opener=lambda req, timeout=30.0: FakeHttpResponse(b"12345"),
        )
        self.assertFalse(r_bad["ok"])
        self.assertIn("SHA-256 mismatch", r_bad["error"])

    def _build_mock_post_publish_universe(
        self,
        win_draft: bool = False,
        tamper_linux_deb: bool = False,
        cdn_stale_polls: int = 0,
    ) -> tuple[Any, dict[tuple[str, str], bytes]]:
        """Create deterministic miniature payloads for all 7 release assets and 3 signed feeds."""
        # Use miniature synthetic binaries and patch PINNED constants in the test context.
        win_exe = b"MZ-win-exe-2.8.0"
        win_zip = b"PK\x03\x04-win-zip-2.8.0"
        win_exe_sha = hashlib.sha256(win_exe).hexdigest()
        win_zip_sha = hashlib.sha256(win_zip).hexdigest()
        win_sums = f"{win_exe_sha}  Clonedivers.exe\n{win_zip_sha}  Clonedivers-windows-2.8.0.zip\n".encode("utf-8")
        win_sums_sha = hashlib.sha256(win_sums).hexdigest()

        lin_tar = b"\x1f\x8b-linux-tar-2.8.0"
        lin_deb = b"!<arch>\n-linux-deb-2.8.0"
        lin_tar_sha = hashlib.sha256(lin_tar).hexdigest()
        lin_deb_sha = hashlib.sha256(lin_deb).hexdigest()

        priv_d = 0x55AA55AA55AA55AA55AA55AA55AA55AA55AA55AA55AA55AA55AA55AA55AA55AA
        win_url = "https://github.com/owendavidgoode/clonedivers/releases/download/v2.8.0/Clonedivers.exe"
        lin_url = "https://github.com/owendavidgoode/clonedivers/releases/download/linux-v2.8.0/Clonedivers-linux-x64.tar.gz"

        spki_b64, win_sig = _pure_python_ecdsa_sign_for_test(
            priv_d,
            v280.build_canonical_release_payload("forge", "2.8.0", win_url, len(win_exe), win_exe_sha).encode("utf-8"),
            nonce_k=0x1111222233334444555566667777888899990000AAAABBBBCCCCDDDDEEEEFFFF,
        )
        _, lin_sig = _pure_python_ecdsa_sign_for_test(
            priv_d,
            v280.build_canonical_release_payload("forge", "2.8.0", lin_url, len(lin_tar), lin_tar_sha).encode("utf-8"),
            nonce_k=0x222233334444555566667777888899990000AAAABBBBCCCCDDDDEEEEFFFF1111,
        )

        channel_json = (
            json.dumps(
                {
                    "format": 1,
                    "channel": "forge",
                    "architecture": "x64",
                    "gameBuild": "25480438",
                    "versions": {"windows": "2.8.0", "linux": "2.8.0", "bridge": "2.8.0"},
                    "url": lin_url,
                    "size": len(lin_tar),
                    "sha256": lin_tar_sha,
                    "signature": lin_sig,
                },
                separators=(",", ":"),
            )
            + "\n"
        ).encode("utf-8")
        channel_sha = hashlib.sha256(channel_json).hexdigest()

        lin_sums = (
            f"{lin_tar_sha}  Clonedivers-linux-x64.tar.gz\n"
            f"{lin_deb_sha}  Clonedivers-linux-x64.deb\n"
            f"{channel_sha}  clonedivers-forge-channel.json\n"
        ).encode("utf-8")
        lin_sums_sha = hashlib.sha256(lin_sums).hexdigest()

        pinned_assets = {
            "v2.8.0": [
                {"name": "Clonedivers.exe", "size": len(win_exe), "sha256": win_exe_sha, "kind": "win-exe"},
                {"name": "Clonedivers-windows-2.8.0.zip", "size": len(win_zip), "sha256": win_zip_sha, "kind": "win-zip"},
                {
                    "name": "SHA256SUMS",
                    "size": len(win_sums),
                    "sha256": win_sums_sha,
                    "kind": "sha256sums",
                    "expectedRows": {"Clonedivers.exe": win_exe_sha, "Clonedivers-windows-2.8.0.zip": win_zip_sha},
                },
            ],
            "linux-v2.8.0": [
                {"name": "Clonedivers-linux-x64.tar.gz", "size": len(lin_tar), "sha256": lin_tar_sha, "kind": "linux-tar"},
                {"name": "Clonedivers-linux-x64.deb", "size": len(lin_deb), "sha256": lin_deb_sha, "kind": "linux-deb"},
                {
                    "name": "clonedivers-forge-channel.json",
                    "size": len(channel_json),
                    "sha256": channel_sha,
                    "kind": "forge-channel",
                },
                {
                    "name": "SHA256SUMS",
                    "size": len(lin_sums),
                    "sha256": lin_sums_sha,
                    "kind": "sha256sums",
                    "expectedRows": {
                        "Clonedivers-linux-x64.tar.gz": lin_tar_sha,
                        "Clonedivers-linux-x64.deb": lin_deb_sha,
                        "clonedivers-forge-channel.json": channel_sha,
                    },
                },
            ],
        }
        pinned_win_app = {
            "channel": "forge",
            "version": "2.8.0",
            "url": win_url,
            "size": len(win_exe),
            "sha256": win_exe_sha,
        }
        pinned_lin_tar = {
            "channel": "forge",
            "version": "2.8.0",
            "architecture": "x64",
            "tag": "linux-v2.8.0",
            "url": lin_url,
            "size": len(lin_tar),
            "sha256": lin_tar_sha,
        }

        blobs = {
            ("v2.8.0", "Clonedivers.exe"): win_exe,
            ("v2.8.0", "Clonedivers-windows-2.8.0.zip"): win_zip,
            ("v2.8.0", "SHA256SUMS"): win_sums,
            ("linux-v2.8.0", "Clonedivers-linux-x64.tar.gz"): lin_tar,
            ("linux-v2.8.0", "Clonedivers-linux-x64.deb"): (lin_deb + b"X") if tamper_linux_deb else lin_deb,
            ("linux-v2.8.0", "clonedivers-forge-channel.json"): channel_json,
            ("linux-v2.8.0", "SHA256SUMS"): lin_sums,
        }

        feeds_280: dict[str, bytes] = {}
        feeds_270: dict[str, bytes] = {}
        for fname in v280.FEEDS:
            fmt = 2 if fname == "manifest.json" else 3
            pack_block = {
                "version": "2026.11.01-r25",
                "files": [
                    {
                        "name": "shard.patch_0",
                        "url": "https://github.com/owendavidgoode/clonedivers/releases/download/p/s",
                        "size": 12,
                    }
                ],
            }
            feeds_280[fname] = json.dumps(
                {"format": fmt, "pack": pack_block, "app": dict(pinned_win_app, signature=win_sig)}, indent=2
            ).encode("utf-8")
            feeds_270[fname] = json.dumps(
                {
                    "format": fmt,
                    "pack": pack_block,
                    "app": dict(pinned_win_app, version="2.7.0", url=win_url.replace("v2.8.0", "v2.7.0")),
                },
                indent=2,
            ).encode("utf-8")

        raw_polls: dict[str, int] = {f: 0 for f in v280.FEEDS}

        def opener(req: Any, timeout: float = 30.0) -> FakeHttpResponse:
            u = req.full_url
            if u.endswith("/releases/tags/v2.8.0"):
                payload = {
                    "tag_name": "v2.8.0",
                    "draft": win_draft,
                    "prerelease": False,
                    "assets": [
                        {"name": a["name"], "size": a["size"], "digest": f"sha256:{a['sha256']}"}
                        for a in pinned_assets["v2.8.0"]
                    ],
                }
                return FakeHttpResponse(json.dumps(payload).encode("utf-8"))
            if u.endswith("/releases/tags/linux-v2.8.0"):
                payload = {
                    "tag_name": "linux-v2.8.0",
                    "draft": False,
                    "prerelease": True,
                    "assets": [
                        {"name": a["name"], "size": a["size"], "digest": f"sha256:{a['sha256']}"}
                        for a in pinned_assets["linux-v2.8.0"]
                    ],
                }
                return FakeHttpResponse(json.dumps(payload).encode("utf-8"))
            for (tag, name), data in blobs.items():
                if u == f"https://github.com/owendavidgoode/clonedivers/releases/download/{tag}/{name}":
                    return FakeHttpResponse(data)
            for fname in v280.FEEDS:
                if u == f"https://api.github.com/repos/owendavidgoode/clonedivers/contents/{fname}?ref=main":
                    return FakeHttpResponse(feeds_280[fname])
                if u.startswith(f"https://raw.githubusercontent.com/owendavidgoode/clonedivers/main/{fname}?t="):
                    raw_polls[fname] += 1
                    if raw_polls[fname] <= cdn_stale_polls:
                        return FakeHttpResponse(feeds_270[fname])
                    return FakeHttpResponse(feeds_280[fname])
            raise AssertionError(f"Unexpected URL in fake opener: {u}")

        ctx = (
            spki_b64,
            pinned_assets,
            pinned_win_app,
            pinned_lin_tar,
            feeds_270,
            opener,
        )
        return ctx, blobs

    def test_post_publish_live_happy_path_and_cdn_warmup_poll(self) -> None:
        (spki_b64, pinned_assets, pinned_win_app, pinned_lin_tar, feeds_270, opener), _ = (
            self._build_mock_post_publish_universe(cdn_stale_polls=1)
        )
        with tempfile.TemporaryDirectory() as tmp:
            wt = Path(tmp)
            for fname, data in feeds_270.items():
                (wt / fname).write_bytes(data)

            with (
                mock.patch.object(v280, "PRODUCTION_PUBLIC_KEY_SPKI_B64", spki_b64),
                mock.patch.object(v280, "PINNED_RELEASE_ASSETS", pinned_assets),
                mock.patch.object(v280, "PINNED_WIN_APP", pinned_win_app),
                mock.patch.object(v280, "PINNED_LINUX_TAR", pinned_lin_tar),
                mock.patch.object(v280.compare_feed_against_baseline, "__defaults__", (pinned_win_app, spki_b64)),
                mock.patch.object(
                    v280.verify_forge_channel_metadata,
                    "__defaults__",
                    ("linux-v2.8.0", "2.8.0", "x64", pinned_lin_tar["size"], pinned_lin_tar["sha256"], spki_b64),
                ),
                mock.patch("time.sleep"),
            ):
                report = v280.verify_post_publish_live(wt_root=wt, cdn_wait_seconds=6.0, opener=opener)

        self.assertTrue(report["passed"], f"Expected post-publish pass, got failures: {report['failures']}")
        self.assertEqual(report["publicReleaseAssetsVerified"], 7)
        self.assertEqual(report["signedFeedsVerified"], 3)

    def test_post_publish_catches_draft_release_and_tampered_binary(self) -> None:
        (spki_b64, pinned_assets, pinned_win_app, pinned_lin_tar, feeds_270, opener), _ = (
            self._build_mock_post_publish_universe(win_draft=True, tamper_linux_deb=True)
        )
        with (
            mock.patch.object(v280, "PRODUCTION_PUBLIC_KEY_SPKI_B64", spki_b64),
            mock.patch.object(v280, "PINNED_RELEASE_ASSETS", pinned_assets),
            mock.patch.object(v280, "PINNED_WIN_APP", pinned_win_app),
            mock.patch.object(v280, "PINNED_LINUX_TAR", pinned_lin_tar),
            mock.patch.object(v280.compare_feed_against_baseline, "__defaults__", (pinned_win_app, spki_b64)),
            mock.patch.object(
                v280.verify_forge_channel_metadata,
                "__defaults__",
                ("linux-v2.8.0", "2.8.0", "x64", pinned_lin_tar["size"], pinned_lin_tar["sha256"], spki_b64),
            ),
        ):
            report = v280.verify_post_publish_live(wt_root=None, cdn_wait_seconds=0.0, opener=opener)

        self.assertFalse(report["passed"])
        joined = "\n".join(report["failures"])
        self.assertIn("v2.8.0` is still a draft", joined)
        self.assertIn("Clonedivers-linux-x64.deb", joined)


class PrePublishReceiptAndDryRunTests(unittest.TestCase):
    def test_pre_publish_audit_receipt_and_cli_dry_run(self) -> None:
        receipt_candidates = [
            THIS_DIR / "pre_publish_audit.json",
            Path(r"C:\Users\goode\Clonedivers-QA\v29-prep\release-readback\pre_publish_audit.json"),
        ]
        receipt_path = next((p for p in receipt_candidates if p.is_file()), None)
        if receipt_path is None:
            self.skipTest("Optional local v2.8.0 pre_publish_audit.json receipt not present")
        receipt = v280.parse_json_strict(receipt_path.read_text(encoding="utf-8"))
        self.assertTrue(receipt["passed"])

        backing = receipt["publishedBackingAudit"]
        self.assertTrue(backing["anonymousFullStream"])
        self.assertEqual(backing["totalAssetsExpected"], 48)
        self.assertEqual(backing["totalAssetsVerified"], 48)
        self.assertEqual(backing["cdelta1HeadersVerified"], 17)
        # Archived v2.8.0 pre_publish_audit.json fixture schema:
        self.assertEqual(backing["gameplayCatalogR33"]["verifiedCount"], 19)
        self.assertEqual(backing["gameplayCatalogR33"]["hfModUrlCount"], 0)
        self.assertEqual(backing["clonesPackR55"]["verifiedCount"], 12)
        self.assertEqual(backing["clonesPackR55"]["totalBytes"], 31855160)
        self.assertEqual(backing["clonesPackR55"]["cdeltaCount"], 6)
        self.assertEqual(backing["clonesPackR55"]["hfModUrlCount"], 0)
        self.assertEqual(backing["empirePackR74"]["verifiedCount"], 17)
        self.assertEqual(backing["empirePackR74"]["totalBytes"], 42668897)
        self.assertEqual(backing["empirePackR74"]["cdeltaCount"], 11)
        self.assertEqual(backing["empirePackR74"]["hfModUrlCount"], 0)

        staged = receipt["stagedCiAndFeedsAudit"]
        self.assertTrue(staged["passed"])
        self.assertTrue(staged["feedsV280"]["allEcdsaSignaturesValid"])
        self.assertTrue(staged["feedsV280"]["allJsonNonAppPreserved"])
        self.assertTrue(staged["linuxCi"]["forgeChannelSignatureValid"])

        wt_v28 = Path(r"C:\Users\goode\Clonedivers-QA\v26\wt-v28")
        if v280.V280_STAGING_CI.exists() and v280.V280_STAGING_FEEDS.exists() and wt_v28.exists():
            rc = v280.main(["--version", "2.8.0", "--wt-root", str(wt_v28), "--dry-run"])
            self.assertEqual(rc, 0)


class Version290AndSignReleaseTests(unittest.TestCase):
    def test_v290_default_parameterization_and_post_publish_verification(self) -> None:
        self.assertEqual(v280.DEFAULT_VERSION, "2.9.0")
        self.assertEqual(v280.EXPECTED_VERSION, "2.9.0")
        self.assertEqual(v280.infer_previous_version("2.9.0"), "2.8.0")
        prof = v280.build_version_profile("2.9.0")
        self.assertEqual(prof["winTag"], "v2.9.0")
        self.assertEqual(prof["linuxTag"], "linux-v2.9.0")
        self.assertEqual(
            [a["name"] for a in prof["releaseAssets"]["v2.9.0"]],
            ["Clonedivers.exe", "Clonedivers-windows-2.9.0.zip", "SHA256SUMS"],
        )

        # Build synthetic v2.9.0 release universe without pre-pinned hashes in Python source
        win_exe = b"MZ-win-exe-2.9.0"
        win_zip = b"PK\x03\x04-win-zip-2.9.0"
        win_exe_sha = hashlib.sha256(win_exe).hexdigest()
        win_zip_sha = hashlib.sha256(win_zip).hexdigest()
        win_sums = f"{win_exe_sha}  Clonedivers.exe\n{win_zip_sha}  Clonedivers-windows-2.9.0.zip\n".encode("utf-8")
        win_sums_sha = hashlib.sha256(win_sums).hexdigest()

        lin_tar = b"\x1f\x8b-linux-tar-2.9.0"
        lin_deb = b"!<arch>\n-linux-deb-2.9.0"
        lin_tar_sha = hashlib.sha256(lin_tar).hexdigest()
        lin_deb_sha = hashlib.sha256(lin_deb).hexdigest()

        priv_d = 0x33AA55AA55AA55AA55AA55AA55AA55AA55AA55AA55AA55AA55AA55AA55AA55BB
        win_url = "https://github.com/owendavidgoode/clonedivers/releases/download/v2.9.0/Clonedivers.exe"
        lin_url = "https://github.com/owendavidgoode/clonedivers/releases/download/linux-v2.9.0/Clonedivers-linux-x64.tar.gz"
        spki_b64, win_sig = _pure_python_ecdsa_sign_for_test(
            priv_d,
            v280.build_canonical_release_payload("forge", "2.9.0", win_url, len(win_exe), win_exe_sha).encode("utf-8"),
            nonce_k=0x1234567890ABCDEF1234567890ABCDEF1234567890ABCDEF1234567890ABCDEF,
        )
        _, lin_sig = _pure_python_ecdsa_sign_for_test(
            priv_d,
            v280.build_canonical_release_payload("forge", "2.9.0", lin_url, len(lin_tar), lin_tar_sha).encode("utf-8"),
            nonce_k=0xFEDCBA0987654321FEDCBA0987654321FEDCBA0987654321FEDCBA0987654321,
        )
        channel_json = (
            json.dumps(
                {
                    "format": 1,
                    "channel": "forge",
                    "architecture": "x64",
                    "gameBuild": "25480438",
                    "versions": {"windows": "2.9.0", "linux": "2.9.0", "bridge": "2.9.0"},
                    "url": lin_url,
                    "size": len(lin_tar),
                    "sha256": lin_tar_sha,
                    "signature": lin_sig,
                },
                separators=(",", ":"),
            )
            + "\n"
        ).encode("utf-8")
        channel_sha = hashlib.sha256(channel_json).hexdigest()
        lin_sums = (
            f"{lin_tar_sha}  Clonedivers-linux-x64.tar.gz\n"
            f"{lin_deb_sha}  Clonedivers-linux-x64.deb\n"
            f"{channel_sha}  clonedivers-forge-channel.json\n"
        ).encode("utf-8")
        lin_sums_sha = hashlib.sha256(lin_sums).hexdigest()

        blobs = {
            ("v2.9.0", "Clonedivers.exe"): win_exe,
            ("v2.9.0", "Clonedivers-windows-2.9.0.zip"): win_zip,
            ("v2.9.0", "SHA256SUMS"): win_sums,
            ("linux-v2.9.0", "Clonedivers-linux-x64.tar.gz"): lin_tar,
            ("linux-v2.9.0", "Clonedivers-linux-x64.deb"): lin_deb,
            ("linux-v2.9.0", "clonedivers-forge-channel.json"): channel_json,
            ("linux-v2.9.0", "SHA256SUMS"): lin_sums,
        }
        feeds_290: dict[str, bytes] = {}
        feeds_280: dict[str, bytes] = {}
        for fname in v280.FEEDS:
            fmt = 2 if fname == "manifest.json" else 3
            pack_block = {"version": "2026.11.01-r25", "files": []}
            app_290 = {
                "channel": "forge",
                "version": "2.9.0",
                "url": win_url,
                "size": len(win_exe),
                "sha256": win_exe_sha,
                "signature": win_sig,
            }
            feeds_290[fname] = json.dumps({"format": fmt, "pack": pack_block, "app": app_290}, indent=2).encode("utf-8")
            feeds_280[fname] = json.dumps(
                {"format": fmt, "pack": pack_block, "app": dict(app_290, version="2.8.0")}, indent=2
            ).encode("utf-8")

        def opener_290(req: Any, timeout: float = 30.0) -> FakeHttpResponse:
            u = req.full_url
            if u.endswith("/releases/tags/v2.9.0"):
                return FakeHttpResponse(
                    json.dumps(
                        {
                            "tag_name": "v2.9.0",
                            "draft": False,
                            "prerelease": False,
                            "assets": [
                                {"name": "Clonedivers.exe", "size": len(win_exe), "digest": f"sha256:{win_exe_sha}"},
                                {"name": "Clonedivers-windows-2.9.0.zip", "size": len(win_zip), "digest": f"sha256:{win_zip_sha}"},
                                {"name": "SHA256SUMS", "size": len(win_sums), "digest": f"sha256:{win_sums_sha}"},
                            ],
                        }
                    ).encode("utf-8")
                )
            if u.endswith("/releases/tags/linux-v2.9.0"):
                return FakeHttpResponse(
                    json.dumps(
                        {
                            "tag_name": "linux-v2.9.0",
                            "draft": False,
                            "prerelease": True,
                            "assets": [
                                {"name": "Clonedivers-linux-x64.tar.gz", "size": len(lin_tar), "digest": f"sha256:{lin_tar_sha}"},
                                {"name": "Clonedivers-linux-x64.deb", "size": len(lin_deb), "digest": f"sha256:{lin_deb_sha}"},
                                {"name": "clonedivers-forge-channel.json", "size": len(channel_json), "digest": f"sha256:{channel_sha}"},
                                {"name": "SHA256SUMS", "size": len(lin_sums), "digest": f"sha256:{lin_sums_sha}"},
                            ],
                        }
                    ).encode("utf-8")
                )
            for (tag, name), data in blobs.items():
                if u == f"https://github.com/owendavidgoode/clonedivers/releases/download/{tag}/{name}":
                    return FakeHttpResponse(data)
            for fname in v280.FEEDS:
                if u == f"https://api.github.com/repos/owendavidgoode/clonedivers/contents/{fname}?ref=main":
                    return FakeHttpResponse(feeds_290[fname])
                if u.startswith(f"https://raw.githubusercontent.com/owendavidgoode/clonedivers/main/{fname}?t="):
                    return FakeHttpResponse(feeds_290[fname])
            raise AssertionError(f"Unexpected URL in v2.9.0 fake opener: {u}")

        with tempfile.TemporaryDirectory() as tmp:
            wt = Path(tmp)
            for fname, data in feeds_280.items():
                (wt / fname).write_bytes(data)
            with mock.patch.object(v280, "PRODUCTION_PUBLIC_KEY_SPKI_B64", spki_b64):
                rep = v280.verify_post_publish_live(wt_root=wt, cdn_wait_seconds=0.0, opener=opener_290, version="2.9.0")
        self.assertTrue(rep["passed"], f"Expected v2.9.0 post-publish pass, got {rep['failures']}")
        self.assertEqual(rep["version"], "2.9.0")
        self.assertEqual(rep["publicReleaseAssetsVerified"], 7)
        self.assertEqual(rep["signedFeedsVerified"], 3)

        # Verify live audit_published_backing_urls emits strictly generalized v2.9.0 report keys (no legacy R33/R55/R74 keys):
        zip_buf = io.BytesIO()
        with zipfile.ZipFile(zip_buf, "w", zipfile.ZIP_DEFLATED) as zf:
            zf.writestr("hellforge-mod.json", '{"id":"test"}')
        zip_payload = zip_buf.getvalue()
        zip_sha = hashlib.sha256(zip_payload).hexdigest()
        shard_payload = b"PACK-SHARD-V290"
        shard_sha = hashlib.sha256(shard_payload).hexdigest()

        with tempfile.TemporaryDirectory() as tmp_backing:
            b_wt = Path(tmp_backing)
            res_dir = b_wt / "Clonedivers" / "Resources"
            res_dir.mkdir(parents=True)
            gp_arts = [
                {
                    "Id": f"mod.{idx}",
                    "Bytes": len(zip_payload),
                    "Sha256": zip_sha,
                    "Url": f"https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-27-r34/m{idx}.zip",
                }
                for idx in range(19)
            ]
            (res_dir / "forge-gameplay-build25480438-r34.json").write_text(
                json.dumps({"Id": "build25480438-r34", "GameBuild": "25480438", "Artifacts": gp_arts}),
                encoding="utf-8",
            )
            for pack_file, pack_ver in (("hellforge-clones-r56.json", "2026.12.27-r56"), ("hellforge-empire-r75.json", "2026.12.27-r75")):
                tag = f"pack-{pack_ver}-files"
                (res_dir / pack_file).write_text(
                    json.dumps(
                        {
                            "format": 3,
                            "pack": {
                                "version": pack_ver,
                                "files": [
                                    {
                                        "name": "a.patch_0",
                                        "size": len(shard_payload),
                                        "sha256": shard_sha,
                                        "url": f"https://github.com/owendavidgoode/clonedivers/releases/download/{tag}/a.patch_0",
                                    }
                                ],
                            },
                        }
                    ),
                    encoding="utf-8",
                )

            def backing_opener(req: Any, timeout: float = 30.0) -> FakeHttpResponse:
                u = req.full_url
                for pack_ver in ("2026.12.27-r56", "2026.12.27-r75"):
                    tag = f"pack-{pack_ver}-files"
                    if u.endswith(f"/releases/tags/{tag}"):
                        return FakeHttpResponse(
                            json.dumps(
                                {
                                    "tag_name": tag,
                                    "draft": False,
                                    "assets": [{"name": "a.patch_0", "size": len(shard_payload), "digest": f"sha256:{shard_sha}"}],
                                }
                            ).encode("utf-8")
                        )
                    if u == f"https://github.com/owendavidgoode/clonedivers/releases/download/{tag}/a.patch_0":
                        return FakeHttpResponse(shard_payload)
                if "/releases/download/forge-mods-2026-12-27-r34/" in u:
                    return FakeHttpResponse(zip_payload)
                raise AssertionError(f"Unexpected backing URL: {u}")

            live_backing = v280.audit_published_backing_urls(wt_root=b_wt, workers=2, opener=backing_opener, version="2.9.0")

        self.assertTrue(live_backing["passed"], f"Expected backing audit pass, got {live_backing['failures']}")
        self.assertEqual(live_backing["gameplayCatalog"]["verifiedCount"], 19)
        self.assertEqual(live_backing["clonesPack"]["verifiedCount"], 1)
        self.assertEqual(live_backing["empirePack"]["verifiedCount"], 1)
        self.assertNotIn("gameplayCatalogR33", live_backing)
        self.assertNotIn("clonesPackR55", live_backing)
        self.assertNotIn("empirePackR74", live_backing)

    @unittest.skipUnless(sys.platform == "win32", "Windows PowerShell sign-release.ps1 test")
    def test_sign_release_ps1_preserves_100pct_of_raw_non_app_bytes(self) -> None:
        script = THIS_DIR / "sign-release.ps1"
        self.assertTrue(script.is_file(), f"Missing {script}")

        d_int = 0x1A2B3C4D5E6F77889900AABBCCDDEEFF112233445566778899AABBCCDDEEFF01
        d_bytes = d_int.to_bytes(32, "big")
        pub_pt = v280._p256_mul(d_int, v280.P256_G)
        assert pub_pt is not None
        xy_bytes = pub_pt[0].to_bytes(32, "big") + pub_pt[1].to_bytes(32, "big")
        spki_b64 = base64.b64encode(v280.P256_SPKI_PREFIX + xy_bytes).decode("ascii")

        ec_priv = (
            bytes.fromhex("30770201010420")
            + d_bytes
            + bytes.fromhex("a00a06082a8648ce3d030107a14403420004")
            + xy_bytes
        )
        seq_body = bytes.fromhex("020100301306072a8648ce3d020106082a8648ce3d030107") + bytes([0x04, len(ec_priv)]) + ec_priv
        pkcs8_der = bytes([0x30, 0x81, len(seq_body)]) + seq_body
        pem = "-----BEGIN PRIVATE KEY-----\n" + base64.b64encode(pkcs8_der).decode("ascii") + "\n-----END PRIVATE KEY-----\n"

        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            key_path = tdir / "test-p256.pem"
            key_path.write_text(pem, encoding="utf-8")

            crlf_doc = (
                '{\r\n'
                '  "format": 3,\r\n'
                '  "pack": {\r\n'
                '    "notes": "Built by tools\\\\optimize-pack.ps1 with \\"quotes\\" and {app: 1}",\r\n'
                '    "files": [\r\n'
                '      {\r\n'
                '        "name": "9ba626afa44a3aa3.patch_0",\r\n'
                '        "size":   12345\r\n'
                '      }\r\n'
                '    ]\r\n'
                '  },\r\n'
                '  "app": {\r\n'
                '    "channel": "forge",\r\n'
                '    "version": "2.9.0",\r\n'
                '    "url": "https://github.com/owendavidgoode/clonedivers/releases/download/v2.9.0/Clonedivers.exe",\r\n'
                '    "size": 77000111,\r\n'
                '    "sha256": "' + ("ab" * 32) + '"\r\n'
                '  }\r\n'
                '}\r\n'
            ).encode("utf-8")
            lf_resign_doc = (
                '{\n'
                '  "format": 2,\n'
                '  "app": {\n'
                '    "channel": "forge",\n'
                '    "version": "2.9.0",\n'
                '    "url": "https://github.com/owendavidgoode/clonedivers/releases/download/v2.9.0/Clonedivers.exe",\n'
                '    "size": 77000111,\n'
                '    "sha256": "' + ("cd" * 32) + '",\n'
                '    "signature": "stale-old-signature"\n'
                '  },\n'
                '  "pack": { "trailingSpaces":   true }\n'
                '}\n'
            ).encode("utf-8")

            p1 = tdir / "manifest-v3.json"
            p2 = tdir / "manifest.json"
            p1.write_bytes(crlf_doc)
            p2.write_bytes(lf_resign_doc)

            subprocess.run(
                [
                    "powershell.exe",
                    "-NoProfile",
                    "-ExecutionPolicy",
                    "Bypass",
                    "-Command",
                    f"& '{script}' -Action Sign -KeyPath '{key_path}' -AllowExternalTestKey -ManifestPath @('{p1}','{p2}')",
                ],
                check=True,
                capture_output=True,
                text=True,
            )
            subprocess.run(
                [
                    "powershell.exe",
                    "-NoProfile",
                    "-ExecutionPolicy",
                    "Bypass",
                    "-Command",
                    f"& '{script}' -Action Verify -PublicKeySpkiBase64 '{spki_b64}' -ManifestPath @('{p1}','{p2}')",
                ],
                check=True,
                capture_output=True,
                text=True,
            )

            for path_i, orig_b, exp_sha in ((p1, crlf_doc, "ab" * 32), (p2, lf_resign_doc, "cd" * 32)):
                signed_b = path_i.read_bytes()
                comp = v280.compare_feed_against_baseline(
                    orig_b,
                    signed_b,
                    path_i.name,
                    expected_app={
                        "channel": "forge",
                        "version": "2.9.0",
                        "url": "https://github.com/owendavidgoode/clonedivers/releases/download/v2.9.0/Clonedivers.exe",
                        "size": 77000111,
                        "sha256": exp_sha,
                    },
                    spki_b64=spki_b64,
                )
                self.assertEqual(comp["errors"], [])
                self.assertTrue(comp["ecdsaSignatureValid"])
                self.assertTrue(comp["jsonNonAppEqual"])
                self.assertTrue(comp["rawOutsideAppBytesUnchanged"])


if __name__ == "__main__":
    unittest.main()
