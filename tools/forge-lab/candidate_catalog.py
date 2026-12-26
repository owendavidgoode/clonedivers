"""Rebuild the r32 QA catalog from the published r31 catalog, checked source packages and official Forge content hashes.

This command never publishes, installs, downloads, or modifies a profile. Run from a
clean source checkout after the component builds. With --archives, verify all 19
local QA inputs. Only the 13 ZIPs assigned to PLANNED belong in upload staging.
Check changed packages against their sources. Reviewed membership changes come from scope_ledger.MEMBERSHIP.
"""
from __future__ import annotations

import argparse
from copy import deepcopy
import hashlib
import json
from pathlib import Path, PurePosixPath
import subprocess
import zipfile

from qa_manifest import RESOURCES, check_identity, identity, policy, read, require, sha
from scope_ledger import MEMBERSHIP, R33_RELEASE as PLANNED, check_r33_pins

REPO = RESOURCES.parents[1]

# Keep the exact r30 URLs for these six artifacts. The others move to the new tag.
KEEP_EXISTING_URL = {
    # Direct from the authors. Guard Dogs prohibits mirroring.
    "pack.6f1d2c8e-5a47-4b93-9e0a-3c7b1f4d8a21",  # Smarter Guard Dogs & Sentries
    "pack.612eaf70-d682-43c7-9efd-16dcc695f977",  # Bingus Shared Loader
    # Already published in forge-gameplay-build25480438-r5.
    "local.hf-shared-dispatcher",
    "local.operation-reroller",
    "local.mod-9fd7880666f6",
    # VPM Compat is already on forge-mods-2026-12-12.
    "cowboybingus.vanilla-plus-megapack",
}

# Changes relative to the r22 control baseline. IDs refer to the immutable execution
# plan, independent of file or version names.
CHANGES = {
    "clonedivers.empire-atst-writer": ("empire-atst-writer", "0.2.14", "W06 C06",
                                        "Soften AT-ST procedural stomp amplitude, reject unreachable ankle planes and expand 3D wreck hull collapse"),
    "clonedivers.empire-camera-pullback": ("empire-camera-pullback", "0.1.16", "W05 W06 C07",
                                               "Align AT-TE weapon aim during zoom, improve weapon mount detection and charge safety watchdog to render-thread CPU cycles"),
    "clonedivers.empire-lego-yoda": ("empire-lego-yoda", "0.3.3", "C04",
                                     "Support potato256 Stormtrooper Salute chest hashes and gate salute latch on verified SND_NOSTOP playback and cooldown"),
    "clonedivers.lego-compact-leaf-writer": ("lego-compact-leaf-writer", "0.2.13", "C06",
                                               "Refresh compact garment ownership during a local avatar handoff"),
    "clonedivers.clean-exit": ("clean-exit", "0.3.9", "R01 R02 R03",
                               "Add lock-free 16-slot co-op flight-recorder breadcrumbs for ship-join freezes and host-departure drops alongside VirtualQuery cache filters"),
    "clonedivers.empire-tie-switch": ("empire-tie-switch", "0.4.9", "C05 W01 R04",
                                      "Check base, repaired and legacy Empire profiles in order and retain Republic fallback"),
    "clonedivers.titanfall-walker-hud": ("titanfall-walker-hud", "0.2.1", "W05 W06",
                                         "Add subtle AT-TE and AT-ST cockpit systems-online comm chirp with 2s tacticalRadioComms hot-reload on Imperial 106-node and Republic 198-node walkers"),
    "clonedivers.starwars-localization": ("starwars-localization", "0.2.26", "C03 C04 C08 C09 R06 R07",
                                          "Align Empire r72 Armory labels, localize enemy and outpost names and ship prefixes, and remove debug citations"),
    "vibeslacker.dedicated-melee-slot": ("dedicated-melee-slot", "1.5.2-clonedivers.18", "C07 R02 R04",
                                         "Anchor Drop Prep melee badge below Ready Up, switch picker toggle to F6 and repair Entrenchment Tool discovery"),
    "clonedivers.chaos-invasions": ("chaos-invasions", "0.5.107", "R01 R02 R04 R05 R06 G01a G02 G03 G04 G05 G06 W01 W03 W04 W05",
                                    "Add subtle Star Wars Tactical Radio & Holocomm callouts, skybox capital-ship takedown triggers and co-op joiner replication alongside Battle Director 2s hot-reload"),
    "local.faster-corpse-cleanup": ("faster-corpse-cleanup", "1.0.6-clonedivers.22", "R02 R04 G03",
                                    "Pause cleanup during squad wipes and mission transitions, protect visible wrecks and accept legacy galactic-civil-war host options"),
    "cowboybingus.vanilla-plus-megapack": ("vpm-compat", "0.2.1-clonedivers.5", "G08",
                                           "CowboyBingus compatibility adapter with bounded retries for unreadable startup data"),
    "local.heavy-seaf-presence": ("heavy-seaf-presence", "1.2.0-clonedivers.48", "R01 R02 R04 R05 W01 W02 W05",
                                  "Add Dynamic Battle Director escalation, adaptive wave ceilings, behind-enemy-lines dropship suppression and 2s host hot-reload"),
    "clonedivers.doubled-stratagems": ("doubled-stratagems", "0.2.1", "X01 R06 A07",
                                       "Choose up to nine unique stratagems in a 5+4 D11 and D12 Drop Prep grid with a vertical mission HUD"),
}
DEATH_WAVE = "audio/classic-lego-yoda-death.wav"
DEATH_SHA = "f5f49f73e435113295fef77add8c4941b2b6fd7f0c1958ba1a8b3a9d038f4cef"
VENDOR = "420d881fd496acbc6fa630b9d8af6b3e8ee1bc2d5f2c9ee7fab0066892024e1b"
GENERATED = {"LICENSE", "UPSTREAM-README.md", "hellforge-mod.json", "icon.png",
             "vendor/vanilla_plus_megapack.dll", "vpm_compat.dll"}


