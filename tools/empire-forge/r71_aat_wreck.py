#!/usr/bin/env python3
"""Build the shared Empire r70 / Clones r52 AAT wreck override for HellForge 25480438."""
from __future__ import annotations

import argparse
from collections import defaultdict
from pathlib import Path
import shutil
import struct
import subprocess
from uuid import uuid4
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

import empire_port as P
import visuals_v25 as V
import r70_assets as A
import r70_compile as C
import r70_finish as F
import r70_mesh as M
import visual_asset_audit as audit
from r70_assets import MAT, TEX, UNIT, Parts, require, table, u

STAGE = Path("D:/v255-staging")
OUT = STAGE / "shared-aat-wreck-fix"
DOTNET = A.PROJECT.parent / "toolchains/dotnet8-sdk-8.0.428/sdk/dotnet.exe"
CODEC = STAGE / "empire-r71/bc/EmpireBC.dll"
CATALOGS = (A.CATALOG.with_name("hellforge-empire-r70.json"),
            A.CATALOG.with_name("hellforge-clones-r52.json"))
SLOTS = {"empire": (1044, 1081), "clonedivers": (43, 61)}
GATES = ({"option": "droids", "unlessOption": "mixed-droids"}, {"option": "mixed-droids"})
HULLS = (0x1127b5b2e2e60f62, 0xa8e00ec2c637c631)
CANNON = 0xcecd6979cf7bb0f2
EXISTING = (*HULLS, 0x00bcf8247a544cdc, 0x49674794a165eda8, 0x5d142c3a73ebc634,
            CANNON, 0xb8fe3a0fe1a58465)
WRECK = 0x5721a2904fd3a147
DEBRIS = (0x9653a9a329999c90, 0x13366314b782bb4f)
HULL_MAT, LIVE_MAT = 0x3aa5894eea5e9e58, 0x00c27dccb8878332
HULL_TEX, LIVE_TEX = 0x409453f3dd0d353e, 0xa3387e9ecb7bd18b
BURNT_MAT = M.murmur64("clonedivers/25480438/r71/aat_wreck/material")
BURNT_TEX = M.murmur64("clonedivers/25480438/r71/aat_wreck/albedo")
PRIVATE = {(BURNT_MAT, MAT), (BURNT_TEX, TEX)}
TYPES = {UNIT: "UNIT", MAT: "MAT", TEX: "TEX"}


def hx(value: int) -> str:
    return f"{value:016x}"


def blob_index(packs: dict, blobs: Path) -> dict[str, Path]:
    """Prefer the supplied SHA store. Some old release assets only survive in QA caches."""
    legacy = Path("D:/ClaudeWork/clonedivers-2.4-qa/persistent")
    roots = [blobs]
    named = {}
    if blobs == A.BLOBS:
        roots.extend(legacy / "audio" / name for name in
                     ("empire-sha-cache", "clones-sha-cache", "clones-sha-cache-31"))
        for folder in (A.EMPIRE, A.CLONES):
            export = folder / "clonedivers-export.json"
            if export.is_file():
                for row in P.read(export)["Selection"]["Files"]:
                    named[row["Sha256"].lower()] = folder / row["Name"]
    paths = {}
    for pack in packs.values():
        for row in pack["files"]:
            key = row["sha256"]
            if key in paths or not row["size"]:
                continue
            require(len(key) == 64 and bytes.fromhex(key).hex() == key, "Bad blob name")
            path = next((d / key for d in roots if (d / key).is_file()), named.get(key))
            if path is None and blobs == A.BLOBS and P.MAIN.fullmatch(row["name"]):
                # Two Lighter Clones archives and the r65 Potato relay shell.
                folder = (legacy / "remediation91/c02/tier-delta" if row["name"] == V.BUNDLE + "1051"
                          else V.QA / "mods/commandos-e99f990472be48e2bedf94073495c317")
                path = folder / row["name"]
            if path is not None and path.is_file():
                paths[key] = path
    return paths


def selected_files(pack: dict, mode: str, tier: str, gate: dict) -> dict:
    opts = {o["id"] for o in pack["options"] if o["default"]} - {"mixed-droids"}
    opts.add(gate["option"])
    selected = [r for r in pack["files"] if mode in r["modes"] and tier in r.get("textureProfiles", [tier])
                and ("option" not in r or r["option"] in opts) and r.get("unlessOption") not in opts]
    files = {r["name"]: r for r in selected}
    require(len(files) == len(selected), "Overlapping selectors")
    return files


class Sources:
    """Resolve the last provider for each typed resource, separately for both droid gates."""
    def __init__(self, catalogs: tuple[Path, Path], blobs: Path):
        self.packs = {mode: P.read(path)["pack"] for mode, path in zip(SLOTS, catalogs, strict=True)}
        self.index = blob_index(self.packs, blobs)
        self.checked = set()
        self.directories = {}
        for mode, pack in self.packs.items():
            require(pack["gameBuild"] == "25480438" and
                    {r["id"] for r in pack["textureProfiles"]} == F.PROFILES.keys(), mode)
            target = V.BUNDLE + str(SLOTS[mode][1])
            require(not any(r["name"] == target or r["name"].startswith(target + ".") for r in pack["files"]),
                    f"Occupied patch {target}")

    def check(self, row: dict) -> Path | None:
        h = row["sha256"]
        if not row["size"]:
            require(h == P.sha(b""), row["name"])
            return None
        path = self.index.get(h)
        require(path and path.stat().st_size == row["size"], (row["name"], h))
        if h not in self.checked:
            require(V.digest(path) == h, f"Blob digest mismatch {path}")
            self.checked.add(h)
        return path

    def select(self, mode: str, tier: str, gate: dict) -> tuple[A.Archive, dict]:
        files = selected_files(self.packs[mode], mode, tier, gate)
        first = SLOTS[mode][0]
        targets = {V.BUNDLE + str(i) for i in range(first, first + 4)}
        triplets, resources, owners = {}, {}, {}
        for name in sorted((n for n in files if P.MAIN.fullmatch(n)), key=lambda n: int(n.split("_")[-1])):
            entries = [files[name + suffix] for suffix in P.SUFFIXES]
            main = self.check(entries[0])
            if name in targets:
                require(all((r.get("option"), r.get("unlessOption")) ==
                            (gate["option"], gate.get("unlessOption")) for r in entries), name)
                for entry in entries[1:]:
                    self.check(entry)
                triplets[name] = [r["sha256"] for r in entries]
            if main not in self.directories:
                self.directories[main] = P.directory(main)
            paths = tuple(self.index.get(e["sha256"]) for e in entries)
            for row in self.directories[main]:
                key = row[:2]
                require(key not in PRIVATE, f"Private ID already exists in {name}")
                resources[key] = P.Resource(main, row, paths)
                owners[key] = name
        require(len(triplets) == 4, (mode, tier, gate))
        for key in ([(n, UNIT) for n in EXISTING] + [(n, MAT) for n in (HULL_MAT, LIVE_MAT)]
                    + [(n, TEX) for n in (HULL_TEX, LIVE_TEX)]):
            require(owners.get(key) in triplets, f"Unexpected AAT provider {key}")
        require(all((n, UNIT) not in resources for n in (WRECK, *DEBRIS)), "New native override")
        return resources, triplets


