"""Offline unit tests for fold_v8_into_r26 manifest selection and folding (no game data needed)."""
from __future__ import annotations

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from clonewars_v23 import fold_v8_into_r26 as F  # noqa: E402

URL = "https://github.com/owendavidgoode/clonedivers/releases/download/pack-2026.11.28-r26-files/"


def entry(name, sha, size, profs=None, option=None, unless=None, modes=("clonedivers", "commandos")):
    e = {"name": name, "url": URL + sha if size else "", "size": size, "sha256": sha, "modes": list(modes)}
    if option:
        e["option"] = option
    if unless:
        e["unlessOption"] = unless
    if profs:
        e["textureProfiles"] = list(profs)
    return e


def manifest():
    files = []
    for t in F.TIERS:
        files.append(entry("9ba626afa44a3aa3.patch_22", "22" + t, 10, [t]))
    files.append(entry("9ba626afa44a3aa3.patch_35", "35fl", 5, ["full", "lighter"], option="droids"))
    files.append(entry("9ba626afa44a3aa3.patch_35", "35r1", 5, ["reduced1024"], option="droids"))
    files.append(entry("9ba626afa44a3aa3.patch_35", "35r5", 5, ["reduced512"], option="droids"))
    files.append(entry("9ba626afa44a3aa3.patch_35", "35p", 5, ["potato256"], option="droids"))
    files.append(entry("9ba626afa44a3aa3.patch_35", "35noop", 1, None, unless="droids"))
    for suf in (".stream", ".gpu_resources"):
        files.append(entry("9ba626afa44a3aa3.patch_35" + suf, "35s" + suf, 3, F.TIERS, option="droids"))
        files.append(entry("9ba626afa44a3aa3.patch_35" + suf, F.EMPTY_SHA, 0, None, unless="droids"))
    files.append(entry("9ba626afa44a3aa3.patch_47", "47alld", 2, None, option="droids", unless="mixed-droids"))
    for t in F.TIERS:
        files.append(entry("9ba626afa44a3aa3.patch_47", "47" + t, 2, [t], option="mixed-droids"))
        files.append(entry("9ba626afa44a3aa3.patch_47.stream", F.EMPTY_SHA, 0, [t], option="mixed-droids"))
        files.append(entry("9ba626afa44a3aa3.patch_47.gpu_resources", "47g" + t, 2, [t], option="mixed-droids"))
    return {"pack": {"version": "2026.11.28-r26", "files": files, "totalSize": sum(f["size"] for f in files)}}


class SelectTests(unittest.TestCase):
    def test_option_and_unless_gating(self):
        files = manifest()["pack"]["files"]
        mixed = {f["name"]: f for f in F.select(files, "clonedivers", "lighter", F.V7_OPTIONS)}
        self.assertEqual(mixed["9ba626afa44a3aa3.patch_35"]["sha256"], "35fl")
        self.assertEqual(mixed["9ba626afa44a3aa3.patch_47"]["sha256"], "47lighter")
        alld = {f["name"]: f for f in F.select(files, "clonedivers", "lighter", F.ALL_DROIDS_OPTIONS)}
        self.assertEqual(alld["9ba626afa44a3aa3.patch_47"]["sha256"], "47alld")
        native = {f["name"]: f for f in F.select(files, "clonedivers", "full", dict(F.V7_OPTIONS, droids=False, **{"mixed-droids": False}))}
        self.assertEqual(native["9ba626afa44a3aa3.patch_35"]["sha256"], "35noop")
        self.assertNotIn("9ba626afa44a3aa3.patch_47", native)

    def test_duplicate_selection_is_rejected(self):
        files = manifest()["pack"]["files"] + [entry("9ba626afa44a3aa3.patch_22", "dup", 1, ["full"])]
        with self.assertRaises(ValueError):
            F.select(files, "clonedivers", "full", F.V7_OPTIONS)