def package_path(mod_id: str, root: Path = REPO) -> Path:
    folder, version, _, _ = CHANGES[mod_id]
    base = "Clonedivers-Heavy-SEAF" if folder == "heavy-seaf-presence" else folder
    return root / "forge-mods" / folder / "dist" / f"{base}-{version}.zip"


def archive_inputs(path: Path, folder: Path, mid: str, version: str) -> dict:
    """Check every member against its source or a named build output. Never extract."""
    expected_root = "heavy" if folder.name == "heavy-seaf-presence" else folder.name
    member_hashes = {}
    with zipfile.ZipFile(path) as z:
        require(0 < len(z.infolist()) <= 256 and sum(x.file_size for x in z.infolist()) <= 64 * 1024 * 1024,
                "unexpected source package size")
        for a in z.infolist():
            name = a.filename
            parts = PurePosixPath(name).parts
            require(not a.is_dir() and len(parts) > 1 and parts[0] == expected_root
                    and all(s not in {"", "..", "."} for s in name.split("/")) and "\\" not in name and ":" not in name
                    and (a.external_attr >> 16) & 0o170000 != 0o120000, f"unexpected member {name}")
            inner = "/".join(parts[1:])
            require(inner.casefold() not in member_hashes, f"duplicate member {inner}")
            data = z.read(a)
            member_hashes[inner.casefold()] = hashlib.sha256(data).hexdigest()
            if folder.name == "vpm-compat" and inner in GENERATED:
                if inner == "vendor/vanilla_plus_megapack.dll":
                    require(member_hashes[inner] == VENDOR, "vendor DLL changed")
                if inner == "vpm_compat.dll":
                    require((folder/"build"/inner).read_bytes() == data, "stale compatibility binary")
                continue
            # The original cue is supplied separately to the private pack builder.
            if mid == "clonedivers.empire-lego-yoda" and inner == DEATH_WAVE:
                require(member_hashes[inner] == DEATH_SHA, "wrong local death cue")
                continue
            source = folder / inner
            if inner in {"src/clonedivers_em_layout.h", "src/clonedivers_host_options.h"} and not source.exists():
                source = folder.parent / "shared" / source.name
            require(source.resolve().is_relative_to(folder.parent.resolve()) and source.read_bytes() == data,
                    f"{mid} changed or missing source {inner}")
        manifest = json.loads(z.read(expected_root + "/hellforge-mod.json"))
    require(manifest["id"] == mid and manifest["version"] == version, f"wrong package {mid}")
    if mid == "clonedivers.empire-lego-yoda":
        require(member_hashes.get(DEATH_WAVE) == DEATH_SHA, "missing local death cue")
    if folder.name == "vpm-compat":
        require({x.casefold() for x in GENERATED}.issubset(member_hashes), "incomplete adapter package")
    return {"members": member_hashes, "manifest": manifest}


def content_hash(cli: Path, path: Path) -> str:
    require(sha(cli) == policy()["runtime"]["sha256"]["app/cli/HellForge.Cli.exe"], "unqualified CLI")
    got = subprocess.check_output([cli.resolve(strict=True), "mod-hash", "--mod", path.resolve(strict=True)],
                                  cwd=cli.resolve().parents[2], timeout=120)
    digest = json.loads(got)["hash"]
    require(len(digest) == 64 and all(x in "0123456789abcdef" for x in digest), "invalid Forge hash")
    return digest


