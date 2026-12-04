#!/usr/bin/env python3
"""Fold the approved `clones-full-v8` changes into every texture tier of `hellforge-clones-r26.json`.

`clones-full-v8` is a single flattened export (mode `clonedivers`, tier `full`,
droids + mixed-droids + aimpoints + covenant + mixed-covenant). This tool replays
the same `build_clones_v8()` transformation against every tier of the multi-tier
r26 manifest so that all five texture profiles receive:

  * `patch_22`: FX-12 Shield Generator Relay bank `0xe8a04c9d4ec99f36` rebased onto build 25480438.
  * `patch_35` (`option: droids`): Acclamator, Lucrehulk, bolt_blue, bolt_red, hull_flash skybox
    units, the extended orbital skybox package and `cis_fleet.lua` v0.3.1.
  * `patch_47` (`option: mixed-droids`): CIS HMP Gunship `0x282eb766c1ffa6a1` + surface closure,
    taken from the same tier's `all-droids` `patch_43..46`.

Steps:
  1. Resolve every blob of the selected views from local content-addressed stores and verify
     size + SHA-256 before hardlinking it into `<out>/views/<variant>/<tier>/`.
  2. Prove the selector by reproducing `clones-full-v7/clonedivers-export.json` exactly for `full`.
  3. Run `build_clones_v8()` per tier. The `full` run must reproduce `clones-full-v8` byte-for-byte.
  4. Write each new blob to `<out>/blobs/<sha256>` and update only the touched r26 entries.

Nothing is uploaded, committed or pushed. The Steam game install is never read.
"""
from __future__ import annotations

import argparse
import copy
import hashlib
import json
import os
import shutil
import sys
from pathlib import Path
from typing import Any

TOOLS_DIR = Path(__file__).resolve().parents[1]
REPO_ROOT = TOOLS_DIR.parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

TIERS = ("full", "lighter", "reduced1024", "reduced512", "potato256")
MODE = "clonedivers"
V7_OPTIONS = {
    "commandos": False,
    "droids": True,
    "mixed-droids": True,
    "aimpoints": True,
    "covenant": True,
    "mixed-covenant": True,
    "empire": False,
}
ALL_DROIDS_OPTIONS = dict(V7_OPTIONS, **{"mixed-droids": False})
TOUCHED = (
    "9ba626afa44a3aa3.patch_22",
    "9ba626afa44a3aa3.patch_35",
    "9ba626afa44a3aa3.patch_35.stream",
    "9ba626afa44a3aa3.patch_35.gpu_resources",
    "9ba626afa44a3aa3.patch_47",
    "9ba626afa44a3aa3.patch_47.stream",
    "9ba626afa44a3aa3.patch_47.gpu_resources",
)
HMP_SOURCE_PATCHES = (43, 44, 45, 46)
EMPTY_SHA = hashlib.sha256(b"").hexdigest()
# r26 convention (tools/build_clones_r26.py): 16-byte stream alignment on `full`, 64 on streamed tiers.
STREAM_ALIGNMENT = {"full": 16, "lighter": 64, "reduced1024": 64, "reduced512": 64, "potato256": 64}

NOTES_SUFFIX = (
    " v2.3 fold (`clones-full-v8`, all 5 tiers): Republic `Acclamator` and CIS `Lucrehulk` capital ships with "
    "`bolt_blue`/`bolt_red`/`hull_flash` skybox units for active orbital broadsides plus `cis_fleet.lua` "
    "v0.3.1 (`patch_35`); CIS HMP Gunship `0x282eb766c1ffa6a1` material/texture closure for "
    "`mixed-droids` (`patch_47`); and the FX-12 Shield Generator Relay bank rebased onto build "
    "`25480438` (`patch_22`)."
)


def sha256_file(path: Path) -> str:
    with path.open("rb") as fh:
        return hashlib.file_digest(fh, "sha256").hexdigest()


