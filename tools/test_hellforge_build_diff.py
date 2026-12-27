#!/usr/bin/env python3
"""Offline unit test suite for `hellforge_build_diff.py`.

Exercises:
  - Built-in 13-manifest-mod (+ `vpm-compat` + `cis-fleet`) pin catalog invariants
  - Read-only dynamic extraction parity against `wt-v28` (when present on disk)
  - PE32+ & raw `.text` capture parsing, exact RVA matching, `clonedivers_em_layout.h`
    relocated-descriptor decoding, unique `.text` relocation & RIP-relative target
    recalculation, ambiguous/broken pin triage, and packed retail stub handling
  - Stingray `0xF0000011` loose archive + SLIM `DSAR`/`DSAA` `bundles.nxa` (raw & LZ4)
    delta scanning and incoming content archetype classification (Warbonds, guard
    dogs, ships/stratagems, vehicles, weapons)
  - DX12 root occlusion proxy shader (`0xA27D943B47749D46`) `0x0120` version checks
  - Wwise v154 `BKHD`/`DIDX`/`HIRC` delta scanning (`CAkSound`, `CAkAction`,
    `CAkEvent`, `uSourceID` rotation, `stype` stream migration, codec switch,
    pilot bank SHA-256 verification, and `0xF1BC14BA` Yoda event collision check)
  - End-to-end CLI execution (`--json-out` and `--markdown-out`)
"""

from __future__ import annotations

from pathlib import Path
import json
import struct
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
THIS_DIR = Path(__file__).resolve().parent
if str(THIS_DIR) not in sys.path:
    sys.path.insert(0, str(THIS_DIR))

import hellforge_build_diff as hbd  # noqa: E402

REPO_ROOT = THIS_DIR.parent


# ---------------------------------------------------------------------------
# Synthetic Binary Builders (PE32+, Stingray 0xF0000011, DSAR/DSAA, Wwise v154)
# ---------------------------------------------------------------------------

def build_synthetic_pe(
    *,
    timestamp: int,
    size_of_image: int,
    text_rva: int = 0x1000,
    text_size: int = 0x2000000,
    raw_text_size: int | None = None,
    fill_byte: int = 0xCC,
    placements: list[tuple[int, bytes]] | None = None,
) -> bytes:
    """Construct a minimal valid PE32+ image with one executable `.text` section."""
    pe_off = 0x80
    opt_size = 0xF0
    num_sections = 1
    headers_end = pe_off + 24 + opt_size + 40 * num_sections
    raw_ptr = 0x200
    actual_raw_size = text_size if raw_text_size is None else raw_text_size

    buf = bytearray(raw_ptr + actual_raw_size)
    buf[0:2] = b"MZ"
    struct.pack_into("<I", buf, 0x3C, pe_off)
    buf[pe_off : pe_off + 4] = b"PE\x00\x00"
    struct.pack_into("<HHIIIHH", buf, pe_off + 4, 0x8664, num_sections, timestamp, 0, 0, opt_size, 0x0022)

    opt_off = pe_off + 24
    struct.pack_into("<H", buf, opt_off, 0x020B)  # PE32+
    struct.pack_into("<I", buf, opt_off + 56, size_of_image)
    struct.pack_into("<I", buf, opt_off + 60, raw_ptr)

    sec_off = opt_off + opt_size
    assert sec_off + 40 <= raw_ptr and headers_end <= raw_ptr
    buf[sec_off : sec_off + 8] = b".text\x00\x00\x00"
    struct.pack_into(
        "<IIIIIIHHI",
        buf,
        sec_off + 8,
        text_size,
        text_rva,
        actual_raw_size,
        raw_ptr,
        0,
        0,
        0,
        0,
        0x60000020,  # IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ
    )

    if actual_raw_size > 0 and fill_byte != 0:
        buf[raw_ptr : raw_ptr + actual_raw_size] = bytes([fill_byte]) * actual_raw_size

    if placements:
        for rva, payload in placements:
            rel = rva - text_rva
            if 0 <= rel and rel + len(payload) <= actual_raw_size:
                buf[raw_ptr + rel : raw_ptr + rel + len(payload)] = payload
            else:
                raise AssertionError(f"Placement at RVA 0x{rva:X} (+{len(payload)}) outside synthetic .text")
    return bytes(buf)


def materialize_pin_bytes(
    pin: hbd.CodePin,
    placed_rva: int,
    *,
    target_rva_override: int | None = None,
    imm32_override: int | None = None,
) -> bytes:
    """Materialize concrete instruction bytes satisfying `pin` at `placed_rva`."""
    raw = bytearray(pin.pattern)
    if pin.mask is not None:
        for idx, m in enumerate(pin.mask):
            if m == 0x00:
                raw[idx] = 0x90
    if pin.rip_disp_offset is not None and pin.rip_instr_len is not None:
        target = target_rva_override if target_rva_override is not None else (pin.expected_target_rva or (placed_rva + pin.rip_instr_len + 0x100000))
        disp = target - (placed_rva + pin.rip_instr_len)
        struct.pack_into("<i", raw, pin.rip_disp_offset, disp)
    if pin.imm32_offset is not None:
        val = imm32_override if imm32_override is not None else (pin.expected_imm32 or 0)
        encoded = val - pin.imm32_bias
        struct.pack_into("<I", raw, pin.imm32_offset, encoded & 0xFFFFFFFF)
    return bytes(raw)


