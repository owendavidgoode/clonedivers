from copy import deepcopy
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))

import candidate_catalog
import package_pins as package
import scope_ledger as scope
import qa_manifest as q


class Scope(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.scope = scope.baseline_scope()
        cls.flags = dict(scope.EXPECTED_FLAGS)
        cls.versions = [scope.resources(k) for k in (q.policy()["production"]["source"],
                        q.policy()["control"]["source"], scope.revision("HEAD"))]

    def test_every_changed_source_has_a_test_in_the_integrated_tree(self):
        source = q.policy()["production"]["source"]
        required = self.scope["routes"]["full"]["required"]
        changes = scope.source_delta(source, scope.revision("HEAD"), required)
        for path, test in (
            ("Clonedivers/LauncherExperience.cs", "Clonedivers.Tests/ExperienceTests.cs"),
            ("Clonedivers/HellForgeSetup.cs", "Clonedivers.Tests/ForgeSetupTests.cs"),
            ("Clonedivers.Linux/DesktopShortcut.cs", "Clonedivers.Linux.Tests/LinuxFeedbackTests.cs"),
            ("Clonedivers.Linux/LinuxForgeTerminal.cs", "Clonedivers.Linux.Tests/LinuxForgePlayerTests.cs"),
        ):
            self.assertIn(test, changes[path]["tests"])
        warbonds = changes["Clonedivers/HellForgeWarbonds.cs"]
        self.assertEqual(warbonds["rows"], ["R08", "C09"])
        self.assertIn("Clonedivers.Tests/WarbondTests.cs", warbonds["tests"])
        for report_src in ("Clonedivers/CrashTriage.cs", "Clonedivers/DiscordReportFormatter.cs",
                           "Clonedivers/SquadReportClient.cs"):
            _, report_tests = scope.describe(report_src)
            self.assertIn("Clonedivers.Tests/NoSessionTests.cs", report_tests)
        _, fmt_tests = scope.describe("Clonedivers/DiscordReportFormatter.cs")
        self.assertIn("Clonedivers.Tests/UltrakillPerfTests.cs", fmt_tests)
        _, exit_tests = scope.describe("Clonedivers/ForgeExitEvidence.cs")
        self.assertIn("Clonedivers.Tests/Milestone1CoreTests.cs", exit_tests)
        _, client_tests = scope.describe("Clonedivers/HellForgeClient.cs")
        self.assertIn("Clonedivers.Tests/AppearanceCatalogTests.cs", client_tests)
        _, pack_tests = scope.describe("Clonedivers/HellForgePack.cs")
        self.assertIn("Clonedivers.Tests/UltrakillPerfTests.cs", pack_tests)
        _, prog_tests = scope.describe("Clonedivers/Program.cs")
        self.assertIn("Clonedivers.Tests/ExperienceTests.cs", prog_tests)
        for loopback_src in ("Clonedivers/Ui/WindowsForgeHost.cs", "Clonedivers/HellForgeModels.cs",
                             "Clonedivers/SquadReportClient.cs", "Clonedivers/CrashTriage.cs",
                             "Clonedivers/DiscordRpcClient.cs"):
            _, lb_tests = scope.describe(loopback_src)
            self.assertIn("Clonedivers.Tests/LauncherLoopbackFixture.cs", lb_tests)
        _, chaos_tests = scope.describe("forge-mods/chaos-invasions/build-offline.ps1")
        self.assertIn("forge-mods/chaos-invasions/tools/verify-deterministic-package.ps1", chaos_tests)
        self.assertIn("forge-mods/chaos-invasions/tests/population_matrix.c", chaos_tests)
        self.assertIn("forge-mods/chaos-invasions/tests/carbon51_test.c", chaos_tests)
        for wwise_src in ("tools/verify-wwise-audibility.py", "tools/hd2-bank-rebase.py", "tools/test-hd2-bank-rebase.py"):
            _, wwise_tests = scope.describe(wwise_src)
            self.assertIn("tools/test-hd2-bank-rebase.py", wwise_tests)
            self.assertIn("tools/test-wwise-routes.py", wwise_tests)
            self.assertIn("tools/forge-lab/test_competing_hirc.py", wwise_tests)
        tracked_mod_tests = [
            line for line in scope.git("ls-files", "forge-mods/*/tests/*").decode("utf-8").splitlines() if line
        ]
        self.assertGreaterEqual(len(tracked_mod_tests), 100)
        for mod_test_file in tracked_mod_tests:
            folder = mod_test_file.split("/")[1]
            _, self_tests = scope.describe(mod_test_file)
            self.assertIn(mod_test_file, self_tests)
            primary_src = (
                "forge-mods/cis-fleet/src/cis_fleet.lua"
                if folder == "cis-fleet"
                else f"forge-mods/{folder}/hellforge-mod.json"
            )
            _, src_tests = scope.describe(primary_src)
            self.assertIn(mod_test_file, src_tests)

    def test_source_delta_owns_deleted_predecessor_catalogs(self) -> None:
        # Use the RC1 -> RC2 range even after a later RC replaces these successors.
        previous_rc = "46f55636ccbb8ce95ac60bbc00ef7f2845afab90"
        next_rc = "fe199adc276ff96a67388ac1276281d094361275"
        changes = scope.source_delta(previous_rc, next_rc, self.scope["routes"]["full"]["required"])
        for family, revision, successor in (("hellforge-empire", 71, 72), ("hellforge-clones", 53, 54),
                                            ("forge-gameplay-build25480438", 29, 30)):
            with self.subTest(family=family):
                prefix = f"Clonedivers/Resources/{family}-r"
                deleted = changes[f"{prefix}{revision}.json"]
                added = changes[f"{prefix}{successor}.json"]
                self.assertIsNone(deleted["new"])
                self.assertEqual(deleted["rows"], added["rows"])
                self.assertEqual(deleted["tests"], added["tests"])
                self.assertEqual(scope.describe(f"{prefix}999.json", deleted=True),
                                 scope.describe(f"{prefix}{successor}.json"))
                with self.assertRaises(ValueError):
                    scope.describe(f"{prefix}999.json")
        with self.assertRaises(ValueError):
            scope.describe("Clonedivers/Resources/forge-gameplay-build00000000-r29.json", deleted=True)

    def test_evidence_paths_include_the_tests_that_review_their_outputs(self) -> None:
        lab = "tools/forge-lab/"
        for path, owners, test in (
                ("deduplicate_qa_backups.py", "A02 A03 A07", "test_dedup_review.py"),
                ("test_dedup_review.py", "A02 A03 A07", "test_dedup_review.py"),
                ("qa_attempt.py", "A02 R01 R03 R04", "test_qa_evidence.py"),
                ("test_qa_evidence.py", "A02 R01 R03 R04", "test_mission_performance.py"),
                ("perf-capture.md", "R04 A03 Q02", "test_perf_capture.py")):
            with self.subTest(path=path):
                rows, tests = scope.describe(lab + path)
                self.assertEqual(set(rows.split()), set(owners.split()))
                self.assertIn(lab + test, tests)

    def test_companion_and_publishers_have_explicit_packaging_owners(self):
        for file in ("build-forge-companion.ps1", "test-forge-companion.ps1"):
            owners, tests = scope.describe("tools/" + file)
            self.assertEqual(set(owners.split()), {"A07", "Q03"})
            self.assertIn("tools/test-forge-companion.ps1", tests)
        for filename in ("publish-tested-assets.ps1", "test-publish-tested-assets.ps1"):
            owners, tests = scope.describe("tools/" + filename)
            self.assertEqual(set(owners.split()), {"A07", "Q03"})
            self.assertIn("tools/test-publish-tested-assets.ps1", tests)
        for filename in ("publish-app.ps1", "publish-pack.ps1", "test-publish-pack.ps1"):
            self.assertIn("tools/test-publish-pack.ps1", scope.describe("tools/" + filename)[1])
        with self.assertRaises(ValueError):
            scope.describe("tools/unknown-companion.ps1")

    def test_privacy_and_restore_owners(self):
        self.assertIn("Clonedivers.Tests/UltrakillPerfTests.cs", scope.describe("Clonedivers/UltrakillRuntimeProfile.cs")[1])
        for path in ("telemetry/src/index.ts", "telemetry/src/schema.ts", "telemetry/src/ui.ts",
                     "telemetry/migrations/0004_squad_presence.sql", "telemetry/migrations/0005_after_action_reports.sql",
                     "telemetry/migrations/0006_presence_theater_enemy.sql",
                     "telemetry/test/report-privacy.test.ts", "telemetry/test/schema.test.ts"):
            owners, tests = scope.describe(path)
            self.assertIn("R08", owners.split())
            self.assertIn("telemetry/test/report-privacy.test.ts", tests)
        with self.assertRaises(ValueError):
            scope.describe("telemetry/src/unknown.ts")

    def test_exclusions_are_complements(self):
        rows = set(self.scope["rows"])
        self.assertEqual(len(rows), 53)
        self.assertEqual(set(self.scope["promoted25"]), scope.PROMOTED_25)
        self.assertEqual(set(self.scope["held"]), scope.HELD)
        for name, expected in (("repair", 19), ("full", 48)):
            case = self.scope["routes"][name]
            self.assertEqual(len(case["required"]), expected)
            self.assertEqual(set(case["excluded"]), rows-set(case["required"]))
            self.assertFalse(set(case["required"]) & scope.HELD)
            if name == "full":
                self.assertTrue(scope.PROMOTED_25 <= set(case["required"]))
            self.assertEqual(len(case["gates"]), 57)
            self.assertEqual(set(case["issues"]), scope.ISSUES)
            self.assertTrue(all(case["issues"].values()))
        self.assertFalse(self.scope["authorizedForRelease"])

    def test_held_steps_dont_hide_supported_requests(self):
        rows = self.scope["requests"]
        self.assertIn("C07b", rows["3773"]["rows"])
        self.assertIn("C09", rows["3773"]["rows"])
        self.assertIn("W06", rows["3773"]["rows"])
        self.assertEqual(len(rows), 93)
        self.assertIn("no action", rows["12477"]["disposition"])
        self.assertEqual(self.scope["oneTimeActions"], [])
        self.assertEqual([g for g, x in self.scope["routes"]["full"]["gates"].items() if not x["selected"]], [])
        for gate_id, promoted_row in (("G35", "C04b"), ("G36", "C07b"), ("G39", "X01")):
            self.assertIn(promoted_row, self.scope["routes"]["full"]["gates"][gate_id]["selected"])

    def test_source_ownership(self):
        for bad in ("Clonedivers/NewFeature.cs", "Clonedivers/Resources/newgameplay.json",
                    "Clonedivers/Resources/hellforge-clones-r43.json", "forge-mods/cis-fleet/src/new.lua",
                    "forge-mods/beta/thing.cpp", "tools/forge-lab/plugin.dll", "../archive"):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                scope.describe(bad)
        for path in ("Clonedivers/PerformanceTierAdvisor.cs", "Clonedivers/OperationProgress.cs",
                     "Clonedivers/Ui/WindowsForgeHost.cs", "Clonedivers.Linux/LinuxForgeHost.cs"):
            owners, tests = scope.describe(path)
            self.assertIn("L02a", owners.split())
            self.assertIn("Clonedivers.Tests/LauncherRedesignTests.cs", tests)
        for leaf in ("r72_bridge.py", "r72_officer.py", "r72_proof.py"):
            self.assertIn("tools/empire-forge/test_r70.py", scope.describe(scope.FORGE + leaf)[1])
        self.assertIn("tools/test_live_v255_deep_qa.py", scope.describe("tools/live_v255_deep_qa.py")[1])
        for path in scope.CLIENT:
            owners, tests = scope.describe(path)
            self.assertTrue(owners and tests)
            self.assertTrue(all((scope.ROOT / k).is_file() for k in tests))

    def test_description_and_debrief_owners(self):
        for path in ("tools/title-fields-25480438.json", "tools/audit-localization-catalogue.py",
                     "tools/forge-lab/test_title_fields.py"):
            owners, tests = scope.describe(path)
            self.assertIn("C08", owners.split())
            self.assertIn("tools/forge-lab/test_title_fields.py", tests)
        for name in ("ordinary_return.py", "ordinary_windows.py", "ordinary_journey.py",
                     "journey_coverage.py", "test_ordinary_return.py", "ordinary-journey.md"):
            owners, tests = scope.describe("tools/forge-lab/" + name)
            self.assertEqual(set(owners.split()), {"A03", "R03", "R06"})
            self.assertIn("tools/forge-lab/test_ordinary_return.py", tests)
        with self.assertRaises(ValueError):
            scope.describe("tools/title-fields-unknown.json")

    def test_all_baselines(self):
        data = scope.changed_content(self.versions, self.flags)
        self.assertEqual([x["match"] for x in data["identities"][:2]], ["r21-baf2", "r22-269a"])
        expected = (22 - sum(v["change"] == "removed" for v in scope.MEMBERSHIP.values())
                    + sum(v["change"] == "added" for v in scope.MEMBERSHIP.values()))
        self.assertEqual(len(data["order"]), expected)
        smarter = data["membership"]["pack.f7c3abbe-902c-41a7-8183-057a6ab15768"]
        self.assertEqual(smarter["change"], "removed")
        self.assertIn("forge-mods/heavy-seaf-presence/tests/heavy_seaf_test.cpp", smarter["tests"])
        self.assertTrue(data["mods"]["clonedivers.chaos-invasions"]["fromControl"])
        self.assertTrue(data["mods"]["clonedivers.empire-atst-writer"]["fromControl"])
        self.assertTrue(data["mods"]["clonedivers.empire-atst-writer"]["fromProduction"])
        for mode, version, added, removed, digest in (
            ("commandos", "2026.12.27-r56", 466, 370, "6acb6da6beaf5b306751d1fe718638f5e3c20c154bf6a4fd95f8393ec6d40eee"),
            ("empire", "2026.12.27-r75", 782, 640, "6c6db30e40517ac43e761148bdf0fb4e0729538ac4f87057a82cf57f2c4606b6"),
        ):
            with self.subTest(mode=mode):
                pack = data["packs"][mode]
                catalog = self.versions[-1]["appearance"][mode]
                self.assertEqual(catalog["totalSize"], sum(f["size"] for f in catalog["files"]))
                self.assertEqual((pack["version"], pack["content"]), (version, digest))
                self.assertEqual(len(pack["fromControl"]), added)
                self.assertEqual(len(pack["removedSinceControl"]), removed)

    def test_r27_release_archives(self):
        current = q.read(q.RESOURCES / "forge-gameplay-build25480438-r27.json")
        previous = q.read(q.RESOURCES / "forge-gameplay-build25480438-r26.json")
        self.assertEqual(q.identity(current)["match"], "r27-a1bd")
        self.assertEqual(current["Order"], previous["Order"])
        artifacts = {a["Id"]: a for a in current["Artifacts"]}
        self.assertEqual(sum(a["Bytes"] for a in artifacts.values()), 8_407_619)
        moved = changed = 0
        r27_tag = "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-18-r27/"
        r26_tag = "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-17-r26/"
        for old in previous["Artifacts"]:
            new = artifacts[old["Id"]]
            if old["Version"] != new["Version"]:
                changed += 1
                self.assertTrue(new["Url"].startswith(r27_tag))
                self.assertNotEqual(old["Sha256"], new["Sha256"])
                self.assertNotEqual(old["ContentHash"], new["ContentHash"])
            else:
                url = old["Url"].replace(r26_tag, r27_tag)
                moved += url != old["Url"]
                self.assertEqual(new, dict(old, Url=url))
        self.assertEqual((changed, moved), (6, 7))

    def test_r28_release_archives(self):
        current = q.read(q.RESOURCES / "forge-gameplay-build25480438-r28.json")
        previous = q.read(q.RESOURCES / "forge-gameplay-build25480438-r27.json")
        self.assertEqual(q.identity(current)["match"], "r28-7233")
        self.assertEqual(current["Order"], previous["Order"])
        artifacts = {a["Id"]: a for a in current["Artifacts"]}
        self.assertEqual(sum(a["Bytes"] for a in artifacts.values()), 8_471_995)
        moved = changed = 0
        r28_tag = "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-19-r28/"
        r27_tag = "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-18-r27/"
        for old in previous["Artifacts"]:
            new = artifacts[old["Id"]]
            if old["Version"] != new["Version"]:
                changed += 1
                self.assertTrue(new["Url"].startswith(r28_tag))
                self.assertNotEqual(old["Sha256"], new["Sha256"])
                self.assertNotEqual(old["ContentHash"], new["ContentHash"])
            else:
                url = old["Url"].replace(r27_tag, r28_tag)
                moved += url != old["Url"]
                self.assertEqual(new, dict(old, Url=url))
        self.assertEqual((changed, moved), (8, 5))

    def test_release_pack_urls_by_content(self):
        inputs = package.selected()
        for key, name, shipped, expected_delta in (("empire", "empire", 74, 415), ("commandos", "clones", 55, 364)):
            previous = q.read(q.RESOURCES / f"hellforge-{name}-r{shipped}.json")["pack"]
            inherited = {f["sha256"]: f["url"] for f in previous["files"] if f["size"]}
            current = q.read(inputs[key])["pack"]
            prefix = f"https://github.com/owendavidgoode/clonedivers/releases/download/pack-{current['version']}-files/"
            delta = set()
            for item in current["files"]:
                digest = item["sha256"]
                expected = inherited.get(digest, prefix + digest) if item["size"] else ""
                self.assertEqual(item["url"], expected, (name, item["name"]))
                if expected.startswith(prefix):
                    delta.add(digest)
            self.assertEqual(len(delta), expected_delta, name)

    def test_r31_release_archives(self):
        current = q.read(q.RESOURCES / "forge-gameplay-build25480438-r31.json")
        previous = q.read(q.RESOURCES / "forge-gameplay-build25480438-r28.json")
        self.assertEqual(q.identity(current)["match"], "r31-85d9")
        self.assertEqual(current["Order"], previous["Order"])
        artifacts = {a["Id"]: a for a in current["Artifacts"]}
        self.assertEqual(sum(a["Bytes"] for a in artifacts.values()), 8_974_025)
        moved = changed = 0
        for old in previous["Artifacts"]:
            new = artifacts[old["Id"]]
            if old["Version"] != new["Version"]:
                changed += 1
                self.assertTrue(new["Url"].startswith(scope.R31_RELEASE))
                self.assertNotEqual(old["Sha256"], new["Sha256"])
                self.assertNotEqual(old["ContentHash"], new["ContentHash"])
            else:
                url = old["Url"].replace(scope.R28_RELEASE, scope.R31_RELEASE)
                moved += url != old["Url"]
                self.assertEqual(new, dict(old, Url=url))
        self.assertEqual((changed, moved), (7, 6))

    def test_r32_release_archives(self):
        current = q.read(q.RESOURCES / "forge-gameplay-build25480438-r32.json")
        previous = q.read(q.RESOURCES / "forge-gameplay-build25480438-r31.json")
        self.assertEqual(q.identity(current)["match"], "r32-946c")
        self.assertEqual(current["Order"], previous["Order"])
        artifacts = {a["Id"]: a for a in current["Artifacts"]}
        self.assertEqual(sum(a["Bytes"] for a in artifacts.values()), 9_003_032)
        moved = changed = 0
        for old in previous["Artifacts"]:
            new = artifacts[old["Id"]]
            if old["Version"] != new["Version"]:
                changed += 1
                self.assertTrue(new["Url"].startswith(scope.R32_RELEASE))
                self.assertNotEqual(old["Sha256"], new["Sha256"])
                self.assertNotEqual(old["ContentHash"], new["ContentHash"])
            else:
                url = old["Url"].replace(scope.R31_RELEASE, scope.R32_RELEASE)
                moved += url != old["Url"]
                self.assertEqual(new, dict(old, Url=url))
        self.assertEqual((changed, moved), (4, 9))

    def test_r33_release_archives(self):
        current = q.read(q.RESOURCES / "forge-gameplay-build25480438-r33.json")
        previous = q.read(q.RESOURCES / "forge-gameplay-build25480438-r32.json")
        self.assertEqual(q.identity(current)["match"], "r33-ab25")
        self.assertEqual(current["Order"], previous["Order"])
        artifacts = {a["Id"]: a for a in current["Artifacts"]}
        self.assertEqual(sum(a["Bytes"] for a in artifacts.values()), 9_027_198)
        moved = changed = 0
        for old in previous["Artifacts"]:
            new = artifacts[old["Id"]]
            if old["Version"] != new["Version"]:
                changed += 1
                self.assertTrue(new["Url"].startswith(scope.R33_RELEASE))
                self.assertNotEqual(old["Sha256"], new["Sha256"])
                self.assertNotEqual(old["ContentHash"], new["ContentHash"])
            else:
                url = old["Url"].replace(scope.R32_RELEASE, scope.R33_RELEASE)
                moved += url != old["Url"]
                self.assertEqual(new, dict(old, Url=url))
        self.assertEqual((changed, moved), (2, 11))

    def test_r34_release_archives(self):
        current = q.read(package.selected()["gameplay"])
        previous = q.read(q.RESOURCES / "forge-gameplay-build25480438-r33.json")
        self.assertEqual(q.identity(current)["match"], "r34-865b")
        self.assertEqual(current, self.versions[-1]["catalog"])
        self.assertEqual(current["Order"], previous["Order"])
        artifacts = {a["Id"]: a for a in current["Artifacts"]}
        self.assertEqual(sum(a["Bytes"] for a in artifacts.values()), 9_038_319)
        moved = changed = 0
        for old in previous["Artifacts"]:
            new = artifacts[old["Id"]]
            if old["Version"] != new["Version"]:
                changed += 1
                self.assertTrue(new["Url"].startswith(candidate_catalog.PLANNED))
                self.assertNotEqual(old["Sha256"], new["Sha256"])
                self.assertNotEqual(old["ContentHash"], new["ContentHash"])
            else:
                url = old["Url"].replace(scope.R33_RELEASE, candidate_catalog.PLANNED)
                moved += url != old["Url"]
                self.assertEqual(new, dict(old, Url=url))
        self.assertEqual((changed, moved), (4, 9))

    def test_r34_uses_the_same_thirteen_upload_ids_as_r33(self):
        current = q.read(package.selected()["gameplay"])
        previous = q.read(q.RESOURCES / "forge-gameplay-build25480438-r33.json")
        kept = {a["Id"]: a for a in previous["Artifacts"] if not a["Url"].startswith(scope.R33_RELEASE)}
        self.assertEqual(len(kept), 6)
        self.assertEqual(candidate_catalog.KEEP_EXISTING_URL, kept.keys())
        uploads = [a for a in current["Artifacts"] if a["Url"].startswith(candidate_catalog.PLANNED)]
        self.assertEqual((len(uploads), sum(a["Bytes"] for a in uploads)), (13, 2_090_456))
        self.assertEqual({a["Id"]: a for a in current["Artifacts"] if a not in uploads}, kept)
        # Rebuild from bare ZIP names so a no-op generator cannot pass this check.
        generated = deepcopy(current)
        for row in generated["Artifacts"]:
            row["Url"] = row["Url"].rsplit("/", 1)[-1]
        candidate_catalog.assign_download_urls(generated, previous)
        self.assertEqual(generated, current)

    def test_r34_rejects_mirrors_of_both_author_downloads(self):
        for mid, source in (
            ("pack.6f1d2c8e-5a47-4b93-9e0a-3c7b1f4d8a21", "Th3chef/Smarter-Guard-Dogs-and-Sentries/releases/download/v5.2.0/"),
            ("pack.612eaf70-d682-43c7-9efd-16dcc695f977", "CowboyBingus/BingusSharedLoader/releases/download/v20/"),
        ):
            with self.subTest(author=source):
                current = q.read(package.selected()["gameplay"])
                row = next(a for a in current["Artifacts"] if a["Id"] == mid)
                self.assertTrue(row["Url"].startswith("https://github.com/" + source))
                row["Url"] = candidate_catalog.PLANNED + row["Url"].rsplit("/", 1)[-1]
                with self.assertRaisesRegex(ValueError, "changed retained download"):
                    scope.check_r34_pins(current)

    def test_release_notes_and_package_inputs_agree(self):
        inputs = package.selected()
        current = q.read(inputs["gameplay"])
        scope.check_r34_pins(current)
        archives = {a["Id"]: a for a in current["Artifacts"]}
        for baseline, expected in (("r28", set(scope.R34_PINS)),
                                   ("r33", {"clonedivers.clean-exit", "clonedivers.titanfall-walker-hud",
                                            "clonedivers.chaos-invasions", "local.heavy-seaf-presence"})):
            before = q.read(q.RESOURCES / f"forge-gameplay-build25480438-{baseline}.json")
            self.assertEqual(before["Order"], current["Order"])
            self.assertEqual({a["Id"] for a in before["Artifacts"] if a["Sha256"] != archives[a["Id"]]["Sha256"]}, expected)
        facts = [current["Id"], q.identity(current)["match"], f'{sum(a["Bytes"] for a in archives.values()):,}',
                 *(q.read(inputs[mode])["pack"]["version"] for mode in ("commandos", "empire"))]
        for path in ("README.md", "docs/FORGE-MIGRATION.md",
                     "docs/releases/v2.9.0.md", "docs/releases/linux-v2.9.0.md"):
            with self.subTest(path=path):
                self.assertIn("Q03", scope.describe(path)[0].split())
                text = (scope.ROOT / path).read_text(encoding="utf-8")
                for fact in facts:
                    self.assertIn(fact, text)
                if path.startswith("docs/releases/"):
                    for version, _, _ in scope.R34_PINS.values():
                        self.assertIn(f"`{version}`", text)

    def test_integrated_packages_have_a_matching_owner_and_source_test(self):
        plan = scope.changed_content(self.versions, self.flags)["mods"]
        self.assertEqual({mid for mid, item in plan.items() if item["fromControl"]}, set(candidate_catalog.CHANGES))
        for mid, (folder, version, owners, _) in candidate_catalog.CHANGES.items():
            with self.subTest(component=mid):
                self.assertEqual(plan[mid]["rows"], owners.split())
                self.assertEqual(plan[mid]["artifact"]["Version"], version)
                self.assertIn(f"forge-mods/{folder}/tests/{scope.MOD_TEST[folder]}", plan[mid]["tests"])

    def test_flag_omissions_or_prototypes_fail(self):
        data = scope.changed_content(self.versions, self.flags)
        self.assertEqual(data["promoted25"], {
            "acclamatorTrial": True, "doubleStratagem": True,
            "frvHoverTrial": True, "studBlasterTrial": True,
        })
        self.assertEqual(data["mandatoryOff"], {
            "hellforge06": False, "matchYourColors": False, "missingHullFallback": False,
            "unverifiedGreeting": False, "visiblePilotTrial": False,
        })
        for k, expected in self.flags.items():
            for flag in (not expected, 0, None):
                with self.subTest(key=k, flag=flag), self.assertRaises(ValueError):
                    scope.changed_content(self.versions, dict(self.flags, **{k: flag}))
        with self.assertRaises(ValueError):
            scope.changed_content(self.versions, {})

    def test_content_replacement_or_toggle(self):
        for k, value in [("Sha256", "4" * 64), ("Optional", True), ("Source", "gameplay false")]:
            versions = deepcopy(self.versions)
            target = next(a for a in versions[-1]["catalog"]["Artifacts"] if a["Id"] == "local.operation-reroller")
            target[k] = value
            with self.subTest(key=k), self.assertRaises(ValueError):
                scope.changed_content(versions, self.flags)
        with self.assertRaises(ValueError):
            q.check_identity(dict(match="r22-269a", gameplay="unexpected"), [self.versions[1]["identity"]])

    def test_unreviewed_membership_or_order_changes_fail(self):
        removed = deepcopy(self.versions)
        cat = removed[-1]["catalog"]
        cat["Artifacts"] = [a for a in cat["Artifacts"] if a["Id"] != "local.operation-reroller"]
        cat["Order"] = [m for m in cat["Order"] if m != "local.operation-reroller"]
        removed[-1]["identity"] = q.identity(cat)
        with self.subTest("unreviewed removal"), self.assertRaisesRegex(ValueError, "unreviewed mod (order|membership)"):
            scope.changed_content(removed, self.flags)

        added = deepcopy(self.versions)
        cat = added[-1]["catalog"]
        extra = dict(cat["Artifacts"][0], Id="clonedivers.unreviewed", Name="Unreviewed")
        cat["Artifacts"].append(extra)
        cat["Order"].insert(0, extra["Id"])
        added[-1]["identity"] = q.identity(cat)
        with self.subTest("unreviewed addition"), self.assertRaisesRegex(ValueError, "unreviewed mod (order|membership)"):
            scope.changed_content(added, self.flags)

        reordered = deepcopy(self.versions)
        cat = reordered[-1]["catalog"]
        cat["Order"][0], cat["Order"][1] = cat["Order"][1], cat["Order"][0]
        reordered[-1]["identity"] = q.identity(cat)
        with self.subTest("unreviewed reorder"), self.assertRaisesRegex(ValueError, "unreviewed mod order"):
            scope.changed_content(reordered, self.flags)

    def test_metadata_and_both_staged_catalogs(self):
        current = package.selected()
        metadata = package.check(archive=current["gameplay"])
        self.assertEqual(set(metadata), {"empire", "commandos", "gameplay"})
        stale = current["gameplay"].with_name("forge-gameplay-build25480438-r24.json")
        with self.assertRaises(ValueError):
            package.check(archive=stale)
        with tempfile.TemporaryDirectory() as temp:
            bad = Path(temp)/"gameplay-catalog.json"
            bad.write_bytes(current["gameplay"].read_bytes()+b"\n")
            with self.assertRaises(ValueError):
                package.check(archive=bad)
        workflow = (scope.ROOT / ".github/workflows/forge-packages.yml").read_text(encoding="utf-8")
        self.assertEqual(workflow.count(current["gameplay"].name), 2)
        self.assertEqual(workflow.count("package_pins.py --staged"), 2)


if __name__ == "__main__":
    unittest.main()
