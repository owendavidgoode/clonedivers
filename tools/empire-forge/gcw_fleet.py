"""Build and package the Galactic Civil War skybox battle fleet for EmpireDivers."""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import shutil
import struct
import sys

import r70_assets as A
from r70_assets import Archive, Key, MAT, Native, P, TEX, UNIT, V, bindings, require, u
import r70_finish as finish
import r70_fleet as fleet
import r70_preserve as pins
import r70_roster as roster
import r70_verify as RV
import r71_pelican as pelican
import verify_candidate as VC
import visual_asset_audit as audit

REPO_ROOT = A.TOOLS.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))
from tools.clonewars_v23 import build_skybox_units as sky

PACK_1074 = "9ba626afa44a3aa3.patch_1074"
LUA_ADDON_KEY: Key = (0x9283799D76D06123, 0xA14E8DFA2CD117E2)
CIS_FLEET_LUA = REPO_ROOT / "forge-mods/cis-fleet/src/cis_fleet.lua"
ADDON_PACKER = REPO_ROOT / "forge-mods/dedicated-melee-slot/picker/pack.py"
DEFAULT_OUT = Path("D:/v255-staging/empire-gcw-fleet-v27")
REPO_R72_MANIFEST = REPO_ROOT / "Clonedivers/Resources/hellforge-empire-r72.json"
ROW_STRUCT = struct.Struct("<7Q6I")


def compile_lua_addon(source_path: Path = CIS_FLEET_LUA) -> tuple[Key, P.Generated, str]:
    """Compile cis_fleet.lua into a Bingus Shared Loader SLIM MAIN resource."""
    source = source_path.read_bytes()
    require(b"-- HD2-Addon: mods/clonedivers/cis_fleet" in source, "Missing HD2-Addon header in cis_fleet.lua")
    require(b"ClonediversEmpireFleet" in source and (b"revision = '0.5.0'" in source or b"revision = '0.4.0'" in source),
            "cis_fleet.lua missing Empire GCW v0.5.0 support")
    spec = importlib.util.spec_from_file_location("addon_packer", ADDON_PACKER)
    require(spec is not None and spec.loader is not None, f"Missing addon packer {ADDON_PACKER}")
    packer = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(packer)
    _, addon = packer.build(source)
    added = ROW_STRUCT.unpack_from(addon, 104)
    key: Key = (added[0], added[1])
    require(key == LUA_ADDON_KEY, f"Unexpected cis_fleet addon key {key[0]:016x}.{key[1]:016x}")
    payload = addon[added[2] : added[2] + added[7]]
    require(len(payload) == added[7] and added[8] == 0 and added[9] == 0, "Invalid Lua addon row")
    return key, P.Generated((payload, b"", b"")), hashlib.sha256(source).hexdigest()


def protected_empire_keys(kits: dict | None = None) -> set[Key]:
    """Collect pinned Empire E-Web, TIE, Yoda/Salute LEGO torso, and Compact LEGO keys."""
    protected: set[Key] = set(pins.eweb_pins().keys())
    for _, _, unit_id, _ in pins.torso_rows():
        protected.add((unit_id, UNIT))
    for tie_header in (pins.TIE / "assets.h", pins.TIE / "repaired_streamed_assets.h"):
        if tie_header.is_file():
            for row in pins.parse_tie_pins(tie_header):
                if isinstance(row, tuple) and len(row) >= 2 and isinstance(row[0], int) and isinstance(row[1], int):
                    protected.add((row[0], row[1]))
    for hex_id, spec in A.garments.pins().items():
        if spec.get("faction") == "empire":
            protected.add((int(hex_id, 16), UNIT))
    if kits is not None:
        for kit_id in roster.protected(kits):
            for uid in A.units(kits[kit_id]):
                protected.add((uid, UNIT))
    return protected


