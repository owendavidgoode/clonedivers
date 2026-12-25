"""End-to-end offline packaging, readback, and launcher-contract tests for LEGO Star Wars Arcade."""
from __future__ import annotations

import shutil
import unittest
from pathlib import Path
from uuid import uuid4

import package_lego_arcade as pkg


class PackageLegoArcadeTests(unittest.TestCase):
    def test_end_to_end_lego_arcade_overlay_zip_readback_and_determinism(self) -> None:
        native_data = Path("D:/HellForge/game/data")
        index_path = Path("D:/ClaudeWork/empire-forge/native-index-25480438.json")
        if not native_data.is_dir() or not index_path.is_file():
            self.skipTest("Native Build 25480438 data/index not mounted")

        out1 = Path("D:/v255-staging") / f"test-lego-arcade-1-{uuid4().hex[:8]}"
        out2 = Path("D:/v255-staging") / f"test-lego-arcade-2-{uuid4().hex[:8]}"
        try:
            first = pkg.build_and_verify_lego_arcade_pack(out1)
            second = pkg.build_and_verify_lego_arcade_pack(out2)

            # Launcher Customize -> LEGO Star Wars Arcade contract checks
            manifest = first["overlayZip"]["manifest"]
            self.assertEqual(manifest["id"], "clonedivers.lego-arcade-stud-blaster")
            self.assertIn("LEGO Star Wars Arcade", manifest["name"])
            self.assertFalse(manifest["name"].startswith(("Clonedivers", "EmpireDivers")))
            self.assertFalse(manifest["gameplay"])
            self.assertEqual(manifest["coop"], "per-player")
            self.assertEqual(manifest["game"], "25480438")

            # Binary/rig/LUT/LOD readback & disjointness checks
            zb = first["zipReadback"]
            self.assertTrue(zb["unitSafe"])
            self.assertTrue(zb["prefixPreserved"])
            self.assertLess(zb["muzzleErrorM"], 1e-6)
            self.assertGreaterEqual(zb["protectedPinsChecked"], 200)
            self.assertEqual(zb["negativeControlsRejected"], 5)

            # Opt-in pack manifest checks (180 standard unchanged + 180 opt-in LEGO Arcade = 360)
            mc = first["optInManifestCandidate"]
            self.assertEqual(mc["optInOption"], "lego-arcade")
            self.assertEqual(mc["bindings"], [{"slot": 1087, "option": "lego-arcade"}])
            self.assertEqual(mc["selection"]["combinationsChecked"], 360)
            self.assertTrue(mc["selection"]["standardSelectionsUnchanged"])

            # Byte-for-byte deterministic overlay ZIP & opt-in manifest across independent builds
            self.assertEqual(first["overlayZip"]["zipSha256"], second["overlayZip"]["zipSha256"])
            self.assertEqual(first["overlayZip"]["zipSize"], second["overlayZip"]["zipSize"])
            self.assertEqual(mc["candidateSha256"], second["optInManifestCandidate"]["candidateSha256"])
        finally:
            shutil.rmtree(out1, ignore_errors=True)
            shutil.rmtree(out2, ignore_errors=True)


if __name__ == "__main__":
    unittest.main()
