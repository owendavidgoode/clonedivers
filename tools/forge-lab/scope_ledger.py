"""Reconcile project scope without accepting runs or granting a release.

A scope describes the requested work, not permission to upload a package. The
repair route uses the published base and contains no implicit r22/r23 transfers.
No raw session text, credentials or operator paths are recorded in this file.
"""
from __future__ import annotations

import argparse
from collections import defaultdict
import csv
import hashlib
import io
import json
from pathlib import Path
import re
import subprocess

from qa_manifest import HERE, RESOURCES, policy, digest, identity, check_identity, read, require, save_once, sha

ROOT = HERE.parents[1]
DOCS = ROOT / "docs/maintenance"
PLAN = DOCS / "2026-12-11-implementation-plan.csv"
GATES = DOCS / "2026-11-30-gate-audit.md"
PLAN_SHA = "24eeb3e195b898f3593b19fbc1b9cb3dd9b6632d6674c254214089abfa96b8ed"
GATES_SHA = "b179dad42fbcdf44522774f918e8512df8dec7e5dd60c0e3f7f8308df43c8eb9"
REPAIR_ONLY = {"Q02r", "Q03r", "Q04r"}
PROMOTED_25 = {"C04b", "C07b", "W03b", "X01"}
HELD = {"W05b", "X02"}
ISSUES = {"#" + x for x in "28 37 43 44 45 46 49 50 51 52 53".split()}
REQUESTS = """0 1347 1352 1365 1779 1797 1928 1932 1943 3164 3216 3616 3626 3669 3698 3757 3773 3839 3958 4329
4331 4341 4361 4367 4374 4394 4409 4411 4415 4448 4450 4457 4494 4532 4579 4739 4940 4957 4959 5000 5008
5042 5169 5218 5335 5343 9726 9731 10479 10783 10785 10894 10909 10916 10949 11055 11067 11074 11084
11092 11099 11182 11184 11191 11213 11218 11255 11270 11291 11406 11408 11416 11445 11514 11577 11602
11613 11615 11641 12356 12473 12477 12501 12547 12568 12594 13143 13311 13324 13337 13341 13348 13423""".split()

# Several notes describe multiple features. The CSV records their primary
# provenance. Keep secondary requests explicit, including mixed held scopes.
MORE = {
    "1352": "C08 R06", "1365": "C08 R06", "1797": "X02", "1928": "X02",
    "3164": "C06 C07 C08 R01 R04 R06 G01a G02 G06 W01 W03 W05 W05b",
    "3216": "C05 C06 C08 G01a W02 W06", "3698": "R06", "3757": "R06",
    "3773": "C09 R08 W06 G01a G05", "3839": "C09 G05",
    "4532": "W01 G05 R04 R06", "4579": "W01 W03", "10909": "C01 G05",
    "10916": "C01 C02 G06 W01", "11084": "A02 A03 G01a W01 W02",
    "11099": "R05 G06", "11184": "C01", "11191": "C01", "11213": "C01",
    "11514": "A01 R01 R03 L01a", "11577": "G02 G03 R07", "11602": "Q01",
    "11641": "R04 R07 C01 C02 G01a G03 G05 G06", "12356": "Q02 Q03 Q04",
    "12501": "R01 R03 Q01", "12547": "R01 R03 Q01", "12594": "A07 Q01",
    "13341": "L02a Q03", "13423": "G02 Q01 R01 R02 R04",
}



def frozen_text(path: Path, expected: str) -> str:
    content = path.read_bytes().replace(b"\r\n", b"\n")
    require(hashlib.sha256(content).hexdigest() == expected, f"review scope drift in {path.name}")
    return content.decode("utf-8-sig")


def baseline_scope() -> dict:
    rows = list(csv.DictReader(io.StringIO(frozen_text(PLAN, PLAN_SHA))))
    assigned = {r["id"]: r for r in rows}
    require(len(assigned) == len(rows) == 53, "duplicate or missing plan row")
    csv_stable = {key for key, r in assigned.items() if r["stable"] == "Required"}
    repair = {key for key, r in assigned.items() if r["repair"] == "Required"}
    require(len(csv_stable) == 44 and len(repair) == 19 and repair - csv_stable == REPAIR_ONLY
            and PROMOTED_25.isdisjoint(HELD)
            and set(assigned) - csv_stable - repair == PROMOTED_25 | HELD, "unexpected route membership")
    stable = csv_stable | PROMOTED_25
    linked = defaultdict(set)
    for row in rows:
        if row["id"] == "Q04":
            continue  # the reconciliation task itself cannot be its own proof
        for s in row["source"].split():
            linked[s].add(row["id"])
    for step, extra in MORE.items():
        require(step in REQUESTS and set(extra.split()) <= set(assigned), "unknown request mapping")
        linked[step].update(extra.split())
    index = re.findall(r"^\| ([GL]\d\d) ([^|\r\n]+) \|", frozen_text(GATES, GATES_SHA), re.MULTILINE)
    gates = dict(index)
    require(len(index) == len(gates) == 57 and set(gates) ==
            {f"{k}{n:02d}" for k, count in (("G", 44), ("L", 13)) for n in range(1, count+1)},
            "missing inherited gates")
    require(set(linked) <= set(REQUESTS) | set(gates) | ISSUES, "unresolved source reference")
    require(all(linked[s] for s in set(gates) | ISSUES), "unassigned issue or gate")
    require({s for s in gates if not linked[s] & csv_stable} == {"G35", "G36", "G39"}
            and all(linked[s] & stable for s in gates),
            "a supported gate lost its owner")
    require(len(set(REQUESTS)) == len(REQUESTS) == 93, "request set changed")
    steps = {}
    for step in REQUESTS:
        entries = sorted(linked[step])
        state = "tracked" if entries else "historical coordination, access, follow-up or status only"
        if step == "12477":
            state = "historical one-time code clear, no action or carryover"
        steps[step] = {"rows": entries, "disposition": state}
    routes = {}
    for route, selected in (("full", stable), ("repair", repair)):
        routes[route] = {
            "required": sorted(selected), "excluded": sorted(set(assigned) - selected),
            "gates": {s: {"title": title.strip(), "selected": sorted(linked[s] & selected),
                          "excluded": sorted(linked[s] - selected)} for s, title in gates.items()},
            "issues": {s: sorted(linked[s] & selected) for s in sorted(ISSUES)},
        }
    return {"rows": {k: {"title": r["title"], "acceptance": r["acceptance"]} for k, r in assigned.items()},
            "plan": PLAN_SHA, "audit": GATES_SHA, "requests": steps, "routes": routes,
            "promoted25": sorted(PROMOTED_25), "held": sorted(HELD),
            "oneTimeActions": [], "authorizedForRelease": False}


# File-level source review in addition to the archive- and option-level checks.
# Entries are intentionally explicit for all code linked into the three launchers.
SOURCE_RULES = {
    "R08": "AccountSyncRequests.cs HellForgeAccount.cs HellForgeAccountSync.cs",
    "R08 R03 L01a L02a": "Program.cs HellForgeForm.cs HellForgeSetupForm.cs Ui/WindowsForgeHost.cs ForgeVerifier.cs",
    "R08 R03 L01a": "HellForgeClient.cs FpvDefaults.cs",
    "R07 R03 L01a": "ForgeDiskManager.cs ManifestStore.cs HellForgeCacheLocation.cs",
    "L01a A07": "HellForgeGameplayCatalog.cs HellForgeGameplayInstall.cs HellForgePreset.cs",
    "R08 A07": "SquadFingerprint.cs HostMutatorConfig.cs SquadReportClient.cs DiscordReportFormatter.cs",
    "R08 R03": "TelemetryStore.cs",
    "R03 R04": "CrashTriage.cs ForgeExitEvidence.cs SessionLog.cs",
    "R03 R08": "HellForgeModels.cs",
    "L01a R08": "HellForgeRecovery.cs HellForgeGameSetup.cs HellForgeSetup.cs HellForgeUpgrade.cs ForgeLauncherUpdate.cs",
    "L02a R03": "DiscordRpcClient.cs",
    "L02a L01a": "LauncherExperience.cs",
    "R04 L01a": "UltrakillRuntimeProfile.cs",
    "L02a R07": "Ui/UiSoundEffects.cs",
    "R03 R04 Q02": "ProcessMemorySampler.cs",
    "R07 C03 C06": "HellForgePack.cs PackArtifactEngine.cs",
    "R08 C09 L02a": "Ui/ForgeUiModels.cs",
    "L02a": "Ui/ForgeAvaloniaApp.cs Ui/ForgeShellWindow.cs Ui/ForgeTheme.cs Ui/PreviewForgeHost.cs OperationProgress.cs PerformanceTierAdvisor.cs WhatsNewFetcher.cs",
}
CLIENT = {"Clonedivers/" + k: tasks for tasks, paths in SOURCE_RULES.items() for k in paths.split()}
CLIENT.update({
    "Clonedivers.Linux/DesktopShortcut.cs": "L02a L01a",
    "Clonedivers.Linux/LinuxForgeTerminal.cs": "L02a R03 R08",
    "Clonedivers.Linux/ForgePresentation.cs": "R08 L02a R03",
    "Clonedivers.Linux/ForgeWindow.cs": "L02a R03",
    "Clonedivers.Linux/LinuxForgeBootstrap.cs": "L01a R03 R08",
    "Clonedivers.Linux/LinuxForgeHost.cs": "L02a R03 R04",
    "Clonedivers.Linux/LinuxForgePlan.cs": "R07 R08 L01a",
    "Clonedivers.Linux/LinuxRecording.cs": "R03 R04 Q02",
    "Clonedivers.Linux/LinuxSupport.cs": "R03 R04 Q02",
    "Clonedivers.Linux/LinuxForgePlayer.cs": "R08 L02a",
    "Clonedivers.Linux/LinuxForgeTransport.cs": "R03 R08",
    "Clonedivers.Linux/Installer.cs": "L01a R03 R07",
    "Clonedivers.Linux/LauncherUpdates.cs": "L01a R03 R08",
    "Clonedivers.Linux/LauncherWindow.cs": "L02a L01a R03",
    "Clonedivers.Linux/Program.cs": "L01a L02a R03",
    "Clonedivers.ForgeBridge/PlayerCommands.cs": "R08 L01a R03",
    "Clonedivers.ForgeBridge/OfficialCommands.cs": "R08 L01a R03",
    "Clonedivers.ForgeBridge/BridgeSession.cs": "R03 R08",
    "Clonedivers.ForgeBridge/Program.cs": "R03 R08",
})
for project in ("Clonedivers", "Clonedivers.ForgeBridge", "Clonedivers.Linux"):
    CLIENT[f"{project}/{project}.csproj"] = "A07 L01a Q03"
