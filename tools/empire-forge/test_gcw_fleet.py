"""Unit and archive-readback verification for Empire Galactic Civil War skybox battle fleet."""
from __future__ import annotations

import shutil
import unittest
from pathlib import Path
from uuid import uuid4

import gcw_fleet
import r70_assets as A
from r70_assets import MAT, P, TEX, UNIT, V, u
import r70_finish as finish
import r70_fleet as fleet
import verify_candidate as VC


class GcwFleetTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        if not (A.FORGE / "clones/verification/native-index-25480438.json").is_file() or not A.STAGE.is_dir():
            raise unittest.SkipTest("Build 25480438 native index / r72 stage not mounted")
        cls.native = A.Native()
        cls.base_1074 = V.archive(A.STAGE / "full" / gcw_fleet.PACK_1074)

    def test_compile_lua_addon_produces_valid_shared_loader_entry(self) -> None:
        key, gen, src_sha = gcw_fleet.compile_lua_addon()
        self.assertEqual(key, (0x9283799D76D06123, 0xA14E8DFA2CD117E2))
        main, stream, gpu = gen.parts()
        self.assertGreater(len(main), 1024)
        self.assertEqual(stream, b"")
        self.assertEqual(gpu, b"")
        self.assertEqual(len(src_sha), 64)

    def test_gcw_skybox_resources_closure_and_vista_residency(self) -> None:
        pack = A.r69()
        kits = A.selectors(pack)
        changes, report = fleet.gcw_skybox_resources(self.native, self.base_1074, kits=kits)
        # 9 UNIT + 13 MAT + 18 TEX (6 vista styles x 3 maps) + 8 PACKAGE + 1 LUA_ADDON = 49 resources
        self.assertEqual(len(changes), 49)
        self.assertEqual(len(report["vistaPackagesExtended"]), 8)
        self.assertIn("d7c2e611770fa32f", report["vistaPackagesExtended"])
        self.assertEqual(set(report["units"]), {
            "arquitens", "mc80", "nebulon", "cr90",
            "tie_ln", "xwing", "bolt_green", "bolt_red", "hull_flash",
        })

        # Verify every extended VISTA package includes all 9 GCW UNITs, VISTA ISD, FTL ISD, and all MAT/TEX deps
        expected_units = {
            (UNIT, fleet.VISTA),
            (UNIT, fleet.FTL),
            *((UNIT, int(uinfo["idHex"], 16)) for uinfo in report["units"].values()),
        }
        for pkg_hex in report["vistaPackagesExtended"]:
            pkg_raw, pkg_s, pkg_g = changes[(int(pkg_hex, 16), fleet.PACKAGE)].parts()
            self.assertEqual((pkg_s, pkg_g), (b"", b""))
            entries = list(gcw_fleet.struct.iter_unpack("<QQ", pkg_raw[16:]))
            self.assertEqual(u(pkg_raw, 8), len(entries))
            self.assertEqual(entries, sorted(set(entries)))
            self.assertTrue(expected_units.issubset(set(entries)))

    def test_repackage_empire_gcw_fleet_round_trip_and_determinism(self) -> None:
        out_dir = Path("D:/v255-staging") / f"test-gcw-fleet-{uuid4().hex[:8]}"
        try:
            first = gcw_fleet.repackage_empire_gcw_fleet(out_dir)
            self.assertEqual(first["updatedManifestRows"], 15)
            self.assertEqual(set(first["profiles"]), set(finish.PROFILES))

            # Independent readback on full & potato256 shards
            for profile in ("full", "potato256"):
                main_path = out_dir / profile / gcw_fleet.PACK_1074
                arch = V.archive(main_path)
                self.assertEqual(len(arch), 87 + 41)  # 87 original (incl 8 packages) + 40 GCW + 1 Lua
                self.assertIn(gcw_fleet.LUA_ADDON_KEY, arch)
                scan = VC.geometry_provider_scan(
                    {k: v for k, v in arch.items() if k[0] in {
                        0xA6E55E5B6B12AA51, 0x4C82726F875B9786, 0x2067C43D7BDD4E29,
                        0xB5B7B1E6FBDD3401, 0x35A7202C9BE00EC8, 0xF3186BFFD461A874,
                        0x1F6BA1253DF23DB4, 0x07E40FD5CCB24748, 0xE455B055AD9DCF33,
                    }},
                    self.native.index,
                )
                self.assertEqual(scan["unitsScanned"], 9)
                self.assertEqual(scan["findings"], [])

            # Repeat rebuild into same structure must produce byte-identical manifest and shard hashes
            second = gcw_fleet.repackage_empire_gcw_fleet(out_dir)
            self.assertEqual(first["outputManifestSha256"], second["outputManifestSha256"])
            self.assertEqual(first["profiles"], second["profiles"])
        finally:
            shutil.rmtree(out_dir, ignore_errors=True)


if __name__ == "__main__":
    unittest.main()
