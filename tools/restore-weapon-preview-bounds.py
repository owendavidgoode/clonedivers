"""Undo r26 humanoid-sized weapon bounds without changing models, rigs, or sidecars."""
from __future__ import annotations

import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import struct

import build_clones_r26 as B


def restore_bounds(current: bytes, previous: bytes) -> bytes:
    result = bytearray(current)
    for field in (48, 100):
        now = B.VC.pointers(current, field)
        old = B.VC.pointers(previous, field)
        if len(now) != len(old):
            raise ValueError('Weapon bounds table shape changed')
        for target, source in zip(now, old, strict=True):
            if field == 100:
                if current[target + 36:target + 40] != previous[source + 36:source + 40]:
                    raise ValueError('Weapon mesh type changed')
                offsets = [(target + 8, source + 8)]
            else:
                nc, nl = struct.unpack_from('<II', current, target + 12)
                oc, ol = struct.unpack_from('<II', previous, source + 12)
                if (nc, nl) != (oc, ol):
                    raise ValueError('Weapon LOD shape changed')
                offsets = [(target + struct.unpack_from('<I', current, target + 20 + 4*nl + 4*i)[0],
                            source + struct.unpack_from('<I', previous, source + 20 + 4*ol + 4*i)[0]) for i in range(nc)]
            for to, at in offsets:
                bounds = previous[at:at+28]
                values = struct.unpack('<7f', bounds)
                if not all(math.isfinite(v) for v in values) or values[6] < 0 or any(values[i] > values[i+3] for i in range(3)):
                    raise ValueError('Invalid original weapon bounds')
                result[to:to+28] = bounds
    return bytes(result)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--manifest', required=True, type=Path)
    parser.add_argument('--baseline', required=True, type=Path)
    parser.add_argument('--blobs', action='append', required=True, type=Path)
    parser.add_argument('--out', required=True, type=Path)
    args = parser.parse_args()
    if args.out.exists():
        raise ValueError('Use a fresh output directory')
    manifest = json.loads(args.manifest.read_text(encoding='utf-8-sig'))
    baseline = json.loads(args.baseline.read_text(encoding='utf-8-sig'))
    args.out.mkdir(parents=True)
    (args.out / 'blobs').mkdir()

    def read(entry: dict) -> bytes:
        path = next((root / entry['sha256'] for root in args.blobs if (root / entry['sha256']).is_file()), None)
        if path is None:
            raise FileNotFoundError(entry['sha256'])
        data = path.read_bytes()
        if len(data) != entry['size'] or hashlib.sha256(data).hexdigest() != entry['sha256']:
            raise ValueError('Source pin changed')
        return data

    def key(entry: dict) -> dict:
        return {k:v for k,v in entry.items() if k not in ('size','sha256','url')}

    cache = {}
    receipts = []
    for entry in manifest['pack']['files']:
        match = re.fullmatch(r'9ba626afa44a3aa3\.patch_(\d+)', entry['name'])
        # r25's shared base and weapon-override shards are 0..34. Later
        # r26-only grafts have no same-shape baseline and are built separately.
        if not match or int(match[1]) > 34:
            continue
        current = read(entry)
        _, nt, nf = struct.unpack_from('<III', current)
        rows = list(B.P.ROW.iter_unpack(current[72+32*nt:72+32*nt+80*nf]))
        if not any(r[1] == B.UNIT_T and r[0] in B.PREVIEW_WEAPON_UNITS for r in rows):
            continue
        prior = next(e for e in baseline['pack']['files'] if key(e) == key(entry))
        pair = entry['sha256'], prior['sha256']
        if pair not in cache:
            current, original = read(entry), read(prior)
            _, nt, nf = struct.unpack_from('<III', original)
            previous = {r[:2]: original[r[2]:r[2]+r[7]] for r in B.P.ROW.iter_unpack(original[72+32*nt:72+32*nt+80*nf])}
            changes = []
            def patch(uid: int, raw: bytes) -> bytes:
                if uid not in B.PREVIEW_WEAPON_UNITS:
                    return raw
                restored = restore_bounds(raw, previous[uid, B.UNIT_T])
                if restored != raw:
                    changes.append(f'{uid:016x}')
                return restored
            rewritten, _ = B.rewrite_main_archive_preserving_companions(current, None, patch)
            digest = hashlib.sha256(rewritten).hexdigest()
            if changes:
                (args.out / 'blobs' / digest).write_bytes(rewritten)
                receipts.append({'name':entry['name'], 'originalSha256':entry['sha256'], 'sha256':digest,
                                 'weapons':changes, 'sidecarsChanged':False})
            cache[pair] = (digest, len(rewritten))
        digest, size = cache[pair]
        if digest != entry['sha256']:
            entry.update(sha256=digest, size=size,
                         url=f"https://github.com/owendavidgoode/clonedivers/releases/download/pack-{manifest['pack']['version']}-files/{digest}")
    manifest['pack']['totalSize'] = sum(e['size'] for e in manifest['pack']['files'])
    (args.out / 'manifest.json').write_text(json.dumps(manifest, indent=2)+'\n', encoding='utf-8')
    (args.out / 'report.json').write_text(json.dumps(receipts, indent=2)+'\n', encoding='utf-8')
    print(f'Restored weapon bounds in {len(receipts)} unique MAIN archives; all sidecars unchanged.')


if __name__ == '__main__':
    main()