COMPONENTS = {
    "chaos-invasions": "R01 R02 R04 R05 R06 G01a G02 G03 G04 G05 G06 W01 W03 W04 W05",
    "clean-exit": "R01 R02 R03",
    "dedicated-melee-slot": "C07 R02 R04",
    "empire-atst-writer": "W06 C06",
    "empire-camera-pullback": "W05 W06 C07",
    "empire-lego-yoda": "C04",
    "lego-compact-leaf-writer": "C06",
    "empire-tie-switch": "C05 W01 R04",
    "faster-corpse-cleanup": "R02 R04 G03",
    "heavy-seaf-presence": "R01 R02 R04 R05 W01 W02 W05",
    "shared": "R01 R02 R03 W06",
    "starwars-localization": "C03 C04 C08 C09 R06 R07",
    "titanfall-walker-hud": "W05 W06",
    "vpm-compat": "G08",
    "doubled-stratagems": "X01 R06 A07",
}


MOD_TEST = {
    "chaos-invasions": "chaos_test.c", "clean-exit": "clean_exit_test.c",
    "dedicated-melee-slot": "melee_slot_test.c", "empire-atst-writer": "test_empire_atst_writer.c",
    "empire-camera-pullback": "camera_pullback_test.c", "empire-lego-yoda": "yoda_test.c",
    "empire-tie-switch": "tie_test.c", "faster-corpse-cleanup": "corpse_cleanup_test.c",
    "lego-compact-leaf-writer": "coop_writer_test.c",
    "heavy-seaf-presence": "heavy_seaf_test.cpp", "starwars-localization": "starwars_localization_test.c",
    "titanfall-walker-hud": "titanfall_hud_test.c", "vpm-compat": "colors_disable_test.c",
    "doubled-stratagems": "doubled_test.c",
}
CIS_FLEET_TESTS = (
    "forge-mods/cis-fleet/tests/bridge_fleet_reference_probe.lua",
    "forge-mods/cis-fleet/tests/bridge_fleet_reference_probe_test.lua",
    "forge-mods/cis-fleet/tests/bridge_lifecycle_test.lua",
    "forge-mods/cis-fleet/tests/bridge_scene_probe.lua",
    "forge-mods/cis-fleet/tests/bridge_scene_probe_test.lua",
    "forge-mods/cis-fleet/tests/bridge_transit_minimal_probe.lua",
    "forge-mods/cis-fleet/tests/bridge_transit_minimal_probe_test.lua",
    "forge-mods/cis-fleet/tests/empire_fleet_test.lua",
    "forge-mods/cis-fleet/tests/fleet_test.lua",
    "forge-mods/cis-fleet/tests/walker_entry_probe.lua",
)
CIS_FLEET_FILES = frozenset({
    "forge-mods/cis-fleet/README.md",
    "forge-mods/cis-fleet/src/cis_fleet.lua",
    "forge-mods/cis-fleet/repackage.py",
    "tools/clonewars_v23/run_fleet_test.py",
    *CIS_FLEET_TESTS,
})
MOD_EXTRA_TESTS = {
    "chaos-invasions": [
        "forge-mods/chaos-invasions/tests/air_notifications_test.c",
        "forge-mods/chaos-invasions/tests/air_preflight63.inc",
        "forge-mods/chaos-invasions/tests/alias_publication_test.c",
        "forge-mods/chaos-invasions/tests/alias_registration_test.c",
        "forge-mods/chaos-invasions/tests/attribution_test.c",
        "forge-mods/chaos-invasions/tests/carbon51_extended.inc",
        "forge-mods/chaos-invasions/tests/carbon51_test.c",
        "forge-mods/chaos-invasions/tests/carbon_native_mock.h",
        "forge-mods/chaos-invasions/tests/combat_floor_test.inc",
        "forge-mods/chaos-invasions/tests/d12_capacity38_test.inc",
        "forge-mods/chaos-invasions/tests/d12_host_cardinality42_test.inc",
        "forge-mods/chaos-invasions/tests/d12_observation36_test.inc",
        "forge-mods/chaos-invasions/tests/d12_physical37_test.inc",
        "forge-mods/chaos-invasions/tests/d12_physical39_test.inc",
        "forge-mods/chaos-invasions/tests/d12_ratio41_test.inc",
        "forge-mods/chaos-invasions/tests/diagnostic_test.c",
        "forge-mods/chaos-invasions/tests/diegetic_spawns53_test.c",
        "forge-mods/chaos-invasions/tests/factory_mode_test.inc",
        "forge-mods/chaos-invasions/tests/field_pressure_test.c",
        "forge-mods/chaos-invasions/tests/full_alias_test.inc",
        "forge-mods/chaos-invasions/tests/kill_credit_guard_test.c",
        "forge-mods/chaos-invasions/tests/lifecycle35_test.inc",
        "forge-mods/chaos-invasions/tests/map_capacity_guard_test.c",
        "forge-mods/chaos-invasions/tests/menu_test.py",
        "forge-mods/chaos-invasions/tests/monte_carlo_report.py",
        "forge-mods/chaos-invasions/tests/owned_alias_test.inc",
        "forge-mods/chaos-invasions/tests/ownership_api_mock.h",
        "forge-mods/chaos-invasions/tests/p0_guards52_test.c",
        "forge-mods/chaos-invasions/tests/physical_sources.inc",
        "forge-mods/chaos-invasions/tests/population_d10_d12_scale.c",
        "forge-mods/chaos-invasions/tests/population_factory_test.c",
        "forge-mods/chaos-invasions/tests/population_handoff54.inc",
        "forge-mods/chaos-invasions/tests/population_matrix.c",
        "forge-mods/chaos-invasions/tests/population_queue_test.c",
        "forge-mods/chaos-invasions/tests/population_trace_test.c",
        "forge-mods/chaos-invasions/tests/portal_pressure64.inc",
        "forge-mods/chaos-invasions/tests/ray_window64.inc",
        "forge-mods/chaos-invasions/tests/recycler40_test.inc",
        "forge-mods/chaos-invasions/tests/release253_test.inc",
        "forge-mods/chaos-invasions/tests/rockets_test.c",
        "forge-mods/chaos-invasions/tests/visual_checks.inc",
        "forge-mods/chaos-invasions/tests/voteless_test.c",
        "forge-mods/chaos-invasions/tests/world_boundary57.inc",
        "forge-mods/chaos-invasions/tools/verify-deterministic-package.ps1",
        "tools/forge-lab/test_population_d10_d12_scale.py",
    ],
    "clean-exit": [
        "forge-mods/clean-exit/tests/scenegraph_test.h",
        "forge-mods/clean-exit/tests/test_bikeshed_guard.c",
    ],
    "dedicated-melee-slot": [
        "forge-mods/dedicated-melee-slot/tests/melee_picker_test.py",
        "forge-mods/dedicated-melee-slot/tests/test_picker_input_source.py",
    ],
    "empire-atst-writer": [
        "forge-mods/empire-atst-writer/tests/atst_clip_fixture.h",
        "forge-mods/empire-atst-writer/tests/d11_stress_bench.c",
        "forge-mods/empire-atst-writer/tests/run_c_tests.ps1",
    ],
    "faster-corpse-cleanup": [
        "forge-mods/faster-corpse-cleanup/tests/health_observer_test.inc",
        "forge-mods/faster-corpse-cleanup/tests/live_protection_test.c",
        "forge-mods/faster-corpse-cleanup/tests/terminal_health_fixture.inc",
    ],
    "heavy-seaf-presence": [
        "forge-mods/heavy-seaf-presence/tests/attribution_test.c",
        "forge-mods/heavy-seaf-presence/tests/diagnostic_test.c",
        "forge-mods/heavy-seaf-presence/tests/flight_safety.h",
        "forge-mods/heavy-seaf-presence/tests/ownership_api_mock.h",
        "forge-mods/heavy-seaf-presence/tests/squad_pool_test.cpp",
        "forge-mods/heavy-seaf-presence/tests/steer_test.cpp",
    ],
    "lego-compact-leaf-writer": [
        "forge-mods/lego-compact-leaf-writer/tests/arm_binding_test.c",
        "forge-mods/lego-compact-leaf-writer/tests/arm_fixture.c",
        "forge-mods/lego-compact-leaf-writer/tests/attachment_test.c",
        "forge-mods/lego-compact-leaf-writer/tests/d11_stress_bench.c",
        "forge-mods/lego-compact-leaf-writer/tests/invocation_checks.h",
        "forge-mods/lego-compact-leaf-writer/tests/leaf_integration_test.c",
        "forge-mods/lego-compact-leaf-writer/tests/leaf_test.c",
        "forge-mods/lego-compact-leaf-writer/tests/metadata_fixture.h",
        "forge-mods/lego-compact-leaf-writer/tests/mixed_owner.c",
        "forge-mods/lego-compact-leaf-writer/tests/mixed_pose.c",
        "forge-mods/lego-compact-leaf-writer/tests/mixed_preview.c",
        "forge-mods/lego-compact-leaf-writer/tests/mixed_scope.c",
        "forge-mods/lego-compact-leaf-writer/tests/neck_binding_test.c",
        "forge-mods/lego-compact-leaf-writer/tests/neck_fixture.c",
        "forge-mods/lego-compact-leaf-writer/tests/queue_integration_test.c",
        "forge-mods/lego-compact-leaf-writer/tests/sampler_integration_test.c",
        "forge-mods/lego-compact-leaf-writer/tests/shadow_test.c",
        "forge-mods/lego-compact-leaf-writer/tests/writer_integration_test.c",
        "forge-mods/lego-compact-leaf-writer/tests/writer_test.c",
    ],
    "vpm-compat": [
        "forge-mods/vpm-compat/tests/hash_file_test.c",
        "forge-mods/vpm-compat/tests/layout_patch_test.c",
        "forge-mods/vpm-compat/tests/startup_retry_test.c",
    ],
}


def mod_tests(folder: str) -> list[str]:
    return [f"forge-mods/{folder}/tests/{MOD_TEST[folder]}", *MOD_EXTRA_TESTS.get(folder, ())]
