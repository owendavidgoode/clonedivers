"""Test disjoint candidate payloads, independently of visual acceptance."""
import hashlib
import unittest
from unittest.mock import patch
import audit_pack_audio_content as content


class ShellPins(unittest.TestCase):
    def test_disjoint_winners(self):
        with patch.object(content.V, "sha256_bytes", side_effect=lambda v: v):
            for rev, assets in content.SHELL_PINS.items():
                gold = {(0xBF6C75E150316E2A, content.MATERIAL):
                        "3fe757c9e0534c67feac15be2ea3c8ca9bc41a7a3c2ee95726c0dae973706818"}
                raw = content.EWEB_ASSETS | content.RELAY_R60 | gold | assets
                self.assertTrue(content.check_effects(raw, True, "test-" + rev))
                for k in raw:
                    with self.assertRaises(ValueError):
                        content.check_effects(raw | {k: "altered"}, True, "test-" + rev)
                for other in ("r60", "r61", "r62", "r63", "r64"):
                    if other != rev:
                        with self.assertRaises(ValueError):
                            content.check_effects(raw, True, "test-" + other)
                for wrong in (raw | content.RELAY_R61, raw | content.SHELL_PINS["r62"] | content.SHELL_PINS["r63"]):
                    with self.assertRaises(ValueError):
                        content.check_effects(wrong, True, "test-" + rev)
                with self.assertRaises(ValueError):
                    content.check_effects(assets, False, "test-r31")

    def test_r65_tier_specific_payloads(self):
        name = content.SHELL_ARCHIVE
        assets = content.EWEB_ASSETS | content.RELAY_R60 | {
            (0xBF6C75E150316E2A, content.MATERIAL):
                "3fe757c9e0534c67feac15be2ea3c8ca9bc41a7a3c2ee95726c0dae973706818"}
        cases = (("full", "lighter", "reduced1024"), ("reduced512", "potato256"))
        with patch.object(content.V, "sha256_bytes", side_effect=lambda v: v):
            for tiers, pins, main in (
                    (cases[0], content.SHELL_PINS["r63"], content.SHELL_MAIN["r63"]),
                    (cases[1], content.R65_LOW_PINS, content.R65_LOW_MAIN)):
                files = {name + suffix: dict(size=n, sha256=h) for suffix, (n, h) in (
                    ("", main), (".stream", (0, hashlib.sha256(b"").hexdigest())),
                    (".gpu_resources", content.SHELL_GPU))}
                owners = {k: (None, name) for k in pins}
                for tier in (*cases[0], *cases[1], "unknown", None):
                    if tier in tiers:
                        content.shell_selection(files, owners, "r65", tier)
                        self.assertTrue(content.check_effects(assets | pins, True, "test-r65", tier))
                        for k in pins:
                            with self.assertRaises(ValueError):
                                content.check_effects(assets | pins | {k: "changed"}, True, "test-r65", tier)
                    else:
                        with self.assertRaises(ValueError):
                            content.shell_selection(files, owners, "r65", tier)
                        with self.assertRaises(ValueError):
                            content.check_effects(assets | pins, True, "test-r65", tier)
                    with self.assertRaises(ValueError):
                        content.check_effects(pins, False, "test-r44", tier)

    def test_r66_tier_specific_payloads(self):
        name = content.SHELL_ARCHIVE
        assets = content.EWEB_ASSETS | content.RELAY_R60 | {
            (0xBF6C75E150316E2A, content.MATERIAL):
                "3fe757c9e0534c67feac15be2ea3c8ca9bc41a7a3c2ee95726c0dae973706818"}
        cases = (("full", "lighter", "reduced1024", "reduced512"), ("potato256",))
        with patch.object(content.V, "sha256_bytes", side_effect=lambda v: v):
            for tiers, pins, main in (
                    (cases[0], content.SHELL_PINS["r63"], content.SHELL_MAIN["r63"]),
                    (cases[1], content.R65_LOW_PINS, content.R65_LOW_MAIN)):
                files = {name + suffix: dict(size=n, sha256=h) for suffix, (n, h) in (
                    ("", main), (".stream", (0, hashlib.sha256(b"").hexdigest())),
                    (".gpu_resources", content.SHELL_GPU))}
                owners = {k: (None, name) for k in pins}
                for rev in ("r66", "r67", "r68", "r69", "r70", "r71", "r72"):
                    for tier in (*cases[0], *cases[1], "unknown", None):
                        if tier in tiers:
                            content.shell_selection(files, owners, rev, tier)
                            self.assertTrue(content.check_effects(assets | pins, True, "test-" + rev, tier))
                        else:
                            with self.assertRaises(ValueError):
                                content.shell_selection(files, owners, rev, tier)
                            with self.assertRaises(ValueError):
                                content.check_effects(assets | pins, True, "test-" + rev, tier)

    def test_r64_preserves_r60_effects(self):
        with patch.object(content.V, "sha256_bytes", side_effect=lambda v: v):
            raw = content.EWEB_ASSETS | content.RELAY_R60
            version = "2026.12.12-r64"
            self.assertTrue(content.check_effects(raw, True, version))
            for k in raw:
                with self.assertRaises(ValueError):
                    content.check_effects(raw | {k: "altered"}, True, version)
                with self.assertRaises(ValueError):
                    content.check_effects({key: v for key, v in raw.items() if key != k}, True, version)
            with self.assertRaises(ValueError):
                content.check_effects(raw | content.RELAY_R61, True, version)
            with self.assertRaises(ValueError):
                content.check_effects(raw, True, "test-r65")

    def test_archive_and_priority(self):
        for rev in content.SHELL_PINS:
            name = content.SHELL_ARCHIVE
            files = {name + suffix: dict(size=n, sha256=h) for suffix, (n, h) in (
                ("", content.SHELL_MAIN[rev]), (".stream", (0, hashlib.sha256(b"").hexdigest())),
                (".gpu_resources", content.SHELL_GPU))}
            owners = {k: (None, name) for k in content.SHELL_PINS[rev]}
            content.shell_selection(files, owners, rev)
            for k in files:
                with self.assertRaises(ValueError):
                    content.shell_selection(files | {k: dict(size=0, sha256="changed")}, owners, rev)
            for k in owners:
                with self.assertRaises(ValueError):
                    content.shell_selection(files, owners | {k: (None, "later")}, rev)


if __name__ == "__main__":
    unittest.main()
