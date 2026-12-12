"""Stage notices from the exact .NET runtime packs used by the local restore."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re

NOTICE = "THIRD-PARTY-NOTICES.TXT"
CORE = "microsoft.netcore.app.runtime."
DESKTOP = "microsoft.windowsdesktop.app.runtime.win-x64"
NOTICES = {
    "windows": {CORE+"win-x64": {"LICENSE.TXT": CORE+"win-x64-LICENSE.TXT",
                                 NOTICE: CORE+"win-x64-"+NOTICE},
                DESKTOP: {"LICENSE": DESKTOP+"-LICENSE"}},
    "linux": {CORE+"linux-x64": {"LICENSE.TXT": "dotnet-linux-x64-LICENSE.TXT",
                                 NOTICE: "dotnet-linux-x64-NOTICES.TXT"}},
}


def resolve(assets: Path, platform: str) -> dict[str, Path]:
    data = json.loads(assets.read_bytes())
    packages = [Path(d) for d in data["packageFolders"]]
    dependencies = [entry for tfm in data["project"]["frameworks"].values()
                    for entry in tfm.get("downloadDependencies", [])]
    selected = {}
    for name, documents in NOTICES[platform].items():
        versions = {d["version"] for d in dependencies if d["name"].lower() == name}
        if len(versions) != 1 or not (match := re.fullmatch(r"\[(8\.\d+\.\d+),\s*\1\]", versions.pop())):
            raise ValueError(f"Missing or ambiguous pinned .NET 8 version for {name}")
        candidates = [p/name/match[1] for p in packages if (p/name/match[1]).is_dir()]
        if not candidates:
            raise ValueError(f"Missing restored {name} {match[1]}")
        folder = candidates[0]
        for source, target in documents.items():
            path = folder/source
            if not path.is_file() or not path.stat().st_size:
                raise ValueError(f"Missing runtime notice {path}")
            selected[target] = path
        # Include additional license and notices files if a runtime pack adds them.
        for source in ("LICENSE", "LICENSE.TXT", NOTICE):
            if source not in documents and (folder/source).is_file():
                selected[name+"-"+source] = folder/source
    return selected


def stage(assets: Path, platform: str, output: Path) -> dict[str, str]:
    sources = resolve(assets, platform)
    hashes = {}
    for leaf, path in sources.items():
        raw = path.read_bytes()
        if not raw:
            raise ValueError(f"Empty runtime notice {leaf}")
        with (output/leaf).open("xb") as dest:
            dest.write(raw)
        if (output/leaf).read_bytes() != raw:
            raise IOError(f"Copy mismatch {leaf}")
        hashes[leaf] = hashlib.sha256(raw).hexdigest()
    return hashes


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("assets", type=Path)
    p.add_argument("platform", choices=NOTICES)
    p.add_argument("output", type=Path)
    a = p.parse_args()
    print(json.dumps(stage(a.assets, a.platform, a.output), indent=2))