# Reviewed gameplay catalog membership changes against the published and
# control presets. Any other addition, removal or reordering still fails.
# An addition also names the ID it follows in the reviewed load order and
# whether it is optional, and needs a candidate_catalog.CHANGES row.
MEMBERSHIP = {
    "pack.f7c3abbe-902c-41a7-8183-057a6ab15768": {
        "change": "removed", "folder": "heavy-seaf-presence",
        "reason": "Smarter SEAF 1.0.4 is superseded by native host steering in local.heavy-seaf-presence "
                  "1.2.0-clonedivers.39. Two steering loops must not run together.",
    },
    "clonedivers.doubled-stratagems": {
        "change": "added", "after": "clonedivers.chaos-invasions", "optional": True,
        "folder": "doubled-stratagems",
        "reason": "Doubled Stratagems 0.1.4 adds default-on D11/D12 mission bonuses and two-column HUD.",
    },
}
# Clean Exit, localization and camera had same-version rebuilds during qualification.
# Check both archive bytes and HellForge identity before projecting a preset or staging QA.
R28_RELEASE = "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-19-r28/"
R31_RELEASE = "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-24-r31/"
R32_RELEASE = "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-25-r32/"
R33_RELEASE = "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-26-r33/"
R34_RELEASE = "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-27-r34/"
R31_PINS = {
    "clonedivers.clean-exit": (
        "0.3.8", "d5be5fde23bbe0c56890c04515ae800f606da0234b75d3569b50903ea1c8c20e",
        "c0a16a660c5eb28ecc30a40cd7d5a7e4977b8e32c7977e29fad3d233d1c0b973"),
    "clonedivers.chaos-invasions": (
        "0.5.105", "9d23c43d1cb007da031910c113c40df6da2bf2af89c177ec539c372ab1aed2ae",
        "f0f10ed614045e004f781f348f7dd51193fdf0007eee3da1bbda5b260dfe16f3"),
    "clonedivers.starwars-localization": (
        "0.2.26", "7bb26c27032662f103d978b50edda670f1ce705ba5e82c32da104f5b27e96227",
        "7c185a80957513c90828e5ef78f50d845487cbd65df09cb667738602b954e026"),
    "local.heavy-seaf-presence": (
        "1.2.0-clonedivers.47", "9de3c64c462ea315efa52b6e0254f838c941bf6d3b465453b7d72f6462d8ce49",
        "149b284caf9e0b528ac78b65878a13ce859cc070f9170e33d3ec69d59e14e969"),
    "clonedivers.empire-atst-writer": (
        "0.2.14", "418ed9dd9fd7ddeb92c90ca23127d95f6b506fa7d7da844431ffd236048af6bc",
        "c598bba9d9d2686e5678bb7364ceab61e08ec7b67213469ee6cf10a1e80038c6"),
    "local.faster-corpse-cleanup": (
        "1.0.6-clonedivers.22", "51ef6c807aabe60a2a2384c9c7055da37fb8c7d2baa00dd6c4fc57b0e3f8c756",
        "266aadc1a0543a8afc969434e1b05b34d08228562e8e0d6544c89fb53cc1ad99"),
    "clonedivers.empire-camera-pullback": (
        "0.1.16", "85152f28b9ec340b32b0850efcb3a739d737d88c9ba282b2be142ff8ebc792e9",
        "6e9c5c00651d61b6549876eece16f7cdbad1c9828dd5d436837257050e2c93e9"),
}
R32_PINS = {
    "clonedivers.clean-exit": (
        "0.3.9", "3f862ef14bb046a73e05a144ae779485c9c9841750a05d5c1744950dd8b5fd72",
        "1b53d0b301410f3a38ed9624c00a3b5072626327a2a3036da552ad4440136066"),
    "clonedivers.titanfall-walker-hud": (
        "0.2.0", "663df63f52b8d3980bbcf9ffccd9fc62040e1ba35a389f7de251db92a807d999",
        "5522ac08bfaf20693dfcd5f2c8b8e45c710ee826b4c9abb4abcebfc608af17bb"),
    "clonedivers.chaos-invasions": (
        "0.5.106", "a6d3488ec039b06a73d8101d96af227eeb574e3fcffdc781a3ac26cfd30cc49d",
        "4f12f37074ea896dadfacfd36152a5138f090905473e688b9eb9036010e8a0c6"),
    "clonedivers.starwars-localization": (
        "0.2.26", "7bb26c27032662f103d978b50edda670f1ce705ba5e82c32da104f5b27e96227",
        "7c185a80957513c90828e5ef78f50d845487cbd65df09cb667738602b954e026"),
    "local.heavy-seaf-presence": (
        "1.2.0-clonedivers.48", "0783bb50759f2d9f3ca8c4f857c52139b51b1cd3b6fc15981c7a0efc6564fac9",
        "9e37e5ae1743a7c698a9ff6bf0e27ea6d7237b1d778e06dd3a24fbd0ac765696"),
    "clonedivers.empire-atst-writer": (
        "0.2.14", "418ed9dd9fd7ddeb92c90ca23127d95f6b506fa7d7da844431ffd236048af6bc",
        "c598bba9d9d2686e5678bb7364ceab61e08ec7b67213469ee6cf10a1e80038c6"),
    "local.faster-corpse-cleanup": (
        "1.0.6-clonedivers.22", "51ef6c807aabe60a2a2384c9c7055da37fb8c7d2baa00dd6c4fc57b0e3f8c756",
        "266aadc1a0543a8afc969434e1b05b34d08228562e8e0d6544c89fb53cc1ad99"),
    "clonedivers.empire-camera-pullback": (
        "0.1.16", "85152f28b9ec340b32b0850efcb3a739d737d88c9ba282b2be142ff8ebc792e9",
        "6e9c5c00651d61b6549876eece16f7cdbad1c9828dd5d436837257050e2c93e9"),
}
R33_PINS = {
    "clonedivers.clean-exit": (
        "0.3.9", "3f862ef14bb046a73e05a144ae779485c9c9841750a05d5c1744950dd8b5fd72",
        "1b53d0b301410f3a38ed9624c00a3b5072626327a2a3036da552ad4440136066"),
    "clonedivers.titanfall-walker-hud": (
        "0.2.1", "97be8559e936380af841b05f161a0536301a2e505b3bf545b297bbe970ab4e15",
        "f24fa6c37595ba69c760a62add1b73be149c7b8229fa67fb2690dcf471cda1ac"),
    "clonedivers.chaos-invasions": (
        "0.5.107", "d7146f8f496a7874c53f57dcd99d41e2d84443ed1c94a960667a816cd1bd6bbd",
        "f9a7bd6f1a437f51cabdfa78dc12a70a97d192a4743932bc8d06bf77789c380d"),
    "clonedivers.starwars-localization": (
        "0.2.26", "7bb26c27032662f103d978b50edda670f1ce705ba5e82c32da104f5b27e96227",
        "7c185a80957513c90828e5ef78f50d845487cbd65df09cb667738602b954e026"),
    "local.heavy-seaf-presence": (
        "1.2.0-clonedivers.48", "0783bb50759f2d9f3ca8c4f857c52139b51b1cd3b6fc15981c7a0efc6564fac9",
        "9e37e5ae1743a7c698a9ff6bf0e27ea6d7237b1d778e06dd3a24fbd0ac765696"),
    "clonedivers.empire-atst-writer": (
        "0.2.14", "418ed9dd9fd7ddeb92c90ca23127d95f6b506fa7d7da844431ffd236048af6bc",
        "c598bba9d9d2686e5678bb7364ceab61e08ec7b67213469ee6cf10a1e80038c6"),
    "local.faster-corpse-cleanup": (
        "1.0.6-clonedivers.22", "51ef6c807aabe60a2a2384c9c7055da37fb8c7d2baa00dd6c4fc57b0e3f8c756",
        "266aadc1a0543a8afc969434e1b05b34d08228562e8e0d6544c89fb53cc1ad99"),
    "clonedivers.empire-camera-pullback": (
        "0.1.16", "85152f28b9ec340b32b0850efcb3a739d737d88c9ba282b2be142ff8ebc792e9",
        "6e9c5c00651d61b6549876eece16f7cdbad1c9828dd5d436837257050e2c93e9"),
}
R34_PINS = {
    "clonedivers.clean-exit": (
        "0.3.10", "7abb051232391a9d3bd71f8c5b025d3021e56379505ffdcb690afd5688c40e0b",
        "4712aae74051c0a4727269e35da85086011daa7410e29398eef524c2c8f787fb"),
    "clonedivers.titanfall-walker-hud": (
        "0.2.2", "f371ed7b7f06de36f966a4d537951414d7741dd285cd7312aafdf21aa4a774d5",
        "ffface8b4950c0d9a9f7f53c5c530696c2c313b6388db0bcac49dee2be9c32f6"),
    "clonedivers.chaos-invasions": (
        "0.5.108", "55aa9e25a77c842ff03881afecc293b714a9435e80fba009a0ac37bfb8f8b3d6",
        "09e645ec7619e1c3fd98d8ce85443c479299e7ad544d922d162349a437098e15"),
    "clonedivers.starwars-localization": (
        "0.2.26", "7bb26c27032662f103d978b50edda670f1ce705ba5e82c32da104f5b27e96227",
        "7c185a80957513c90828e5ef78f50d845487cbd65df09cb667738602b954e026"),
    "local.heavy-seaf-presence": (
        "1.2.0-clonedivers.49", "fe338c4cadf744ee1c21bdfecb3feb3046571a3ac98fd6bb4ecfc80f42c4a82d",
        "57b3df12174d7dfaf71ffd1d859ae45ae0384a6461feb282898f3a5228bfa8bf"),
    "clonedivers.empire-atst-writer": (
        "0.2.14", "418ed9dd9fd7ddeb92c90ca23127d95f6b506fa7d7da844431ffd236048af6bc",
        "c598bba9d9d2686e5678bb7364ceab61e08ec7b67213469ee6cf10a1e80038c6"),
    "local.faster-corpse-cleanup": (
        "1.0.6-clonedivers.22", "51ef6c807aabe60a2a2384c9c7055da37fb8c7d2baa00dd6c4fc57b0e3f8c756",
        "266aadc1a0543a8afc969434e1b05b34d08228562e8e0d6544c89fb53cc1ad99"),
    "clonedivers.empire-camera-pullback": (
        "0.1.16", "85152f28b9ec340b32b0850efcb3a739d737d88c9ba282b2be142ff8ebc792e9",
        "6e9c5c00651d61b6549876eece16f7cdbad1c9828dd5d436837257050e2c93e9"),
}