def gcw_vista_packages(
    native: Native,
    pack: Archive,
    gcw_resources: dict[Key, P.Generated],
    retained_native_deps: set[Key],
) -> dict[Key, P.Generated]:
    """Extend all 8 VISTA .package manifests with ISD vista/FTL + GCW skybox fleet dependencies."""
    dependencies: set[Key] = {
        (fleet.VISTA_SHADER, MAT),
        (fleet.ISD_VISTA_HULL, MAT),
        *((n, TEX) for n in (*fleet.VISTA_MAPS.values(), fleet.VISTA_MASK)),
    }
    if (fleet.FTL, UNIT) in pack and (fleet.ISD_HULL, MAT) in pack:
        hull_tex = {tid for _, tid in V.textures(pack[fleet.ISD_HULL, MAT].parts()[0]) if tid}
        dependencies.add((fleet.FTL, UNIT))
        dependencies.add((fleet.ISD_HULL, MAT))
        dependencies.update((tid, TEX) for tid in hull_tex)

    dependencies.update(gcw_resources.keys())
    dependencies.update(retained_native_deps)

    combined_keys = set(pack.keys()) | set(gcw_resources.keys())
    for dep in sorted(dependencies):
        require(dep in combined_keys or bool(native.providers(dep)),
                f"Unresolved GCW VISTA package dependency {dep[0]:016x}.{dep[1]:016x}")

    providers = {int(row["archive"], 16) for row in native.providers((fleet.VISTA, UNIT))}
    require(len(providers) == 8, "Unexpected VISTA package provider count")
    changes: dict[Key, P.Generated] = {}
    for identity in sorted(providers):
        key = (identity, fleet.PACKAGE)
        raw, stream, gpu = native.parts(key)
        entries = list(struct.iter_unpack("<QQ", raw[16:]))
        require(
            not stream and not gpu and u(raw, 0) == 1 and (UNIT, fleet.VISTA) in entries
            and entries == sorted(set(entries)) and u(raw, 8) == len(entries),
            f"Malformed native VISTA package {identity:016x}",
        )
        merged = sorted(set(entries) | {(t, n) for n, t in dependencies})
        header = bytearray(raw[:16])
        struct.pack_into("<I", header, 8, len(merged))
        body = b"".join(struct.pack("<QQ", *row) for row in merged)
        changes[key] = P.Generated((bytes(header) + body, b"", b""))
    return changes


