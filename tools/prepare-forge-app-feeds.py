#!/usr/bin/env python3
"""Prepare three app-only feed updates from a verified downloaded Windows binary.

Writes a fresh review directory, never modifies repository feeds or publishes.
The caller must separately verify that BinaryPath was downloaded from the URL
and that the release/CI source is qualified. The receipt does not assert either.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import logging
import re
from pathlib import Path
from typing import Any

FEEDS = ("manifest.json", "manifest-v3.json", "manifest-v3-current.json")
LOG = logging.getLogger(__name__)


def unique_object(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    result: dict[str, Any] = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"Duplicate JSON key: {key}")
        result[key] = value
    return result


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def app_span(text: str) -> tuple[int, int]:
    """Find the root app value by decoding values, not matching nested text."""
    decoder = json.JSONDecoder(object_pairs_hook=unique_object)
    root = decoder.decode(text)
    if not isinstance(root, dict) or not isinstance(root.get("app"), dict):
        raise ValueError("Expected root object with app object")
    offset = text.index("{") + 1
    while True:
        while text[offset].isspace() or text[offset] == ",":
            offset += 1
        key, offset = decoder.raw_decode(text, offset)
        while text[offset].isspace():
            offset += 1
        if text[offset] != ":":
            raise ValueError("Expected property separator")
        offset += 1
        while text[offset].isspace():
            offset += 1
        start = offset
        _, offset = decoder.raw_decode(text, offset)
        if key == "app":
            return start, offset


def prepare(root: Path, binary: Path, version: str, previous: str,
            expected_sha: str, expected_size: int, output: Path) -> dict[str, Any]:
    for value in (version, previous):
        if not re.fullmatch(r"\d+\.\d+\.\d+", value):
            raise ValueError("Versions must be X.Y.Z")
    if tuple(map(int, version.split("."))) <= tuple(map(int, previous.split("."))):
        raise ValueError("New version must advance the expected previous version")
    if not re.fullmatch(r"[0-9a-f]{64}", expected_sha) or expected_size <= 0:
        raise ValueError("Expected positive size and lowercase SHA-256")
    if binary.stat().st_size != expected_size:
        raise ValueError("Downloaded binary size mismatch")
    with binary.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != expected_sha:
            raise ValueError("Downloaded binary SHA-256 mismatch")

    url = f"https://github.com/owendavidgoode/clonedivers/releases/download/v{version}/Clonedivers.exe"
    candidates: dict[str, bytes] = {}
    rows: list[dict[str, Any]] = []
    common_app: dict[str, Any] | None = None
    for name in FEEDS:
        original = (root / name).read_bytes()
        text = original.decode("utf-8")
        parsed = json.loads(text, object_pairs_hook=unique_object)
        if not isinstance(parsed, dict):
            raise ValueError(f"Expected root object: {name}")
        if parsed.get("format") != (2 if name == "manifest.json" else 3):
            raise ValueError(f"Unexpected feed format: {name}")
        old_app = parsed.get("app")
        if not isinstance(old_app, dict) or old_app.get("channel") != "forge":
            raise ValueError(f"Expected Forge app channel: {name}")
        if old_app.get("version") != previous:
            raise ValueError(f"Previous version changed: {name}")
        if common_app is not None and old_app != common_app:
            raise ValueError("Existing app blocks disagree")
        common_app = old_app
        new_app = dict(old_app, version=version, url=url, size=expected_size, sha256=expected_sha)
        start, end = app_span(text)
        newline = "\r\n" if "\r\n" in text else "\n"
        replacement = json.dumps(new_app, indent=2, ensure_ascii=False).replace("\n", newline + "  ")
        updated = (text[:start] + replacement + text[end:]).encode("utf-8")
        candidate = json.loads(updated, object_pairs_hook=unique_object)
        if candidate.pop("app") != new_app:
            raise ValueError("Candidate app verification failed")
        without_app = dict(parsed)
        without_app.pop("app")
        if candidate != without_app:
            raise ValueError("Non-app feed content changed")
        candidates[name] = updated
        rows.append({"name": name, "originalSha256": sha(original),
                     "candidateSha256": sha(updated), "format": parsed["format"],
                     "outsideAppBytesUnchanged": True})
    receipt = {"previousVersion": previous, "version": version, "url": url,
               "size": expected_size, "sha256": expected_sha, "binary": str(binary.resolve()),
               "hostedDownloadProvenanceVerified": False, "productionCiQualified": False,
               "published": False, "feeds": rows}
    output.mkdir(parents=True, exist_ok=False)
    for name, data in candidates.items():
        with (output / name).open("xb") as stream:
            stream.write(data)
    with (output / "receipt.json").open("x", encoding="utf-8", newline="\n") as stream:
        json.dump(receipt, stream, indent=2)
        stream.write("\n")
    return receipt


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parent.parent)
    parser.add_argument("--binary", required=True, type=Path)
    parser.add_argument("--version", required=True)
    parser.add_argument("--previous-version", required=True)
    parser.add_argument("--sha256", required=True)
    parser.add_argument("--size", required=True, type=int)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(levelname)s: %(message)s")
    try:
        receipt = prepare(args.root, args.binary, args.version, args.previous_version,
                          args.sha256, args.size, args.output)
        LOG.info("Prepared %d feeds in %s; no source feeds changed", len(receipt["feeds"]), args.output)
    except KeyboardInterrupt:
        return 130
    except (OSError, ValueError):
        LOG.exception("Feed preparation failed")
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