def _check_catalog_pins(catalog: dict, expected_id: str, release_prefix: str, pins: dict, tag_label: str) -> None:
    require(catalog["Id"] == expected_id, f"expected {expected_id}")
    entries = {a["Id"]: a for a in catalog["Artifacts"]}
    require(len(entries) == len(catalog["Artifacts"]) == len({a["Url"] for a in entries.values()}) == 19,
            "expected 19 unique gameplay downloads")
    # Independently verify the six unchanged rows against the live catalog, including author URLs.
    live = read(RESOURCES / "forge-gameplay-build25480438-r28.json")
    retained = {a["Id"]: a for a in live["Artifacts"] if not a["Url"].startswith(R28_RELEASE)}
    require(len(retained) == 6, "expected six retained r28 downloads")
    for mid, original in retained.items():
        require(entries.get(mid) == original, f"changed retained download for {mid}")
    for mid in entries.keys() - retained.keys():
        url = entries[mid]["Url"]
        require(url.startswith(release_prefix) and re.fullmatch(r"[A-Za-z0-9._-]+\.zip", url[len(release_prefix):]),
                f"expected {tag_label} archive URL for {mid}")
    for mid, expected in pins.items():
        row = entries.get(mid, {})
        require((row.get("Version"), row.get("Sha256"), row.get("ContentHash")) == expected,
                f"unexpected {tag_label} pins for {mid}")


def check_r31_pins(catalog: dict) -> None:
    _check_catalog_pins(catalog, "build25480438-r31", R31_RELEASE, R31_PINS, "r31")


def check_r32_pins(catalog: dict) -> None:
    _check_catalog_pins(catalog, "build25480438-r32", R32_RELEASE, R32_PINS, "r32")


def check_r33_pins(catalog: dict) -> None:
    _check_catalog_pins(catalog, "build25480438-r33", R33_RELEASE, R33_PINS, "r33")


def check_r34_pins(catalog: dict) -> None:
    _check_catalog_pins(catalog, "build25480438-r34", R34_RELEASE, R34_PINS, "r34")


APPEARANCE_CHECKS = ["Clonedivers.Tests/AppearanceCatalogTests.cs",
                     "tools/forge-lab/test_audio_selection_witness.py"]
CATALOG_CHECKS = ["Clonedivers.Tests/GameplayInstallTests.cs", "Clonedivers.Tests/Milestone2Tests.cs",
                  "Clonedivers.Tests/TurnkeySetupTests.cs"]