def gcw_skybox_resources(
    native: Native,
    pack: Archive,
    *,
    lua_source: Path = CIS_FLEET_LUA,
    kits: dict | None = None,
) -> tuple[dict[Key, P.Generated], dict]:
    """Compile all 9 GCW skybox UNITs, 13 DX12 MATs, 21 TEXs, 8 VISTA packages, and cis_fleet.lua."""
    stk_m, _, stk_g = native.parts((0x0F3F333C23700D53, UNIT))
    vista_mat = native.parts((sky.NATIVE_VISTA_TEMPLATE_MAT, MAT))[0]
    emis_mat = native.parts((sky.NATIVE_EMIS_CHILD_MAT, MAT))[0]

    vista_providers = {(int(row["archive"], 16), fleet.PACKAGE) for row in native.providers((fleet.VISTA, UNIT))}
    existing_non_package = set(pack.keys()) - vista_providers

    gcw_res, retained_deps, compile_report = sky.build_gcw_skybox_assets(
        stk_m, stk_g, vista_mat, emis_mat, native.index, existing_non_package
    )

    addon_key, addon_res, lua_sha = compile_lua_addon(lua_source)
    require(not native.providers(addon_key) and addon_key not in existing_non_package and addon_key not in gcw_res,
            "Lua addon key collision")

    pkg_changes = gcw_vista_packages(native, pack, gcw_res, retained_deps)
    all_changes: dict[Key, P.Generated] = dict(gcw_res)
    all_changes.update(pkg_changes)
    all_changes[addon_key] = addon_res

    protected = protected_empire_keys(kits)
    overlap_protected = protected & set(all_changes.keys())
    require(not overlap_protected, f"GCW skybox fleet collided with pinned Empire assets: {overlap_protected}")

    # Verify geometry closure, unit_safe, scene-graph parents, DX12 shader roots, and all 5 texture profiles
    scan = VC.geometry_provider_scan({k: v for k, v in gcw_res.items()}, native.index)
    require(scan["unitsScanned"] == 9 and not scan["findings"], f"GCW geometry provider findings: {scan['findings']}")

    def _resolve_mat(mid: int) -> tuple[bytes, bytes]:
        key = (mid, MAT)
        if key in gcw_res:
            m, s, g = gcw_res[key].parts()
        elif key in pack:
            m, s, g = pack[key].parts()
        else:
            m, s, g = native.parts(key)
        require(not s, f"Streamed material {mid:016x}")
        return m, g

    shader_roots: dict[str, str] = {}
    for (rid, rtype), gen in sorted(gcw_res.items()):
        m, s, g = gen.parts()
        if rtype == UNIT:
            require(P.unit_safe((m, s, g), stk_m), f"Unsafe GCW skybox UNIT {rid:016x}")
            require(VC.lod_descriptors(m) == [[1]], f"Unexpected LOD descriptor on {rid:016x}")
            pelican.check_parents(m)
        elif rtype == MAT:
            require(u(m, 0) == 0x120, f"Non-DX12 GCW skybox MATERIAL {rid:016x}")
            root_id = audit.shader_root(rid, _resolve_mat)
            shader_roots[f"{rid:016x}"] = f"{root_id:016x}"
        elif rtype == TEX:
            for profile in finish.PROFILES:
                tiered = finish.tier((m, s, g), profile)
                RV.texture(tiered, generated=True, albedo=(len(g) > 4), profile=profile)

    report = {
        "luaAddonKey": f"{addon_key[0]:016x}.{addon_key[1]:016x}",
        "luaSourceSha256": lua_sha,
        "luaPayloadSha256": P.sha(addon_res.parts()[0]),
        "luaPayloadBytes": len(addon_res.parts()[0]),
        "vistaPackagesExtended": [f"{pid:016x}" for pid, _ in sorted(pkg_changes)],
        "shaderRoots": shader_roots,
        "totalChangedResources": len(all_changes),
        **compile_report,
    }
    return all_changes, report


def _verify_written_archive(main_path: Path) -> Archive:
    pack = V.archive(main_path)
    for slot, suffix in enumerate(P.SUFFIXES):
        path = main_path.with_name(main_path.name + suffix)
        end = 0
        for ordinal, ref in enumerate(pack.values()):
            begin, size = ref.row[slot + 2], ref.row[slot + 7]
            require(
                ref.row[-1] == ordinal and begin >= end and begin % (64 if slot else 16) == 0,
                f"Unaligned or out-of-order record in {path}",
            )
            end = begin + size
        require(end == path.stat().st_size, f"Trailing bytes in {path}")
    return pack


