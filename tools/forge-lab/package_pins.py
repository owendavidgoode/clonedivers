"""Cross-check the private package metadata against the three actual project inputs."""
from __future__ import annotations

import argparse
from copy import deepcopy
import json
from pathlib import Path
import xml.etree.ElementTree as ET

from qa_manifest import BUNDLED, HERE, PACKS, identity, read, require, sha
from scope_ledger import MEMBERSHIP

ROOT = HERE.parents[1]
PRESET = ROOT / "docs/forge-preset-build25480438.json"
RES = {"Clonedivers.Forge.Gameplay.json": "gameplay", "Clonedivers.HellForge.Manifest.json": "commandos",
       "Clonedivers.HellForge.Empire.Manifest.json": "empire"}


def selected(root: Path = ROOT) -> dict[str, Path]:
    paths = {}
    for project in ["Clonedivers", "Clonedivers.Linux", "Clonedivers.ForgeBridge"]:
        folder = root / project
        tree = ET.parse(folder / (project + ".csproj"))
        require([v.text for v in tree.iter("Version")] == ["2.5.5"], f"unexpected {project} version")
        actual = {}
        for node in tree.iter("EmbeddedResource"):
            name = node.get("LogicalName")
            if name in RES:
                key = RES[name]
                path = (folder / node.attrib["Include"].replace("\\", "/")).resolve(strict=True)
                require(key not in actual and path.parent == (root / "Clonedivers/Resources").resolve(),
                        f"unexpected {project} resource {key}")
                actual[key] = path
        require(set(actual) == set(RES.values()), f"missing {project} resources")
        require(not paths or paths == actual, f"cross-platform resource drift in {project}")
        paths = actual
    return paths


def project_preset(before: dict, inputs: dict[str, Path]) -> dict:
    result = deepcopy(before)
    catalog = read(inputs["gameplay"])
    entries = {a["Id"]: a for a in catalog["Artifacts"]}
    require(catalog["Id"] == "build25480438-r30" and
            entries["clonedivers.empire-camera-pullback"]["Version"] == "0.1.15" and
            entries["clonedivers.starwars-localization"]["Version"] == "0.2.26", "unexpected gameplay pins")
    rows = {m["Id"]: m for m in result["Mods"]}
    expected_downloads = (19 - sum(v["change"] == "removed" for v in MEMBERSHIP.values())
                          + sum(v["change"] == "added" for v in MEMBERSHIP.values()))
    require(len(entries) == len(catalog["Artifacts"]) == expected_downloads and len(rows) == len(result["Mods"])
            and set(rows) == set(entries) | set(BUNDLED) | {PACKS["empire"]}
            and catalog["Order"] + [PACKS["empire"]] == result["Order"], "unexpected preset membership")
    require(result["GameBuild"] == catalog["GameBuild"] and result["ContainsAccountData"] is False
            and result["RequiredHostingShare"] is False, "incorrect build or sharing settings")
    result["GameplayCatalog"] = catalog["Id"]
    code = identity(catalog)["match"]
    result["Qualification"] = (
        "Clonedivers 2.5.5 Windows and Linux Forge gameplay and appearance preset targeting official "
        "HellForge 0.5.0-beta, engine 0.1.58, SDK 20 and game build 25480438. Static checks only. "
        "Windows Direct3D 12, WASAPI audio, GUI, multiplayer and Linux/Proton gameplay require live verification."
    )
    total = sum(a["Bytes"] for a in entries.values())
    optional = sum(a.get("Optional", False) for a in entries.values())
    result["InstallerQualification"] = (
        f"{len(entries)} downloads ({len(entries)-optional} required and {optional} optional defaults, "
        f"{total:,} B, {code}). Every archive has independent SHA-256 and official HellForge content-hash pins."
    )
    appearance = result["Appearance"]
    for mode, section, version in (("commandos", appearance["ClonesCatalog"], "2026.12.20-r54"),
                                   ("empire", appearance, "2026.12.20-r72")):
        pack = read(inputs[mode])["pack"]
        require(pack["version"] == version, f"unexpected {mode} pack revision")
        require(pack["gameBuild"] == catalog["GameBuild"], "mixed pack builds")
        section["Catalog"] = pack["version"]
        section["CatalogSha256"] = sha(inputs[mode])
    skin = rows[PACKS["empire"]]
    skin.update(Name=f"EmpireDivers {appearance['Catalog']}",
                Source=f"Pinned Empire {appearance['Catalog']} and Clones {appearance['ClonesCatalog']['Catalog']}")
    for mid, item in entries.items():
        old = rows[mid]
        require(old.get("Optional", False) == item.get("Optional", False), f"opt-in drift {mid}")
        if old["Version"] != item["Version"] and old["Version"]:
            old["License"] = old["License"].replace(old["Version"], item["Version"])
        old.update(Version=item["Version"], ArchiveSha256=item["Sha256"], Source=item["Url"],
                   NativeContentHash=item["ContentHash"])
        if "forge-mods-2026-12-" in item["Url"]:
            old["ChangeSummary"] = item["Source"]
    return result


def check(root: Path = ROOT, archive: Path | None = None) -> dict:
    pins = selected(root)
    preset = read(root / "docs/forge-preset-build25480438.json")
    require(project_preset(preset, pins) == preset, "update the preset from reviewed project inputs")
    expected = pins["gameplay"]
    if archive:
        require(archive.is_file() and not archive.is_symlink() and sha(archive) == sha(expected),
                "staged gameplay catalog differs from the launchers")
    return {key: {"filename": file.name, "sha256": sha(file)} for key, file in pins.items()}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--staged", type=Path)
    parser.add_argument("--write-preset", action="store_true")
    args = parser.parse_args()
    if args.write_preset:
        doc = project_preset(read(PRESET), selected())
        PRESET.write_text(json.dumps(doc, ensure_ascii=False, indent=2) + "\n", encoding="utf-8", newline="\r\n")
    print(json.dumps(check(archive=args.staged), sort_keys=True))
