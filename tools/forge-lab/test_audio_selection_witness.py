"""Offline integration test of official single-tier exports. Supply complete local source roots."""
import argparse
import json
from pathlib import Path
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("witness", "clones", "empire", "output"):
        parser.add_argument("--" + key, required=True, type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=False)

    def check(mode, tier, name, flags, source, expect):
        dest = args.output / name
        result = subprocess.run(["dotnet", args.witness, "--export", mode, tier, dest,
                                 flags, source], capture_output=True, text=True)
        if result.returncode != (0 if expect else 1):
            raise RuntimeError(f"Unexpected {name} status {result.returncode} {result.stderr}")
        if expect:
            row = json.loads(result.stdout)
            if (row["Mode"] != mode or row["Texture"] != tier or row["verifiedFiles"] < 1
                    or len(row["ManifestSha256"]) != 64 or not row["Options"]["mixed-droids"]
                    or not row["Options"]["mixed-covenant"] or not dest.is_dir()):
                raise ValueError(f"Wrong export for {name}")
        elif not result.stderr.strip() or (name != "existing" and dest.exists()):
            raise ValueError(f"Invalid selection wrote output or gave no diagnostic for {name}")

    existing = args.output / "existing"
    existing.mkdir()
    sentinel = existing / "keep"
    sentinel.write_bytes(b"untouched")
    empty = args.output / "empty"
    empty.mkdir()
    check("empire", "full", "existing", "none", args.empire, False)
    if list(existing.iterdir()) != [sentinel] or sentinel.read_bytes() != b"untouched":
        raise ValueError("Existing output changed")
    check("empire", "full", "missing-assets", "none", empty, False)
    check("commandos", "lighter", "orphan", "mixed-covenant", args.clones, False)
    check("empire", "unknown", "invalid-tier", "mixed", args.empire, False)
    check("clonedivers", "potato256", "clones", "mixed", args.clones, True)
    check("empire", "reduced512", "empire", "mixed", args.empire, True)
    print("2 mixed tier exports verified, 4 negative controls rejected")


if __name__ == "__main__":
    main()
