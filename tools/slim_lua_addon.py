"""Embed a shared-loader Lua addon without moving STREAM or GPU payloads."""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[1]
ROW = struct.Struct('<7Q6I')
TYPE = struct.Struct('<QQQII')


def embed(main: bytes, source: bytes) -> bytes:
    """Add/update one Lua resource, retaining every existing sidecar reference."""
    spec = importlib.util.spec_from_file_location('addon_packer', ROOT / 'forge-mods/dedicated-melee-slot/picker/pack.py')
    assert spec and spec.loader
    packer = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(packer)
    _, addon = packer.build(source)
    added = ROW.unpack_from(addon, 104)
    payload = addon[added[2]:added[2] + added[7]]
    magic, nt, nf = struct.unpack_from('<III', main)
    if magic != 0xF0000011 or 72 + nt * 32 + nf * 80 > len(main):
        raise ValueError('Invalid SLIM directory')
    types = list(TYPE.iter_unpack(main[72:72 + nt * 32]))
    rows = list(ROW.iter_unpack(main[72 + nt * 32:72 + nt * 32 + nf * 80]))
    for row in rows:
        if row[2] + row[7] > len(main):
            raise ValueError('Invalid MAIN resource bounds')
    matching = [i for i, row in enumerate(rows) if row[:2] == added[:2]]
    if len(matching) > 1:
        raise ValueError('Duplicate addon resource')
    payloads = [main[r[2]:r[2] + r[7]] for r in rows]
    if matching:
        index = matching[0]
        if rows[index][8] or rows[index][9]:
            raise ValueError('Lua addon unexpectedly has sidecars')
        if payloads[index] == payload:
            return main
        payloads[index] = payload
    else:
        rows.append((*added[:12], len(rows)))
        payloads.append(payload)
        same_type = [i for i, t in enumerate(types) if t[1] == added[1]]
        if same_type:
            i = same_type[0]
            t = types[i]
            types[i] = (t[0], t[1], t[2] + 1, t[3], t[4])
            insertion = max(i for i, row in enumerate(rows[:-1]) if row[1] == added[1]) + 1
            rows.insert(insertion, rows.pop())
            payloads.insert(insertion, payloads.pop())
        else:
            types.append(TYPE.unpack_from(addon, 72))
    end = 72 + len(types) * 32 + len(rows) * 80
    output = bytearray(main[:72])
    output.extend(b''.join(TYPE.pack(*t) for t in types))
    padded_end = ((end + 8 + 255) // 256) * 256
    output.extend(bytes(padded_end - end + len(rows) * 80))
    rewritten = []
    for ordinal, (row, raw) in enumerate(zip(rows, payloads, strict=True)):
        output.extend(bytes(-len(output) % 16))
        offset = len(output)
        output.extend(raw)
        if row[1] == 0x504B55235D21440E and len(raw) < 16:
            output.extend(bytes(16 - len(raw)))
        rewritten.append(ROW.pack(row[0], row[1], offset, *row[3:7], len(raw), *row[8:12], ordinal))
    output.extend(bytes(-len(output) % 16))
    struct.pack_into('<III', output, 0, magic, len(types), len(rows))
    struct.pack_into('<Q', output, 32, len(output))
    start = 72 + len(types) * 32
    output[start:end] = b''.join(rewritten)
    return bytes(output)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--manifest', required=True, type=Path)
    parser.add_argument('--source', required=True, type=Path)
    parser.add_argument('--blobs', required=True, action='append', type=Path)
    parser.add_argument('--out', required=True, type=Path)
    args = parser.parse_args()
    args.out.mkdir(exist_ok=False, parents=True)
    (args.out / 'blobs').mkdir()
    manifest = json.loads(args.manifest.read_text(encoding='utf-8-sig'))
    source = args.source.read_bytes()
    changed: dict[str, tuple[str, int]] = {}
    count = 0
    tiers: list[str] = []
    for entry in manifest['pack']['files']:
        if entry['name'] != '9ba626afa44a3aa3.patch_35' or entry.get('option') != 'droids':
            continue
        old = entry['sha256']
        if old not in changed:
            candidates = [p for root in args.blobs for p in (root / old, root / (old + '.partial')) if p.is_file()]
            if not candidates:
                raise FileNotFoundError(old)
            raw = candidates[0].read_bytes()
            if len(raw) != entry['size'] or hashlib.sha256(raw).hexdigest() != old:
                raise ValueError('Source pin mismatch')
            packed = embed(raw, source)
            digest = hashlib.sha256(packed).hexdigest()
            (args.out / 'blobs' / digest).write_bytes(packed)
            changed[old] = (digest, len(packed))
        digest, size = changed[old]
        entry.update(sha256=digest, size=size, url=entry['url'].replace(old, digest))
        count += 1
        tiers.extend(entry['textureProfiles'])
    if sorted(tiers) != sorted(['full', 'lighter', 'reduced1024', 'reduced512', 'potato256']):
        raise ValueError(f'Expected five distinct droids tiers, found {tiers}')
    manifest['pack']['totalSize'] = sum(e['size'] for e in manifest['pack']['files'])
    (args.out / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')
    (args.out / 'report.json').write_text(json.dumps({'sourceSha256': hashlib.sha256(source).hexdigest(), 'tiers': tiers, 'mainReplacements': changed, 'sidecarsChanged': False}, indent=2) + '\n', encoding='utf-8')
    print(f'Embedded addon into {len(tiers)} tiers ({len(changed)} unique MAIN archives); sidecars unchanged.')


if __name__ == '__main__':
    main()
