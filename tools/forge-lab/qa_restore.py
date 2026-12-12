#!/usr/bin/env python3
"""Back up and restore only a disposable Forge QA copy. Never point at a player's install."""
from __future__ import annotations

import argparse
from contextlib import contextmanager
from pathlib import Path
import shutil
import sys
from typing import Iterator
import uuid

from qa_manifest import Doc, PROFILE, checked, digest, file_set, read, require, save_once, sha

ITEMS = (f"profiles/{PROFILE}", f"userdata/profiles/{PROFILE}", "userdata/environment",
         "launcher-settings.json", "mods/hellforge-mods.json", "mods/clonedivers-host-options.json")


def qa_root(root: Path) -> Path:
    root = root.resolve(strict=True)
    require(root.name == "HellForge" and root.parent.parent.name.lower() == "qa" and
            root.parent.name != "project" and
            read(checked(root, "launcher-settings.json"))["selectedProfile"] == PROFILE,
            "need a designated disposable qa/<run>/HellForge copy")
    return root


def tree(root: Path) -> Doc:
    result = {}
    for name in ITEMS:
        item = checked(root, name)
        result[name] = digest(file_set(item)) if item.is_dir() else sha(item)
    return result


def copy_items(src: Path, target: Path) -> None:
    target.mkdir(exist_ok=False, parents=True)
    for name in ITEMS:
        item = checked(src, name)
        out = target / name
        out.parent.mkdir(exist_ok=True, parents=True)
        if item.is_dir():
            shutil.copytree(item, out)
        else:
            shutil.copy2(item, out)


def snapshot(root: Path, output: Path) -> Doc:
    root = qa_root(root)
    require(not output.resolve().is_relative_to(root), "snapshot must be external")
    before = tree(root)
    copy_items(root, output)
    require(before == tree(output) == tree(root), "profile changed during snapshot")
    receipt = {"format": 1, "origin": digest(str(root)), "sha256": before}
    save_once(output / "receipt.json", receipt)
    return receipt


def restore(root: Path, source: Path, *, stopped: bool) -> Doc:
    require(stopped, "must confirm that the QA session has stopped")
    root = qa_root(root)
    receipt = read(source / "receipt.json")
    require(receipt["format"] == 1 and receipt["origin"] == digest(str(root))
            and receipt["sha256"] == tree(source), "wrong or changed snapshot")
    # A fresh sibling keeps renames on the same volume and preserves the prior
    # state on rollback, including a failed run's saves and diagnostic log.
    transaction = root.parent / ("recovery-" + uuid.uuid4().hex)
    prior = transaction / "prior"
    fresh = transaction / "staged"
    copy_items(source, fresh)
    require(tree(fresh) == receipt["sha256"], "staged restore corrupted")
    replaced = []
    try:
        for name in ITEMS:
            current = checked(root, name)
            retained = prior / name
            retained.parent.mkdir(parents=True, exist_ok=True)
            current.rename(retained)
            replaced.append(name)
            (fresh / name).rename(current)
        require(tree(root) == receipt["sha256"], "restore did not verify")
    except BaseException:
        for name in reversed(replaced):
            current = root / name
            if current.exists():
                current.rename(fresh / name)
            (prior / name).rename(current)
        raise
    evidence = {"format": 1, "restored": digest(receipt["sha256"]),
                "preserved": digest(tree(prior)), "transaction": transaction.name}
    save_once(transaction / "restoration.json", evidence)
    return evidence


@contextmanager
def isolated_state(root: Path, store: Path, is_stopped) -> Iterator[Doc]:
    require(is_stopped(), "existing session owns the profile")
    state = {"start": snapshot(root, store)}
    try:
        yield state
    finally:
        state["end"] = restore(root, store, stopped=is_stopped())


def drill(root: Path, trial: Path) -> Doc:
    """Exercise recovery on another copy so the live QA state cannot be touched."""
    root = qa_root(root)
    exercise = trial / "qa/check/HellForge"
    require(not trial.exists() and not trial.resolve().is_relative_to(root), "use a new external drill path")
    before = tree(root)
    copy_items(root, exercise)
    original = trial / "original"
    snapshot(exercise, original)
    for name in (f"profiles/{PROFILE}/profile.json", f"userdata/profiles/{PROFILE}/user_settings.config",
                 "mods/hellforge-mods.json"):
        (exercise / name).write_bytes(b"simulated interrupted save\n")
    require(before != tree(exercise), "fault did not alter the copy")
    proof = restore(exercise, original, stopped=True)
    require(tree(exercise) == before == tree(root), "byte recovery failed")
    save_once(trial / "drill.json", proof)
    return proof


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("install", type=Path)
    parser.add_argument("trial", type=Path)
    args = parser.parse_args()
    print(drill(args.install, args.trial))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        sys.exit(130)
