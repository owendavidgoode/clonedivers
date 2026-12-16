"""Rebuild the r25 QA catalog from the published r24 catalog, checked source packages and official Forge content hashes.

This command never publishes, installs, downloads, or modifies a profile. Run from a
clean source checkout after the component builds. Supply the previous catalog roots
when checking unchanged offline release files with the separate scope verifier.
Only components whose version differs from r24 are rebuilt; reviewed membership
changes come from scope_ledger.MEMBERSHIP.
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
from scope_ledger import MEMBERSHIP

REPO = RESOURCES.parents[1]
RELEASE = "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-12/"
PLANNED = "https://github.com/owendavidgoode/clonedivers/releases/download/forge-mods-2026-12-16-r25/"
STATUS = ""
HELD: dict[str, str] = {}
# Changes relative to the r22 control baseline. IDs refer to the immutable execution
# plan, independent of file or version names.
CHANGES = {
    "clonedivers.empire-atst-writer": ("empire-atst-writer", "0.2.11", "W06 C06",
                                        "Preserve verified pilot pose across rejected parent transforms and release retired walker masks"),
    "clonedivers.empire-camera-pullback": ("empire-camera-pullback", "0.1.11", "W05 W06 C07",
                                               "Walker camera and HUD handoff with mission and pose ownership checks"),
    "clonedivers.empire-lego-yoda": ("empire-lego-yoda", "0.3.2", "C04",
                                     "Support potato256 Stormtrooper Salute chest hashes and gate salute latch on verified SND_NOSTOP playback and cooldown"),
    "clonedivers.lego-compact-leaf-writer": ("lego-compact-leaf-writer", "0.2.12", "C06",
                                               "Refresh compact garment ownership during a local avatar handoff"),
    "clonedivers.clean-exit": ("clean-exit", "0.3.2", "R01 R02 R03", "Task pool guard and auditable shutdown"),
    "clonedivers.empire-tie-switch": ("empire-tie-switch", "0.4.6", "C05 W01 R04",
                                      "Verify streamed r66/r67 TIE textures and deduplicate runtime proof checks across Empire and Republic wings"),
    "clonedivers.titanfall-walker-hud": ("titanfall-walker-hud", "0.1.11", "W05 W06", "Clear walker readings on a change of rider or mission during an update"),
    "clonedivers.starwars-localization": ("starwars-localization", "0.2.20", "C03 C04 C08 C09 R06 R07",
                                          "Localize SEAF and Super Earth dialogue leaks, align Republic air labels, and clean VPM counterpart titles"),
    "vibeslacker.dedicated-melee-slot": ("dedicated-melee-slot", "1.5.2-clonedivers.15", "C07 R02 R04",
                                        "Cancel stale picker actions and retain only one unresolved picker surface"),
    "clonedivers.chaos-invasions": ("chaos-invasions", "0.5.93", "R01 R02 R04 R05 R06 G01a G02 G03 G04 G05 G06 W01 W03 W04 W05",
                                   "Localize STRATAGEM INBOUND air banners for Empire TIE and Republic LAAT/i, ARC-170, and Y-Wing sorties"),
    "local.faster-corpse-cleanup": ("faster-corpse-cleanup", "1.0.6-clonedivers.18", "R02 R04 G03",
                                    "Retire settled wreck queue ages on observed mission and host changes"),
    "cowboybingus.vanilla-plus-megapack": ("vpm-compat", "0.2.1-clonedivers.5", "G08",
                                           "CowboyBingus compatibility adapter with bounded retries for unreadable startup data"),
    "local.heavy-seaf-presence": ("heavy-seaf-presence", "1.2.0-clonedivers.39", "R01 R02 R04 R05 W01 W02 W05",
                                  "Enable Tank Hunter heavy targeting in Clone Wars by default with session-persistent toggle, transient read-failure resilience, and remote vehicle look-ahead"),
    "clonedivers.doubled-stratagems": ("doubled-stratagems", "0.1.4", "X01 R06 A07",
                                       "D11 and D12 mission bonuses with 16-slot mixed-mission objective headroom and compacted two-column stratagem HUD"),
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


def generate(cli: Path, root: Path = REPO) -> tuple[dict, dict]:
    resources = root / "Clonedivers/Resources"
    bases = [read(resources/f"forge-gameplay-build25480438-r{v}.json") for v in (21, 22, 23, 24)]
    result = deepcopy(bases[-1])
    require(result["Id"] == "build25480438-r24", "wrong base")
    result["Id"] = "build25480438-r25"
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
            continue
        path = package_path(mid, root)
        name, version, owners, description = CHANGES[mid]
        check = archive_inputs(path, root / "forge-mods" / name, mid, version)
        added = not art["Version"]
        gameplay = check["manifest"].get("gameplay", True) if added else "gameplay false" not in art["Source"].lower()
        require(check["manifest"].get("gameplay", True) is gameplay, f"scope change in {mid}")
        flag = "gameplay true" if gameplay else "gameplay false, per-player"
        digest = content_hash(cli, path)
        require(art["Version"] != version and art["ContentHash"] != digest and art["Sha256"] != sha(path),
                f"unversioned, repacked or unchanged component {mid}")
        status = " ".join(filter(None, (STATUS, HELD.get(mid))))
        suffix = f". {status}" if status else ""
        art.update(Version=version, Url=PLANNED + path.name, Bytes=path.stat().st_size, Sha256=sha(path),
                   ContentHash=digest, Source=f"{description} ({version}, {flag}){suffix}")
        if added:
            art["Name"] = check["manifest"]["name"]
        witnesses[mid] = {"owners": owners.split(), "archive": art["Sha256"], "content": digest,
                          "members": check["members"]}
    require(witnesses, "no changed component")
    check_identity(identity(result), [identity(doc) for doc in bases])
    return result, witnesses


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", required=True, type=Path)
    parser.add_argument("--out", type=Path, required=True, help="fresh local QA directory")
    args = parser.parse_args()
    result, witnesses = generate(args.cli)
    args.out.mkdir(parents=True, exist_ok=False)
    for leaf, doc in (("forge-gameplay-build25480438-r25.json", result), ("sources.json", witnesses)):
        (args.out / leaf).write_text(json.dumps(doc, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")
    print(identity(result), sum(a["Bytes"] for a in result["Artifacts"]))


if __name__ == "__main__":
    main()