def _lod_end(raw: bytes) -> int:
    return max(at + 40 for _, _, at in audit.check_lod_steps(raw, table(raw, 100)))


def _mesh_end(raw: bytes) -> int:
    return max(m + u(raw, m + 124) + 24 * u(raw, m + 120) for m in table(raw, 100))


def _compatible(empire: Parts, clones: Parts) -> None:
    """Clones r26 appended wider boxes. Prove that *only* those boxes differ."""
    a, b = empire[0], clones[0]
    require(empire[1:] == clones[1:], "Cross-pack AAT stream or GPU mismatch")
    prefix = bytearray(b[:len(a)])
    for field, end in ((48, _lod_end), (100, _mesh_end)):
        start, other = u(a, field), u(b, field)
        struct.pack_into("<I", prefix, field, start)
        body = bytearray(b[other:end(b)])
        boxes = ([at for _, _, at in audit.check_lod_steps(a, table(a, 100))] if field == 48
                 else [m + 8 for m in table(a, 100)])
        for at in boxes:
            old = np.frombuffer(a, "<f4", 7, at)
            new = np.frombuffer(body, "<f4", 7, at - start)
            require((new[:3] <= old[:3]).all() and (new[3:] >= old[3:]).all(), "Narrowed box")
            new[:] = old
        require(a[start:end(a)] == body, "Non-bounds difference between visual tables")
    require(a == prefix, "Different AAT source UNITs")


def _surfaces(parts: Parts) -> list[M.Surface]:
    return [M.load_group(parts, m, g, mid) for m, g, mid in A.draws(parts[0])]


def _rebase(stock: bytes, source: Parts, wider: bytes) -> Parts:
    """Put the exact tier's visuals on the 25480438 prefix and retain native node indices."""
    raw, stream, gpu = source
    src, dst = M.graph(raw)[0], M.graph(stock)[0]
    lookup = {name: i for i, name in enumerate(dst)}
    require(len(lookup) == len(dst) and set(src) <= lookup.keys(), "Ambiguous node mapping")
    nodes = np.array([lookup[h] for h in src], "<u4")
    # One legacy autocannon rig omits a native socket. Match by name, never by ordinal.
    skins = []
    for at in table(raw, 88):
        skin = bytearray(C.native.skin_record(raw, at, C.native.remaps(raw, at)))
        joint = np.frombuffer(skin, "<u4", u(skin, 0), u(skin, 8))
        joint[:] = nodes[joint]
        skins.append(skin)
    meshes = bytearray(wider[u(wider, 100):_mesh_end(wider)])
    for m, n in zip(table(wider, 100), table(stock, 100), strict=True):
        refs = nodes[[u(wider, m + 44), u(wider, m + 48)]]
        require(tuple(refs) == struct.unpack_from("<II", stock, n + 44)
                and u(wider, m + 40) == u(stock, n + 40), "Mesh attachment mismatch")
        struct.pack_into("<II", meshes, m - u(wider, 100) + 44, *refs)
    at = u(raw, 112)
    blocks = {48: wider[u(wider, 48):_lod_end(wider)],
              92: raw[u(raw, 92):max(table(raw, 92)) + 448], 100: meshes,
              112: raw[at:at + 4 + 12 * u(raw, at)]}
    if skins:
        blocks[88] = C.native.B.pointer_table(skins)
    result = C.append_tables(stock, blocks), stream, gpu
    for before, after in zip(_surfaces(source), _surfaces(result), strict=True):
        require(before.material == after.material and np.array_equal(before.joints, after.joints)
                and np.array_equal(before.faces, after.faces) and np.array_equal(before.uv, after.uv)
                and np.allclose(before.xyz, after.xyz, atol=1e-5, rtol=0), "AAT bind pose drift")
    return result


def _bounds(xyz: np.ndarray) -> np.ndarray:
    return np.stack((xyz.min(0), xyz.max(0)))


def _local(xyz: np.ndarray, frame: np.ndarray) -> np.ndarray:
    return (xyz - frame[3, :3]) @ np.linalg.inv(frame[:3, :3])


def _fragment(s: M.Surface, index: int) -> M.Surface:
    """Box-project torn plates. Split only the vertices shared by different projection axes."""
    a, b, c = s.xyz[s.faces].transpose(1, 0, 2)
    cross = np.cross(b - a, c - a)
    axis = np.argmax(abs(cross), 1)
    code, inverse = np.unique(s.faces + axis[:, None] * len(s.xyz), return_inverse=True)
    axes, refs = np.divmod(code, len(s.xyz))
    xyz = s.xyz[refs]
    coords = (xyz - _bounds(xyz).mean(0)) * (.39 / np.ptp(xyz, axis=0).max())
    uv = np.column_stack([coords[np.arange(len(coords)), (axes + j) % 3] for j in (1, 2)])
    # The bottom of the private atlas is continuous plate, with flat native normal/ORM maps.
    uv += (.26 if index % 2 == 0 else .74, .75)
    return M.Surface(BURNT_MAT, xyz, s.normal[refs], np.repeat(uv[:, None], 3, axis=1),
                     inverse.reshape(-1, 3), s.weights[refs], s.joints[refs], s.color[refs])


def _turret(source: Parts, live: Parts, wreck: Parts, compact: bool) -> tuple[M.Surface, dict]:
    """Break the tube at the last collar, then fit the shell in the native wreck's bind frame."""
    native = _bounds(M.surfaces(live)[0].xyz)
    target = _bounds(M.surfaces(wreck)[0].xyz)
    # The rear, both sides and height coincide. Only the forward barrel detaches.
    delta = native - target
    require(delta[1, 1] > 2 and abs(np.delete(delta.ravel(), 4)).max() < .05, "Turret basis")
    lod = int(compact)
    donor, = M.surfaces(source, lod)
    require(donor.material == LIVE_MAT and donor.xyz[:, 1].max() > 6, "CIS turret donor")
    shell = donor.subset(donor.xyz[donor.faces, 1].max(1) < 3.56)
    # The next ring is 1.43 m further forward. Close the broken bore with a separate hard edge.
    end = np.flatnonzero(shell.xyz[:, 1] > 3.54)
    rim, unique = np.unique(shell.xyz[end].round(5), axis=0, return_index=True)
    require(len(rim) == (4 if compact else 8), "Barrel collar changed")
    x, _, z = (rim - rim.mean(0)).T
    ring = end[unique[np.argsort(np.arctan2(x, z))]]
    first = len(shell.xyz)
    refs = np.r_[np.arange(first), ring]
    shell.xyz = shell.xyz[refs]
    shell.uv = shell.uv[refs]
    shell.normal = shell.normal[refs]
    shell.color = shell.color[refs]
    shell.joints, shell.weights = shell.joints[refs], shell.weights[refs]
    shell.normal[first:] = (0, 1, 0)
    shell.uv[first:, 0] = (.74, .75) + (shell.xyz[ring][:, [0, 2]] - (0, .85)) * .2
    fan = [(first, first + i, first + i + 1) for i in range(1, len(ring) - 1)]
    shell.faces = np.vstack((shell.faces, fan))
    bounds = _bounds(shell.xyz)
    scale = np.ptp(target, axis=0) / np.ptp(bounds, axis=0)
    shell = shell.move(np.diag(scale), bounds.mean(0), target.mean(0) - bounds.mean(0))
    shell.material = BURNT_MAT
    require(np.allclose(_bounds(shell.xyz), target, atol=1e-5), "Detached turret fit")
    return shell, dict(forward="+Y", up="+Z", sourceLod=lod, sourceTriangles=len(donor.faces),
                       wreckTriangles=len(shell.faces), nativeLive=native.tolist(), nativeWreck=target.tolist(),
                       donorBounds=_bounds(donor.xyz).tolist(), fitScale=scale.tolist(),
                       capTriangles=len(fan), pivot=M.graph(wreck[0])[1][23, 3, :3].tolist())