def select(files: list[dict[str, Any]], mode: str, tier: str, options: dict[str, bool]) -> list[dict[str, Any]]:
    """Mirror the launcher's mode/tier/option selection over r26 `pack.files`."""
    active = {k for k, v in options.items() if v}
    out = []
    for f in files:
        modes = f.get("modes")
        if modes and mode not in modes:
            continue
        profs = f.get("textureProfiles")
        if profs and tier not in profs:
            continue
        if f.get("option") and f["option"] not in active:
            continue
        if f.get("unlessOption") and f["unlessOption"] in active:
            continue
        out.append(f)
    names = [f["name"] for f in out]
    if len(names) != len(set(names)):
        dup = sorted({n for n in names if names.count(n) > 1})
        raise ValueError(f"Ambiguous selection for {mode}/{tier}: duplicate names {dup[:5]}")
    return out


def export_rows(selected: list[dict[str, Any]]) -> list[dict[str, Any]]:
    return [
        {
            "Name": f["name"],
            "Url": f.get("url", ""),
            "Size": f["size"],
            "Sha256": f["sha256"],
            "Option": f.get("option"),
            "UnlessOption": f.get("unlessOption"),
            "Modes": f.get("modes"),
            "TextureProfiles": f.get("textureProfiles"),
        }
        for f in selected
    ]


class BlobResolver:
    """Find verified local copies of content-addressed blobs (hash index first, then name+size index)."""

    def __init__(self, hash_index: dict[str, list[str]], name_index: dict[str, list[str]], cache_path: Path):
        self.hash_index = hash_index
        self.name_index = name_index
        self.cache_path = cache_path
        self.cache: dict[str, str] = {}
        if cache_path.is_file():
            self.cache = json.loads(cache_path.read_text(encoding="utf-8"))

    def _key(self, p: Path) -> str:
        st = p.stat()
        return f"{p}|{st.st_size}|{st.st_mtime_ns}"

    def verified_sha(self, p: Path) -> str:
        k = self._key(p)
        if k not in self.cache:
            self.cache[k] = sha256_file(p)
        return self.cache[k]

    def save(self) -> None:
        tmp = self.cache_path.with_name(self.cache_path.name + ".tmp")
        tmp.write_text(json.dumps(self.cache, indent=0), encoding="utf-8")
        tmp.replace(self.cache_path)

    def resolve(self, name: str, size: int, sha: str) -> Path | None:
        cands = [Path(p) for p in self.hash_index.get(sha, [])]
        cands += [Path(p) for p in self.name_index.get(f"{name}|{size}", [])]
        for p in cands:
            try:
                if p.stat().st_size != size:
                    continue
            except OSError:
                continue
            if self.verified_sha(p) == sha:
                return p
        return None


def materialize_view(
    vdir: Path,
    selected: list[dict[str, Any]],
    resolver: BlobResolver,
    *,
    only: set[str] | None = None,
) -> list[str]:
    if vdir.exists():
        shutil.rmtree(vdir)
    vdir.mkdir(parents=True)
    missing: list[str] = []
    for f in selected:
        if only is not None and f["name"] not in only:
            continue
        dst = vdir / f["name"]
        if f["size"] == 0:
            dst.write_bytes(b"")
            continue
        src = resolver.resolve(f["name"], f["size"], f["sha256"])
        if src is None:
            missing.append(f"{f['name']} {f['size']} {f['sha256']}")
            continue
        try:
            os.link(src, dst)
        except OSError:
            shutil.copyfile(src, dst)
        if dst.stat().st_size != f["size"]:
            raise RuntimeError(f"Linked size mismatch for {dst}")
    return missing


def write_manifest(path: Path, doc: dict[str, Any]) -> None:
    text = json.dumps(doc, indent=2, ensure_ascii=True) + "\n"
    data = text.replace("\n", "\r\n").encode("utf-8")
    tmp = path.with_name(path.name + ".tmp")
    tmp.write_bytes(data)
    tmp.replace(path)


