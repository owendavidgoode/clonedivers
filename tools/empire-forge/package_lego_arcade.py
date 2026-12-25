#!/usr/bin/env python3
"""Self-contained opt-in LEGO Star Wars Arcade overlay packager and verifier.

Builds and verifies:
1. Deterministic HellForge per-player overlay mod ZIP (`lego-arcade-stud-blaster-0.2.0.zip`)
   matching Clonedivers Customize -> LEGO Star Wars Arcade (`ForgeDirectorConfig.IsOptionalLegoArcadeOverlayMod`)
   with `id = "clonedivers.lego-arcade-stud-blaster"`, `gameplay = false`, `coop = "per-player"`.
2. Opt-in Empire pack manifest candidate (`opt-in-candidate/candidate.json`) gated behind
   `option = "lego-arcade"` (`default = false`), preserving all 180 standard non-LEGO selections
   verbatim while validating all 180 opt-in LEGO Arcade + Compact LEGO + Yoda/Stormtrooper Salute selections.
"""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import zipfile

import assemble_stud_blaster_candidate as assembler
import gcw_fleet
import r70_assets as A
from r70_assets import P, V, require

REPO_ROOT = A.TOOLS.parent
MOD_ID = "clonedivers.lego-arcade-stud-blaster"
MOD_NAME = "LEGO Star Wars Arcade - Classic Megaphone Stud Blaster"
MOD_VERSION = "0.2.0"
GAME_BUILD = "25480438"
ZIP_FILENAME = f"lego-arcade-stud-blaster-{MOD_VERSION}.zip"
ZIP_TIMESTAMP = (2026, 1, 1, 0, 0, 0)
DEFAULT_OUT = Path("D:/v255-staging/lego-arcade-v27")
DEFAULT_BLOB_PREFIX = "https://github.com/owendavidgoode/clonedivers/releases/download/pack-2026.12.25-lego-arcade/"
HELLFORGE_CLI = Path.home() / "Clonedivers-QA/qa/r22-24/HellForge/app/cli/HellForge.Cli.exe"