def assign_download_urls(catalog: dict, previous: dict) -> None:
    """Apply the r33 hosting policy to verified artifacts without changing their identities."""
    prior = {a["Id"]: a for a in previous["Artifacts"]}
    for art in catalog["Artifacts"]:
        mid = art["Id"]
        if mid in KEEP_EXISTING_URL:
            require(art["Sha256"] == prior[mid]["Sha256"], f"changed archive cannot reuse the old URL: {mid}")
            art["Url"] = prior[mid]["Url"]
        else:
            art["Url"] = PLANNED + art["Url"].rsplit("/", 1)[-1]
    check_r33_pins(catalog)


def generate(cli: Path, root: Path = REPO, archives: Path | None = None) -> tuple[dict, dict]:
    resources = root / "Clonedivers/Resources"
    bases = [read(resources/f"forge-gameplay-build25480438-r{v}.json") for v in (21, 22, 23, 24, 25, 26, 27, 28, 30, 31, 32)]
    result = deepcopy(bases[-1])
    require(result["Id"] == "build25480438-r32", "wrong base")
    result["Id"] = "build25480438-r33"
    existing_ids = {a["Id"] for a in result["Artifacts"]}
    removed = {k for k, v in MEMBERSHIP.items() if v["change"] == "removed"} & existing_ids
    result["Artifacts"] = [a for a in result["Artifacts"] if a["Id"] not in removed]
    result["Order"] = [mid for mid in result["Order"] if mid not in removed]
    for mid, entry in MEMBERSHIP.items():
        if entry["change"] == "added" and mid not in existing_ids:
            require(mid in CHANGES and mid not in result["Order"], f"unreviewed addition {mid}")
            result["Artifacts"].append({"Id": mid, "Name": "", "Version": "", "Url": "", "Bytes": 0, "Sha256": "",
                                        "ContentHash": "", "Source": "", "Optional": entry["optional"]})
            result["Order"].insert(result["Order"].index(entry["after"]) + 1, mid)
    witnesses = {}
    for art in result["Artifacts"]:
        mid = art["Id"]
        if mid not in CHANGES or art["Version"] == CHANGES[mid][1]:
            leaf = art["Url"].rsplit("/", 1)[-1]
            if archives is not None:
                path = archives / leaf
                require(path.stat().st_size == art["Bytes"] and sha(path) == art["Sha256"]
                        and content_hash(cli, path) == art["ContentHash"], f"wrong staged archive for {mid}")
            continue
        path = package_path(mid, root)
        if archives is not None:
            path = archives / path.name
        name, version, owners, description = CHANGES[mid]
        check = archive_inputs(path, root / "forge-mods" / name, mid, version)
        added = not art["Version"]
        gameplay = check["manifest"].get("gameplay", True) if added else "gameplay false" not in art["Source"].lower()
        require(check["manifest"].get("gameplay", True) is gameplay, f"scope change in {mid}")
        flag = "gameplay true" if gameplay else "gameplay false, per-player"
        digest = content_hash(cli, path)
        require(art["Version"] != version and art["ContentHash"] != digest and art["Sha256"] != sha(path),
                f"unversioned, repacked or unchanged component {mid}")
        art.update(Version=version, Url=path.name, Bytes=path.stat().st_size, Sha256=sha(path),
                   ContentHash=digest, Source=f"{description} ({version}, {flag})")
        if added:
            art["Name"] = check["manifest"]["name"]
        witnesses[mid] = {"owners": owners.split(), "archive": art["Sha256"], "content": digest,
                          "members": check["members"]}
    require(witnesses, "no changed component")
    assign_download_urls(result, bases[-1])
    check_identity(identity(result), [identity(doc) for doc in bases])
    return result, witnesses


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", required=True, type=Path)
    parser.add_argument("--out", type=Path, required=True, help="fresh local QA directory")
    parser.add_argument("--archives", type=Path, help="all 19 local QA ZIPs, named as in the catalog")
    args = parser.parse_args()
    result, witnesses = generate(args.cli, archives=args.archives)
    args.out.mkdir(parents=True, exist_ok=False)
    for leaf, doc in ((f"forge-gameplay-{result['Id']}.json", result), ("sources.json", witnesses)):
        (args.out / leaf).write_text(json.dumps(doc, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")
    print(identity(result), sum(a["Bytes"] for a in result["Artifacts"]))


if __name__ == "__main__":
    main()