class FoldTests(unittest.TestCase):
    def built(self, shared_35_identical: bool):
        out = {}
        for t in F.TIERS:
            out[t] = {
                "9ba626afa44a3aa3.patch_22": ("n22" + t, 11),
                "9ba626afa44a3aa3.patch_35": ("n35" + ("fl" if shared_35_identical and t in ("full", "lighter") else t), 6),
                "9ba626afa44a3aa3.patch_35.stream": ("35s.stream", 3),
                "9ba626afa44a3aa3.patch_35.gpu_resources": ("n35g", 4),
                "9ba626afa44a3aa3.patch_47": ("n47" + t, 3),
                "9ba626afa44a3aa3.patch_47.stream": (F.EMPTY_SHA, 0),
                "9ba626afa44a3aa3.patch_47.gpu_resources": ("n47g" + t, 5),
            }
        return out

    def test_shared_entry_kept_when_identical(self):
        new, changes = F.fold_manifest(manifest(), self.built(True))
        p35 = [f for f in new["pack"]["files"] if f["name"] == "9ba626afa44a3aa3.patch_35" and f.get("option") == "droids"]
        self.assertEqual([f["textureProfiles"] for f in p35], [["full", "lighter"], ["reduced1024"], ["reduced512"], ["potato256"]])
        self.assertEqual(p35[0]["url"], URL + "n35fl")
        self.assertFalse(any(c["split"] for c in changes if c["name"].endswith("patch_35")))

    def test_shared_entry_split_when_bytes_differ(self):
        new, changes = F.fold_manifest(manifest(), self.built(False))
        p35 = [f for f in new["pack"]["files"] if f["name"] == "9ba626afa44a3aa3.patch_35" and f.get("option") == "droids"]
        self.assertEqual([f["textureProfiles"] for f in p35][:2], [["full"], ["lighter"]])
        self.assertEqual([f["sha256"] for f in p35][:2], ["n35full", "n35lighter"])

    def test_untouched_entries_and_totals(self):
        before = manifest()
        new, _ = F.fold_manifest(before, self.built(True))
        noop = [f for f in new["pack"]["files"] if f["sha256"] in ("35noop", "47alld")]
        self.assertEqual(len(noop), 2)
        empty = [f for f in new["pack"]["files"] if f["name"].endswith("patch_47.stream")]
        self.assertTrue(all(f["url"] == "" and f["size"] == 0 for f in empty))
        self.assertEqual(new["pack"]["totalSize"], sum(f["size"] for f in new["pack"]["files"]))
        self.assertEqual(before["pack"]["files"][0]["sha256"], "22full", "input manifest must not be mutated")

    def test_unchanged_blob_keeps_existing_hosted_url(self):
        m = manifest()
        old = "https://github.com/owendavidgoode/clonedivers/releases/download/pack-2026.11.23-r22-files/35s.stream"
        for f in m["pack"]["files"]:
            if f["name"] == "9ba626afa44a3aa3.patch_35.stream" and f["size"]:
                f["url"] = old
        new, changes = F.fold_manifest(m, self.built(False))
        stm = [f for f in new["pack"]["files"] if f["name"] == "9ba626afa44a3aa3.patch_35.stream" and f["size"]]
        self.assertEqual([f["url"] for f in stm], [old])
        gpu = [f for f in new["pack"]["files"] if f["name"] == "9ba626afa44a3aa3.patch_35.gpu_resources" and f["size"]]
        self.assertEqual(gpu[0]["url"], URL + "n35g")

    def test_tier_agnostic_entry_is_never_split(self):
        m = manifest()
        m["pack"]["files"] = [f for f in m["pack"]["files"] if not (f["name"] == "9ba626afa44a3aa3.patch_22")]
        m["pack"]["files"].insert(0, entry("9ba626afa44a3aa3.patch_22", "22all", 10, None))
        with self.assertRaises(RuntimeError):
            F.fold_manifest(m, self.built(True))


if __name__ == "__main__":
    unittest.main()