def _load_tool(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    require(spec is not None and spec.loader is not None, f"Missing tool {path}")
    mod = importlib.util.module_from_spec(spec)
    sys.modules[name] = mod
    spec.loader.exec_module(mod)
    return mod


def hellforge_mod_manifest() -> dict:
    return {
        "format": 1,
        "id": MOD_ID,
        "name": MOD_NAME,
        "version": MOD_VERSION,
        "game": GAME_BUILD,
        "description": "Opt-in LEGO Star Wars Arcade classic megaphone stud blaster with transparent red stud for Compact LEGO and Yoda/Stormtrooper Salute.",
        "gameplay": False,
        "coop": "per-player",
    }


def write_deterministic_overlay_zip(zip_path: Path, patch_main: Path) -> dict:
    """Package hellforge-mod.json + data/9ba626afa44a3aa3.patch_0 triplet with deterministic headers."""
    manifest = hellforge_mod_manifest()
    manifest_bytes = (json.dumps(manifest, indent=2, ensure_ascii=False) + "\n").encode("utf-8")
    entries: list[tuple[str, bytes]] = [("hellforge-mod.json", manifest_bytes)]
    payloads: list[tuple[str, bytes]] = []
    for suffix, expected_size, expected_sha in assembler.PARTS:
        src = patch_main.with_name(patch_main.name + suffix)
        raw = src.read_bytes()
        require(
            len(raw) == expected_size and hashlib.sha256(raw).hexdigest() == expected_sha,
            f"Stud Blaster v2 {suffix or 'MAIN'} pin mismatch before zip packaging",
        )
        payloads.append((f"data/9ba626afa44a3aa3.patch_0{suffix}", raw))
    entries.extend(sorted(payloads, key=lambda item: item[0]))

    zip_path.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(zip_path, "w") as zf:
        for arcname, payload in entries:
            zinfo = zipfile.ZipInfo(filename=arcname, date_time=ZIP_TIMESTAMP)
            zinfo.create_system = 0
            zinfo.external_attr = 0x20
            zinfo.compress_type = zipfile.ZIP_DEFLATED
            zinfo.compress_level = 6
            zf.writestr(zinfo, payload)

    raw_zip = zip_path.read_bytes()
    return {
        "zipPath": str(zip_path.resolve()),
        "zipSize": len(raw_zip),
        "zipSha256": hashlib.sha256(raw_zip).hexdigest(),
        "manifest": manifest,
    }


def build_and_verify_lego_arcade_pack(
    out_dir: Path = DEFAULT_OUT,
    *,
    native_data: Path = Path("D:/HellForge/game/data"),
    index_path: Path = Path("D:/ClaudeWork/empire-forge/native-index-25480438.json"),
    baseline_manifest: Path = REPO_ROOT / "Clonedivers/Resources/hellforge-empire-r72.json",
    blob_prefix: str = DEFAULT_BLOB_PREFIX,
    hellforge_cli: Path = HELLFORGE_CLI,
) -> dict:
    """End-to-end offline build, binary/LUT/rig readback, Compact LEGO/Yoda disjointness, and packaging."""
    if out_dir.exists():
        raise FileExistsError(f"Output must be a fresh directory: {out_dir}")

    prod = _load_tool("stud_blaster_production", REPO_ROOT / "tools/build-lego-stud-blaster-production.py")
    validator = _load_tool("stud_blaster_validator", REPO_ROOT / "tools/validate-lego-stud-blaster-candidate.py")

    raw_dir = out_dir / "stud-blaster-v2"
    rc = prod.main([
        "--native-data", str(native_data),
        "--index", str(index_path),
        "--out", str(raw_dir),
        "--slot", "1087",
    ])
    require(rc == 0, f"build-lego-stud-blaster-production failed with rc={rc}")
    patch_main = raw_dir / "9ba626afa44a3aa3.patch_1087"

    # Collect all protected Empire Compact LEGO (79 units), Yoda/Salute (26 torsos), TIE (174), and E-Web (6) keys
    kits = None
    if A.BLOBS.is_dir():
        pack = A.r69()
        kits = A.selectors(pack)
    protected = gcw_fleet.protected_empire_keys(kits)

    # Validate raw SLIM archive triplet
    archive_readback, _ = validator.validate_archive_or_zip(
        patch_main, native_data=native_data, index_path=index_path, protected_keys=protected
    )

    # Package deterministic opt-in HellForge overlay mod ZIP & validate the ZIP directly
    zip_path = out_dir / ZIP_FILENAME
    zip_info = write_deterministic_overlay_zip(zip_path, patch_main)
    zip_readback, _ = validator.validate_archive_or_zip(
        zip_path, native_data=native_data, index_path=index_path, protected_keys=protected
    )

    cli_mod_hash = None
    if hellforge_cli.is_file():
        proc = subprocess.run(
            [str(hellforge_cli), "mod-hash", "--mod", str(zip_path)],
            capture_output=True,
            text=True,
            check=True,
        )
        cli_mod_hash = json.loads(proc.stdout)
        require(cli_mod_hash.get("class") == "raw" and cli_mod_hash.get("files") == 4,
                f"Unexpected HellForge.Cli mod-hash output: {cli_mod_hash}")

    # Assemble opt-in Empire pack manifest candidate (default=False lego-arcade option on slot 1087)
    baseline_bytes = assembler.stable_read(baseline_manifest)
    baseline_sha = assembler.digest(baseline_bytes)
    artifacts = [patch_main.with_name(patch_main.name + s) for s, _, _ in assembler.PARTS]
    candidate_report = assembler.assemble(
        baseline_manifest,
        baseline_sha,
        artifacts,
        blob_prefix,
        out_dir / "opt-in-candidate",
        expected_slot=1087,
        opt_in_option=assembler.LEGO_ARCADE_OPTION_ID,
    )

    summary = {
        "modId": MOD_ID,
        "modName": MOD_NAME,
        "modVersion": MOD_VERSION,
        "overlayZip": zip_info,
        "hellforgeCliModHash": cli_mod_hash,
        "archiveReadback": archive_readback,
        "zipReadback": {
            "zipSha256": zip_readback["zipSha256"],
            "unitSafe": zip_readback["unitSafe"],
            "prefixPreserved": zip_readback["prefixPreserved"],
            "muzzleErrorM": zip_readback["muzzleErrorM"],
            "protectedPinsChecked": zip_readback["protectedPinsChecked"],
            "negativeControlsRejected": len(zip_readback["negativeControls"]),
        },
        "optInManifestCandidate": {
            "status": candidate_report["status"],
            "optInOption": candidate_report["optInOption"],
            "bindings": candidate_report["bindings"],
            "selection": candidate_report["selection"],
            "candidateSha256": candidate_report["candidate"]["sha256"],
        },
    }
    A.save(out_dir / "lego-arcade-package-report.json", summary)
    return summary


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    parser.add_argument("--native-data", type=Path, default=Path("D:/HellForge/game/data"))
    parser.add_argument("--index", type=Path, default=Path("D:/ClaudeWork/empire-forge/native-index-25480438.json"))
    parser.add_argument("--baseline", type=Path, default=REPO_ROOT / "Clonedivers/Resources/hellforge-empire-r72.json")
    args = parser.parse_args()
    summary = build_and_verify_lego_arcade_pack(
        args.out,
        native_data=args.native_data,
        index_path=args.index,
        baseline_manifest=args.baseline,
    )
    print(
        f"Packaged {summary['overlayZip']['zipPath']} ({summary['overlayZip']['zipSize']} B, "
        f"sha256={summary['overlayZip']['zipSha256']}) + opt-in manifest ({summary['optInManifestCandidate']['selection']['combinationsChecked']} combinations)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