CLIENT_CHECKS = {
    "Clonedivers": CATALOG_CHECKS + ["Clonedivers.Tests/HellForgeTests.cs",
                    "Clonedivers.Tests/LauncherUiFixture.cs", "Clonedivers.Tests/AccountSyncTests.cs"],
    "Clonedivers.Linux": ["Clonedivers.Linux.Tests/LinuxForgePlayerTests.cs"],
    "Clonedivers.ForgeBridge": ["Clonedivers.ForgeBridge.Tests/GameplayNativeTests.cs",
                                "Clonedivers.ForgeBridge.Tests/PlayerReviewTests.cs"],
}
CLIENT_EXTRA_TESTS = {
    "Clonedivers/WhatsNewFetcher.cs": ["Clonedivers.Tests/Milestone1CoreTests.cs", "Clonedivers.Linux.Tests/LinuxUpdateCacheTests.cs"],
    "Clonedivers/LauncherExperience.cs": ["Clonedivers.Tests/ExperienceTests.cs", "Clonedivers.Tests/Tests.cs"],
    "Clonedivers/HellForgeSetup.cs": ["Clonedivers.Tests/ForgeSetupTests.cs", "Clonedivers.Tests/StorageTests.cs",
                                   "Clonedivers.Tests/AccountSyncTests.cs"],
    "Clonedivers/UltrakillRuntimeProfile.cs": ["Clonedivers.Tests/UltrakillPerfTests.cs"],
    "Clonedivers.Linux/DesktopShortcut.cs": ["Clonedivers.Linux.Tests/LinuxFeedbackTests.cs"],
    "Clonedivers.Linux/LinuxForgeTerminal.cs": ["Clonedivers.Linux.Tests/Program.cs"],
    "Clonedivers/Program.cs": ["Clonedivers.Tests/ExperienceTests.cs",
                               "Clonedivers.Tests/ForgeClarityTests.cs",
                               "Clonedivers.Tests/ForgeFormRecoveryTests.cs",
                               "Clonedivers.Tests/ForgeSetupTests.cs",
                               "Clonedivers.Tests/Milestone1CoreTests.cs",
                               "Clonedivers.Tests/Tests.cs",
                               "Clonedivers.Tests/UpdateRecoveryTests.cs",
                               "Clonedivers.Linux.Tests/ForgePresentationTests.cs",
                               "Clonedivers.Linux.Tests/LinuxBootstrapTests.cs",
                               "Clonedivers.Linux.Tests/Program.cs"],
    "Clonedivers/CrashTriage.cs": ["Clonedivers.Tests/CrashTriageTests.cs",
                                   "Clonedivers.Tests/ForgeClarityTests.cs",
                                   "Clonedivers.Tests/LauncherLoopbackFixture.cs",
                                   "Clonedivers.Tests/Milestone1CoreTests.cs",
                                   "Clonedivers.Tests/NoSessionTests.cs",
                                   "Clonedivers.Tests/SupportCollectionDiagnosticsTests.cs",
                                   "Clonedivers.Tests/Tests.cs",
                                   "Clonedivers.Linux.Tests/LinuxForgePlayerTests.cs"],
    "Clonedivers/HellForgeAccountSync.cs": ["Clonedivers.Tests/ForgeClarityTests.cs"],
    "Clonedivers/HellForgeRecovery.cs": ["Clonedivers.Tests/ModeRollbackTests.cs"],
    "Clonedivers/HellForgeClient.cs": ["Clonedivers.Tests/AccountLeaseTests.cs",
                                       "Clonedivers.Tests/AppearanceCatalogTests.cs",
                                       "Clonedivers.Tests/CacheLocationTests.cs",
                                       "Clonedivers.Tests/ForgeClarityTests.cs",
                                       "Clonedivers.Tests/ForgeFormRecoveryTests.cs",
                                       "Clonedivers.Tests/ForgeMigrationTests.cs",
                                       "Clonedivers.Tests/ForgeSetupTests.cs",
                                       "Clonedivers.Tests/ForgeUpgradeRoutingTests.cs",
                                       "Clonedivers.Tests/GameplayIntegrityReviewTests.cs",
                                       "Clonedivers.Tests/LauncherRedesignTests.cs",
                                       "Clonedivers.Tests/Milestone1CoreTests.cs",
                                       "Clonedivers.Tests/ModeRollbackTests.cs",
                                       "Clonedivers.Tests/StorageTests.cs",
                                       "Clonedivers.Tests/Tests.cs",
                                       "Clonedivers.Tests/UltrakillPerfTests.cs",
                                       "Clonedivers.Tests/WarbondTests.cs",
                                       "Clonedivers.ForgeBridge.Tests/CleanupFlowTests.cs",
                                       "Clonedivers.ForgeBridge.Tests/CliTests.cs",
                                       "Clonedivers.ForgeBridge.Tests/CompatibilityTests.cs",
                                       "Clonedivers.ForgeBridge.Tests/ImportTests.cs",
                                       "Clonedivers.ForgeBridge.Tests/PlayerReviewTests.cs",
                                       "Clonedivers.ForgeBridge.Tests/Program.cs"],
    "Clonedivers/HellForgePack.cs": ["Clonedivers.Tests/AppearanceCatalogTests.cs",
                                     "Clonedivers.Tests/DownloadCacheTests.cs",
                                     "Clonedivers.Tests/ForgeClarityTests.cs",
                                     "Clonedivers.Tests/ForgeFormRecoveryTests.cs",
                                     "Clonedivers.Tests/ForgeSetupTests.cs",
                                     "Clonedivers.Tests/ForgeUpgradeRoutingTests.cs",
                                     "Clonedivers.Tests/LauncherRedesignTests.cs",
                                     "Clonedivers.Tests/Milestone1CoreTests.cs",
                                     "Clonedivers.Tests/ModeRollbackTests.cs",
                                     "Clonedivers.Tests/StorageTests.cs",
                                     "Clonedivers.Tests/Tests.cs",
                                     "Clonedivers.Tests/UltrakillPerfTests.cs",
                                     "Clonedivers.Linux.Tests/ForgePolishTests.cs",
                                     "Clonedivers.Linux.Tests/LinuxForgePlayerTests.cs",
                                     "Clonedivers.Linux.Tests/Program.cs",
                                     "Clonedivers.ForgeBridge.Tests/CompatibilityTests.cs",
                                     "Clonedivers.ForgeBridge.Tests/ExportTests.cs",
                                     "Clonedivers.ForgeBridge.Tests/GameplayNativeTests.cs",
                                     "Clonedivers.ForgeBridge.Tests/ImportTests.cs",
                                     "Clonedivers.ForgeBridge.Tests/PlayerReviewTests.cs",
                                     "Clonedivers.ForgeBridge.Tests/Program.cs"],
    "Clonedivers/HellForgeModels.cs": ["Clonedivers.Tests/DownloadCacheTests.cs",
                                       "Clonedivers.Tests/ForgeClarityTests.cs",
                                       "Clonedivers.Tests/ForgeFormRecoveryTests.cs",
                                       "Clonedivers.Tests/ForgeSetupTests.cs",
                                       "Clonedivers.Tests/ForgeUpgradeRoutingTests.cs",
                                       "Clonedivers.Tests/GameplayIntegrityReviewTests.cs",
                                       "Clonedivers.Tests/LauncherLoopbackFixture.cs",
                                       "Clonedivers.Tests/Milestone1CoreTests.cs",
                                       "Clonedivers.Tests/ModeRollbackTests.cs",
                                       "Clonedivers.Tests/StorageTests.cs",
                                       "Clonedivers.Tests/UltrakillPerfTests.cs",
                                       "Clonedivers.Linux.Tests/ForgeFlowRegressionTests.cs",
                                       "Clonedivers.Linux.Tests/ForgePolishTests.cs",
                                       "Clonedivers.Linux.Tests/ForgePresentationTests.cs",
                                       "Clonedivers.Linux.Tests/LinuxBootstrapTests.cs",
                                       "Clonedivers.ForgeBridge.Tests/CliTests.cs",
                                       "Clonedivers.ForgeBridge.Tests/ImportTests.cs",
                                       "Clonedivers.ForgeBridge.Tests/Program.cs"],
    "Clonedivers/DiscordRpcClient.cs": ["Clonedivers.Tests/AccessibilityIntegrationTests.cs",
                                        "Clonedivers.Tests/LauncherLoopbackFixture.cs",
                                        "Clonedivers.Tests/Milestone1CoreTests.cs",
                                        "Clonedivers.Tests/Tests.cs",
                                        "Clonedivers.Linux.Tests/LinuxBootstrapTests.cs"],
    "Clonedivers/DiscordReportFormatter.cs": ["Clonedivers.Tests/Milestone1CoreTests.cs",
                                              "Clonedivers.Tests/NoSessionTests.cs",
                                              "Clonedivers.Tests/SupportCollectionDiagnosticsTests.cs",
                                              "Clonedivers.Tests/Tests.cs",
                                              "Clonedivers.Tests/UltrakillPerfTests.cs",
                                              "Clonedivers.Linux.Tests/LinuxForgePlayerTests.cs"],
    "Clonedivers/ForgeExitEvidence.cs": ["Clonedivers.Tests/Milestone1CoreTests.cs",
                                         "Clonedivers.Tests/SupportCollectionDiagnosticsTests.cs"],
    "Clonedivers/ForgeLauncherUpdate.cs": ["Clonedivers.Tests/StorageTests.cs",
                                           "Clonedivers.Tests/ForgeMigrationTests.cs"],
    "Clonedivers.Linux/LauncherUpdates.cs": ["Clonedivers.Linux.Tests/LinuxUpdateCacheTests.cs",
                                             "Clonedivers.Tests/StorageTests.cs"],
    "Clonedivers/HostMutatorConfig.cs": ["Clonedivers.Tests/StorageTests.cs"],
    "Clonedivers/ManifestStore.cs": ["Clonedivers.Tests/StorageTests.cs",
                                     "Clonedivers.Linux.Tests/LinuxBootstrapTests.cs"],
    "Clonedivers/SessionLog.cs": ["Clonedivers.Tests/Milestone1CoreTests.cs",
                                  "Clonedivers.Tests/SupportCollectionDiagnosticsTests.cs"],
    "Clonedivers/TelemetryStore.cs": ["Clonedivers.Tests/TelemetryTests.cs",
                                      "Clonedivers.Tests/SupportCollectionDiagnosticsTests.cs",
                                      "Clonedivers.Linux.Tests/LinuxBootstrapTests.cs"],
    "Clonedivers/SquadReportClient.cs": ["Clonedivers.Tests/ForgeClarityTests.cs",
                                         "Clonedivers.Tests/LauncherLoopbackFixture.cs",
                                         "Clonedivers.Tests/Milestone1CoreTests.cs",
                                         "Clonedivers.Tests/NoSessionTests.cs",
                                         "Clonedivers.Tests/SupportCollectionDiagnosticsTests.cs",
                                         "Clonedivers.Linux.Tests/LinuxBootstrapTests.cs"],
    "Clonedivers/ForgeDiskManager.cs": ["Clonedivers.Tests/CacheLocationTests.cs",
                                        "Clonedivers.Tests/Milestone1CoreTests.cs",
                                        "Clonedivers.Tests/StorageTests.cs",
                                        "Clonedivers.Tests/UltrakillPerfTests.cs"],
    "Clonedivers/FpvDefaults.cs": ["Clonedivers.Tests/FpvDefaultsTests.cs",
                                   "Clonedivers.Tests/Tests.cs",
                                   "Clonedivers.Linux.Tests/Program.cs"],
    "Clonedivers/Ui/UiSoundEffects.cs": ["Clonedivers.Tests/Milestone1CoreTests.cs",
                                         "Clonedivers.Tests/AccessibilityIntegrationTests.cs"],
    "Clonedivers/Ui/WindowsForgeHost.cs": ["Clonedivers.Tests/ForgeClarityTests.cs",
                                           "Clonedivers.Tests/ForgeUpgradeRoutingTests.cs",
                                           "Clonedivers.Tests/LauncherLoopbackFixture.cs",
                                           "Clonedivers.Tests/UltrakillPerfTests.cs"],
    "Clonedivers.Linux/ForgePresentation.cs": ["Clonedivers.Linux.Tests/ForgeFlowRegressionTests.cs",
                                               "Clonedivers.Linux.Tests/ForgePolishTests.cs",
                                               "Clonedivers.Linux.Tests/ForgePresentationTests.cs"],
    "Clonedivers.Linux/LinuxForgeBootstrap.cs": ["Clonedivers.Linux.Tests/ForgePolishTests.cs",
                                                 "Clonedivers.Linux.Tests/LinuxBootstrapTests.cs"],
    "Clonedivers.Linux/LinuxForgeTransport.cs": ["Clonedivers.Linux.Tests/ForgePolishTests.cs",
                                                 "Clonedivers.ForgeBridge.Tests/CliTests.cs",
                                                 "Clonedivers.ForgeBridge.Tests/ImportTests.cs",
                                                 "Clonedivers.ForgeBridge.Tests/Program.cs"],
    "Clonedivers.Linux/LinuxForgeHost.cs": ["Clonedivers.Linux.Tests/ForgeFlowRegressionTests.cs"],
    "Clonedivers.Linux/LinuxForgePlan.cs": ["Clonedivers.Linux.Tests/ForgeFlowRegressionTests.cs",
                                            "Clonedivers.Linux.Tests/ForgePolishTests.cs"],
    "Clonedivers.Linux/LinuxForgePlayer.cs": ["Clonedivers.Linux.Tests/ForgeFlowRegressionTests.cs",
                                              "Clonedivers.Linux.Tests/ForgePolishTests.cs",
                                              "Clonedivers.Linux.Tests/ForgePresentationTests.cs",
                                              "Clonedivers.Linux.Tests/LinuxBootstrapTests.cs",
                                              "Clonedivers.Linux.Tests/Program.cs",
                                              "Clonedivers.ForgeBridge.Tests/GameplayNativeTests.cs",
                                              "Clonedivers.ForgeBridge.Tests/Program.cs"],
    "Clonedivers.Linux/LinuxRecording.cs": ["Clonedivers.Linux.Tests/LinuxBootstrapTests.cs",
                                            "Clonedivers.Linux.Tests/Program.cs"],
    "Clonedivers.Linux/LinuxSupport.cs": ["Clonedivers.Linux.Tests/LinuxBootstrapTests.cs"],
    "Clonedivers/HellForgeCacheLocation.cs": ["Clonedivers.Tests/CacheLocationTests.cs",
                                              "Clonedivers.Tests/StorageTests.cs"],
    "Clonedivers.Linux/Installer.cs": ["Clonedivers.Linux.Tests/Program.cs"],
    "Clonedivers.Linux/LauncherWindow.cs": ["Clonedivers.Linux.Tests/Program.cs"],
    "Clonedivers.Linux/Program.cs": ["Clonedivers.Linux.Tests/LinuxBootstrapTests.cs",
                                     "Clonedivers.Linux.Tests/Program.cs"],
    "Clonedivers.ForgeBridge/BridgeSession.cs": ["Clonedivers.ForgeBridge.Tests/CleanupFlowTests.cs",
                                                 "Clonedivers.ForgeBridge.Tests/CliTests.cs",
                                                 "Clonedivers.ForgeBridge.Tests/ImportTests.cs",
                                                 "Clonedivers.ForgeBridge.Tests/NativeControlTests.cs",
                                                 "Clonedivers.ForgeBridge.Tests/Program.cs"],
    "Clonedivers.ForgeBridge/Program.cs": ["Clonedivers.ForgeBridge.Tests/CleanupFlowTests.cs",
                                           "Clonedivers.ForgeBridge.Tests/CliTests.cs",
                                           "Clonedivers.ForgeBridge.Tests/ImportTests.cs",
                                           "Clonedivers.ForgeBridge.Tests/NativeControlTests.cs",
                                           "Clonedivers.ForgeBridge.Tests/Program.cs"],
    "Clonedivers.ForgeBridge/PlayerCommands.cs": ["Clonedivers.ForgeBridge.Tests/CleanupFlowTests.cs",
                                                  "Clonedivers.ForgeBridge.Tests/Program.cs"],
    "Clonedivers.ForgeBridge/OfficialCommands.cs": ["Clonedivers.ForgeBridge.Tests/CliTests.cs",
                                                    "Clonedivers.ForgeBridge.Tests/CleanupFlowTests.cs",
                                                    "Clonedivers.ForgeBridge.Tests/ImportTests.cs",
                                                    "Clonedivers.ForgeBridge.Tests/NativeControlTests.cs",
                                                    "Clonedivers.ForgeBridge.Tests/Program.cs"],
}
RELEASE_CHECKS = ["tools/forge-lab/test_scope_ledger.py", "tools/qa-forge-package.sh"]
APPEARANCE_OWNERS = "R07 C01 C02 C03 C04 C05 C06 C07 C08 C09 W01 W02 W03 W05 W06"
# 2.5 track sources: (owners, files, tests). Every file is listed by name.
FORGE = "tools/empire-forge/"
V25 = [
    ("R03 L02a", "Clonedivers/Diagnostics.cs Clonedivers/SupportHistory.cs",
     "Clonedivers.Tests/Tests.cs Clonedivers.Tests/LauncherRedesignTests.cs Clonedivers.Tests/SupportCollectionDiagnosticsTests.cs"),
    ("L01a R03", "Clonedivers/PackCore.cs Clonedivers/PackOperations.cs",
     "Clonedivers.Tests/Tests.cs Clonedivers.Tests/StorageTests.cs"),
    ("L01a C06", "tools/Hd2Compatibility.Select/Hd2Compatibility.Select.csproj tools/Hd2Compatibility.Select/Select.cs",
     "Clonedivers.Tests/Tests.cs Clonedivers.Tests/AppearanceCatalogTests.cs"),
    (APPEARANCE_OWNERS, "tools/build-empire-visuals-v25.py tools/verify-empire-textures-v25.py " + " ".join(
        FORGE + leaf for leaf in ("visuals_v25.py", "visual_checks_v25.py", "test_visuals_v25.py",
                                  "ultra_streamed.py", "codec/EmpireBC.csproj", "codec/Mode6.cs", "codec/Program.cs")),
     " ".join([*APPEARANCE_CHECKS, FORGE + "test_visuals_v25.py", FORGE + "test_imperial_v25.py"])),
    (APPEARANCE_OWNERS, " ".join(FORGE + leaf for leaf in ("build_imperial_v25.py", "imperial_art.py", "imperial_pack.py",
                                                          "test_imperial_v25.py")),
     " ".join([*APPEARANCE_CHECKS, FORGE + "test_imperial_v25.py"])),
    (APPEARANCE_OWNERS, "tools/build-empire-voices-v25.py tools/verify-voices-v25.py tools/test-voices-v25.py "
                        "tools/build-voice-fill.py", " ".join([*APPEARANCE_CHECKS, "tools/test-voices-v25.py"])),
    (APPEARANCE_OWNERS + " C04b", "tools/build-frv-hover-audio.py tools/audit-frv-hover-audio.py",
     " ".join([*APPEARANCE_CHECKS, "tools/test_frv_package_source.py"])),
    (APPEARANCE_OWNERS + " C07b", "tools/build-lego-stud-blaster-production.py",
     " ".join([*APPEARANCE_CHECKS, "tools/test_lego_stud_production.py"])),
    (APPEARANCE_OWNERS + " C07b", "tools/validate-lego-stud-blaster-candidate.py "
                                  + " ".join(FORGE + leaf for leaf in ("assemble_stud_blaster_candidate.py",
                                                                       "test_assemble_stud_blaster_candidate.py",
                                                                       "package_lego_arcade.py",
                                                                       "test_package_lego_arcade.py")),
     " ".join([*APPEARANCE_CHECKS, "tools/test_lego_stud_production.py",
               FORGE + "test_assemble_stud_blaster_candidate.py", FORGE + "test_package_lego_arcade.py"])),
    (APPEARANCE_OWNERS + " W03b", "tools/clonewars_v23/build_skybox_units.py tools/clonewars_v23/skybox_meshes.py "
                                  "tools/clonewars_v23/test_capital_art.py",
     " ".join([*APPEARANCE_CHECKS, "tools/clonewars_v23/test_capital_art.py"])),
    # New one-shot builders without unit tests of their own. Their archives
    # are reviewed through the appearance catalog checks when composed.
    (APPEARANCE_OWNERS, "tools/build-death-star-v25.py", " ".join(APPEARANCE_CHECKS)),
    (APPEARANCE_OWNERS + " C04b", "tools/build-frv-v25.py", " ".join(APPEARANCE_CHECKS)),
    (APPEARANCE_OWNERS + " C07b", "tools/build-lego-stud-blaster-v25.py", " ".join(APPEARANCE_CHECKS)),
    (APPEARANCE_OWNERS, "tools/build-empire-audio-v254.py tools/empire_audio_bank.py tools/empire_audio_dsp.py "
                        "tools/verify-empire-audio-v254.py tools/test-empire-audio-v254.py",
     " ".join([*APPEARANCE_CHECKS, "tools/test-empire-audio-v254.py"])),
    (APPEARANCE_OWNERS, "tools/build-empire-audio-v255.py tools/verify-empire-audio-v255.py tools/test-empire-audio-v255.py",
     " ".join([*APPEARANCE_CHECKS, "tools/test-empire-audio-v255.py"])),
    ("A02 R06 Q02", "tools/live_v255_deep_qa.py tools/test_live_v255_deep_qa.py", "tools/test_live_v255_deep_qa.py"),
    ("R01 R03 R04 A02", "tools/coop_flight_analyzer.py tools/test_coop_flight_analyzer.py",
     "tools/test_coop_flight_analyzer.py"),
    ("A07 R02 R04 Q03", "tools/hellforge_build_diff.py tools/test_hellforge_build_diff.py",
     "tools/test_hellforge_build_diff.py"),
    ("R07 C03 C06 Q03 A07", "tools/pack_delta_optimizer.py tools/test_pack_delta_optimizer.py",
     " ".join([*APPEARANCE_CHECKS, "tools/test_pack_delta_optimizer.py"])),
    ("Q03 A07", "tools/verify_public_release.py tools/test_verify_public_release.py",
     " ".join([*RELEASE_CHECKS, "tools/test_verify_public_release.py"])),
    (APPEARANCE_OWNERS, "tools/build_clones_r53.py tools/test_clones_r53.py",
     " ".join([*APPEARANCE_CHECKS, "tools/test_clones_r53.py"])),
    (APPEARANCE_OWNERS + " W02", FORGE + "build_lambda_wings.py " + FORGE + "test_lambda_wings.py",
     " ".join([*APPEARANCE_CHECKS, FORGE + "test_lambda_wings.py"])),
    (APPEARANCE_OWNERS, " ".join(FORGE + leaf for leaf in ("gcw_fleet.py", "test_gcw_fleet.py")),
     " ".join([*APPEARANCE_CHECKS, FORGE + "test_r70.py", FORGE + "test_gcw_fleet.py"])),
    (APPEARANCE_OWNERS, " ".join(FORGE + leaf for leaf in (
        "r70_assets.py", "r70_beacon.py", "r70_build.py", "r70_census.py", "r70_compile.py",
        "r70_evidence.py", "r70_field.py", "r70_finish.py", "r70_fit.py", "r70_fleet.py",
        "r70_labels.py", "r70_mesh.py", "r70_motion.py", "r70_package.py", "r70_pose.py",
        "r70_preserve.py", "r70_proof.py", "r70_render.py", "r70_roster.py", "r70_shape.py",
        "r70_storm.py", "r70_title.py", "r70_verify.py",
        "r71_aat_wreck.py", "r71_helmets.py", "r71_pelican.py",
        "r72_bridge.py", "r72_officer.py", "r72_proof.py", "test_r70.py")),
     " ".join([*APPEARANCE_CHECKS, FORGE + "test_r70.py"])),
]
V25_FILES = {name: (owners, tests.split()) for owners, names, tests in V25 for name in names.split()}
FLAGS = {
    "doubleStratagem": "X01", "hellforge06": "X02", "acclamatorTrial": "W03b",
    "visiblePilotTrial": "W05b", "frvHoverTrial": "C04b", "studBlasterTrial": "C07b",
    "unverifiedGreeting": "C04", "missingHullFallback": "W04", "matchYourColors": "G08",
}
PROMOTED_FLAGS = {k for k, row in FLAGS.items() if row in PROMOTED_25}
MANDATORY_OFF_FLAGS = {k for k, row in FLAGS.items() if row not in PROMOTED_25}
EXPECTED_FLAGS = {k: (row in PROMOTED_25) for k, row in FLAGS.items()}


