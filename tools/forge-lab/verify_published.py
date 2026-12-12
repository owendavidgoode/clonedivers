"""Validate local .NET 8 publish outputs against the exact build assemblies and data.

Only for local CI outputs produced from the corresponding reviewed tree. Does not
run a launcher, access an account, fetch dependencies or authorize publication.
"""
from __future__ import annotations
import argparse
import hashlib
from pathlib import Path
import struct
import zlib

from package_pins import selected, check
from qa_manifest import sha, require, save_once

# .NET single-file apphost bundle header marker (format 6, .NET 8 SDK).
MARKER = bytes.fromhex("8b1202b96a612038727b930214d7a03213f5b9e6efae3318ee3b2dce24b36aae")
TARGETS = {
    "windows": ("Clonedivers", "net8.0-windows/win-x64", "Clonedivers.exe", "Clonedivers.dll"),
    "linux": ("Clonedivers.Linux", "net8.0/linux-x64", "clonedivers", "clonedivers.dll"),
    "bridge": ("Clonedivers.ForgeBridge", "net8.0/linux-x64",
               "HellForge.Launcher.ClonediversBridge", "HellForge.Launcher.ClonediversBridge.dll"),
}


def unpack_name(data: bytes, cursor: int) -> tuple[str, int]:
    length = 0
    for shift in range(0, 35, 7):
        require(0 <= cursor < len(data), "bundle string overrun")
        v = data[cursor]
        cursor += 1
        length |= (v & 127) << shift
        if v < 128:
            break
    else:
        raise ValueError("invalid string length")
    require(0 < length <= 4096 and cursor+length <= len(data), "invalid bundle file name")
    return data[cursor:cursor+length].decode("utf-8"), cursor+length


def compare_assembly(executable: bytes, assembly: bytes, name: str) -> dict:
    marker = executable.find(MARKER)
    require(marker >= 8 and executable.count(MARKER) == 1, "missing or duplicate .NET bundle marker")
    header = struct.unpack_from("<Q", executable, marker-8)[0]
    require(marker < header <= len(executable)-12, "missing bundle directory")
    major, minor, count = struct.unpack_from("<iii", executable, header)
    require(major == 6 and minor == 0 and 10 < count <= 8192, "unexpected .NET bundle version or member count")
    _, cursor = unpack_name(executable, header+12)
    cursor += 40
    seen = set()
    verified = False
    for _ in range(count):
        require(cursor+25 < len(executable), "truncated bundle entry")
        pos, length, compressed, kind = struct.unpack_from("<qqqB", executable, cursor)
        filename, cursor = unpack_name(executable, cursor+25)
        require(filename not in seen and min(pos, length, compressed) >= 0 and
                pos+(compressed or length) <= header, "ambiguous bundle entry")
        seen.add(filename)
        if filename == name:
            require(length == len(assembly) and kind == 1, f"wrong assembly type or size for {name}")
            stored = executable[pos:pos+(compressed or length)]
            if compressed:
                decoder = zlib.decompressobj(-15)
                stored = decoder.decompress(stored, length+1)
                require(decoder.eof and not decoder.unused_data, "corrupt embedded application")
            require(stored == assembly, f"embedded {name} differs from build output")
            verified = True
    require(verified, f"missing application assembly {name}")
    return {"memberCount": count, "bundleFormat": major, "assemblySha256": hashlib.sha256(assembly).hexdigest()}


def verify(root: Path, publish: Path) -> dict:
    pins = check(root)
    files = selected(root)
    report = {}
    for platform, (project, folder, exe, dll) in TARGETS.items():
        binary = publish/platform/exe
        app = binary.read_bytes()
        built = (root/project/"bin/Release"/folder/dll).read_bytes()
        if platform == "windows":
            require(app[:2] == b"MZ", "missing Windows launcher")
            off = struct.unpack_from("<I", app, 60)[0]
            require(app[off:off+6] == b"PE\0\0\x64\x86", "wrong Windows architecture")
        else:
            require(app[:7] == b"\x7fELF\x02\x01\x01" and struct.unpack_from("<HHI", app, 16)
                    in ((2, 62, 1), (3, 62, 1)) and struct.unpack_from("<H", app, 52)[0] == 64,
                    f"wrong native package platform {platform}")
        verified = compare_assembly(app, built, dll)
        for key, file in files.items():
            require(built.count(file.read_bytes()) == 1, f"{platform} missing or duplicated {key}")
        report[platform] = {**verified, "file": exe, "bytes": len(app), "sha256": sha(binary)}
    return {"resources": pins, "targets": report, "releaseAuthorized": False}


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("root", type=Path)
    cli.add_argument("publish", type=Path)
    cli.add_argument("out", type=Path)
    a = cli.parse_args()
    manifest = verify(a.root.resolve(), a.publish.resolve())
    save_once(a.out, manifest)
    print("Verified launchers and bridge", list(manifest["targets"]))