def fold_manifest(
    r26: dict[str, Any],
    built: dict[str, dict[str, tuple[str, int]]],
) -> tuple[dict[str, Any], list[dict[str, Any]]]:
    """Return an updated copy of r26 plus a change log.

    `built[tier][name] = (sha256, size)` for every TOUCHED name.
    """
    new = copy.deepcopy(r26)
    files = new["pack"]["files"]
    version = new["pack"]["version"]
    owners: dict[int, dict[str, Any]] = {}
    per_entry: dict[int, dict[str, tuple[str, int]]] = {}
    for tier in TIERS:
        sel = select(files, MODE, tier, V7_OPTIONS)
        by_name = {f["name"]: f for f in sel}
        for name in TOUCHED:
            e = by_name[name]
            owners[id(e)] = e
            per_entry.setdefault(id(e), {})[tier] = built[tier][name]

    changes: list[dict[str, Any]] = []
    replacement: dict[int, list[dict[str, Any]]] = {}
    for eid, tier_map in per_entry.items():
        e = owners[eid]
        covered = list(e.get("textureProfiles") or TIERS)
        if set(covered) != set(tier_map):
            raise RuntimeError(f"{e['name']} covers {covered} but was built for {sorted(tier_map)}")
        groups: dict[tuple[str, int], list[str]] = {}
        for t in covered:
            groups.setdefault(tier_map[t], []).append(t)
        out_entries = []
        for (sha, size), tiers in groups.items():
            ne = copy.deepcopy(e)
            if len(groups) > 1:
                if e.get("textureProfiles") is None:
                    raise RuntimeError(f"Refusing to split tier-agnostic entry {e['name']}")
                ne["textureProfiles"] = [t for t in TIERS if t in tiers]
            ne["sha256"] = sha
            ne["size"] = size
            if sha != e["sha256"]:
                # Unchanged blobs keep their existing (already hosted) URL; only new bytes move to this pack's tag.
                ne["url"] = (
                    f"https://github.com/owendavidgoode/clonedivers/releases/download/pack-{version}-files/{sha}"
                    if size else ""
                )
            out_entries.append(ne)
            changes.append({
                "name": e["name"],
                "option": e.get("option"),
                "unlessOption": e.get("unlessOption"),
                "textureProfiles": ne.get("textureProfiles"),
                "oldSha256": e["sha256"],
                "oldSize": e["size"],
                "newSha256": sha,
                "newSize": size,
                "changed": sha != e["sha256"],
                "split": len(groups) > 1,
            })
        replacement[eid] = out_entries

    rebuilt: list[dict[str, Any]] = []
    for f in files:
        rebuilt.extend(replacement.get(id(f), [f]))
    new["pack"]["files"] = rebuilt
    new["pack"]["totalSize"] = sum(f["size"] for f in rebuilt)
    return new, changes


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--manifest", type=Path, default=REPO_ROOT / "Clonedivers/Resources/hellforge-clones-r26.json")
    ap.add_argument("--out", type=Path, default=Path("D:/ClaudeWork/swarm-packs/clones-r26-v8"))
    ap.add_argument("--hash-index", type=Path, required=True)
    ap.add_argument("--name-index", type=Path, required=True)
    ap.add_argument("--v7-dir", type=Path, default=Path("C:/Users/goode/Clonedivers-QA/exports/clones-full-v7"))
    ap.add_argument("--v8-dir", type=Path, default=Path("C:/Users/goode/Clonedivers-QA/exports/clones-full-v8"))
    ap.add_argument("--native-data", type=Path, default=Path("D:/HellForge/game/data"))
    ap.add_argument("--native-index", type=Path, default=Path("D:/ClaudeWork/empire-forge/native-index-25480438.json"))
    ap.add_argument("--lua-source", type=Path, default=REPO_ROOT / "forge-mods/cis-fleet/src/cis_fleet.lua")
    ap.add_argument("--tiers", default=",".join(TIERS))
    ap.add_argument("--write-manifest", action="store_true", help="Rewrite --manifest in place after all gates pass")
    args = ap.parse_args(argv)

    if "steamapps" in str(args.native_data).lower():
        raise SystemExit("Refusing to read the Steam game install; pass a separate game copy.")

    from clonewars_v23 import build_clones_full_v8 as V8

    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    (out / "blobs").mkdir(exist_ok=True)
    (out / "receipts").mkdir(exist_ok=True)

    manifest_bytes = args.manifest.read_bytes()
    manifest_sha = hashlib.sha256(manifest_bytes).hexdigest()
    r26 = json.loads(manifest_bytes.decode("utf-8-sig"))
    files = r26["pack"]["files"]

    resolver = BlobResolver(
        json.loads(args.hash_index.read_text(encoding="utf-8")),
        json.loads(args.name_index.read_text(encoding="utf-8")),
        out / "verified-sha-cache.json",
    )

    v7_exp = json.loads((args.v7_dir / "clonedivers-export.json").read_text(encoding="utf-8-sig"))
    v8_exp = json.loads((args.v8_dir / "clonedivers-export.json").read_text(encoding="utf-8-sig"))
    v7_manifest_doc = json.loads((args.v7_dir / "manifest.json").read_text(encoding="utf-8-sig"))

    # Gate 1: the selector must reproduce the v7 export (taken from this exact manifest) for `full`.
    if v7_exp["Selection"]["ManifestSha256"] != manifest_sha:
        raise SystemExit(f"v7 was exported from manifest {v7_exp['Selection']['ManifestSha256']}, not {manifest_sha}")
    full_rows = export_rows(select(files, MODE, "full", V7_OPTIONS))
    if full_rows != v7_exp["Selection"]["Files"]:
        raise SystemExit("Selector does not reproduce clones-full-v7/clonedivers-export.json")
    print("gate selector: reproduces clones-full-v7 export (144 rows)", flush=True)

    tiers = [t for t in args.tiers.split(",") if t]
    built: dict[str, dict[str, tuple[str, int]]] = {}
    receipts: dict[str, Any] = {}
    for tier in tiers:
        sel = select(files, MODE, tier, V7_OPTIONS)
        if len(sel) != 144:
            raise SystemExit(f"{tier}: expected 144 selected files, got {len(sel)}")
        vdir = out / "views" / "mixed-droids" / tier
        missing = materialize_view(vdir, sel, resolver)
        ad_names = {f"9ba626afa44a3aa3.patch_{n}{s}" for n in HMP_SOURCE_PATCHES for s in ("", ".stream", ".gpu_resources")}
        adir = out / "views" / "all-droids" / tier
        missing += materialize_view(adir, select(files, MODE, tier, ALL_DROIDS_OPTIONS), resolver, only=ad_names)
        resolver.save()
        if missing:
            raise SystemExit(f"{tier}: {len(missing)} blobs unavailable locally:\n  " + "\n  ".join(missing))
        exp = {
            "Format": 1,
            "Selection": {
                "Mode": MODE,
                "Texture": tier,
                "Version": r26["pack"]["version"],
                "GameBuild": r26["pack"]["gameBuild"],
                "ManifestSha256": manifest_sha,
                "Options": V7_OPTIONS,
                "Files": export_rows(sel),
            },
            "RuntimeTested": False,
        }
        (vdir / "clonedivers-export.json").write_text(json.dumps(exp, indent=2) + "\n", encoding="utf-8")
        mdoc = dict(v7_manifest_doc, Name=f"Clonedivers {r26['pack']['version']} ({tier})")
        (vdir / "manifest.json").write_text(json.dumps(mdoc, indent=2) + "\n", encoding="utf-8")

        bdir = out / "built" / tier
        print(f"{tier}: building (stream_alignment={STREAM_ALIGNMENT[tier]})", flush=True)
        receipt = V8.build_clones_v8(
            v7_dir=vdir,
            v8_dir=bdir,
            all_droids_dir=adir,
            native_data_dir=args.native_data,
            native_index_path=args.native_index,
            lua_source_path=args.lua_source,
            receipt_out=out / "receipts" / f"{tier}.json",
            stream_alignment=STREAM_ALIGNMENT[tier],
        )
        receipts[tier] = receipt
        built[tier] = {}
        for name in TOUCHED:
            p = bdir / name
            sha, size = sha256_file(p), p.stat().st_size
            built[tier][name] = (sha, size)
            if size:
                dst = out / "blobs" / sha
                if not dst.exists():
                    shutil.copyfile(p, dst)
                if dst.stat().st_size != size or sha256_file(dst) != sha:
                    raise RuntimeError(f"Blob copy verification failed for {dst}")
        print(f"{tier}: " + ", ".join(f"{n.split('.', 1)[1]}={built[tier][n][0][:12]}/{built[tier][n][1]}" for n in TOUCHED), flush=True)

        if tier == "full":
            # Gate 2: `full` must reproduce the played `clones-full-v8` bytes exactly.
            want = {r["Name"]: (r["Sha256"], r["Size"]) for r in v8_exp["Selection"]["Files"] if r["Name"] in TOUCHED}
            if want != built["full"]:
                raise SystemExit(f"full tier does not reproduce clones-full-v8: {built['full']} != {want}")
            print("gate regression: full tier reproduces clones-full-v8 byte-for-byte", flush=True)

    (out / "built-summary.json").write_text(json.dumps({"manifestSha256": manifest_sha, "built": built}, indent=2) + "\n", encoding="utf-8")

    if set(tiers) != set(TIERS):
        print("Partial tier run; manifest not folded.")
        return 0

    new, changes = fold_manifest(r26, built)
    if NOTES_SUFFIX.strip() not in new["pack"]["notes"]:
        new["pack"]["notes"] = new["pack"]["notes"].rstrip() + NOTES_SUFFIX
    status = new["pack"]["statusNotes"]
    extra = (" v2.3 fold re-verified after adding the `clones-full-v8` `patch_22`/`patch_35`/`patch_47` "
             "changes to every tier; the `full` tier is byte-identical to the played `clones-full-v8` candidate.")
    if extra.strip() not in status:
        new["pack"]["statusNotes"] = status.rstrip() + extra
    write_manifest(out / "hellforge-clones-r26.json", new)
    (out / "fold-changes.json").write_text(json.dumps(changes, indent=2) + "\n", encoding="utf-8")
    # Upload set = blobs whose bytes are new and therefore move to this pack's release tag.
    upload = {c["newSha256"]: c["newSize"] for c in changes if c["changed"] and c["newSize"]}
    for p in (out / "blobs").iterdir():
        if p.name not in upload:
            p.unlink()  # unchanged bytes keep their existing hosted URL; never re-upload them
    for sha, size in upload.items():
        p = out / "blobs" / sha
        if p.stat().st_size != size or sha256_file(p) != sha:
            raise RuntimeError(f"Upload blob verification failed for {p}")
    (out / "upload-set.json").write_text(json.dumps({
        "releaseTag": f"pack-{new['pack']['version']}-files",
        "count": len(upload),
        "bytes": sum(upload.values()),
        "blobs": [{"sha256": s, "size": n, "path": str(out / "blobs" / s)} for s, n in sorted(upload.items())],
    }, indent=2) + "\n", encoding="utf-8")
    new_sha = sha256_file(out / "hellforge-clones-r26.json")
    print(f"folded manifest: {out / 'hellforge-clones-r26.json'} sha256={new_sha} totalSize={new['pack']['totalSize']}")
    if args.write_manifest:
        shutil.copyfile(out / "hellforge-clones-r26.json", args.manifest)
        print(f"wrote {args.manifest}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