def describe(path: str, *, deleted: bool = False) -> tuple[str, list[str]]:
    """Return owners and test sources. Unknown production files have no implicit owner."""
    parts = path.split("/")
    require(all(p and p not in {".", ".."} for p in parts) and "\\" not in path, f"bad source path {path}")
    if path in {"tools/forge-lab/ethan/"+leaf for leaf in ("collect.py", "prepare.py", "README.md",
                                                          "test_collect.py", "test_prepare.py", "memory.py", "test_memory.py")}:
        return "A05 Q01 Q03 R04", ["tools/forge-lab/ethan/test_collect.py", "tools/forge-lab/ethan/test_prepare.py",
                                   "tools/forge-lab/ethan/test_memory.py"]
    if path in {"tools/forge-lab/audit_pack_audio_content.py", "tools/forge-lab/test_shell_pins.py"}:
        return "C01 C02 C03 C04 C05 A04", ["tools/forge-lab/test_shell_pins.py", "tools/forge-lab/test_audio_selection_witness.py"]
    if path in {"tools/forge-lab/retirement_memory.py", "tools/forge-lab/test_retirement_memory.py",
                "tools/forge-lab/retirement_review.py", "tools/forge-lab/test_retirement_review.py",
                "tools/forge-lab/repeated-observations.md"}:
        return "R03 R04 Q02", ["tools/forge-lab/test_retirement_memory.py", "tools/forge-lab/test_qa_memory.py",
                               "tools/forge-lab/test_retirement_review.py"]
    if path in {"tools/forge-lab/deduplicate_qa_backups.py", "tools/forge-lab/test_dedup_review.py"}:
        return "A02 A03 A07", ["tools/forge-lab/test_dedup_review.py"]
    if path in {"tools/forge-lab/qa_attempt.py", "tools/forge-lab/test_qa_evidence.py"}:
        return "A02 R01 R03 R04", ["tools/forge-lab/test_qa_evidence.py",
                                   "tools/forge-lab/test_mission_performance.py"]
    if path in {"tools/forge-lab/perf_capture.py", "tools/forge-lab/test_perf_capture.py",
                "tools/forge-lab/perf-capture.md"}:
        return "R04 A03 Q02", ["tools/forge-lab/test_perf_capture.py", "tools/forge-lab/test_mission_performance.py"]
    if path in {"tools/forge-lab/population_d10_d12_scale.py", "tools/forge-lab/test_population_d10_d12_scale.py"}:
        return "G02 G04 R05 A03", ["tools/forge-lab/test_population_d10_d12_scale.py"]
    if path in {"tools/forge-lab/visual_asset_audit.py", "tools/forge-lab/test_visual_asset_audit.py"}:
        return APPEARANCE_OWNERS, [*APPEARANCE_CHECKS, "tools/forge-lab/test_visual_asset_audit.py"]
    if path == "tools/forge-lab/test_competing_hirc.py":
        return APPEARANCE_OWNERS, [*APPEARANCE_CHECKS, "tools/forge-lab/test_competing_hirc.py"]
    if path in {"tools/forge-lab/population_respawns.py", "tools/forge-lab/test_population_respawns.py"}:
        return "R05 A03", ["tools/forge-lab/test_population_respawns.py"]
    if path in {"tools/title-fields-25480438.json", "tools/audit-localization-catalogue.py",
                "tools/forge-lab/test_title_fields.py"}:
        return "C08 A07", ["tools/forge-lab/test_title_fields.py",
                           "forge-mods/starwars-localization/tests/starwars_localization_test.c"]
    if path in {"tools/forge-lab/" + leaf for leaf in ("ordinary_journey.py", "ordinary_windows.py",
                "ordinary_return.py", "ordinary-journey.md", "journey_coverage.py", "test_ordinary_return.py",
                "test_ordinary_journey.py")}:
        return "A03 R03 R06", ["tools/forge-lab/test_ordinary_return.py", "tools/forge-lab/test_ordinary_journey.py",
                               "tools/forge-lab/test_qa_input_receipts.py"]
    if path in {"tools/forge-lab/diagnostic_revisits.py", "tools/forge-lab/test_diagnostic_revisits.py"}:
        return "R04 R06 A03", ["tools/forge-lab/test_diagnostic_revisits.py", "tools/forge-lab/test_paired_performance.py"]
    if path in {"tools/forge-lab/paired_performance.py", "tools/forge-lab/test_paired_performance.py"}:
        return "R04 Q02", ["tools/forge-lab/test_paired_performance.py", "tools/forge-lab/test_mission_performance.py"]
    if path in {"tools/forge-lab/mission_performance.py", "tools/forge-lab/test_mission_performance.py"}:
        return "R01 R04 Q02", ["tools/forge-lab/test_perf_capture.py", "tools/forge-lab/test_mission_performance.py"]
    if path in {"tools/forge-lab/audit_character_audio.py", "tools/forge-lab/test_character_host.py",
                "tools/empire-forge/build_salute_wav.py"}:
        return "C04 A04", ["tools/forge-lab/test_character_host.py", "tools/forge-lab/test_character_evidence.py"]
    if path in {"tools/forge-lab/diagnostic_transition.py", "tools/forge-lab/test_diagnostic_transition.py"}:
        return "R03 R04 R06 A03", ["tools/forge-lab/test_diagnostic_transition.py"]
    if path in {"tools/forge-lab/surface_exposure.py", "tools/forge-lab/test_surface_exposure.py"}:
        return "R04 A04 C01 C02", ["tools/forge-lab/test_surface_exposure.py"]
    if path in {"tools/forge-lab/release_review.py", "tools/forge-lab/test_release_review.py",
                "tools/forge-lab/release-review.md"}:
        return "A07 Q04", ["tools/forge-lab/test_release_review.py", *RELEASE_CHECKS]
    if path in {"telemetry/src/index.ts", "telemetry/src/schema.ts", "telemetry/src/ui.ts",
                "telemetry/migrations/0003_launcher_events.sql", "telemetry/migrations/0004_squad_presence.sql",
                "telemetry/migrations/0005_after_action_reports.sql",
                "telemetry/migrations/0006_presence_theater_enemy.sql",
                "telemetry/test/report-privacy.test.ts", "telemetry/test/schema.test.ts", "telemetry/test/worker.test.ts"}:
        return "R08 R03 A07", ["telemetry/test/report-privacy.test.ts", "telemetry/test/schema.test.ts",
                               "telemetry/test/worker.test.ts"]
    if path in {"tools/build-pack-deltas.py", "tools/sign-release.ps1"}:
        return "R07 C03 C06 Q03 A07", ["Clonedivers.Tests/StorageTests.cs", *RELEASE_CHECKS]
    if path in {"tools/publish-app.ps1", "tools/publish-pack.ps1", "tools/test-publish-pack.ps1"}:
        return "Q03 A07", ["tools/test-publish-pack.ps1", *RELEASE_CHECKS]
    if path in {"tools/publish-tested-assets.ps1", "tools/test-publish-tested-assets.ps1"}:
        return "Q03 A07", ["tools/test-publish-tested-assets.ps1", *RELEASE_CHECKS]
    if path in {"tools/build-forge-companion.ps1", "tools/test-forge-companion.ps1"}:
        return "Q03 A07", ["tools/test-forge-companion.ps1", *RELEASE_CHECKS]
    if path == "Clonedivers/HellForgeWarbonds.cs":
        return "R08 C09", ["Clonedivers.Tests/WarbondTests.cs", "Clonedivers.Tests/AccountSyncTests.cs"]
    if path in {"Clonedivers.Tests/SessionMemoryTests.cs", "Clonedivers.Tests/UltrakillPerfTests.cs",
                "Clonedivers.Linux.Tests/Program.cs"}:
        return "A02 R03 R04", ["Clonedivers.Tests/SessionMemoryTests.cs", "Clonedivers.Linux.Tests/Program.cs",
                               *RELEASE_CHECKS]
    if path in {"tools/forge-lab/rebuild_comparison.py", "tools/forge-lab/test_rebuild_comparison.py",
                "tools/forge-lab/pack-comparison.md"}:
        return "R04 R07 C03 C06", ["tools/forge-lab/test_rebuild_comparison.py"]
    if path in {"tools/forge-lab/landing_timing.py", "tools/forge-lab/test_landing_timing.py",
                "tools/forge-lab/landing-timing.md"}:
        return "R01 R04 R05 W02", ["tools/forge-lab/test_landing_timing.py"]
    if path in {"tools/forge-lab/pressure_admission.py", "tools/forge-lab/test_pressure_admission.py",
                "tools/forge-lab/pressure-admission.md"}:
        return "G01a G02 G05 R02", ["tools/forge-lab/test_pressure_admission.py"]
    if path in CLIENT:
        tests = CLIENT_CHECKS[parts[0]]
        if "L02a" in CLIENT[path].split():
            tests = [*tests, "Clonedivers.Tests/LauncherRedesignTests.cs"]
        if path in {"Clonedivers/ProcessMemorySampler.cs", "Clonedivers.Linux/LinuxForgeHost.cs",
                    "Clonedivers.Linux/LinuxSupport.cs"}:
            tests = [*tests, "Clonedivers.Tests/SessionMemoryTests.cs", "Clonedivers.Linux.Tests/Program.cs"]
        for item in CLIENT_EXTRA_TESTS.get(path, ()):
            if item not in tests:
                tests = [*tests, item]
        return CLIENT[path], tests
    if path in V25_FILES:
        owners, tests = V25_FILES[path]
        return owners, list(tests)
    if path in CIS_FLEET_FILES:
        return "W03 W03b R02 R04", list(CIS_FLEET_TESTS)
    if path.startswith("forge-mods/") and len(parts) >= 3 and parts[1] in COMPONENTS:
        folder = parts[1]
        if folder == "shared":
            return COMPONENTS[folder], [*mod_tests("chaos-invasions"), *mod_tests("faster-corpse-cleanup"),
                                        *mod_tests("heavy-seaf-presence")]
        tests = mod_tests(folder)
        if parts[2] == "hellforge-mod.json":
            tests = [*tests, *CATALOG_CHECKS]
        return COMPONENTS[folder], tests
    # A previous RC can contain revisions that never shipped. Keep the reviewed
    # allowlists for files present in the target tree.
    if (re.fullmatch(r"Clonedivers/Resources/forge-gameplay-build25480438-r(?:2[2-8]|30|31|32|33|34)\.json", path)
            or deleted and re.fullmatch(r"Clonedivers/Resources/forge-gameplay-build25480438-r[0-9]+\.json", path)):
        return "L01a A07 R08", CATALOG_CHECKS
    if (re.fullmatch(r"Clonedivers/Resources/hellforge-(?:clones-r(?:30|31|41|42|44|45|46|47|48|49|50|51|52|54|55|56)|empire-r(?:59|60|64|65|66|67|68|69|70|72|73|74|75))\.json", path)
            or deleted and re.fullmatch(r"Clonedivers/Resources/hellforge-(?:clones|empire)-r[0-9]+(?:-[a-z0-9]+)*\.json", path)):
        return APPEARANCE_OWNERS, APPEARANCE_CHECKS
    if path in {"README.md", "manifest.json", "manifest-v3.json", "manifest-v3-current.json",
                ".gitattributes", ".github/workflows/forge-packages.yml",
                ".github/workflows/forge-readiness.yml", ".github/workflows/linux-launcher.yml",
                ".github/workflows/nightly-link-check.yml", "docs/STATUS.md",
                "docs/FORGE-MIGRATION.md", "docs/forge-preset-build25480438.json",
                "docs/releases/linux-v2.4.0.md", "docs/releases/v2.4.0.md",
                "docs/releases/linux-v2.5.0.md", "docs/releases/v2.5.0.md",
                "docs/releases/linux-v2.5.1.md", "docs/releases/v2.5.1.md",
                "docs/releases/linux-v2.5.2.md", "docs/releases/v2.5.2.md",
                "docs/releases/linux-v2.5.3.md", "docs/releases/v2.5.3.md",
                "docs/releases/linux-v2.5.4.md", "docs/releases/v2.5.4.md",
                "docs/releases/linux-v2.5.5.md", "docs/releases/v2.5.5.md",
                "docs/releases/linux-v2.6.0.md", "docs/releases/v2.6.0.md",
                "docs/releases/linux-v2.6.1.md", "docs/releases/v2.6.1.md",
                "docs/releases/linux-v2.7.0.md", "docs/releases/v2.7.0.md",
                "docs/releases/linux-v2.8.0.md", "docs/releases/v2.8.0.md",
                "docs/releases/linux-v2.9.0.md", "docs/releases/v2.9.0.md",
                "docs/SEAF-COMPATIBILITY-PERMISSION.md", "docs/FORGE-MOD-COVERAGE.md",
                "docs/DEVELOPING.md", "docs/FORGE.md", "docs/LINUX.md", "docs/TEAM-SETUP.md",
                "docs/HELLFORGE-SQUAD-ACCEPTANCE.md", "docs/PLAYTEST.md", "docs/PERFORMANCE-TESTING.md",
                "docs/AUTOMATIC-PERFORMANCE-REPORTS.md", "docs/PUBLISHING.md", "tools/qa-forge-package.sh"}:
        return "Q03 A07", RELEASE_CHECKS
    if path.startswith(("tools/forge-lab/", "docs/maintenance/")) or parts[0] in {
            "Clonedivers.Tests", "Clonedivers.ForgeBridge.Tests", "Clonedivers.Linux.Tests"}:
        require(path.endswith((".cs", ".csproj", ".py", ".csv", ".json", ".md", ".ps1", ".patch",
                               ".txt", ".sh", ".c", ".pyi")), f"unrecognized test file {path}")
        return "A02 A07", RELEASE_CHECKS
    if "/".join(parts[:-1]) in {"tools", "tools/empire-forge"} and parts[-1] in {
            "build_eweb_visual.py", "verify_lambda_surface.py",
            "wwise-routing-wrapped-native-v1.json",
            "wwise-routing-r30-r59.json", "wwise-routing-r31-r60.json", "build-wwise-audio-packs.py", "hd2-bank-rebase.py",
            "rebase-player-audio.py", "repair-extraction-voices.py", "test-hd2-bank-rebase.py", "test-wwise-routes.py",
            "verify-wwise-audibility.py", "wwise-audio-packs.md", "wwise_routes.py"}:
        return APPEARANCE_OWNERS, [*APPEARANCE_CHECKS, "tools/test-hd2-bank-rebase.py",
                                   "tools/test-wwise-routes.py", "tools/forge-lab/test_competing_hirc.py"]
    if path in {"tools/qa-d12-session.py", "tools/test-qa-d12-session.py"}:
        return "A02 R06", ["tools/test-qa-d12-session.py"]
    raise ValueError(f"unowned change {path}")


