#!/usr/bin/env python3
"""Assemble local G36 candidate JSON from a pinned baseline and reviewed v2 files.

No native builder import, asset generation/copy, upload, installation or release
promotion. The historical selection validator is hash-pinned and only its two
pure JSON functions are executed. Runtime and resource closure remain separate.
"""
from __future__ import annotations

import argparse
import ast
from collections.abc import Callable, Sequence
from copy import deepcopy
import hashlib
import json
import logging
import os
from pathlib import Path
import re
import stat
import sys
from typing import Any
from urllib.parse import urlsplit

LOGGER = logging.getLogger(__name__)
VALIDATOR_SHA256 = "4e0d88aa71421efb0c0146e9917ffc60970511af7e297a8a49dcdb8e11df7064"
PROFILES = ("full", "lighter", "reduced1024", "reduced512", "potato256")
PARTS = (
    ("", 18368, "0e586986dabfee0723f7dbd250bfe5ed708bf30c9cd1eb61bf7a02184c6cc0c5"),
    (".stream", 0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"),
    (".gpu_resources", 114816, "527a864a5a0204c559dfccc1e22ce3e406fbc75ebb72782b91cf3fd3e451d0a2"),
)
LEGO_ARCADE_OPTION_ID = "lego-arcade"
LEGO_ARCADE_OPTION_SPEC: dict[str, Any] = {
    "id": LEGO_ARCADE_OPTION_ID,
    "name": "LEGO Star Wars Arcade (Classic Stud Blaster)",
    "description": "Equips the classic LEGO megaphone stud blaster alongside Compact LEGO minifigures and Yoda/Stormtrooper Salute.",
    "default": False,
    "modes": ["empire"],
}
PATCH = re.compile(r"9ba626afa44a3aa3\.patch_(\d+)(?:\.stream|\.gpu_resources)?")
Validator = Callable[[dict[str, Any], dict[str, Any]], dict[str, Any]]


def digest(raw: bytes) -> str:
    return hashlib.sha256(raw).hexdigest()


def stable_read(path: Path) -> bytes:
    before = path.stat()
    if not stat.S_ISREG(before.st_mode):
        raise ValueError(f"Ordinary input file required: {path}")
    raw = path.read_bytes()
    after = path.stat()
    stamp = lambda value: (value.st_dev, value.st_ino, value.st_size, value.st_mtime_ns)
    if stamp(before) != stamp(after) or len(raw) != after.st_size:
        raise ValueError(f"Input changed during read: {path}")
    return raw


def load_validator(path: Path) -> Validator:
    raw = stable_read(path)
    if digest(raw) != VALIDATOR_SHA256:
        raise ValueError("Historical selection-validator source pin changed")
    tree = ast.parse(raw)
    names = {"entry_matches", "verify_manifest_contiguity"}
    nodes = [node for node in tree.body if isinstance(node, ast.FunctionDef) and node.name in names]
    if {node.name for node in nodes} != names or len(nodes) != 2:
        raise ValueError("Expected exactly the two reviewed JSON functions")
    scope: dict[str, Any] = {"re": re, "PROFILES": PROFILES}
    exec(compile(ast.Module(body=nodes, type_ignores=[]), str(path), "exec"), scope)
    # Reuse the pinned validator's actual option enumeration, not a second list.
    verifier = next(node for node in nodes if node.name == "verify_manifest_contiguity")
    enumeration = [node for node in verifier.body if
                   (isinstance(node, ast.AnnAssign) and isinstance(node.target, ast.Name)
                    and node.target.id == "valid_opt_sets") or
                   (isinstance(node, ast.For) and isinstance(node.target, ast.Name)
                    and node.target.id == "cmd")]
    if len(enumeration) != 2:
        raise ValueError("Reviewed option enumeration not found")
    wrapper = ast.parse("def reviewed_option_sets():\n    pass\n").body[0]
    wrapper.body = deepcopy(enumeration) + [ast.Return(value=ast.Name(id="valid_opt_sets", ctx=ast.Load()))]
    module = ast.fix_missing_locations(ast.Module(body=[wrapper], type_ignores=[]))
    exec(compile(module, str(path), "exec"), scope)
    return scope["verify_manifest_contiguity"]


def addition_rows(slot: int, blob_prefix: str) -> list[dict[str, Any]]:
    if type(slot) is not int or not 1000 <= slot <= 9999:
        raise ValueError("Candidate slot must be an integer in 1000..9999")
    url = urlsplit(blob_prefix)
    if (url.scheme != "https" or not url.hostname or url.username or url.password
            or url.query or url.fragment or not blob_prefix.endswith("/")):
        raise ValueError("Explicit HTTPS content-addressed prefix without credentials/query required")
    return [{"name": f"9ba626afa44a3aa3.patch_{slot}{suffix}",
             "url": blob_prefix + sha if size else "", "size": size,
             "sha256": sha, "modes": ["empire"]} for suffix, size, sha in PARTS]


def propose(baseline: dict[str, Any], slot: int, blob_prefix: str) -> dict[str, Any]:
    addition = addition_rows(slot, blob_prefix)
    occupied = {row["name"] for row in baseline["pack"]["files"]}
    if occupied.intersection(row["name"] for row in addition):
        raise ValueError("Candidate slot collides with existing manifest filenames")
    result = deepcopy(baseline)
    result["pack"]["files"].extend(addition)
    return result


def validate_extension(candidate: dict[str, Any], baseline: dict[str, Any], slot: int,
                       blob_prefix: str, validator: Validator) -> dict[str, Any]:
    expected = propose(baseline, slot, blob_prefix)
    if candidate != expected:
        raise ValueError("Only the exact reviewed v2 triplet extension is permitted")
    return validator(candidate, expected)


def choose_slot(baseline: dict[str, Any], validator: Validator,
                expected_slot: int | None = None) -> int:
    validator(baseline, baseline)
    occupied = {int(match[1]) for row in baseline["pack"]["files"]
                if (match := PATCH.fullmatch(row["name"]))}
    if not occupied:
        raise ValueError("No existing Empire patch series")
    slot = max(occupied) + 1
    if not 1000 <= slot <= 9999:
        raise ValueError("No supported next contiguous slot")
    if expected_slot is not None and (type(expected_slot) is not int or expected_slot != slot):
        raise ValueError(f"Expected slot differs from actual next contiguous slot {slot}")
    return slot


def verify_artifacts(paths: Sequence[Path]) -> list[dict[str, Any]]:
    if len(paths) != 3 or len({path.resolve() for path in paths}) != 3:
        raise ValueError("Three distinct reviewed MAIN/stream/GPU files required")
    result = []
    for path, (suffix, size, sha) in zip(paths, PARTS, strict=True):
        raw = stable_read(path)
        if len(raw) != size or digest(raw) != sha:
            raise ValueError(f"Reviewed v2 size/SHA mismatch for {suffix or 'MAIN'}: {path}")
        result.append({"source": str(path.resolve()), "suffix": suffix, "size": size, "sha256": sha})
    return result


def derive_bindings(baseline: dict[str, Any], validator: Validator,
                    split_option: str | None = None) -> list[dict[str, Any]]:
    """Derive next slots from every actual selection; allow only reviewed droids split."""
    if split_option not in (None, "droids"):
        raise ValueError("Only the explicit droids boundary is supported")
    validator(baseline, baseline)
    scope = validator.__globals__
    groups: dict[bool, set[int]] = {}
    for profile in PROFILES:
        for options in scope["reviewed_option_sets"]():
            selected = [int(match[1]) for row in baseline["pack"]["files"]
                        if scope["entry_matches"](row, profile, options)
                        and (match := re.fullmatch(r"9ba626afa44a3aa3\.patch_(\d+)", row["name"]))]
            group = split_option in options if split_option else False
            groups.setdefault(group, set()).add(max(selected) + 1)
    if any(len(slots) != 1 for slots in groups.values()):
        raise ValueError("Next slot varies within a selection group; explicit supported split required")
    if split_option and set(groups) != {False, True}:
        raise ValueError("Both mutually exclusive droids groups required")
    result = []
    for group, slots in sorted(groups.items()):
        row: dict[str, Any] = {"slot": next(iter(slots))}
        if split_option:
            row["option" if group else "unlessOption"] = split_option
        result.append(row)
    return result


def binding_rows(bindings: Sequence[dict[str, Any]], blob_prefix: str) -> list[dict[str, Any]]:
    return [{**row, **{key: value for key, value in binding.items() if key != "slot"}}
            for binding in bindings for row in addition_rows(binding["slot"], blob_prefix)]


def validate_bound_extension(candidate: dict[str, Any], baseline: dict[str, Any],
                             bindings: Sequence[dict[str, Any]], blob_prefix: str,
                             validator: Validator, split_option: str | None) -> dict[str, Any]:
    if list(bindings) != derive_bindings(baseline, validator, split_option):
        raise ValueError("Bindings differ from actual selection-derived slots")
    expected = deepcopy(baseline)
    expected["pack"]["files"].extend(binding_rows(bindings, blob_prefix))
    if candidate != expected:
        raise ValueError("Only exact reviewed artifacts and derived mutually exclusive bindings permitted")
    # Duplicate active names, gaps and missing companions remain hard failures.
    return validator(candidate, expected)


def opt_in_option_spec(option_id: str = LEGO_ARCADE_OPTION_ID) -> dict[str, Any]:
    if option_id != LEGO_ARCADE_OPTION_ID:
        raise ValueError(f"Unsupported opt-in LEGO Arcade option id: {option_id!r}")
    return deepcopy(LEGO_ARCADE_OPTION_SPEC)


def _check_selection_triplets(files: Sequence[dict[str, Any]], profile: str,
                              opts: set[str], entry_matches: Callable[..., bool]) -> list[int]:
    selected: dict[str, dict[str, Any]] = {}
    for row in files:
        if not entry_matches(row, profile, opts):
            continue
        nm = row["name"]
        if nm in selected:
            raise ValueError(f"Duplicate manifest selection for {nm} under {profile} {sorted(opts)}")
        selected[nm] = row
    mains = sorted(int(m[1]) for n in selected if (m := re.fullmatch(r"9ba626afa44a3aa3\.patch_(\d+)", n)))
    if not mains or mains[0] != 1000:
        raise ValueError(f"Expected patches starting at 1000 for {profile} {sorted(opts)}")
    for slot_num in mains:
        for suffix, _, _ in PARTS:
            if f"9ba626afa44a3aa3.patch_{slot_num}{suffix}" not in selected:
                raise ValueError(f"Missing companion patch_{slot_num}{suffix} for {profile} {sorted(opts)}")
    return mains


def propose_opt_in(baseline: dict[str, Any], validator: Validator, blob_prefix: str,
                   opt_in_option: str = LEGO_ARCADE_OPTION_ID) -> tuple[dict[str, Any], list[dict[str, Any]]]:
    """Propose an opt-in (default=False) LEGO Arcade extension that leaves standard selections untouched."""
    spec = opt_in_option_spec(opt_in_option)
    existing_opts = baseline["pack"].get("options", [])
    if any(isinstance(o, dict) and o.get("id") == opt_in_option for o in existing_opts):
        raise ValueError(f"Opt-in option {opt_in_option!r} already exists in baseline manifest")

    all_slots = sorted({int(m[1]) for r in baseline["pack"]["files"] if (m := PATCH.fullmatch(r["name"]))})
    if not all_slots or all_slots[0] != 1000 or all_slots != list(range(1000, all_slots[-1] + 1)):
        raise ValueError("Baseline manifest slot union must be contiguous starting at 1000")

    scope = validator.__globals__
    entry_matches = scope["entry_matches"]
    next_slots: set[int] = set()
    for profile in PROFILES:
        for opts in scope["reviewed_option_sets"]():
            mains = _check_selection_triplets(baseline["pack"]["files"], profile, opts, entry_matches)
            next_slots.add(mains[-1] + 1)
    if len(next_slots) != 1:
        raise ValueError("Uniform baseline tail required for single opt-in LEGO Arcade slot")
    slot = next(iter(next_slots))
    if slot != all_slots[-1] + 1:
        raise ValueError("Derived opt-in slot does not immediately follow baseline slot series")

    bindings = [{"slot": slot, "option": opt_in_option}]
    added = binding_rows(bindings, blob_prefix)
    occupied = {row["name"] for row in baseline["pack"]["files"]}
    if occupied.intersection(row["name"] for row in added):
        raise ValueError("Opt-in candidate slot collides with existing manifest filenames")
    result = deepcopy(baseline)
    result["pack"]["options"] = list(existing_opts) + [spec]
    result["pack"]["files"].extend(added)
    return result, bindings


def validate_opt_in_extension(candidate: dict[str, Any], baseline: dict[str, Any],
                              blob_prefix: str, validator: Validator,
                              opt_in_option: str = LEGO_ARCADE_OPTION_ID) -> dict[str, Any]:
    """Prove standard non-LEGO selections are 100% unchanged and opt-in LEGO Arcade selections append cleanly."""
    expected, bindings = propose_opt_in(baseline, validator, blob_prefix, opt_in_option)
    if candidate != expected:
        raise ValueError("Only exact reviewed opt-in LEGO Arcade v2 extension (default=False) is permitted")
    slot = bindings[0]["slot"]
    scope = validator.__globals__
    entry_matches = scope["entry_matches"]
    option_sets = scope["reviewed_option_sets"]()
    added_expected = binding_rows(bindings, blob_prefix)
    standard_checked = 0
    opt_in_checked = 0
    for profile in PROFILES:
        for opts in option_sets:
            base_sel = [r for r in baseline["pack"]["files"] if entry_matches(r, profile, opts)]
            std_sel = [r for r in candidate["pack"]["files"] if entry_matches(r, profile, opts)]
            if std_sel != base_sel:
                raise ValueError(f"Standard non-LEGO selection altered for {profile} {sorted(opts)}")
            base_mains = _check_selection_triplets(candidate["pack"]["files"], profile, opts, entry_matches)
            standard_checked += 1

            lego_opts = set(opts) | {opt_in_option}
            lego_sel = [r for r in candidate["pack"]["files"] if entry_matches(r, profile, lego_opts)]
            if lego_sel != base_sel + added_expected:
                raise ValueError(f"Opt-in LEGO Arcade selection mismatch for {profile} {sorted(lego_opts)}")
            lego_mains = _check_selection_triplets(candidate["pack"]["files"], profile, lego_opts, entry_matches)
            if lego_mains != base_mains + [slot] or lego_mains[-1] != base_mains[-1] + 1:
                raise ValueError(f"Non-contiguous opt-in tail for {profile} {sorted(lego_opts)}")
            opt_in_checked += 1
    return {
        "passed": True,
        "standardCombinationsChecked": standard_checked,
        "optInCombinationsChecked": opt_in_checked,
        "combinationsChecked": standard_checked + opt_in_checked,
        "standardSelectionsUnchanged": True,
        "optInOption": opt_in_option,
    }


def save_new(path: Path, value: dict[str, Any]) -> str:
    raw = (json.dumps(value, indent=2, ensure_ascii=False) + "\n").encode("utf-8")
    with path.open("xb") as stream:
        stream.write(raw)
        stream.flush()
        os.fsync(stream.fileno())
    return digest(raw)


def assemble(baseline_path: Path, baseline_sha256: str, artifacts: Sequence[Path],
             blob_prefix: str, output: Path, expected_slot: int | None = None,
             split_option: str | None = None, opt_in_option: str | None = None) -> dict[str, Any]:
    if not re.fullmatch(r"[0-9a-f]{64}", baseline_sha256):
        raise ValueError("Explicit lowercase baseline SHA256 required")
    if split_option is not None and opt_in_option is not None:
        raise ValueError("split_option and opt_in_option are mutually exclusive")
    if output.exists():
        raise FileExistsError("Fresh local candidate directory required")
    baseline_raw = stable_read(baseline_path)
    if digest(baseline_raw) != baseline_sha256:
        raise ValueError("Baseline SHA256 mismatch")
    baseline = json.loads(baseline_raw)
    validator_path = Path(__file__).with_name("stage_and_verify_r55.py")
    validator = load_validator(validator_path)
    inputs = verify_artifacts(artifacts)
    if opt_in_option is not None:
        candidate, bindings = propose_opt_in(baseline, validator, blob_prefix, opt_in_option)
        if expected_slot is not None and (len(bindings) != 1 or bindings[0]["slot"] != expected_slot):
            raise ValueError("Expected single slot differs from actual derived binding(s)")
        selection = validate_opt_in_extension(candidate, baseline, blob_prefix, validator, opt_in_option)
    else:
        bindings = derive_bindings(baseline, validator, split_option)
        if expected_slot is not None and (len(bindings) != 1 or bindings[0]["slot"] != expected_slot):
            raise ValueError("Expected single slot differs from actual derived binding(s)")
        candidate = deepcopy(baseline)
        candidate["pack"]["files"].extend(binding_rows(bindings, blob_prefix))
        selection = validate_bound_extension(candidate, baseline, bindings, blob_prefix, validator, split_option)
    # All validation precedes any output creation; actual inputs are never edited.
    if stable_read(baseline_path) != baseline_raw:
        raise ValueError("Baseline changed before candidate output")
    verify_artifacts(artifacts)
    output.mkdir(parents=False, exist_ok=False)
    candidate_sha = save_new(output / "candidate.json", candidate)
    report = {
        "status": "LOCAL_G36_V2_OPT_IN_CANDIDATE_ONLY" if opt_in_option else "LOCAL_G36_V2_JSON_CANDIDATE_ONLY",
        "bindings": bindings,
        "optInOption": opt_in_option,
        "baseline": {"path": str(baseline_path.resolve()), "sha256": baseline_sha256},
        "validator": {"path": str(validator_path.resolve()), "sha256": VALIDATOR_SHA256},
        "toolSha256": digest(Path(__file__).read_bytes()),
        "candidate": {"path": str((output / "candidate.json").resolve()), "sha256": candidate_sha},
        "selection": selection, "addedRows": binding_rows(bindings, blob_prefix),
        "localArtifactMapping": [{**row, "candidateNames": [f"9ba626afa44a3aa3.patch_{binding['slot']}{row['suffix']}"
                                                            for binding in bindings]}
                                 for row in inputs],
        "baselineMetadataAndPolicyPreserved": True, "baselineFilesChanged": False,
        "assetFilesCopiedOrBuilt": False, "runtimeAccepted": False,
        "resourceOverrideClosureQualified": False, "published": False,
        "limits": ["Local JSON proposal only; content-addressed URLs are not checked or uploaded.",
                   "Five profiles x36 option sets are checked; resource override/dependency closure is separate.",
                   "Global maximum plus one can gap shorter selections; each binding uses consistent per-selection next slots.",
                   "No version, localization or release pin promotion; baseline entries and policy remain identical.",
                   "LEGO hand fit remains failed; normal-B22 fine contact/distance acceptance remains open."],
    }
    save_new(output / "report.json", report)
    return report


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--baseline", type=Path, required=True)
    parser.add_argument("--baseline-sha256", required=True)
    parser.add_argument("--main", type=Path, required=True)
    parser.add_argument("--stream", type=Path, required=True)
    parser.add_argument("--gpu", type=Path, required=True)
    parser.add_argument("--blob-prefix", required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--expected-slot", type=int)
    parser.add_argument("--split-option", choices=("droids",), help="Explicitly permit the reviewed droids/no-droids boundary")
    parser.add_argument("--opt-in-option", choices=(LEGO_ARCADE_OPTION_ID,), help="Gate behind default=False lego-arcade option")
    args = parser.parse_args(argv)
    logging.basicConfig(level=logging.INFO, format="%(levelname)s: %(message)s")
    try:
        report = assemble(args.baseline, args.baseline_sha256, [args.main, args.stream, args.gpu],
                          args.blob_prefix, args.output, args.expected_slot, args.split_option, args.opt_in_option)
        LOGGER.info("Local candidate bindings %s; %s selections; no publication", report["bindings"],
                    report["selection"]["combinationsChecked"])
        return 0
    except (OSError, ValueError, KeyError, TypeError) as error:
        LOGGER.error("Candidate refused: %s", error)
        return 1
    except KeyboardInterrupt:
        return 130


if __name__ == "__main__":
    sys.exit(main())
