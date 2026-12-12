"""Prepare Ethan's local Linux evidence kit from two matching, unsigned QA stages."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import tarfile

from collect import BRIDGE

PORTABLE = "Clonedivers-linux-x64.tar.gz"
INPUTS = ("clonedivers", BRIDGE, "forge/companion.json", "gameplay-catalog.json", "preset.json")


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def compare(first, second):
    """Package reports may use different JSON indentation. All values must agree."""
    require(not first.samefile(second), "need two distinct staging directories")
    a, b = [json.loads((stage/"report.json").read_bytes()) for stage in (first, second)]
    if "comparison" in a:
        first, second, a, b = second, first, b, a
    compare_receipt = b.pop("comparison", None)
    require("comparison" not in a and compare_receipt == {
        "previousReport": digest(first/"report.json"),
        "differences": {k: [] for k in ("staged", "debOnly", "controls", "products")},
        "sameCompanionValues": True, "companionKeyOrderChanged": False}, "missing or mismatched comparison")
    require(a == b and re.fullmatch("[0-9a-f]{40}", a["git"]), "inconsistent stages")
    require(all(a[key] is False for key in ("releaseAuthorized", "linuxTested", "protonTested", "trialNoticeFallback")),
            "expected local unqualified stages")
    require(a["sourceFilesCompared"] > 0, "missing source comparison")
    for name in INPUTS:
        require(a["staged"][name]["mode"] == ("0o755" if name in ("clonedivers", BRIDGE) else "0o644"),
                "unexpected installed permissions")
    require(not (first/"packages"/PORTABLE).samefile(second/"packages"/PORTABLE),
            "the same package was supplied twice")
    for source in (first, second):
        path = source/"packages"/PORTABLE
        require(dict(bytes=path.stat().st_size, sha256=digest(path)) == a["products"][PORTABLE],
                "changed portable archive")
    return a


def archive(path, report):
    """Hash the actual tar members in place. Never extract them."""
    expected = report["staged"]
    found = set()
    with tarfile.open(path, "r|gz") as tar:
        for member in tar:
            name = member.name.removeprefix("./")
            require(member.isreg() and name not in found and name in expected and
                    not PurePosixPath(name).is_absolute() and ".." not in name.split("/") and "\\" not in name,
                    "unexpected or duplicate portable member")
            pin = expected[name]
            require(member.mode == int(pin["mode"], 8) and 0 < member.size == pin["bytes"] < 2**31,
                    "wrong portable member size or mode")
            with tar.extractfile(member) as stream:
                if name == "forge/companion.json":
                    require(member.size <= 16_384, "oversized companion")
                    raw = stream.read()
                    co = json.loads(raw)
                    require(co["bridgeSha256"] == expected[BRIDGE]["sha256"] and co["control"] == "native-linux" and
                            co["gameBuild"] == "25480438" and co["engine"] == "0.1.58",
                            "wrong Forge companion")
                    actual = hashlib.sha256(raw).hexdigest()
                else:
                    actual = hashlib.file_digest(stream, "sha256").hexdigest()
                require(actual == pin["sha256"], "wrong portable member digest")
            found.add(name)
    require(found == expected.keys(), "incomplete portable archive")


def prepare(first: Path, second: Path, destination: Path):
    report = compare(first, second)
    archive(first/"packages"/PORTABLE, report)
    root = Path(__file__).resolve().parent
    receipt = dict(format=2, source=report["git"], portable=report["products"][PORTABLE],
                   files={k: report["staged"][k] for k in INPUTS}, testedOnLinux=False, releaseApproved=False)
    dest = destination.resolve()
    require(all(not dest.is_relative_to(p.resolve()) for p in (first, second, root)), "choose a separate output")
    dest.mkdir(parents=True, exist_ok=False)
    guide = (root/"README.md").read_text(encoding="utf-8")
    for title, path in (("launcher", "clonedivers"), ("bridge", BRIDGE)):
        label = f"replace-with-reviewed-{title}-digest"
        require(guide.count(label) == 1, "guide lost the checksum placeholder")
        guide = guide.replace(label, receipt["files"][path]["sha256"])
    guide = guide.replace("Replace the sample paths and both checksums.",
                          "Replace the sample paths and independently confirm both prefilled checksums.")
    tools = ("collect.py", "test_collect.py", "memory.py", "test_memory.py")
    for name in tools:
        (dest/name).write_bytes((root/name).read_bytes())
    (dest/"README.md").write_text(guide, encoding="utf-8", newline="\n")
    receipt["tools"] = {key: digest(dest/key) for key in (*tools, "README.md")}
    (dest/"candidate.json").write_text(json.dumps(receipt, indent=2, sort_keys=True)+"\n", encoding="utf-8", newline="\n")
    print("Evidence kit only. Portable and installer remain separate. No Linux runtime acceptance.")
    print("candidate.json SHA256", digest(dest/"candidate.json"))
    return receipt


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("first", type=Path)
    p.add_argument("second", type=Path)
    p.add_argument("--out", type=Path, required=True)
    opts = p.parse_args()
    prepare(opts.first, opts.second, opts.out)