def populate_builtin_baseline_pes(rva_shift: int = 0, target_shift: int = 0) -> tuple[bytes, bytes]:
    """Build synthetic `game.dll` and `helldivers2.exe` matching all built-in pins."""
    cat = hbd.build_builtin_mod_catalog()
    game_placements: dict[int, bytes] = {}
    exe_placements: dict[int, bytes] = {}

    # Shared EntityManager relocated 4,096-record witness sites (records_offset = -0x210000, cap = 4096)
    em_offset = -0x210000
    em_cap = 4096
    game_placements[0xFD9DDB + rva_shift] = b"\x48\x8d\x80" + struct.pack("<i", em_offset // 8)
    game_placements[0x6F41F4 + rva_shift] = b"\x49\x8d\x85" + struct.pack("<i", em_offset)
    game_placements[0xFDA1C2 + rva_shift] = b"\x8b\xd0\xba" + struct.pack("<I", em_cap)
    game_placements[0xFDC06C + rva_shift] = b"\xf3\x00\x3d" + struct.pack("<I", em_cap)

    next_unpinned_game = 0x1E00000 + rva_shift
    next_unpinned_exe = 0x1200000 + rva_shift

    seen_keys: set[tuple[str, int | None, bytes, bytes | None]] = set()
    for spec in cat.values():
        for pin in spec.code_pins:
            if pin.source_file == "shared/clonedivers_em_layout.h":
                continue
            key = (pin.module, pin.rva, pin.pattern, pin.mask)
            if key in seen_keys:
                continue
            seen_keys.add(key)

            if pin.rva is not None:
                at_rva = pin.rva + rva_shift
            elif pin.module == "game.dll":
                at_rva = next_unpinned_game
                next_unpinned_game += 0x100
            else:
                at_rva = next_unpinned_exe
                next_unpinned_exe += 0x100

            tgt_override = None
            if pin.expected_target_rva is not None and target_shift != 0:
                tgt_override = pin.expected_target_rva + target_shift

            concrete = materialize_pin_bytes(pin, at_rva, target_rva_override=tgt_override)
            if pin.module == "game.dll":
                game_placements[at_rva] = concrete
            elif pin.module == "helldivers2.exe":
                exe_placements[at_rva] = concrete

    game_pe = build_synthetic_pe(
        timestamp=hbd.GAME_DLL_BASELINE["timestamp"] + (100 if rva_shift else 0),
        size_of_image=hbd.GAME_DLL_BASELINE["size_of_image"],
        text_size=0x2000000,
        placements=sorted(game_placements.items()),
    )
    exe_pe = build_synthetic_pe(
        timestamp=hbd.EXE_BASELINE["timestamp"] + (100 if rva_shift else 0),
        size_of_image=hbd.EXE_BASELINE["size_of_image"],
        text_size=0x1600000,
        placements=sorted(exe_placements.items()),
    )
    return game_pe, exe_pe


def build_stingray_archive(
    resources: list[tuple[int, int, bytes, bytes, bytes]],
) -> tuple[bytes, bytes, bytes]:
    """Build a valid `0xF0000011` Stingray `(main, stream, gpu)` archive triplet."""
    unique_types = sorted({t for _, t, _, _, _ in resources})
    num_types = len(unique_types)
    num_files = len(resources)

    header = bytearray(72)
    struct.pack_into("<III", header, 0, hbd.STINGRAY_ARCHIVE_MAGIC, num_types, num_files)

    type_table = bytearray(32 * num_types)
    for idx, tid in enumerate(unique_types):
        struct.pack_into("<Q", type_table, idx * 32 + 8, tid)

    dir_start = 72 + len(type_table)
    payload_start = dir_start + 80 * num_files
    # Align main payloads to 16 bytes
    pad0 = (-payload_start) % 16
    main_blob = bytearray(bytes(pad0))
    stream_blob = bytearray()
    gpu_blob = bytearray()
    dir_rows = bytearray()

    for ordinal, (res_id, type_id, m_bytes, s_bytes, g_bytes) in enumerate(resources):
        m_off = payload_start + len(main_blob) if m_bytes else 0
        main_blob.extend(m_bytes)
        main_blob.extend(bytes((-len(main_blob)) % 16))

        s_off = len(stream_blob) if s_bytes else 0
        stream_blob.extend(s_bytes)

        g_off = len(gpu_blob) if g_bytes else 0
        gpu_blob.extend(g_bytes)

        dir_rows.extend(
            hbd.STINGRAY_ROW_STRUCT.pack(
                res_id,
                type_id,
                m_off,
                s_off,
                g_off,
                0,
                0,
                len(m_bytes),
                len(s_bytes),
                len(g_bytes),
                16,
                0,
                ordinal,
            )
        )

    return bytes(header + type_table + dir_rows + main_blob), bytes(stream_blob), bytes(gpu_blob)


def build_dx12_root_shader_main(version: int, gpu_size: int) -> bytes:
    buf = bytearray(32)
    struct.pack_into("<I", buf, 0, version)
    struct.pack_into("<I", buf, 16, gpu_size)
    return bytes(buf)


def build_child_material_main(parent_shader_id: int) -> bytes:
    buf = bytearray(32)
    struct.pack_into("<I", buf, 0, 0x9999)  # Not a root shader when gpu_size == 0
    struct.pack_into("<Q", buf, 24, parent_shader_id)
    return bytes(buf)


def lz4_encode_literal_only_or_rle(payload: bytes) -> bytes:
    """Valid raw LZ4 block encoder (uses literal token + optional final match for test coverage)."""
    n = len(payload)
    out = bytearray()
    token = (15 << 4) if n >= 15 else (n << 4)
    out.append(token)
    if n >= 15:
        rem = n - 15
        while rem >= 255:
            out.append(255)
            rem -= 255
        out.append(rem)
    out.extend(payload)
    return bytes(out)


def wrap_dsar_chunks(chunks_uncomp: list[bytes], *, use_lz4: bool = False) -> bytes:
    codec = 3 if use_lz4 else 0
    count = len(chunks_uncomp)
    hdr_size = 32 + 32 * count
    total_uncomp = sum(len(c) for c in chunks_uncomp)
    hdr = struct.pack("<4s4sIIQ8s", b"DSAR", b"\x01\x00\x00\x00", count, hdr_size, total_uncomp, bytes(8))
    chunk_entries = bytearray()
    comp_blobs = bytearray()
    uncomp_cur = 0
    file_off_cur = hdr_size
    for raw in chunks_uncomp:
        comp = lz4_encode_literal_only_or_rle(raw) if use_lz4 else raw
        chunk_entries.extend(hbd.DSAR_CHUNK_STRUCT.pack(uncomp_cur, file_off_cur, len(raw), len(comp), codec, 0))
        comp_blobs.extend(comp)
        uncomp_cur += len(raw)
        file_off_cur += len(comp)
    return hdr + bytes(chunk_entries) + bytes(comp_blobs)


def write_slim_bundles_nxa(data_dir: Path, logical_files: dict[str, bytes], *, use_lz4: bool = True) -> None:
    """Write `bundles.nxa` + `bundle_0.nxb` in SLIM `DSAR`/`DSAA` format (one DSAR chunk per logical file)."""
    bundle_name = "bundle_0.nxb"
    arch_order = sorted(logical_files.keys())
    chunks_list: list[bytes] = []
    spans: dict[str, tuple[int, int]] = {}
    uncomp_cur = 0
    for name in arch_order:
        raw = logical_files[name]
        spans[name] = (uncomp_cur, len(raw))
        chunks_list.append(raw)
        uncomp_cur += len(raw)

    (data_dir / bundle_name).write_bytes(wrap_dsar_chunks(chunks_list, use_lz4=use_lz4))

    num_arch = len(arch_order)
    num_files = 1
    entries_start = 24 + 24 * num_arch + 4 * num_files
    entries_buf = bytearray()
    strings_buf = bytearray()
    arch_records = bytearray()

    str_base = entries_start + 16 * num_arch

    def add_str(s: str) -> int:
        off = str_base + len(strings_buf)
        strings_buf.extend(s.encode("ascii") + b"\x00")
        return off

    for idx, name in enumerate(arch_order):
        uncomp_off, sz = spans[name]
        ent_off = entries_start + 16 * idx
        entries_buf.extend(struct.pack("<I4xI3xB", 0, uncomp_off, 0))
        name_off = add_str(name)
        arch_records.extend(struct.pack("<QIIQ", sz, name_off, 1, ent_off))

    fn_off = add_str(bundle_name)
    dsaa_hdr = struct.pack("<4s5I", b"DSAA", 1, 0, num_files, num_arch, 0)
    dsaa_payload = dsaa_hdr + arch_records + struct.pack("<I", fn_off) + entries_buf + strings_buf
    (data_dir / "bundles.nxa").write_bytes(wrap_dsar_chunks([dsaa_payload], use_lz4=use_lz4))


def build_wwise_bank_v154(
    *,
    bkhd_version: int = 154,
    bank_short_id: int = 0x12345678,
    didx_media: dict[int, bytes] | None = None,
    sounds: list[tuple[int, int, int, int, int]] | None = None,  # (oid, plugin, stype, src_id, mem_sz)
    play_actions: list[tuple[int, int]] | None = None,          # (action_oid, target_oid)
    events: list[tuple[int, list[int]]] | None = None,          # (event_oid, [action_oids])
) -> bytes:
    """Build a valid Wwise `.bnk` containing `BKHD`, optional `DIDX`/`DATA`, and `HIRC`."""
    chunks = bytearray()

    bkhd_body = struct.pack("<IIII", bkhd_version, bank_short_id, 0, 0)
    chunks.extend(struct.pack("<4sI", b"BKHD", len(bkhd_body)) + bkhd_body)

    if didx_media:
        didx_body = bytearray()
        data_body = bytearray()
        for mid, wem in sorted(didx_media.items()):
            data_body.extend(bytes((-len(data_body)) % 16))
            didx_body.extend(struct.pack("<III", mid, len(data_body), len(wem)))
            data_body.extend(wem)
        chunks.extend(struct.pack("<4sI", b"DIDX", len(didx_body)) + didx_body)
        chunks.extend(struct.pack("<4sI", b"DATA", len(data_body)) + data_body)

    hirc_objs: list[bytes] = []
    for oid, plugin, stype, src_id, mem_sz in (sounds or []):
        # kind=2 CAkSound: <IBIIIB (18 bytes) + minimal NodeBaseParams (12 bytes)
        payload = struct.pack("<IBIIIB", plugin, stype, src_id, src_id, mem_sz, 0) + bytes(12)
        hirc_objs.append(struct.pack("<BII", 2, 4 + len(payload), oid) + payload)

    for act_oid, target_oid in (play_actions or []):
        # kind=3 CAkAction: scope=0x03, type=0x04 (Play), idExt=<I>, flags=0x00
        payload = struct.pack("<BBIB", 3, 4, target_oid, 0)
        hirc_objs.append(struct.pack("<BII", 3, 4 + len(payload), act_oid) + payload)

    for ev_oid, act_ids in (events or []):
        assert len(act_ids) < 128
        payload = bytes([len(act_ids)]) + b"".join(struct.pack("<I", a) for a in act_ids)
        hirc_objs.append(struct.pack("<BII", 4, 4 + len(payload), ev_oid) + payload)

    hirc_body = struct.pack("<I", len(hirc_objs)) + b"".join(hirc_objs)
    chunks.extend(struct.pack("<4sI", b"HIRC", len(hirc_body)) + hirc_body)
    return bytes(chunks)


# ---------------------------------------------------------------------------
# Unit Test Cases
# ---------------------------------------------------------------------------

class HellforgeBuildDiffTests(unittest.TestCase):

    def test_builtin_catalog_covers_all_13_manifest_mods_plus_companions(self) -> None:
        cat = hbd.build_builtin_mod_catalog()
        manifest_mods = sorted(k for k, v in cat.items() if v.is_hellforge_manifest_mod)
        expected_13 = [
            "chaos-invasions",
            "clean-exit",
            "dedicated-melee-slot",
            "doubled-stratagems",
            "empire-atst-writer",
            "empire-camera-pullback",
            "empire-lego-yoda",
            "empire-tie-switch",
            "faster-corpse-cleanup",
            "heavy-seaf-presence",
            "lego-compact-leaf-writer",
            "starwars-localization",
            "titanfall-walker-hud",
        ]
        self.assertEqual(manifest_mods, expected_13)
        self.assertIn("vpm-compat", cat)
        self.assertIn("cis-fleet", cat)
        self.assertEqual(hbd.BASELINE_DX12_SHADER_VERSION, 0x0120)
        self.assertEqual(hbd.ROOT_OCCLUSION_PROXY_SHADER_ID, 0xA27D943B47749D46)
        self.assertEqual(hbd.WWISE_BASELINE_BKHD_VERSION, 154)

    @unittest.skipUnless((REPO_ROOT / "forge-mods").is_dir(), "forge-mods directory not present")
    def test_live_repo_pin_extraction_and_readonly_parity(self) -> None:
        cat = hbd.extract_wt_pin_catalog(REPO_ROOT)
        manifest_mods = sorted(k for k, v in cat.items() if v.is_hellforge_manifest_mod)
        self.assertEqual(len(manifest_mods), 13)
        total_pins = sum(len(v.code_pins) for v in cat.values())
        self.assertGreaterEqual(total_pins, 1400)
        self.assertGreaterEqual(len(cat["clean-exit"].code_pins), 80)
        self.assertGreaterEqual(len(cat["empire-atst-writer"].code_pins), 17)
        self.assertGreaterEqual(len(cat["empire-tie-switch"].code_pins), 5)

        base_snap = hbd.load_builtin_baseline_snapshot(REPO_ROOT)
        self.assertEqual(len(base_snap.stratagems), 149)
        guard_dogs = [name for name in base_snap.stratagems.values() if name.startswith("AX/")]
        self.assertEqual(len(guard_dogs), 5)

        # Verify every RVA-pinned built-in CodePin is byte-consistent with live wt-v28 extracted pins
        builtin_cat = hbd.build_builtin_mod_catalog()
        for folder, bspec in builtin_cat.items():
            espec = cat[folder]
            extracted_by_rva = {(p.module, p.rva): p for p in espec.code_pins if p.rva is not None}
            for bpin in bspec.code_pins:
                if bpin.rva is not None:
                    self.assertIn((bpin.module, bpin.rva), extracted_by_rva, f"Missing {folder} {bpin.name} 0x{bpin.rva:X}")
                    epin = extracted_by_rva[(bpin.module, bpin.rva)]
                    min_len = min(len(bpin.pattern), len(epin.pattern))
                    self.assertEqual(
                        bpin.pattern[:min_len],
                        epin.pattern[:min_len],
                        f"Byte drift in {folder} {bpin.name} at 0x{bpin.rva:X}",
                    )

    def test_lz4_match_decompression_and_bounds_guard(self) -> None:
        # Token: 4 literals ("ABCD") + match length 8 (4 + 4) at offset 4 -> "ABCDABCDABCD" (12 bytes)
        lz4_stream = bytes([0x44]) + b"ABCD" + struct.pack("<H", 4)
        decoded = hbd.lz4_decompress_block(lz4_stream, 12)
        self.assertEqual(decoded, b"ABCDABCDABCD")
        with self.assertRaises(ValueError):
            hbd.lz4_decompress_block(lz4_stream, 11)

    def test_ambiguous_pin_and_out_of_bounds_global_rva_triage(self) -> None:
        pin = hbd._mk_pin("dup_test", "game.dll", 0x2000, "48 89 5C 24 08 57 48 83 EC 30", "test.h")
        pe_bytes = build_synthetic_pe(
            timestamp=1800000005,
            size_of_image=0x100000,  # Smaller than 0x3326308 globals -> OOB global detection
            text_size=0x20000,
            placements=[
                (0x4000, pin.pattern),
                (0x8000, pin.pattern),
            ],
        )
        img = hbd.BinaryImage("game.dll", pe_bytes)
        res = hbd.evaluate_pin_on_image(pin, img)
        self.assertEqual(res["status"], "AMBIGUOUS")
        self.assertEqual(res["hit_count"], 2)

        snap = hbd.BuildSnapshot(label="shrunk", build_id="26100999", images={"game.dll": img})
        rep = hbd.analyze_build_diff(hbd.load_builtin_baseline_snapshot(), snap)
        # starwars-localization has 0 code pins, 1 global at 0x3326308 (> 0x100000) -> MANUAL_RE_REQUIRED
        self.assertEqual(rep["mods"]["starwars-localization"]["verdict"], "MANUAL_RE_REQUIRED")
        self.assertFalse(rep["mods"]["starwars-localization"]["global_rva_checks"][0]["in_image_bounds"])

    def test_json_manifest_snapshot_roundtrip_and_modified_archives(self) -> None:
        base_manifest = {
            "build_id": "25480438",
            "archives": {
                "deadbeef00000001": [
                    {"resource_id": "0x1111", "type_id": hex(hbd.TYPE_UNIT), "main_size": 100, "stream_size": 0, "gpu_size": 200},
                ],
                "deadbeef00000002": [
                    {"resource_id": "0x2222", "type_id": hex(hbd.TYPE_TEXTURE), "main_size": 64, "stream_size": 512, "gpu_size": 0},
                ],
            },
        }
        cand_manifest = {
            "build_id": "26100999",
            "archive_hints": {"cafebabe00000003": "AX/LAS-99 Heavy Guard Dog"},
            "archives": {
                "deadbeef00000001": [
                    {"resource_id": "0x1111", "type_id": hex(hbd.TYPE_UNIT), "main_size": 128, "stream_size": 0, "gpu_size": 256},
                ],
                "cafebabe00000003": [
                    {"resource_id": "0x3333", "type_id": hex(hbd.TYPE_UNIT), "main_size": 256, "stream_size": 0, "gpu_size": 1024},
                ],
            },
        }
        with tempfile.TemporaryDirectory() as td:
            bp = Path(td) / "base.json"
            cp = Path(td) / "cand.json"
            bp.write_text(json.dumps(base_manifest), encoding="utf-8")
            cp.write_text(json.dumps(cand_manifest), encoding="utf-8")

            rep = hbd.analyze_build_diff(hbd.load_build_snapshot(bp), hbd.load_build_snapshot(cp))
            self.assertEqual(rep["archives"]["added_archive_ids"], ["cafebabe00000003"])
            self.assertEqual(rep["archives"]["removed_archive_ids"], ["deadbeef00000002"])
            self.assertEqual(len(rep["archives"]["modified_archives"]), 1)
            self.assertEqual(rep["archives"]["modified_archives"][0]["archive_id"], "deadbeef00000001")
            self.assertIn("cafebabe00000003", rep["archives"]["added_by_category"]["guard_dog"])

    def test_pe_exact_match_and_shared_em_layout_resolution(self) -> None:
        game_pe, exe_pe = populate_builtin_baseline_pes(rva_shift=0)
        with tempfile.TemporaryDirectory() as td:
            cand_dir = Path(td) / "cand"
            cand_dir.mkdir()
            (cand_dir / "game.dll").write_bytes(game_pe)
            (cand_dir / "helldivers2.exe").write_bytes(exe_pe)

            base = hbd.load_builtin_baseline_snapshot()
            cand = hbd.load_build_snapshot(cand_dir)
            report = hbd.analyze_build_diff(base, cand)

            self.assertFalse(report["is_new_build"])
            self.assertEqual(report["shared_entity_manager_layout"]["status"], "RESOLVED")
            self.assertEqual(report["shared_entity_manager_layout"]["capacity"], 4096)
            self.assertTrue(report["shared_entity_manager_layout"]["relocated"])
            self.assertEqual(report["shared_entity_manager_layout"]["records_offset"], "-0x210000")

            for folder, m in report["mods"].items():
                self.assertEqual(m["verdict"], "MATCHES_BASELINE", f"{folder} did not match baseline: {m['non_matching_pins']}")

    def test_pe_relocation_auto_detection_and_rip_target_recalculation(self) -> None:
        game_pe, exe_pe = populate_builtin_baseline_pes(rva_shift=0x240, target_shift=0x1000)
        with tempfile.TemporaryDirectory() as td:
            cand_dir = Path(td) / "cand_new"
            cand_dir.mkdir()
            (cand_dir / "game.dll").write_bytes(game_pe)
            (cand_dir / "helldivers2.exe").write_bytes(exe_pe)
            (cand_dir / "build-manifest.json").write_text(json.dumps({"build_id": "26100999"}), encoding="utf-8")

            base = hbd.load_builtin_baseline_snapshot()
            cand = hbd.load_build_snapshot(cand_dir)
            report = hbd.analyze_build_diff(base, cand)

            self.assertTrue(report["is_new_build"])
            # Zero-code-pin mods only need build_id bump
            self.assertEqual(report["mods"]["starwars-localization"]["verdict"], "READY_BUILD_ID_BUMP_ONLY")
            self.assertEqual(report["mods"]["cis-fleet"]["verdict"], "READY_BUILD_ID_BUMP_ONLY")

            # Mods with unique code pins become AUTO_RELOCATABLE with +0x240 delta
            tie_mod = report["mods"]["empire-tie-switch"]
            self.assertEqual(tie_mod["verdict"], "AUTO_RELOCATABLE")
            self.assertEqual(len(tie_mod["relocated_pins"]), 5)
            for rp in tie_mod["relocated_pins"]:
                self.assertEqual(rp["rva_delta"], 0x240)
                if rp["name"] == "kTieExeHasLoadedPin":
                    self.assertEqual(rp["resolved_target_rva"], f"0x{0x1A10208 + 0x1000:X}")

            # Masked signature-only RIP resolvers also flag target shift
            hsp_mod = report["mods"]["heavy-seaf-presence"]
            self.assertEqual(hsp_mod["verdict"], "AUTO_RELOCATABLE")
            steer_reloc = [p for p in hsp_mod["relocated_pins"] if p["name"] == "steer.mission.0"]
            self.assertEqual(len(steer_reloc), 1)
            self.assertEqual(steer_reloc[0]["resolved_target_rva"], f"0x{53634720 + 0x1000:X}")

    def test_pe_broken_pin_and_packed_retail_stub_detection(self) -> None:
        # 1. Packed retail stub (0-byte or zero-filled .text raw section) -> UNVERIFIABLE_PACKED
        packed_game = build_synthetic_pe(
            timestamp=1800000000,
            size_of_image=75000000,
            text_size=0x2000000,
            raw_text_size=0x200,
            fill_byte=0x00,
        )
        packed_exe = build_synthetic_pe(
            timestamp=1800000001,
            size_of_image=61000000,
            text_size=0x1600000,
            raw_text_size=0x200,
            fill_byte=0x00,
        )
        with tempfile.TemporaryDirectory() as td:
            pdir = Path(td) / "packed"
            pdir.mkdir()
            (pdir / "game.dll").write_bytes(packed_game)
            (pdir / "helldivers2.exe").write_bytes(packed_exe)

            rep_packed = hbd.analyze_build_diff(hbd.load_builtin_baseline_snapshot(), hbd.load_build_snapshot(pdir))
            self.assertEqual(rep_packed["mods"]["empire-tie-switch"]["verdict"], "UNVERIFIABLE_PACKED")

            # 2. Adding a raw `.text` capture companion file unlocks pin scanning; mutating a pin marks MANUAL_RE_REQUIRED
            game_pe, exe_pe = populate_builtin_baseline_pes(rva_shift=0)
            mutated_game = bytearray(game_pe)
            # Corrupt kTiePkgRequestPin at RVA 0x12FE350 (raw_ptr 0x200 + 0x12FD350)
            corrupt_off = 0x200 + (0x12FE350 - 0x1000)
            mutated_game[corrupt_off : corrupt_off + 16] = b"\x0F\x0B" * 8

            udir = Path(td) / "broken"
            udir.mkdir()
            (udir / "game.dll").write_bytes(bytes(mutated_game))
            (udir / "helldivers2.exe").write_bytes(exe_pe)

            rep_broken = hbd.analyze_build_diff(hbd.load_builtin_baseline_snapshot(), hbd.load_build_snapshot(udir))
            self.assertEqual(rep_broken["mods"]["empire-tie-switch"]["verdict"], "MANUAL_RE_REQUIRED")
            self.assertEqual(rep_broken["mods"]["empire-tie-switch"]["pin_status_counts"]["BROKEN"], 1)

    def test_stingray_archive_and_slim_bundles_nxa_lz4_content_deltas(self) -> None:
        base_arch, _, _ = build_stingray_archive([
            (0x2C26BC4C6592FA14, hbd.TYPE_PACKAGE, b"EAGLE_BASE_PKG\x00\x00", b"", b""),
        ])
        new_guard_dog_bank = build_wwise_bank_v154(
            bank_short_id=0x77889900,
            sounds=[(101, hbd.WWISE_PLUGIN_VORBIS, 0, 5001, 128)],
            play_actions=[(201, 101)],
            events=[(301, [201])],
        )
        # Newly added guard dog archive (1 UNIT + 1 STATE_MACHINE + 1 BANK, compact GPU)
        gd_main, gd_stream, gd_gpu = build_stingray_archive([
            (0xAA11BB22CC33DD44, hbd.TYPE_UNIT, b"NEW_GUARD_DOG_UNIT", b"", b"\x00" * 4096),
            (0xAA11BB22CC33DD44, hbd.TYPE_STATE_MACHINE, b"DRONE_FSM", b"", b""),
            (0xAA11BB22CC33DD45, hbd.TYPE_BANK, new_guard_dog_bank, b"", b""),
        ])
        # Newly added Wings of Annihilation ship/stratagem archive
        ship_main, ship_stream, ship_gpu = build_stingray_archive([
            (0xEE55FF6677889900, hbd.TYPE_UNIT, b"EAGLE_INTERCEPTOR_UNIT", b"", b"\x00" * 16384),
            (0xEE55FF6677889901, hbd.TYPE_PARTICLES, b"AFTERBURNER_VFX", b"", b""),
        ])
        # Newly added Warbond kit archive (1 PACKAGE + 3 UNITs + 2 child MATERIALs)
        wb_main, _, _ = build_stingray_archive([
            (0x1111222233334440, hbd.TYPE_PACKAGE, b"WARBOND_WINGS_PKG", b"", b""),
            (0x1111222233334441, hbd.TYPE_UNIT, b"HELMET_UNIT", b"", b""),
            (0x1111222233334442, hbd.TYPE_UNIT, b"TORSO_UNIT", b"", b""),
            (0x1111222233334443, hbd.TYPE_UNIT, b"CAPE_UNIT", b"", b""),
            (0x1111222233334444, hbd.TYPE_MATERIAL, build_child_material_main(hbd.ROOT_OCCLUSION_PROXY_SHADER_ID), b"", b""),
            (0x1111222233334445, hbd.TYPE_MATERIAL, build_child_material_main(hbd.ROOT_OCCLUSION_PROXY_SHADER_ID), b"", b""),
        ])

        with tempfile.TemporaryDirectory() as td:
            bdir = Path(td) / "base"
            (bdir / "data").mkdir(parents=True)
            write_slim_bundles_nxa(bdir / "data", {"0011223344556677": base_arch}, use_lz4=True)
            (bdir / "title-fields-25480438.json").write_text(
                json.dumps({"build": "25480438", "columns": ["type", "sdkName"], "rows": [[73, "AX/AR-23 Guard Dog"]]}),
                encoding="utf-8",
            )

            cdir = Path(td) / "cand"
            (cdir / "data").mkdir(parents=True)
            write_slim_bundles_nxa(
                cdir / "data",
                {
                    "0011223344556677": base_arch,
                    "a1b2c3d4e5f60001": gd_main,
                    "a1b2c3d4e5f60001.stream": gd_stream,
                    "a1b2c3d4e5f60001.gpu_resources": gd_gpu,
                    "b2c3d4e5f6a10002": wb_main,
                },
                use_lz4=True,
            )
            # Also drop a loose archive file in `data/` to verify hybrid SLIM + loose discovery
            (cdir / "data/c3d4e5f6a1b20003").write_bytes(ship_main)
            (cdir / "data/c3d4e5f6a1b20003.gpu_resources").write_bytes(ship_gpu)
            (cdir / "title-fields-26100999.json").write_text(
                json.dumps({
                    "build": "26100999",
                    "columns": ["type", "sdkName"],
                    "rows": [
                        [73, "AX/AR-23 Guard Dog"],
                        [150, "AX/PLAS-91 Seeker Guard Dog"],
                        [151, "Eagle Interceptor Air Superiority"],
                    ],
                }),
                encoding="utf-8",
            )

            report = hbd.analyze_build_diff(hbd.load_build_snapshot(bdir), hbd.load_build_snapshot(cdir))
            arch = report["archives"]
            self.assertEqual(
                arch["added_archive_ids"],
                ["a1b2c3d4e5f60001", "b2c3d4e5f6a10002", "c3d4e5f6a1b20003"],
            )
            self.assertIn("a1b2c3d4e5f60001", arch["added_by_category"]["guard_dog"])
            self.assertIn("b2c3d4e5f6a10002", arch["added_by_category"]["warbond_or_kit"])
            self.assertIn("c3d4e5f6a1b20003", arch["added_by_category"]["ship_or_stratagem"])
            self.assertEqual(len(arch["new_stratagems"]), 2)
            self.assertEqual(arch["new_stratagems"][0]["category"], "guard_dog")
            self.assertEqual(arch["new_stratagems"][1]["category"], "ship_or_stratagem")

    def test_dx12_root_occlusion_proxy_shader_version_bump(self) -> None:
        gpu_blob = b"\xAA" * 512
        ok_main, _, ok_gpu = build_stingray_archive([
            (hbd.ROOT_OCCLUSION_PROXY_SHADER_ID, hbd.TYPE_MATERIAL, build_dx12_root_shader_main(0x0120, len(gpu_blob)), b"", gpu_blob),
            (0x123456789ABCDEF0, hbd.TYPE_MATERIAL, build_child_material_main(hbd.ROOT_OCCLUSION_PROXY_SHADER_ID), b"", b""),
        ])
        bumped_main, _, bumped_gpu = build_stingray_archive([
            (hbd.ROOT_OCCLUSION_PROXY_SHADER_ID, hbd.TYPE_MATERIAL, build_dx12_root_shader_main(0x0121, len(gpu_blob)), b"", gpu_blob),
            (0x123456789ABCDEF0, hbd.TYPE_MATERIAL, build_child_material_main(hbd.ROOT_OCCLUSION_PROXY_SHADER_ID), b"", b""),
        ])

        with tempfile.TemporaryDirectory() as td:
            d_ok = Path(td) / "ok" / "data"
            d_ok.mkdir(parents=True)
            (d_ok / "1122334455667788").write_bytes(ok_main)
            (d_ok / "1122334455667788.gpu_resources").write_bytes(ok_gpu)

            d_bump = Path(td) / "bump" / "data"
            d_bump.mkdir(parents=True)
            (d_bump / "1122334455667788").write_bytes(bumped_main)
            (d_bump / "1122334455667788.gpu_resources").write_bytes(bumped_gpu)

            rep_ok = hbd.analyze_build_diff(hbd.load_builtin_baseline_snapshot(), hbd.load_build_snapshot(d_ok.parent))
            self.assertFalse(rep_ok["dx12_shaders"]["re_root_required"])
            self.assertEqual(rep_ok["dx12_shaders"]["child_material_count"], 1)
            self.assertTrue(rep_ok["dx12_shaders"]["root_occlusion_proxy_0xa27d943b47749d46"]["matches_baseline"])

            rep_bump = hbd.analyze_build_diff(hbd.load_builtin_baseline_snapshot(), hbd.load_build_snapshot(d_bump.parent))
            self.assertTrue(rep_bump["dx12_shaders"]["re_root_required"])
            self.assertEqual(rep_bump["dx12_shaders"]["bumped_shader_count"], 1)
            self.assertEqual(
                rep_bump["dx12_shaders"]["root_occlusion_proxy_0xa27d943b47749d46"]["observed_version"],
                "0x0121",
            )

    def test_wwise_v154_hirc_deltas_pilot_hashes_and_yoda_collision(self) -> None:
        gd_bank_id = 0xD1549E61C0BA6864
        pilot_bank_a = 0xD367351049E23B33

        b_gd = build_wwise_bank_v154(
            bkhd_version=154,
            bank_short_id=0xC0BA6864,
            didx_media={9001: b"RIFF\x10\x00\x00\x00WAVEfmt "},
            sounds=[(501, hbd.WWISE_PLUGIN_VORBIS, 0, 9001, 24)],
            play_actions=[(601, 501)],
            events=[(701, [601])],
        )
        c_gd = build_wwise_bank_v154(
            bkhd_version=155,
            bank_short_id=0xC0BA6864,
            sounds=[(501, hbd.WWISE_PLUGIN_PCM, 2, 9999, 1024)],  # Vorbis->PCM, embedded->stream, rotated src_id
            play_actions=[(601, 501)],
            events=[(701, [601]), (hbd.YODA_DEATH_EVENT_ID, [601])],
        )
        c_pilot = build_wwise_bank_v154(bkhd_version=155, bank_short_id=0x49E23B33)

        b_main, _, _ = build_stingray_archive([(gd_bank_id, hbd.TYPE_BANK, b_gd, b"", b"")])
        c_main, _, _ = build_stingray_archive([
            (gd_bank_id, hbd.TYPE_BANK, c_gd, b"", b""),
            (pilot_bank_a, hbd.TYPE_BANK, c_pilot, b"", b""),
        ])

        with tempfile.TemporaryDirectory() as td:
            bdir = Path(td) / "base" / "data"
            cdir = Path(td) / "cand" / "data"
            bdir.mkdir(parents=True)
            cdir.mkdir(parents=True)
            (bdir / "9988776655443322").write_bytes(b_main)
            (cdir / "9988776655443322").write_bytes(c_main)

            rep = hbd.analyze_build_diff(hbd.load_build_snapshot(bdir.parent), hbd.load_build_snapshot(cdir.parent))
            ww = rep["wwise"]
            self.assertTrue(ww["bkhd_version_bumped"])
            self.assertTrue(ww["yoda_death_event_0xf1bc14ba_vanilla_collision"])
            self.assertEqual(ww["changed_bank_count"], 1)

            delta = ww["bank_deltas"][0]
            self.assertEqual(delta["bank_id"], f"0x{gd_bank_id:016x}")
            self.assertEqual(delta["added_events"], [hbd.YODA_DEATH_EVENT_ID])
            self.assertEqual(len(delta["rotated_sources"]), 1)
            self.assertEqual(delta["rotated_sources"][0]["new_src_id"], 9999)
            self.assertEqual(delta["stype_migrations"][0]["new_stype"], 2)
            self.assertEqual(delta["codec_changes"][0]["new_plugin"], "0x00010001")

            pilot_chk = ww["pinned_banks"][f"0x{pilot_bank_a:016x}"]
            self.assertTrue(pilot_chk["present"])
            self.assertFalse(pilot_chk["matches_pinned_vanilla_sha256"])

    def test_cli_end_to_end_json_and_markdown_outputs(self) -> None:
        game_pe, exe_pe = populate_builtin_baseline_pes(rva_shift=0)
        with tempfile.TemporaryDirectory() as td:
            cdir = Path(td) / "cand"
            cdir.mkdir()
            (cdir / "game.dll").write_bytes(game_pe)
            (cdir / "helldivers2.exe").write_bytes(exe_pe)
            json_out = Path(td) / "out" / "report.json"
            md_out = Path(td) / "out" / "report.md"

            rc = hbd.main([
                "--baseline", "builtin",
                "--candidate", str(cdir),
                "--json-out", str(json_out),
                "--markdown-out", str(md_out),
            ])
            self.assertEqual(rc, 0)
            self.assertTrue(json_out.is_file())
            self.assertTrue(md_out.is_file())

            parsed = json.loads(json_out.read_text(encoding="utf-8"))
            self.assertEqual(parsed["summary"]["hellforge_manifest_native_mods_total"], 13)
            md_text = md_out.read_text(encoding="utf-8")
            self.assertIn("HellForge Build Rebase Report", md_text)
            self.assertIn("`empire-tie-switch`", md_text)


if __name__ == "__main__":
    unittest.main()