def _rigid(stock: Parts, surfaces: list[M.Surface]) -> Parts:
    """Retain native rigid declarations, slots, node attachments and non-visual data."""
    raw, stream, _ = stock
    world = M.graph(raw)[1]
    meshes, layouts = table(raw, 100), table(raw, 92)
    require(not table(raw, 88) and not stream and not any(raw[16:24]), "External or skinned wreck")
    require(len(surfaces) in (1, len(meshes)), "Rigid surface count")
    vertices = [bytearray() for _ in layouts]
    indices = [bytearray() for _ in layouts]
    records, shared = [], {}
    mapping = A.bindings(raw)
    for i, m in enumerate(meshes):
        # In 25480438 these are five type-11 draws or three/six independent type-1 fragments.
        # Fail if the build adds a helper, instead of ever repurposing its storage.
        require(u(raw, m + 36) in (1, 11) and u(raw, m + 56) == 0xffffffff
                and u(raw, m + 120) == u(raw, m + 104) == 1, "Unexpected helper or skin")
        slot, = C.native.keys(raw, m)
        mapping[slot] = BURNT_MAT
        node = world[u(raw, m + 48)]
        li = u(raw, m + 60)
        key = (li, node.tobytes(), i % len(surfaces))
        if key not in shared:
            s = surfaces[i % len(surfaces)]
            require(len(s.xyz) <= 65535 and np.allclose(node[:3, :3], np.eye(3), atol=1e-6),
                    "Rigid format changed")
            la = layouts[li]
            attrs, stride = M.attributes(raw, la), u(raw, la + 356)
            offset = attrs[0, 0][1]
            require(attrs[0, 0][0] == 2 and attrs[1, 0] == (30, offset + 12)
                    and attrs[4, 0] == (33, offset + 16) and stride - offset in (28, 32)
                    and not u(raw, la + 396), "Rigid vertex declaration")
            v = np.zeros((len(s.xyz), stride), "u1")
            v[:, :offset] = 255
            v[:, offset:offset + 12].view("<f4")[:] = _local(s.xyz, node)
            v[:, offset + 12:offset + 16].view("<u4")[:, 0] = C.packed_frame(s)
            v[:, offset + 16:].view("<f2")[:] = np.tile(s.uv[:, 0], (1, (stride - offset - 16) // 4))
            shared[key] = (0, len(vertices[li]) // stride, len(v), len(indices[li]) // 2, s.faces.size, 0)
            vertices[li].extend(v.tobytes())
            indices[li].extend(s.faces.astype("<u2").tobytes())
        records.append(C.native.mesh_record(raw, m, (slot,), [shared[key]]))

    gpu, declarations = bytearray(), []
    for at, vb, ib in zip(layouts, vertices, indices, strict=True):
        la = bytearray(raw[at:at + 448])
        struct.pack_into("<I", la, 352, len(vb) // u(la, 356))
        struct.pack_into("<I", la, 392, len(ib) // 2)
        struct.pack_into("<4I", la, 416, C.aligned_append(gpu, vb, 64), len(vb),
                         C.aligned_append(gpu, ib, 64), len(ib))
        declarations.append(la)
    n = len(mapping)
    blocks = {92: C.native.B.pointer_table(declarations), 100: C.mesh_table(raw, records),
              112: struct.pack(f"<I{n}I{n}Q", n, *mapping, *mapping.values())}
    if table(raw, 48):
        blocks[48] = raw[u(raw, 48):_lod_end(raw)]
    result = C.append_tables(raw, blocks), stream, bytes(gpu)
    for i, check in enumerate(_surfaces(result)):
        s = surfaces[i % len(surfaces)]
        require(check.material == BURNT_MAT and np.array_equal(check.faces, s.faces)
                and np.allclose(check.xyz, s.xyz, atol=2e-5)
                and np.allclose(check.uv[:, 0], s.uv[:, 0], atol=.00025), "Rigid readback")
    return result


def _expand(raw: bytearray, at: int, points: np.ndarray) -> None:
    box = C.native.box(struct.unpack_from("<7f", raw, at), points)
    struct.pack_into("<7f", raw, at, *box)
    values = np.frombuffer(raw, "<f4", 7, at)
    require((values[:3] <= points.min(0)).all() and (values[3:6] >= points.max(0)).all()
            and np.isfinite(values).all(), "Culling box misses a draw")


def _visibility(parts: Parts, stock: bytes) -> tuple[Parts, dict]:
    """Enclose every local and bind-space draw, including separate shadow LOD chains."""
    raw, stream, gpu = parts
    main = bytearray(raw)
    meshes = table(raw, 100)
    world = M.graph(raw)[1]
    extents = defaultdict(list)
    for m, g, mid in A.draws(raw):
        s = M.load_group(parts, m, g, mid)
        # Skinned buffers can use an inverse-bind frame distinct from the attachment node.
        la = table(raw, 92)[u(raw, m + 60)]
        stride, pos = u(raw, la + 356), M.attributes(raw, la)[0, 0][1]
        local = np.ndarray((u(raw, g + 8), 3), "<f4", gpu,
                           u(raw, la + 416) + stride * u(raw, g + 4) + pos, (stride, 4))
        extents[m].extend((_bounds(local), _bounds(s.xyz), _bounds(_local(s.xyz, world[u(raw, m + 48)]))))
    require(len(extents) == len(meshes), "Missing AAT draw")
    points = np.concatenate([b for boxes in extents.values() for b in boxes])
    for m, boxes in extents.items():
        _expand(main, m + 8, np.concatenate(boxes))
    ranges, original_ranges = [], []
    for lod in table(raw, 48):
        count = u(raw, lod + 16)
        steps = [lod + u(raw, lod + 20 + j * 4) for j in range(count)]
        require(steps and all(u(raw, step + 8) for step in steps), "Empty AAT LOD")
        high = struct.unpack_from("<f", raw, steps[0])[0]
        low = struct.unpack_from("<f", raw, steps[-1] + 4)[0]
        original_ranges.append([high, low])
        struct.pack_into("<f", main, steps[0], max(high, 100.))
        struct.pack_into("<f", main, steps[-1] + 4, 0.)
        levels = [struct.unpack_from("<ff", main, step) for step in steps]
        require(all(a[1] == b[0] for a, b in zip(levels, levels[1:])), "LOD gap")
        ranges.append([levels[0][0], levels[-1][1]])
    footers = audit.check_lod_steps(main, meshes)
    for _, _, at in footers:
        frame = world[u(raw, at + 28)]
        _expand(main, at, np.vstack((points, _local(points, frame))))
    result = bytes(main), stream, gpu
    checks = audit.unit(result[0], weapon=True)
    base = u(stock, 52)
    end = base + 16 + 136 * checks["nodes"]
    require(P.unit_safe(result, stock) and not checks["errors"] and base == u(main, 52)
            and stock[base:end] == main[base:end] and M.VC.lod_descriptors(stock) ==
            M.VC.lod_descriptors(result[0]), "Native prefix, SceneGraph or LOD membership changed")
    used = audit.check_draws(main, gpu)
    draws = {m for m, _, _ in A.draws(main)}
    return result, dict(unit_safe=True, sceneGraphIdentical=True, parentsIdentical=True,
                        graphSha256=P.sha(stock[base:end]), nodes=len(world), meshes=len(meshes),
                        drawTypes=[u(main, m + 36) for m in meshes if m in draws],
                        nonDrawMeshes=len(meshes) - len(draws), inputLodRanges=original_ranges,
                        vertexStrides=[u(main, layout + 356) for layout in table(main, 92)],
                        skins=len(table(main, 88)), lodRanges=ranges, footerBoxes=len(footers),
                        meshBoxes=len(extents), boundsEncloseDraws=True, gpuBytes=len(gpu),
                        gpuSha256=P.sha(gpu), materials=sorted(map(hx, used)))


def _noise(rng: np.random.Generator, size: tuple[int, int], scales: tuple) -> np.ndarray:
    field = np.zeros(size[::-1], np.float32)
    for side, weight in scales:
        grain = rng.standard_normal((side, side), dtype=np.float32)
        field += weight * np.asarray(Image.fromarray(grain).resize(size, Image.Resampling.BICUBIC))
    return field


def _padding(image: Image.Image, active: np.ndarray) -> Image.Image:
    """Feather real edge colors over an ochre ground, including across wrap seams."""
    size = image.width // 4
    rng = np.random.default_rng(LIVE_TEX)
    grain = _noise(rng, (size, size), ((12, 6), (72, 4), (512, 3)))
    plate = np.clip(grain[:, :, None] + [193, 152, 91], 1, 255).astype("u1")
    result = Image.fromarray(plate)
    alpha = Image.fromarray(active.astype("u1") * 255)
    src = image.copy()
    src.putalpha(alpha)
    # Pillow resizes RGBA in premultiplied space. Transparent black has zero weight.
    src = src.resize((size, size), Image.Resampling.BOX)
    src = Image.fromarray(np.pad(np.asarray(src), ((32, 32), (32, 32), (0, 0)), mode="wrap"))
    for factor in (32, 16, 8, 4, 2):
        n = src.width // factor
        edge = src.resize((n, n), Image.Resampling.BOX).resize(src.size, Image.Resampling.BILINEAR)
        edge = edge.crop((32, 32, size + 32, size + 32))
        result.paste(edge.convert("RGB"), mask=edge.getchannel("A").point(lambda a: min(255, a * 3)))
    return result.resize(image.size, Image.Resampling.BILINEAR)


def _blocks(pixels: np.ndarray) -> np.ndarray:
    n = pixels.shape[0]
    if n < 4:
        pixels = np.pad(pixels, ((0, 4 - n), (0, 4 - n), (0, 0)), mode="edge")
    return pixels.reshape(max(1, n // 4), 4, -1, 4, 3).transpose(0, 2, 1, 3, 4).reshape(-1, 16, 3)


def _bc1(rgb: np.ndarray) -> np.ndarray:
    """Opaque RGB565 blocks for new padding and filtered tails. The r70 DLL only writes BC5/7."""
    color = rgb.astype(np.int32)
    light = color.sum(2)
    rows = np.arange(len(color))
    ends = color[rows[:, None], np.column_stack((light.argmax(1), light.argmin(1)))]
    r, g, b = ((ends * [31, 63, 31] + 127) // 255).transpose(2, 0, 1)
    packed = ((r << 11) | (g << 5) | b).clip(1)
    hi, lo = packed.max(1), packed.min(1)
    span = np.ptp(light, axis=1, keepdims=True)
    blend = ((light.max(1, keepdims=True) - light) * 3 + span // 2) // span.clip(1)
    blend[packed[:, 0] < packed[:, 1]] = 3 - blend[packed[:, 0] < packed[:, 1]]
    blend[hi == lo] = 0
    codes = np.array([0, 2, 3, 1], "<u4")[blend]
    indices = np.bitwise_or.reduce(codes << np.arange(0, 32, 2, dtype="<u4"), axis=1)
    return np.column_stack((hi | (lo << 16), indices)).astype("<u4")


def _repair_bc1(parts: Parts) -> tuple[Parts, dict]:
    """Keep every non-black sample at all five catalog resolutions, even in mixed BC1 blocks."""
    raw, stream, gpu = parts
    require(V.dimensions(raw) == (4096, 4096, 13, 71, 1) and not stream, "AAT albedo format")
    output = bytearray()
    levels = []
    for w, h, size in V.levels(raw):
        original = gpu[len(output):len(output) + size]
        src = F.dds.decode(original, w, h, 71)
        pixels = np.asarray(src)[:, :, :3]
        active = pixels.any(2)
        if not output:
            clean = _padding(src, active)
        else:
            clean = clean.resize((w, h), Image.Resampling.BOX)
        if w >= 256:
            blocks = np.frombuffer(original, "<u4").reshape(-1, 2).copy()
            used = _blocks(pixels).any(2)
            empty = ~used.any(1)
            blocks[empty] = _bc1(_blocks(np.asarray(clean))[empty])
            # Change only selectors that pointed at black. Keep endpoints and every other bit.
            mixed = used.any(1) & ~used.all(1)
            shifts = np.arange(0, 32, 2, dtype="<u4")
            codes = (blocks[mixed, 1, None] >> shifts) & 3
            donor = codes[np.arange(len(codes)), used[mixed].argmax(1)]
            codes = np.where(used[mixed], codes, donor[:, None])
            blocks[mixed, 1] = np.bitwise_or.reduce(codes << shifts, axis=1)
        else:
            # Refilter the small tail from repaired colors, all the way through 1x1.
            blocks = _bc1(_blocks(np.asarray(clean)))
        data = blocks.tobytes()
        clean = F.dds.decode(data, w, h, 71).convert("RGB")
        after = np.asarray(clean)
        require(len(data) == size and after.any(2).all(), f"Black BC1 mip {w}")
        if w >= 256:
            require(not np.any(active & np.any(after != pixels, axis=2)), "Changed active BC1 texel")
        levels.append(dict(width=w, blackBefore=int((~active).sum()), blackAfter=0,
                           exactNonblackTexels=int(active.sum()) if w >= 256 else None))
        output.extend(data)
    return (raw, b"", bytes(output)), dict(mips=levels)


def _scorched(live: Parts, wreck: Parts, proc: subprocess.Popen) -> Parts:
    """Reuse the tank's actual abrasion sheet, with localized carbon and oxidized edges."""
    image = np.array(F.top(live))
    wear = F.top(wreck).crop((20, 2080, 3232, 3856)).convert("L")
    wear = np.asarray(wear.resize((4096, 2048), Image.Resampling.LANCZOS))
    rng = np.random.default_rng(BURNT_TEX)
    x = np.arange(4096, dtype=np.float32) / 4096
    for half in (0, 1):
        noise = _noise(rng, (4096, 2048), ((17, .37), (53, .28), (163, .21), (631, .14), (1800, .11)))
        for start in range(0, 2048, 128):
            rows = slice(start, start + 128)
            y = np.arange(start, start + 128, dtype=np.float32)[:, None] / 4096
            metal = image[2048 * half:2048 * (half + 1)][rows, :, :3]
            grit = wear[rows].astype(np.float32) / 255
            grain = noise[rows]
            stain = np.zeros_like(grain)
            # Hatch, exposed turret cheeks, forward shroud and the two fragment fields.
            for cx, cy, radius in ((.605, .25, .065), (.79, .125, .042), (.885, .285, .056),
                                   (.73, .435, .055), (.242, .22, .085), (.67, .085, .042)):
                stain += np.exp(-((x - cx) ** 2 + (y - cy) ** 2) / radius ** 2)
            soot = (.13 + stain * .93 + grain * .38 + (.5 - grit) * .61).clip(0, .94)
            rust = (.6 - grit + grain * .16).clip(0, .6)
            paint = metal * (1 + .30 * (grit - .52)[:, :, None]) * [1., .95, .89]
            paint = paint * (1 - rust[:, :, None]) + [137, 73, 35] * rust[:, :, None]
            char = np.array([37, 31, 27]) + (grain * 10 + grit * 11)[:, :, None]
            metal[:] = np.clip(paint * (1 - soot[:, :, None]) + char * soot[:, :, None], 15, 255)
    return F.dds.encode_chain(live[0], Image.fromarray(image), 98, proc)


def _material(parts: Parts) -> Parts:
    raw, stream, gpu = parts
    slots = V.textures(raw)
    index = slots.index((V.DIFFUSE, LIVE_TEX))
    out = bytearray(raw)
    struct.pack_into("<Q", out, 136 + 4 * len(slots) + index * 8, BURNT_TEX)
    return bytes(out), stream, gpu


def _uv_coverage(parts: Parts, original: np.ndarray | None, size: int) -> dict:
    """Conservatively rasterize every visible triangle of every LOD, including tiny islands."""
    raw = parts[0]
    triangles = []
    for m, g, mid in A.draws(raw):
        if u(raw, m + 36) in (*C.VISIBLE, 1):
            s = M.load_group(parts, m, g, mid)
            triangles.append(s.uv[s.faces, 0])
    uv = np.concatenate(triangles)
    require(uv.min() >= 0 and uv.max() < 1, "Wrapped wreck UVs")
    result = dict(triangles=len(uv), uvMin=uv.min((0, 1)).tolist(), uvMax=uv.max((0, 1)).tolist(),
                  outsideAtlas=0, blackAfter=0)
    if original is None:
        return result
    mask = Image.new("L", (size, size))
    draw = ImageDraw.Draw(mask)
    for tri in (uv * size).astype(int).reshape(-1, 6).tolist():
        draw.polygon(tri, 255)
    covered = np.asarray(mask) != 0
    near = np.asarray(mask.filter(ImageFilter.MaxFilter(3))) != 0
    upper = uv[:, :, 1].max(1) < .5
    lower = uv[~upper]
    require(lower[:, :, 1].min() > .5, "Wreck triangle crosses the atlas seam")
    result.update(coveredTexels=int(covered.sum()), originalBlackCovered=int((original & covered).sum()),
                  originalBlackWithinOneTexel=int((original & near).sum()),
                  upperMarginPixels=float((.5 - uv[upper, :, 1].max()) * size),
                  lowerRightPaddingFaces=int((lower[:, :, 0].max(1) >= 3259 / 4096).sum()))
    return result


def _texture_check(parts: Parts) -> dict:
    meta = V.check(parts)
    raw, stream, gpu = parts
    if meta["dxgi"] == 98:
        require(np.frombuffer(stream or gpu, "u1")[::16].all(), "Invalid BC7 block")
    at = 0
    for w, h, size in V.levels(raw):
        level = F.dds.decode((stream or gpu)[at:at + size], w, h, meta["dxgi"])
        rgba = np.asarray(level)
        require(rgba[:, :, :3].any(2).all(), ("Pure black albedo mip", w, h))
        require(not np.any(rgba.view("<u4") == 0xffff00ff), ("Magenta albedo mip", w, h))
        at += size
    require(meta["mips"] == meta["width"].bit_length(), "Truncated mip tail")
    return dict(meta, blackTexelsAllMips=0, opaqueMagentaAllMips=0)


def _closure(pack: A.Archive, delta: A.Archive, native: A.Native, fallback: dict) -> dict:
    """Check parent shaders, effective samplers, and non-visual UNIT dependencies."""
    def resolve(key: A.Key) -> Parts:
        if key in delta:
            return delta[key].parts()
        if key in pack:
            return pack[key].parts()
        if key not in fallback:
            fallback[key] = native.parts(key)
        return fallback[key]

    shaders = {}

    def shader(mid: int) -> tuple[bytes, bytes]:
        if mid not in shaders:
            raw, stream, gpu = resolve((mid, MAT))
            require(not stream, f"Streamed material {mid:016x}")
            shaders[mid] = raw, gpu
        return shaders[mid]

    materials, wreck, deps = set(), set(), set()
    for (uid, kind), ref in delta.items():
        if kind != UNIT:
            continue
        raw = ref.parts()[0]
        names = set(A.bindings(raw).values())
        materials.update(names)
        if uid in (*HULLS, WRECK, *DEBRIS):
            wreck.update(names)
        for field, resource_type in ((8, 0x18dead01056b72e9), (32, 0xa486d4045106165c)):
            name, = struct.unpack_from("<Q", raw, field)
            if name:
                key = (name, resource_type)
                require(key in pack or native.providers(key), ("Missing rig dependency", key))
                deps.add(f"{name:016x}.{resource_type:016x}")
    roots = {mid: audit.shader_root(mid, shader) for mid in sorted(materials)}
    report, maps, declarations = {}, {}, {}
    for mid, (raw, gpu) in shaders.items():
        slots = V.textures(raw)
        require(len(dict(slots)) == len(slots), f"Duplicate sampler {mid:016x}")
        refs = {f"{slot:08x}": hx(tid) for slot, tid in slots if tid}
        declarations[hx(mid)] = dict(sha256=P.sha(raw + gpu), compiledBytes=len(gpu), slots=refs)
        for tid in refs.values():
            if tid not in maps:
                cpu, stream, data = resolve((int(tid, 16), TEX))
                width, height, _, fmt, _ = V.dimensions(cpu)
                maps[tid] = dict(width=width, height=height, dxgi=fmt, sha256=P.sha(cpu + stream + data))
    for mid, root in roots.items():
        # A sampler on the child overrides the native shader's white default.
        current, effective = mid, {}
        while True:
            effective = declarations[hx(current)]["slots"] | effective
            if current == root:
                break
            current, = struct.unpack_from("<Q", shaders[current][0], 24)
        if mid in wreck:
            for tid in effective.values():
                require(min(maps[tid]["width"], maps[tid]["height"]) > 1, f"Placeholder on wreck {mid:016x}")
        report[hx(mid)] = dict(shader=hx(root), slots=effective, wreck=mid in wreck)
    require({HULL_MAT, BURNT_MAT} <= wreck, "Wreck materials missing")
    wreck_maps = sorted({tid for mat in report.values() if mat["wreck"] for tid in mat["slots"].values()})
    for tid in wreck_maps:
        V.check(resolve((int(tid, 16), TEX)))
    return dict(materials=report, declarations=declarations, textures=maps, rigDependencies=sorted(deps),
                effectiveWreckTextures=wreck_maps, unresolved=[], wreckPlaceholders=[])


def build_aat_wreck_tiers(native: A.Native, proc: subprocess.Popen, empire_catalog_path: Path,
                          clones_catalog_path: Path, blobs_dir: Path
                          ) -> tuple[dict[str, dict[tuple[int, int], P.Resource]], dict]:
    """Generate in memory. Verify both effective selections on both packs before returning."""
    catalogs = Path(empire_catalog_path), Path(clones_catalog_path)
    sources = Sources(catalogs, Path(blobs_dir))
    require(not any(native.providers(key) for key in PRIVATE), "Native private asset collision")
    stock = {uid: native.parts((uid, UNIT)) for uid in (*EXISTING, WRECK, *DEBRIS)}
    report = dict(catalogs={p.name: V.digest(p) for p in catalogs}, profiles={}, padding={})
    repaired, originals, tiers, fallback = {}, {}, {}, {}
    for tier in F.PROFILES:
        selections, triplets = {}, {}
        for mode in SLOTS:
            for gate in GATES:
                key = f"{mode}/{gate['option']}"
                selections[key], triplets[key] = sources.select(mode, tier, gate)
        empire, clones = selections["empire/droids"], selections["clonedivers/droids"]
        entries, checks = {}, {}
        for uid in EXISTING:
            key = uid, UNIT
            a, b = empire[key].parts(), clones[key].parts()
            _compatible(a, b)
            for mode, parts in (("empire", a), ("clonedivers", b)):
                require(parts == selections[mode + "/mixed-droids"][key].parts(), "AAT option conflict")
            entries[uid] = _rebase(stock[uid][0], a, b[0])
        for key in ((HULL_TEX, TEX), (LIVE_TEX, TEX), (LIVE_MAT, MAT), (HULL_MAT, MAT)):
            require(all(pack[key].parts() == empire[key].parts() for pack in selections.values()),
                    f"Different shared AAT asset {key}")
        if tier == "full":
            for tid in (HULL_TEX, LIVE_TEX):
                originals[tid] = empire[tid, TEX].parts()
                repaired[tid], report["padding"][hx(tid)] = _repair_bc1(originals[tid])
            repaired[BURNT_TEX] = _scorched(repaired[LIVE_TEX], repaired[HULL_TEX], proc)
        for tid, original in originals.items():
            require(empire[tid, TEX].parts() == F.tier(original, tier), "Unexpected tier albedo")
        delta = {(tid, TEX): P.Generated(F.tier(parts, tier)) for tid, parts in repaired.items()}
        textures = {hx(tid): _texture_check(delta[tid, TEX].parts()) for tid in repaired}
        delta[BURNT_MAT, MAT] = P.Generated(_material(empire[LIVE_MAT, MAT].parts()))
        turret, fit = _turret(empire[CANNON, UNIT].parts(), stock[CANNON], stock[WRECK], tier == "potato256")
        entries[WRECK] = _rigid(stock[WRECK], [turret])
        for uid in DEBRIS:
            source = _surfaces(stock[uid])
            entries[uid] = _rigid(stock[uid], [_fragment(s, i) for i, s in enumerate(source)])
        mask = ~np.asarray(F.top(empire[HULL_TEX, TEX].parts()))[:, :, :3].any(2)
        for uid, parts in entries.items():
            result, info = _visibility(parts, stock[uid][0])
            if uid in EXISTING:
                require(result[1:] == empire[uid, UNIT].parts()[1:], "Changed tier geometry")
                info.update(tierGpuIdentical=True, crossPackIdenticalExceptBounds=True)
            if uid in (*HULLS, WRECK, *DEBRIS):
                info["uv"] = _uv_coverage(result, mask if uid in HULLS else None, len(mask))
            checks[hx(uid)] = info
            delta[uid, UNIT] = P.Generated(result)
        closures = [_closure(pack, delta, native, fallback) for pack in selections.values()]
        require(all(c == closures[0] for c in closures), f"Dependency mismatch {tier}")
        # Two dormant live-hull samplers are supplied by the pack in one selection
        # and by native archives in the other. Their actual bytes must still agree.
        for tid, meta in closures[0]["textures"].items():
            key = int(tid, 16), TEX
            meta["providers"] = {label: "shard" if key in delta else "pack" if key in pack else "native"
                                 for label, pack in selections.items()}
        tiers[tier] = delta
        report["profiles"][tier] = dict(units=checks, turret=fit, textures=textures, sources=triplets,
                                        checkedSelections=list(selections), dependencies=closures[0])
    for uid in (*EXISTING, WRECK):
        require(len(tiers["potato256"][uid, UNIT].parts()[2]) < len(tiers["full"][uid, UNIT].parts()[2]),
                f"Lost compact geometry {uid:016x}")
    return tiers, report


def _write(folder: Path, tiers: dict) -> dict:
    files = {}
    for tier, delta in tiers.items():
        path = folder / tier / (V.BUNDLE + str(SLOTS["empire"][1]))
        path.parent.mkdir(parents=True, exist_ok=True)
        P.write_archive(path, struct.pack("<I68x", 0xf0000011), delta, stream_alignment=64)
        archive = V.archive(path)
        require(archive.keys() == delta.keys() and
                all(r.parts() == delta[k].parts() for k, r in archive.items()), f"Readback failed {tier}")
        files[tier] = {}
        for part, suffix in zip(("main", "stream", "gpu_resources"), P.SUFFIXES, strict=True):
            file = path.with_name(path.name + suffix)
            files[tier][part] = dict(path=file.relative_to(folder).as_posix(),
                                     size=file.stat().st_size, sha256=V.digest(file))
    return files


def _entries(files: dict, mode: str, url_base: str) -> list[dict]:
    rows = []
    for tier, parts in files.items():
        for part, meta in parts.items():
            name = V.BUNDLE + str(SLOTS[mode][1]) + ("" if part == "main" else "." + part)
            for gate in GATES:
                rows.append(dict(name=name, size=meta["size"], sha256=meta["sha256"],
                                 url=url_base.rstrip("/") + "/" + meta["sha256"] if meta["size"] else "",
                                 modes=[mode], textureProfiles=[tier], **gate))
    return rows


def _readme(manifest: dict) -> str:
    lines = [
        "# CIS AAT wreck fix for build 25480438", "",
        "Offline shared shard for Empire r70 and Clones r52. Static checks only. No install or publication.",
        "", "## Integration", "",
        "Empire r71 already includes this shard. Its authoritative export is `manifest-r71.json`. "
        "The Clones r53 live turret and unversioned manifest are managed separately.",
        "", f"Builder base commit `{manifest['builderCommit']}`. "
        f"Builder SHA-256 `{manifest['builderSha256']}`.",
        "", "Use the following `pack.totalSize` after appending all 30 rows to the indicated unmodified catalog. "
        "This field sums every row, including mutually exclusive options.", "",
        "| Catalog | Mode | Target slot | New total bytes |",
        "|---|---|---:|---:|",
        *(f"| {row['version']} | `{mode}` | {row['slot']} | {row['totalSize']} |"
          for mode, row in manifest["integration"].items()), "",
        f"Empire uses `9ba626afa44a3aa3.patch_{SLOTS['empire'][1]}`. Clones uses `9ba626afa44a3aa3.patch_61` "
        "because r52 already assigns slot 51 to both droid selectors. Only the target name changes. "
        "Check slot ownership again before using these entries with a different catalog.", "",
        "Each tier and companion has two mutually exclusive entries. One requires `droids` and excludes "
        "`mixed-droids`. The other requires `mixed-droids`. Clones targets the `clonedivers` mode only.",
        "", "The URLs are proposed release paths. Set `--url-base` to the approved asset location before publication. "
        "The stored payloads are in `blobs/<sha256>`, including the zero-byte Full stream.",
        "", "## Triplets", "",
        "| Profile | Part | Bytes | SHA-256 |", "|---|---|---:|---|"]
    for tier, parts in manifest["profiles"].items():
        for part, f in parts.items():
            lines.append(f"| {tier} | {part} | {f['size']:,} | `{f['sha256']}` |")
    lines.extend(["", "## Resources", ""])
    for kind, ids in manifest["resources"].items():
        lines.append(f"- {kind} " + ", ".join(f"`{name}`" for name in ids))
    lines.extend([
        "", f"The two existing albedos retain their BC1 palettes on active blocks. The private material "
        f"`{hx(BURNT_MAT)}` inherits the live normal and ORM maps and samples the new BC7 "
        f"albedo `{hx(BURNT_TEX)}`. The lower half holds uninterrupted weathered plating for the debris.",
        "", "## Verification", "",
        "Both builds produced identical triplets. The archives were reopened and compared resource by resource. "
        "See `audit.profiles` for source digests, per-unit GPU hashes, UV coverage, shader roots and texture providers.",
        "", "Empire and Clones have identical AAT geometry. Clones adds wider culling boxes in the tables "
        "referenced at offsets 48 and 100. "
        "The builder checks the underlying bytes and takes the wider bounds. All ten units pass `P.unit_safe` "
        "and retain their complete native SceneGraphs. The seven existing units keep each tier's GPU bytes.",
        "", "All existing draw chains cover 100.0 through 0.0. The native debris units have no LOD steps. "
        "Their nine independent type-1 meshes retain their triangles and attachments. The five rigid turret "
        "draws share a fitted, capped shell. The separate barrel fragment keeps its native attachment.",
        "", "| Profile | Turret triangles | UV texels touching black before, hull / Shredder | Black after, all mips |",
        "|---|---:|---:|---:|"])
    for tier, data in manifest["audit"]["profiles"].items():
        hits = [data["units"][hx(uid)]["uv"]["originalBlackCovered"] for uid in HULLS]
        lines.append(f"| {tier} | {data['turret']['wreckTriangles']:,} | {hits[0]:,} / {hits[1]:,} | 0 |")
    lines.extend([
        "", "The UV test rasterizes every visible LOD into a conservative coverage mask. "
        "Neither hull reaches the large lower-right padding area. No effective wreck sampler uses a 1x1 "
        "placeholder. The supplied BC5/BC7 DLL writes the private atlas. "
        "The BC1 repairs preserve all decoded non-black texels at each tier's top resolution and "
        "refilter the small mip tail through 1x1.",
        "", "## Rebuild", "",
        "Run `tools/empire-forge/r71_aat_wreck.py` with Python 3.13. It uses the pinned catalogs, "
        "the native archive index, the local .NET 8 codec and the SHA store. For missing local blobs, "
        "the default paths also check retained QA exports and SHA caches. The original inputs stay read-only.",
        "", "The [standalone checks](verification/summary.json) cover both droid selections on both packs. "
        "The catalog comparison requires no added issues. Inherited findings remain in the raw reports. "
        "The full Empire comparison is in `empire-r71/verification/visual-asset-audit.json`.", ""])
    return "\n".join(lines)


def _catalog_check(tmp: Path, out: Path, blobs: Path, manifest: dict, native: A.Native) -> dict:
    """Recheck the same two source catalogs with and without the versioned wreck rows."""
    packs = {mode: P.read(path) for mode, path in zip(SLOTS, CATALOGS, strict=True)}
    index = blob_index({mode: data["pack"] for mode, data in packs.items()}, blobs)
    combined = []
    for mode, data in packs.items():
        pack = data["pack"]
        pack["files"].extend(manifest["files"][mode])
        pack["totalSize"] = manifest["integration"][mode]["totalSize"]
        for row in manifest["files"][mode]:
            index[row["sha256"]] = out / "blobs" / row["sha256"]
        path = tmp / f"combined-{mode}.json"
        A.save(path, data)
        combined.append(path)

    def material(mid: int):
        key = mid, MAT
        if not native.providers(key):
            return None
        main, _, gpu = native.parts(key)
        return main, gpu

    before = audit.audit(tmp / "baseline", index, CATALOGS, material)
    after = audit.audit(tmp / "combined", index, combined, material)
    require(before["issues"] == after["issues"] and after["unitsBeforeOverrides"] ==
            before["unitsBeforeOverrides"] + 50, "Shared wreck changed catalog findings")
    # The default audit chooses mixed droids. Exercise the other gate too.
    totals = [0, 0]
    for mode, catalog in zip(SLOTS, CATALOGS, strict=True):
        original = P.read(catalog)["pack"]
        for tier in F.PROFILES:
            results = []
            for i, pack in enumerate((original, packs[mode]["pack"])):
                files = selected_files(pack, mode, tier, GATES[0])
                mains = [dict(row, gpuSha256=files[name + ".gpu_resources"]["sha256"])
                         for name, row in files.items() if P.MAIN.fullmatch(name)]
                issues = audit.verify_geometry(mains, index, material)
                totals[i] += len(issues)
                results.append(sorted(issues))
            require(results[0] == results[1], f"All-droids draw regression {mode} {tier}")
    return dict(tool="tools/forge-lab/visual_asset_audit.py", toolSha256=V.digest(Path(audit.__file__)),
                nativeIndexSha256=V.digest(A.FORGE / "clones/verification/native-index-25480438.json"),
                defaultDrawClosureChecked=True, combinedCatalogs={m: V.digest(p) for m, p in zip(SLOTS, combined)},
                allDroidsGeometry=dict(baselineIssueCount=totals[0], combinedIssueCount=totals[1],
                                       addedIssues=0, resolvedIssues=0),
                baselineArchives=before["archives"], combinedArchives=after["archives"],
                baselineUnitRecords=before["unitsBeforeOverrides"], combinedUnitRecords=after["unitsBeforeOverrides"],
                baselineIssueCount=len(before["issues"]), combinedIssueCount=len(after["issues"]),
                clean=not after["issues"], exactIssueListMatch=True, addedIssues=[], resolvedIssues=[],
                inherited=after["issues"])


def _export(out: Path, manifest: dict, comparison: dict) -> None:
    """Publish only the versioned wreck export. The live turret belongs to another builder."""
    empire = out / "files-empire.json"
    clones = out / "files-clonedivers.json"
    if clones.exists():
        require(P.read(clones) == manifest["files"]["clonedivers"], "Clones integration drift")
    A.save(empire, manifest["files"]["empire"])
    A.save(out / "manifest-r71.json", manifest)
    (out / "README.md").write_text(_readme(manifest), encoding="utf-8", newline="\n")
    files = [item for tier in manifest["profiles"].values() for item in tier.values()]
    blobs = {item["sha256"] for item in files}
    inputs = dict(moduleSha256=manifest["builderSha256"], codecSha256=manifest["codecSha256"],
                  standaloneManifestSha256=V.digest(out / "manifest-r71.json"))
    combined = comparison.pop("combinedCatalogs")
    for mode, catalog in zip(SLOTS, CATALOGS, strict=True):
        inputs[mode] = dict(**manifest["integration"][mode], filename=catalog.name,
                            sha256=V.digest(catalog), combinedTestCatalogSha256=combined[mode],
                            filesAdded=len(manifest["files"][mode]))
        path = out / f"files-{mode}.json"
        if path.is_file():
            inputs[mode]["filesSha256"] = V.digest(path)
    selections = sum(len(t["checkedSelections"]) for t in manifest["audit"]["profiles"].values())
    maps = [v for tier in manifest["audit"]["profiles"].values() for v in tier["textures"].values()]
    require(selections == 20 and len(files) == 15, "Incomplete shared shard")
    A.save(out / "verification/summary.json", dict(
        gameBuild=manifest["gameBuild"], checkTier=manifest["checkTier"], gate="PASSED",
        scope="Standalone shard and zero added catalog issues. Inherited issues remain in wholeCatalog.",
        allDroidsGeometry=comparison.pop("allDroidsGeometry"), wholeCatalog=comparison,
        builderCommit=manifest["builderCommit"], inputs=inputs, published=False, newShardIssues=0,
        profiles=manifest["profiles"], standalone=dict(
            selections=selections, issues=0, repeatedByteIdentical=manifest["repeatByteIdentical"],
            mipLevels=sum(v["mips"] for v in maps), pureBlackTexels=sum(v["blackTexelsAllMips"] for v in maps),
            texturesPerTier=len(manifest["resources"]["TEX"]), materialsPerTier=len(manifest["resources"]["MAT"]),
            archiveTriplets=len(F.PROFILES), blobs=len(blobs), unitsPerTier=len(manifest["resources"]["UNIT"]))))
    # Never glob a shared directory into the archive. It also contains old audit
    # runs, a separate Clones build and its unversioned integration manifest.
    members = {"README.md", "manifest-r71.json", empire.name, "verification/summary.json"}
    if clones.is_file():
        members.add(clones.name)
    members.update(item["path"] for item in files)
    members.update("blobs/" + h for h in blobs)
    archive = out / "r71-aat-wreck.zip"
    with ZipFile(archive, "w") as bundle:
        for name in sorted(members):
            bundle.writestr(ZipInfo(name), (out / name).read_bytes(), ZIP_DEFLATED, compresslevel=1)
    with ZipFile(archive) as bundle:
        require(bundle.namelist() == sorted(members) and
                all(P.sha(bundle.read(name)) == V.digest(out / name) for name in members),
                "Shared AAT zip mismatch")
    # Retire only a byte-identical copy at the old Empire slot after readback.
    for item in files:
        old = out / item["path"].replace(".patch_1081", ".patch_1076")
        if out.resolve() == OUT.resolve() and old.exists():
            require(old.name.startswith(V.BUNDLE + "1076") and V.digest(old) == item["sha256"],
                    f"Unexpected legacy payload {old}")
            old.unlink()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dotnet", type=Path, default=DOTNET)
    parser.add_argument("--codec", type=Path, default=CODEC)
    parser.add_argument("--blobs", type=Path, default=A.BLOBS)
    parser.add_argument("--output", type=Path, default=OUT)
    parser.add_argument("--url-base", default="https://github.com/owendavidgoode/clonedivers/releases/"
                        "download/pack-2026.12.20-r71-files")
    args = parser.parse_args()
    native = A.Native()
    # Python 3.13 creates mode-0700 temporary directories that exclude the QA sandbox.
    stage = (STAGE / "empire-r71").resolve()
    tmp = stage / ("aat-repeat-" + uuid4().hex)
    tmp.mkdir()
    try:
        for run in (1, 2):
            print(f"Building and verifying five profiles, pass {run}/2", flush=True)
            with F.codec(args.dotnet, args.codec) as proc:
                tiers, report = build_aat_wreck_tiers(native, proc, *CATALOGS, args.blobs)
            dest = tmp / str(run)
            files = _write(dest, tiers)
            if run == 1:
                reference, checks = files, report
            else:
                require(reference == files and report == checks, "Nondeterministic build")
        out = args.output
        blobs = out / "blobs"
        shared = out.resolve() == OUT.resolve()
        if not shared:
            blobs.mkdir(exist_ok=True, parents=True)
        for parts in files.values():
            for item in parts.values():
                path = dest / item["path"]
                target = out / item["path"]
                blob = blobs / item["sha256"]
                require(path.read_bytes() == (tmp / "1" / item["path"]).read_bytes(), "Repeat byte mismatch")
                target.parent.mkdir(exist_ok=True)
                shutil.copyfile(path, target)
                if not shared and not blob.exists():
                    shutil.copyfile(path, blob)
                require(V.digest(target) == V.digest(blob) == item["sha256"], "Export digest mismatch")
        rows = {mode: _entries(files, mode, args.url_base) for mode in SLOTS}
        ids = {label: sorted(hx(n) for n, k in tiers["full"] if k == kind) for kind, label in TYPES.items()}
        integration = {}
        for mode, catalog in zip(SLOTS, CATALOGS, strict=True):
            pack = P.read(catalog)["pack"]
            require(V.digest(catalog) == report["catalogs"][catalog.name], "Source catalog changed during build")
            integration[mode] = dict(version=pack["version"], slot=SLOTS[mode][1],
                                     totalSize=sum(r["size"] for r in pack["files"] + rows[mode]))
        head = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=A.TOOLS, text=True).strip()
        manifest = dict(gameBuild="25480438", checkTier="static checks only", repeatByteIdentical=True,
                        builderCommit=head, builderSha256=V.digest(Path(__file__)),
                        codecSha256=V.digest(args.codec), profiles=files, files=rows, resources=ids,
                        integration=integration, published=False, audit=report)
        print("Comparing Empire and Clones catalogs with native draw closure", flush=True)
        _export(out, manifest, _catalog_check(tmp, out, args.blobs, manifest, native))
    finally:
        require(tmp.resolve() == tmp and tmp.parent == stage, "Unexpected scratch path")
        shutil.rmtree(tmp)
    print(f"15 byte-identical files, {len(tiers['full'])} resources per tier, {out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