def git(*args: str) -> bytes:
    return subprocess.check_output(["git", *args], cwd=ROOT, timeout=120)


def revision(name: str) -> str:
    require(bool(re.fullmatch("[a-f0-9]{40}|HEAD", name)), "use an immutable commit or HEAD")
    return git("rev-parse", "--verify", name + "^{commit}").decode("ascii").strip()


def source_delta(base: str, target: str, required: list[str]) -> dict:
    # Compare only committed trees. Separate current working files can never be
    # silently attributed to this snapshot. Git's hashes are repository IDs.
    require(revision(base) == base and revision(target) == target, "unbound revision")
    def tree(commit):
        entries = {}
        for record in git("ls-tree", "-r", "-z", commit).split(b"\0"):
            if not record:
                continue
            info, name = record.split(b"\t", 1)
            mode, kind, oid = info.decode("ascii").split()
            entries[name.decode()] = [mode, kind, oid]
        return entries
    a, b = tree(base), tree(target)
    changed = {}
    for name in sorted(set(a) | set(b)):
        if a.get(name) == b.get(name):
            continue
        owners, tests = describe(name, deleted=name not in b)
        require(set(owners.split()) <= set(required), f"unsupported owner {name}")
        if name in b:
            require(b[name][0] in ("100644", "100755") and b[name][1] == "blob", f"non-file {name}")
        require(all(t in b and b[t][1] == "blob" for t in tests), f"missing tests for {name}")
        changed[name] = {"old": a.get(name), "new": b.get(name), "rows": owners.split(),
                         "tests": {t: b[t][2] for t in tests}}
    return changed


