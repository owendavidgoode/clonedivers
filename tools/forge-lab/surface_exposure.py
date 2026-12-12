"""Report clipped mission images for manual triage. Never awards a rendering pass."""
from __future__ import annotations

import argparse
from datetime import datetime
import json
from pathlib import Path
import re

import numpy as np
from PIL import Image

from qa_manifest import require, save_once, sha


def measure(rgb: np.ndarray) -> dict:
    require(rgb.ndim == 3 and rgb.shape[-1] == 3 and rgb.dtype == np.uint8 and min(rgb.shape[:2]) >= 2,
            "expected RGB bytes")
    clipped = np.min(rgb, axis=2) >= 250
    half = len(clipped) // 2
    total = float(clipped.mean())
    lower = float(clipped[half:].mean())
    return {"white": round(total, 6), "bottomWhite": round(lower, 6),
            "topWhite": round(float(clipped[:half].mean()), 6),
            "black": round(float((np.max(rgb, axis=2) <= 5).mean()), 6),
            "flag": total >= .45 and lower >= .55}


def observations(stages: Path) -> dict:
    phases = {}
    for line in stages.read_text(encoding="utf-8").splitlines():
        row = json.loads(line)
        if row.get("event") != "frame":
            continue
        match = re.fullmatch(r"(mission\d\d)-(surface|warning)-\d{4}\.png", row["file"])
        if not match:
            continue
        stamp = datetime.fromisoformat(row["utc"])
        require(stamp.tzinfo is not None, "untimed image")
        path = stages.parent / row["file"]
        require(path.resolve(strict=True).parent == stages.parent.resolve() and not path.is_symlink(),
                "frame outside session")
        samples = phases.setdefault(match[1], [])
        if samples:
            require(stamp > datetime.fromisoformat(samples[-1]["utc"]) and
                    not any(r["file"] == row["file"] for r in samples), "reordered or duplicate frame")
        with Image.open(path) as image:
            require(image.format == "PNG" and 0 < image.width * image.height <= 16_777_216, "unexpected frame")
            samples.append(dict(file=row["file"], utc=row["utc"], sha256=sha(path),
                                **measure(np.asarray(image.convert("RGB")))))
    require(bool(phases), "no mission samples")
    return {k: {"samples": len(rows), "flagged": sum(x["flag"] for x in rows),
                "episodes": episodes(rows), "frames": rows} for k, rows in phases.items()}


def episodes(rows: list[dict]) -> list[dict]:
    """Summarize adjacent observations. The intervals between them are unobserved."""
    found, current = [], []
    for i, row in enumerate(rows):
        if row["flag"]:
            current.append(row)
        if current and (not row["flag"] or i == len(rows)-1):
            start = i - len(current) + int(row["flag"])
            first, last = current[0], current[-1]
            span = datetime.fromisoformat(last["utc"]) - datetime.fromisoformat(first["utc"])
            found.append({"previous": rows[start-1]["file"] if start else None,
                          "first": first["file"], "last": last["file"], "observations": len(current),
                          "spanSeconds": round(span.total_seconds(), 3),
                          "next": None if row["flag"] else row["file"]})
            current = []
    return found


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stages", type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    sessions = observations(args.stages)
    evidence = {"stages": sha(args.stages), "qualified": False, "missions": sessions,
                "purpose": "Manual review of white clipping. Sparse observations cannot prove continuity or cause."}
    save_once(args.out, evidence)
    print({k: (v["flagged"], v["samples"]) for k, v in sessions.items()})
