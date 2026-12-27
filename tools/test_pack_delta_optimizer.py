#!/usr/bin/env python3
"""
Unit & Integration Tests for Clonedivers v2.9.0 pack_delta_optimizer.py.

Verifies:
  1. Exact Format-3 C#-parity selection across all 5 texture profiles, 9 enemy
     option presets, and 3 modes (135 selections) on hellforge-clones-r55.json
     and hellforge-empire-r74.json.
  2. Exact cold-install vs sequential & direct skip-upgrade download bytes across
     r48..r55 and r66..r74, including active CDELTA1 delta reductions and the
     r48/r49 -> r55 patch_35 missing skip-delta anomaly.
  3. Duplicate SHA-256 catalog row identification, cross-catalog Clones <-> Empire
     reuse quantification, and deterministic FileSafety / pinned URL invariants.
  4. Stingray 0xF0000011 archive directory parsing, global cross-option safety
     (preserving conditionally live resources when optional enemy packs are toggled
     off), OP_COPY-driven CDELTA1 shard compaction, byte-for-byte SHA-256
     reconstruction, effective runtime resource equivalence, and tamper rejection.
"""

from __future__ import annotations

import contextlib
import hashlib
import io
import json
from pathlib import Path
import re
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
THIS_DIR = Path(__file__).resolve().parent
if str(THIS_DIR) not in sys.path:
    sys.path.insert(0, str(THIS_DIR))

import pack_delta_optimizer as opt


class PackDeltaOptimizerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.wt_root = opt.DEFAULT_WT_ROOT
        cls.res_dir = cls.wt_root / "Clonedivers" / "Resources"
        cls.report = opt.run_full_audit(wt_root=cls.wt_root, blob_roots=None, clones_max_rev=55, empire_max_rev=74)

    def test_catalog_hashes_and_revision_discovery(self) -> None:
        clones = self.report["clones"]
        empire = self.report["empire"]
        self.assertEqual(clones["latestVersion"], "2026.12.26-r55")
        self.assertEqual(
            clones["latestManifestSha256"],
            "6af30e225a91b7393cd966f14fa3b8085e0c6dcc8c4550d0a2a86a2f97b45fe2",
        )
        self.assertEqual(clones["revisionsAnalyzed"], [48, 49, 50, 51, 52, 54, 55])
        self.assertEqual(clones["unpublishedInternalRevisions"], [53])

        self.assertEqual(empire["latestVersion"], "2026.12.26-r74")
        self.assertEqual(
            empire["latestManifestSha256"],
            "45e96737b27284f7d7bcd18f3eed344fa65abbe0a0b9f19ec15b0e5ca5a7a7ce",
        )
        self.assertEqual(empire["revisionsAnalyzed"], [66, 67, 68, 69, 70, 72, 73, 74])
        self.assertEqual(empire["unpublishedInternalRevisions"], [71])

    def test_all_135_selections_validate_deterministically(self) -> None:
        c55 = opt.load_catalog(self.res_dir / "hellforge-clones-r55.json")
        e74 = opt.load_catalog(self.res_dir / "hellforge-empire-r74.json")

        checked = 0
        for cat, modes in ((c55, ("clonedivers", "commandos")), (e74, ("empire",))):
            for mode in modes:
                for prof in opt.TEXTURE_PROFILES:
                    for _, eopts in opt.ENEMY_PRESETS:
                        files = opt.select_effective_files(cat.pack, mode, prof, eopts)
                        self.assertGreater(len(files), 100)
                        # Verify gap-free 0..K-1 patch slot numbering after EffectiveFiles
                        slots = sorted({opt.parse_patch_name(f["name"])[1] for f in files})
                        self.assertEqual(slots, list(range(len(slots))))
                        checked += 1
        self.assertEqual(checked, 135)

    def test_exact_cold_install_bytes_across_profiles_and_enemy_options(self) -> None:
        c_cold = self.report["clones"]["matrices"]["coldInstall"]
        e_cold = self.report["empire"]["matrices"]["coldInstall"]

        # Clones r55 default preset across all 5 texture profiles
        self.assertEqual(c_cold["clonedivers"]["full"]["mixed-droids+mixed-covenant"]["downloadBytes"], 12_580_649_316)
        self.assertEqual(c_cold["clonedivers"]["lighter"]["mixed-droids+mixed-covenant"]["downloadBytes"], 12_829_039_928)
        self.assertEqual(c_cold["clonedivers"]["reduced1024"]["mixed-droids+mixed-covenant"]["downloadBytes"], 7_796_892_912)
        self.assertEqual(c_cold["clonedivers"]["reduced512"]["mixed-droids+mixed-covenant"]["downloadBytes"], 7_024_343_248)
        self.assertEqual(c_cold["clonedivers"]["potato256"]["mixed-droids+mixed-covenant"]["downloadBytes"], 5_072_275_604)

        # Commandos voice swap delta (-109,204,616 B vs clonedivers on full)
        self.assertEqual(c_cold["commandos"]["full"]["mixed-droids+mixed-covenant"]["downloadBytes"], 12_471_444_700)

        # Empire r74 default & extreme enemy presets across all 5 texture profiles
        self.assertEqual(e_cold["empire"]["full"]["mixed-droids+mixed-covenant"]["downloadBytes"], 21_928_776_980)
        self.assertEqual(e_cold["empire"]["lighter"]["mixed-droids+mixed-covenant"]["downloadBytes"], 22_491_152_180)
        self.assertEqual(e_cold["empire"]["reduced1024"]["mixed-droids+mixed-covenant"]["downloadBytes"], 13_897_705_308)
        self.assertEqual(e_cold["empire"]["reduced512"]["mixed-droids+mixed-covenant"]["downloadBytes"], 12_193_404_316)
        self.assertEqual(e_cold["empire"]["potato256"]["mixed-droids+mixed-covenant"]["downloadBytes"], 10_445_624_880)
        self.assertEqual(e_cold["empire"]["full"]["full-droids+full-covenant"]["downloadBytes"], 22_751_738_685)
        self.assertEqual(e_cold["empire"]["full"]["no-droids+no-covenant"]["downloadBytes"], 19_374_206_099)

    def test_exact_upgrade_bytes_and_cdelta1_savings(self) -> None:
        c_upg = self.report["clones"]["matrices"]["upgrades"]["clonedivers"]
        e_upg = self.report["empire"]["matrices"]["upgrades"]["empire"]

        # Clones r54 -> r55 active CDELTA1 savings (27,365,794 B raw -> 3,731,947 B delta on full)
        r54_to_55 = c_upg["sequentialSteps"][-1]["defaultEnemyPreset"]["full"]
        self.assertEqual(r54_to_55["rawDownloadBytes"], 27_365_794)
        self.assertEqual(r54_to_55["effectiveDownloadBytes"], 3_731_947)
        self.assertEqual(r54_to_55["deltaSavedBytes"], 23_633_847)

        # Clones r48 -> r55 missing patch_35 skip-delta anomaly (-2,670 B churn)
        c_cum = c_upg["cumulativeSequentialVsDirectFromFirst"]["full"]
        self.assertEqual(c_cum["sequentialCumulativeEffectiveBytes"], 1_367_594_349)
        self.assertEqual(c_cum["directSkipEffectiveBytes"], 1_367_597_019)
        self.assertEqual(c_cum["intermediateChurnBytes"], -2_670)

        # Empire r72 -> r74 multi-base CDELTA1 savings (191,634,834 B raw -> 13,154,760 B on full)
        # (3,775,038 B patch_1053 + 23,536 B patch_1074 from r72 + 9,356,186 B patch_1074.gpu_resources from r72)
        r72_to_74 = next(d for d in e_upg["directToLatest"] if d["fromRevision"] == 72)["defaultEnemyPreset"]["full"]
        self.assertEqual(r72_to_74["rawDownloadBytes"], 191_634_834)
        self.assertEqual(r72_to_74["effectiveDownloadBytes"], 13_154_760)
        self.assertEqual(r72_to_74["deltaSavedBytes"], 178_480_074)

        # Empire r73 -> r74 delta (29,470,162 B raw -> 3,789,966 B on full)
        r73_to_74 = e_upg["sequentialSteps"][-1]["defaultEnemyPreset"]["full"]
        self.assertEqual(r73_to_74["rawDownloadBytes"], 29_470_162)
        self.assertEqual(r73_to_74["effectiveDownloadBytes"], 3_789_966)

        # Empire r70 -> r74 uncompacted / missing skip-delta cliff (4,911,140,591 B on full)
        r70_to_74 = next(d for d in e_upg["directToLatest"] if d["fromRevision"] == 70)["defaultEnemyPreset"]["full"]
        self.assertEqual(r70_to_74["effectiveDownloadBytes"], 4_911_140_591)

    def test_duplicates_and_cross_catalog_reuse(self) -> None:
        cm = self.report["clones"]["manifestChains"]
        em = self.report["empire"]["manifestChains"]
        cr = self.report["crossCatalogReuse"]

        self.assertEqual(cm["duplicateDigestCount"], 5)
        self.assertEqual(cm["redundantCatalogBytes"], 60_279_936)
        self.assertEqual(cm["intraSelectionDuplicatesAcrossAllPresets"], 0)

        self.assertEqual(em["duplicateDigestCount"], 33)
        self.assertEqual(em["redundantCatalogBytes"], 2_330_302_512)
        self.assertEqual(em["intraSelectionDuplicatesAcrossAllPresets"], 0)

        self.assertEqual(cr["catalogSharedBlobCount"], 90)
        self.assertEqual(cr["catalogSharedBytes"], 12_829_555_987)
        self.assertEqual(cr["byProfileDefaultPreset"]["full"]["sharedBytes"], 2_417_373_278)

    def test_stingray_compaction_cdelta1_roundtrip_and_runtime_equivalence(self) -> None:
        """
        Proves Stingray 0xF0000011 triplet compaction + OP_COPY CDELTA1 patching:
          1. Drops superseded resources from lower patch_0 while keeping resources
             still needed when an optional enemy overlay (patch_2) is disabled!
          2. Produces tiny OP_COPY-based CDELTA1 patches (~0.2% of target shard)
             that reconstruct the compacted shard with 100% SHA-256 identity.
          3. Preserves identical effective (resource_id, resource_type) maps across
             both option=ON and option=OFF stacks.
        """
        unit_type = 0xE0A48D0BE9A7453F
        tex_type = 0xCD4238C6A0C69E32

        # Deterministic high-entropy pseudo-BC7 GPU blocks
        def blob(seed: str, blocks_64b: int) -> bytes:
            return b"".join(hashlib.sha512(f"{seed}-{i}".encode()).digest() for i in range(blocks_64b))

        k_always_live = (0x1111111111111111, tex_type)
        k_uncond_dead = (0x2222222222222222, tex_type)  # Overridden unconditionally by patch_1
        k_cond_live = (0x3333333333333333, unit_type)   # Overridden ONLY by optional patch_2 (droids=True)

        p0_res = {
            k_always_live: (blob("p0-cpu-live", 32), b"", blob("p0-gpu-live", 8192)),    # ~524 KB live
            k_uncond_dead: (blob("p0-cpu-dead", 32), b"", blob("p0-gpu-dead", 16384)),   # ~1.05 MB dead!
            k_cond_live:   (blob("p0-cpu-cond", 48), b"", blob("p0-gpu-cond", 2048)),    # ~131 KB conditional!
        }
        p1_core_override = {
            k_uncond_dead: (blob("p1-cpu-new", 32), b"", blob("p1-gpu-new", 8192)),
        }
        p2_optional_droids = {
            k_cond_live: (blob("p2-cpu-droid", 48), b"", blob("p2-gpu-droid", 2048)),
        }

        t0 = opt.build_stingray_triplet_bytes(p0_res)
        t1 = opt.build_stingray_triplet_bytes(p1_core_override)
        t2 = opt.build_stingray_triplet_bytes(p2_optional_droids)

        # Global safety rule: k_always_live and k_cond_live must remain in t0 because
        # k_cond_live wins when optional patch_2 (droids) is OFF; only k_uncond_dead is stripped!
        comp = opt.compact_stingray_triplet(t0, live_keys={k_always_live, k_cond_live})
        self.assertEqual(comp.kept_resource_count, 2)
        self.assertEqual(comp.removed_resource_count, 1)
        self.assertGreater(comp.cold_bytes_saved, 1_048_576)
        # Upgrading player downloads < 2 KB of CDELTA1 OP_COPY instructions instead of ~655 KB compacted shard!
        self.assertLess(comp.upgrade_cdelta_bytes, 2048)

        # Verify CDELTA1 reconstruction matches compacted SHA-256 byte-for-byte
        for lane in (0, 2):
            patch = comp.cdelta_patches[lane]
            self.assertIsNotNone(patch)
            reconstructed = opt.apply_cdelta1_bytes(t0[lane], patch)
            self.assertEqual(hashlib.sha256(reconstructed).hexdigest(), comp.compacted_sha256[lane])
            self.assertEqual(reconstructed, comp.compacted_bytes[lane])

        # Verify effective runtime resource equivalence for BOTH droids=ON and droids=OFF!
        self.assertEqual(
            opt.effective_resource_digest_map([t0, t1, t2]),
            opt.effective_resource_digest_map([comp.compacted_bytes, t1, t2]),
        )
        self.assertEqual(
            opt.effective_resource_digest_map([t0, t1]),
            opt.effective_resource_digest_map([comp.compacted_bytes, t1]),
        )

    def test_cdelta1_tamper_and_corruption_rejection(self) -> None:
        base = b"".join(hashlib.sha256(f"base-{i}".encode()).digest() for i in range(4096))
        target = base[:65536] + b"STAR-WARS-DELTA-INSERT" * 32 + base[66000:]
        patch = opt.encode_cdelta1(base, target)
        self.assertEqual(opt.apply_cdelta1_bytes(base, patch), target)

        cases = [
            ("bad magic", b"NOTDELTA" + patch[8:], base),
            ("bad codec", patch[:8] + b"\x09" + patch[9:], base),
            ("non-zero flags", patch[:9] + b"\x00\x01\x00" + patch[12:], base),
            ("wrong base bytes", patch, b"X" + base[1:]),
            ("tampered target sha", patch[:64] + (b"\xaa" * 32) + patch[96:], base),
            ("trailing compressed byte", patch + b"\x00", base),
        ]
        for label, bad_patch, bad_base in cases:
            with self.subTest(case=label):
                with self.assertRaises(ValueError):
                    opt.apply_cdelta1_bytes(bad_base, bad_patch)

    def test_stingray_compaction_handles_slimmed_zero_length_stale_companion_offset(self) -> None:
        """Slimmed texture profiles can carry stale non-zero gpu_offset on 0-byte GPU rows; compaction must succeed."""
        import struct

        pkg_type = 0xAD9C6D9ED1E5E77A
        tex_type = 0xCD4238C6A0C69E32
        k_live_pkg = (0x1111222233334444, pkg_type)
        k_dead_tex = (0x5555666677778888, tex_type)
        t_raw = opt.build_stingray_triplet_bytes(
            {
                k_live_pkg: (b"PACKAGE-PAYLOAD-16B!", b"", b""),
                k_dead_tex: (b"DEAD-TEX-HEAD-16", b"", b"G" * 4096),
            }
        )
        # Mutate k_live_pkg row's gpu_offset (lane 2, sz2 == 0) to exceed len(gpu_b), mirroring slimmed patch_39
        main_mut = bytearray(t_raw[0])
        _, nt, nf = struct.unpack_from("<III", main_mut, 0)
        dir_off = 72 + 32 * nt
        for i in range(nf):
            row_off = dir_off + 80 * i
            row = list(opt.STINGRAY_ROW_STRUCT.unpack_from(main_mut, row_off))
            if (row[0], row[1]) == k_live_pkg:
                self.assertEqual(row[9], 0)
                row[4] = 999_999_999  # stale offset > len(gpu_b), valid because sz2 == 0
                opt.STINGRAY_ROW_STRUCT.pack_into(main_mut, row_off, *row)
        mut_triplet = (bytes(main_mut), t_raw[1], t_raw[2])
        comp = opt.compact_stingray_triplet(mut_triplet, live_keys={k_live_pkg})
        self.assertEqual(comp.kept_resource_count, 1)
        self.assertEqual(comp.removed_resource_count, 1)
        self.assertEqual(comp.compacted_sizes[2], 0)
        self.assertEqual(
            opt.effective_resource_digest_map([comp.compacted_bytes])[k_live_pkg],
            opt.effective_resource_digest_map([mut_triplet])[k_live_pkg],
        )

    def test_cli_json_and_markdown_export(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            j_out = tmp_path / "audit.json"
            m_out = tmp_path / "audit.md"
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                rc = opt.main(
                    [
                        "--wt-root",
                        str(self.wt_root),
                        "--clones-max-rev",
                        "55",
                        "--empire-max-rev",
                        "74",
                        "--json-out",
                        str(j_out),
                        "--markdown-out",
                        str(m_out),
                    ]
                )
            self.assertEqual(rc, 0)
            parsed = json.loads(j_out.read_text(encoding="utf-8"))
            self.assertEqual(parsed["empire"]["latestVersion"], "2026.12.26-r74")
            md = m_out.read_text(encoding="utf-8")
            self.assertIn("21.929 GB (21,928,776,980 B)", md)

    def test_v290_compacted_r56_and_r75_manifests_when_present(self) -> None:
        r56_path = self.res_dir / "hellforge-clones-r56.json"
        r75_path = self.res_dir / "hellforge-empire-r75.json"
        if not (r56_path.is_file() and r75_path.is_file()):
            self.skipTest("v2.9.0 r56/r75 manifests not yet built")
        rep29 = opt.run_full_audit(wt_root=self.wt_root, blob_roots=None)
        self.assertEqual(rep29["clones"]["latestVersion"], "2026.12.27-r56")
        self.assertEqual(rep29["empire"]["latestVersion"], "2026.12.27-r75")
        self.assertEqual(rep29["clones"]["manifestChains"]["intraSelectionDuplicatesAcrossAllPresets"], 0)
        self.assertEqual(rep29["empire"]["manifestChains"]["intraSelectionDuplicatesAcrossAllPresets"], 0)
        # Cold-install savings vs r55/r74: Clones saves >500 MB and Empire saves >3.0 GB on full/lighter
        c55_full = self.report["clones"]["matrices"]["coldInstall"]["clonedivers"]["full"]["mixed-droids+mixed-covenant"]["downloadBytes"]
        c56_full = rep29["clones"]["matrices"]["coldInstall"]["clonedivers"]["full"]["mixed-droids+mixed-covenant"]["downloadBytes"]
        e74_full = self.report["empire"]["matrices"]["coldInstall"]["empire"]["full"]["mixed-droids+mixed-covenant"]["downloadBytes"]
        e75_full = rep29["empire"]["matrices"]["coldInstall"]["empire"]["full"]["mixed-droids+mixed-covenant"]["downloadBytes"]
        self.assertGreater(c55_full - c56_full, 500_000_000)
        self.assertGreater(e74_full - e75_full, 3_000_000_000)
        # 2.8.0 -> 2.9.0 upgrade via CDELTA1 is < 5 MB total across the entire selection (< 100 KB per shard)
        r55_to_56 = rep29["clones"]["matrices"]["upgrades"]["clonedivers"]["sequentialSteps"][-1]["defaultEnemyPreset"]["full"]
        r74_to_75 = rep29["empire"]["matrices"]["upgrades"]["empire"]["sequentialSteps"][-1]["defaultEnemyPreset"]["full"]
        self.assertEqual(r55_to_56["fullDownloadFiles"], 0)
        self.assertEqual(r74_to_75["fullDownloadFiles"], 0)
        self.assertLess(r55_to_56["effectiveDownloadBytes"], 5_000_000)
        self.assertLess(r74_to_75["effectiveDownloadBytes"], 5_000_000)

    @unittest.skipUnless(
        Path(r"D:\v255-staging\unified-blob-pool").is_dir(),
        "Optional local read-only Stingray blob pool not present",
    )
    def test_live_stingray_overlay_compaction_on_local_blob_pool(self) -> None:
        existing_roots = [p for p in opt.DEFAULT_SAFE_BLOB_ROOTS if p.is_dir()]
        live = opt.run_full_audit(wt_root=self.wt_root, blob_roots=existing_roots, clones_max_rev=55, empire_max_rev=74)
        cs = live["clones"]["stingrayOverlayCompaction"]
        es = live["empire"]["stingrayOverlayCompaction"]
        self.assertTrue(cs["available"])
        self.assertTrue(es["available"])
        # Clones r55: 561,927,830 B unconditionally dead on full (preserving 2,404 B no-droids resource)
        self.assertEqual(cs["byProfile"]["full"]["defaultPresetSupersededBytes"], 561_930_234)
        self.assertEqual(cs["byProfile"]["full"]["unconditionallySupersededBytes"], 561_927_830)
        # Empire r74: 3,159,261,435 B unconditionally dead on full, including 3 100%-dead slots (298,106,160 B)
        self.assertEqual(es["byProfile"]["full"]["unconditionallySupersededBytes"], 3_159_261_435)
        self.assertEqual(es["byProfile"]["lighter"]["unconditionallySupersededBytes"], 3_161_708_299)
        self.assertEqual(es["byProfile"]["potato256"]["unconditionallySupersededBytes"], 2_742_227_757)
        dead_slots = [s["slot"] for s in es["byProfile"]["full"]["unconditionallyDeadSlots"]]
        self.assertEqual(dead_slots, [1057, 1061, 1063])
        self.assertEqual(es["byProfile"]["full"]["unconditionallyDeadSlotFileBytes"], 298_106_160)

    def test_v29_opportunities_doc_seams_match_wt_v28(self) -> None:
        candidates = [
            THIS_DIR / "V29-OPPORTUNITIES.md",
            Path(r"C:\Users\goode\Clonedivers-QA\v29-prep\next-wave\V29-OPPORTUNITIES.md"),
        ]
        doc_path = next((p for p in candidates if p.is_file()), None)
        if doc_path is None:
            self.skipTest("Optional external V29-OPPORTUNITIES.md planning document not present")
        text = doc_path.read_text(encoding="utf-8")

        referenced_files = [
            "Clonedivers/HellForgePack.cs",
            "Clonedivers/PackArtifactEngine.cs",
            "Clonedivers/PackCore.cs",
            "Clonedivers/HellForgeClient.cs",
            "Clonedivers.Linux/LinuxForgePlayer.cs",
            "Clonedivers/SquadFingerprint.cs",
            "Clonedivers/SquadReportClient.cs",
            "Clonedivers/Ui/WindowsForgeHost.cs",
            "Clonedivers.Linux/LinuxForgeHost.cs",
            "Clonedivers/Ui/ForgeShellWindow.cs",
            "Clonedivers/HostMutatorConfig.cs",
            "Clonedivers/PerformanceTierAdvisor.cs",
            "Clonedivers/ProcessMemorySampler.cs",
            "Clonedivers/CrashTriage.cs",
            "forge-mods/shared/clonedivers_host_options.h",
            "forge-mods/chaos-invasions/src/clonedivers_host_options.h",
            "forge-mods/chaos-invasions/src/tactical_radio.h",
            "forge-mods/titanfall-walker-hud/src/titanfall_hud_options.h",
            "forge-mods/titanfall-walker-hud/src/titanfall_walker_hud.c",
            "forge-mods/dedicated-melee-slot/picker/src/melee_picker.lua",
            "telemetry/src/schema.ts",
            "telemetry/src/index.ts",
            "telemetry/src/ui.ts",
            "tools/build-pack-deltas.py",
        ]
        for rel in referenced_files:
            self.assertIn(rel, text)
            full = self.wt_root / rel
            self.assertTrue(full.is_file(), f"Referenced seam {rel} missing in wt-v28")

        for m in re.finditer(r"`((?:Clonedivers|forge-mods|telemetry)[^`]+\.(?:cs|c|h|lua|ts))`[^.\n]*?lines `(\d+)[–-](\d+)`", text):
            rel_file, start_s, end_s = m.group(1), int(m.group(2)), int(m.group(3))
            target = self.wt_root / rel_file
            if target.is_file():
                line_count = len(target.read_text(encoding="utf-8", errors="replace").splitlines())
                self.assertGreaterEqual(start_s, 1)
                self.assertLessEqual(end_s, line_count, f"{rel_file} has {line_count} lines, cited up to {end_s}")


if __name__ == "__main__":
    unittest.main()