def repackage_empire_gcw_fleet(
    out_dir: Path = DEFAULT_OUT,
    *,
    source_stage: Path = A.STAGE,
    source_manifest: Path = REPO_R72_MANIFEST,
    lua_source: Path = CIS_FLEET_LUA,
) -> dict:
    """Repackage Empire patch_1074 across all 5 texture tiers into out_dir without mutating source_stage."""
    require(out_dir.resolve() != source_stage.resolve(), "Refusing to overwrite read-only r72 stage directory")
    native = Native()
    full_src = source_stage / "full" / PACK_1074
    full_old = V.archive(full_src)
    gcw_changes, build_report = gcw_skybox_resources(native, full_old, lua_source=lua_source)

    expected_overlap = {(int(row["archive"], 16), fleet.PACKAGE) for row in native.providers((fleet.VISTA, UNIT))}
    require(len(expected_overlap) == 8, "Expected 8 VISTA packages")

    out_dir.mkdir(parents=True, exist_ok=True)
    blobs_dir = out_dir / "blobs"
    blobs_dir.mkdir(parents=True, exist_ok=True)

    tier_outputs: dict[tuple[str, str], tuple[str, int]] = {}
    profile_summaries: dict[str, dict] = {}

    for profile in finish.PROFILES:
        src_main = source_stage / profile / PACK_1074
        old_arch = V.archive(src_main)
        tier_edits = {
            k: P.Generated(finish.tier(v.parts(), profile)) if k[1] == TEX else v
            for k, v in gcw_changes.items()
        }
        require(old_arch.keys() & tier_edits.keys() == expected_overlap,
                f"Unexpected patch_1074 overlap in {profile}")
        with src_main.open("rb") as fp:
            header = fp.read(72)
        dst_main = out_dir / profile / PACK_1074
        dst_main.parent.mkdir(parents=True, exist_ok=True)
        merged = old_arch | tier_edits
        P.write_archive(dst_main, header, merged, stream_alignment=64)
        written = _verify_written_archive(dst_main)
        require(
            written.keys() == merged.keys()
            and all(written[k].parts() == merged[k].parts() for k in merged),
            f"Archive round-trip mismatch for {dst_main}",
        )
        require(written[LUA_ADDON_KEY].parts()[0] == gcw_changes[LUA_ADDON_KEY].parts()[0],
                f"Lua addon readback mismatch in {profile}")

        files_info = {}
        for suffix in P.SUFFIXES:
            fpath = dst_main.with_name(dst_main.name + suffix)
            size = fpath.stat().st_size
            digest = V.digest(fpath) if size else P.sha(b"")
            if size:
                blob_dest = blobs_dir / digest
                if not blob_dest.exists():
                    shutil.copyfile(fpath, blob_dest)
                require(blob_dest.stat().st_size == size and V.digest(blob_dest) == digest, "Blob copy mismatch")
            tier_outputs[(PACK_1074 + suffix, profile)] = (digest, size)
            files_info[PACK_1074 + suffix] = {"sha256": digest, "size": size}
        profile_summaries[profile] = {
            "resourceCount": len(written),
            "files": files_info,
        }

    manifest = json.loads(source_manifest.read_text(encoding="utf-8-sig"))
    pack_obj = manifest["pack"]
    replaced_rows = 0
    for row in pack_obj["files"]:
        if A.patch_number(row["name"]) == 1074:
            profiles = row.get("textureProfiles") or []
            require(len(profiles) == 1 and profiles[0] in finish.PROFILES, f"Unexpected 1074 row {row}")
            old_sha = row["sha256"]
            new_sha, new_size = tier_outputs[(row["name"], profiles[0])]
            new_url = "" if new_size == 0 else (row["url"].replace(old_sha, new_sha) if old_sha in row["url"] else row["url"].rsplit("/", 1)[0] + "/" + new_sha)
            row.update(sha256=new_sha, size=new_size, url=new_url)
            replaced_rows += 1
    require(replaced_rows == 15, f"Expected 15 patch_1074 manifest rows, updated {replaced_rows}")
    pack_obj["totalSize"] = sum(r["size"] for r in pack_obj["files"])

    manifest_out = out_dir / "hellforge-empire-gcw-fleet.json"
    A.save(manifest_out, manifest)
    summary = {
        "sourceManifest": str(source_manifest),
        "sourceManifestSha256": V.digest(source_manifest),
        "outputManifest": str(manifest_out),
        "outputManifestSha256": V.digest(manifest_out),
        "updatedManifestRows": replaced_rows,
        "profiles": profile_summaries,
        "build": build_report,
    }
    A.save(out_dir / "gcw-fleet-report.json", summary)
    return summary


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    parser.add_argument("--source-stage", type=Path, default=A.STAGE)
    parser.add_argument("--manifest", type=Path, default=REPO_R72_MANIFEST)
    args = parser.parse_args()
    summary = repackage_empire_gcw_fleet(
        args.out, source_stage=args.source_stage, source_manifest=args.manifest
    )
    print(
        f"Staged Empire GCW skybox fleet across {len(summary['profiles'])} profiles -> {summary['outputManifest']} "
        f"({summary['outputManifestSha256'][:16]}...)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