def object_at(commit: str, rel: str) -> dict:
    return json.loads(git("show", f"{commit}:{rel}"))


def pins(commit: str) -> dict:
    """Follow embedded resource names rather than choosing the largest file name."""
    import xml.etree.ElementTree as ET
    result = {}
    for project in CLIENT_CHECKS:
        doc = ET.fromstring(git("show", f"{commit}:{project}/{project}.csproj"))
        names = {}
        for tag in doc.iter("EmbeddedResource"):
            logical = tag.attrib.get("LogicalName", "")
            if logical not in {"Clonedivers.HellForge.Manifest.json", "Clonedivers.HellForge.Empire.Manifest.json",
                               "Clonedivers.Forge.Gameplay.json"}:
                continue
            require(logical not in names, f"duplicate pin in {project}")
            leaf = tag.attrib["Include"].replace("\\", "/").split("/")[-1]
            require(bool(re.fullmatch("[a-z0-9.-]+[.]json", leaf)), f"invalid resource in {project}")
            kind = "empire" if "Empire" in logical else "gameplay" if "Gameplay" in logical else "commandos"
            require(kind not in names, f"multiple resources for {kind}")
            names[kind] = "Clonedivers/Resources/" + leaf
        require(set(names) == {"commandos", "empire", "gameplay"}, f"missing pins for {project}")
        if result:
            require(names == result, f"resource mismatch for {project}")
        result = names
    return result


def resources(commit: str) -> dict:
    files = pins(commit)
    catalog = object_at(commit, files["gameplay"])
    appearance = {m: object_at(commit, files[m])["pack"] for m in ("commandos", "empire")}
    require(all(x["gameBuild"] == catalog["GameBuild"] for x in appearance.values()), "game version mismatch")
    return {"source": commit, "resources": files, "catalog": catalog, "identity": identity(catalog),
            "appearance": appearance}


def changed_content(versions: list[dict], flags: dict) -> dict:
    require(set(flags) == set(FLAGS)
            and all(type(v) is bool and v is EXPECTED_FLAGS[k] for k, v in flags.items()),
            "unknown, missing or mismatched feature flag state")
    require(len(versions) == 3, "need production, control and candidate")
    prod, control, latest = versions
    cfg = policy()
    require(prod["source"] == cfg["production"]["source"] and control["source"] == cfg["control"]["source"]
            and all(s["identity"]["match"] == cfg[k]["match"] for s, k in zip(versions, ("production", "control"))),
            "unexpected baseline")
    check_identity(latest["identity"], [x["identity"] for x in versions[:2]])
    removed = {k for k, v in MEMBERSHIP.items() if v["change"] == "removed"}
    added = {k: v for k, v in MEMBERSHIP.items() if v["change"] == "added"}
    require(set(MEMBERSHIP) == removed | set(added) and all(v["folder"] in MOD_TEST for v in MEMBERSHIP.values()),
            "invalid membership review")
    reviewed = [mid for mid in control["catalog"]["Order"] if mid not in removed]
    for mid, entry in added.items():
        require(mid not in reviewed and entry["after"] in reviewed, f"invalid addition {mid}")
        reviewed.insert(reviewed.index(entry["after"]) + 1, mid)
    require(control["catalog"]["Order"] == prod["catalog"]["Order"] and set(removed) <= set(prod["catalog"]["Order"])
            and latest["catalog"]["Order"] == reviewed, "unreviewed mod order")
    mods = [{a["Id"]: a for a in s["catalog"]["Artifacts"]} for s in versions]
    require(mods[0].keys() == mods[1].keys() and set(removed) <= mods[1].keys()
            and mods[2].keys() == (mods[1].keys() - removed) | set(added), "unreviewed mod membership")
    require(("clonedivers.doubled-stratagems" in mods[2]) is flags["doubleStratagem"],
            "doubleStratagem flag disagrees with gameplay catalog")
    check_r34_pins(latest["catalog"])
    mod_plan = {}
    membership = {}
    for mid, entry in MEMBERSHIP.items():
        folder = entry["folder"]
        membership[mid] = {"change": entry["change"], "reason": entry["reason"], "rows": COMPONENTS[folder].split(),
                           "tests": mod_tests(folder) + CATALOG_CHECKS}
    for mid, art in mods[2].items():
        if mid in added:
            folder = added[mid]["folder"]
            mod_plan[mid] = {"artifact": art, "previous": [], "rows": COMPONENTS[folder].split(),
                             "tests": mod_tests(folder) + CATALOG_CHECKS,
                             "fromControl": True, "fromProduction": True}
            continue
        prior = [m[mid] for m in mods]
        require(len({a.get("Optional", False) for a in prior}) == 1, f"option changed {mid}")
        require(len({a["Name"] for a in prior}) == 1, f"name changed {mid}")
        require(len({"gameplay false" in a["Source"].lower() for a in prior}) == 1, f"scope changed {mid}")
        require(len({v["Version"] for v in prior}) == len({v["ContentHash"] for v in prior})
                == len({v["Sha256"] for v in prior}), f"version, bytes or Forge identity mismatched for {mid}")
        folder = next((k for k in MOD_TEST if art["Url"].rsplit("/", 1)[-1].casefold().startswith(k+"-")), None)
        if mid == "local.heavy-seaf-presence":
            folder = "heavy-seaf-presence"
        # Moving an unchanged archive to the new tag is not a source change.
        # Only the approved prefix may change, never the filename or any other field.
        relocated = [dict(old, Url=R34_RELEASE + old["Url"].rsplit("/", 1)[-1])
                     if art["Url"].startswith(R34_RELEASE) else old for old in prior[:2]]
        changed = art != relocated[0]
        require(not changed or folder in MOD_TEST, f"unowned archive {mid}")
        owners = COMPONENTS[folder].split() if folder else ["L01a"]
        tests = (mod_tests(folder) if folder else []) + CATALOG_CHECKS
        mod_plan[mid] = {"artifact": art, "previous": [x["Sha256"] for x in prior[:2]], "rows": owners,
                         "tests": tests, "fromControl": art != relocated[1], "fromProduction": changed}
    appearance_plan = {}
    for mode in ("commandos", "empire"):
        packs = [v["appearance"][mode] for v in versions]
        hashes = [{f["sha256"] for f in p["files"]} for p in packs]
        files = {}
        for row in packs[2]["files"]:
            key, size = row["sha256"], row["size"]
            require(bool(re.fullmatch(r"[0-9a-f]{64}", key)) and type(size) is int and size >= 0, "bad asset")
            require(size == files.get(key, size), "ambiguous asset size")
            files[key] = size
        require(packs[2]["options"] == packs[1]["options"], f"unreviewed pack defaults {mode}")
        appearance_plan[mode] = {
            "version": packs[2]["version"], "files": files, "manifest": latest["resources"][mode],
            "defaults": packs[2]["options"], "rows": APPEARANCE_OWNERS.split(), "tests": APPEARANCE_CHECKS,
            "fromControl": sorted(hashes[2]-hashes[1]), "fromProduction": sorted(hashes[2]-hashes[0]),
            "removedSinceControl": sorted(hashes[1]-hashes[2]), "removedSinceProduction": sorted(hashes[0]-hashes[2]),
            "content": digest(packs[2]),
        }
    return {"mods": mod_plan, "membership": membership, "packs": appearance_plan,
            "flags": dict(flags),
            "promoted25": {k: flags[k] for k in sorted(PROMOTED_FLAGS)},
            "mandatoryOff": {k: flags[k] for k in sorted(MANDATORY_OFF_FLAGS)},
            "identities": [v["identity"] for v in versions],
            "catalog": digest(latest["catalog"]), "order": latest["catalog"]["Order"]}


def snapshot() -> dict:
    scope = baseline_scope()
    config = policy()
    current = revision("HEAD")
    commits = [config[k]["source"] for k in ("production", "control")] + [current]
    full = scope["routes"]["full"]
    sources = source_delta(commits[0], current, full["required"])
    control_paths = set(source_delta(commits[1], current, full["required"]))
    for path, item in sources.items():
        item["fromControl"] = path in control_paths
    history = [resources(h) for h in commits]
    full.update({"baseline": commits[1], "production": commits[0], "revision": current,
                 "changedSources": sources, "changesRelativeToControl": sorted(control_paths),
                 "content": changed_content(history, dict(EXPECTED_FLAGS))})
    scope["routes"]["repair"].update({
        "baseline": commits[0], "references": config["production"]["releases"],
        "backports": [], "suspended": True, "reason": "No separately isolated, rebuilt and qualified repair.",
        "identity": history[0]["identity"], "publishedDefaults": history[0]["catalog"]["Order"],
        "excludedFullPayloads": sorted(sources),
    })
    return scope


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    doc = snapshot()
    save_once(args.out, doc)
    print("Scope", digest(doc), "source", doc["routes"]["full"]["revision"], "release held")
