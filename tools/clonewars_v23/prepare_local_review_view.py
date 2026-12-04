#!/usr/bin/env python3
"""Derive an isolated review view with hardlinks and independent overlay copies.

Unchanged archive hashes are inherited from the previously verified selection;
this tool checks their sizes and hardlink identities without rehashing the pack.
It never writes into an installation or modifies its source view.
"""
from __future__ import annotations

import argparse
import copy
import hashlib
import json
import os
from pathlib import Path
import re
import shutil


def pin(path: Path) -> dict:
    with path.open('rb') as stream:
        digest = hashlib.file_digest(stream, 'sha256').hexdigest()
    return {'path': str(path), 'bytes': path.stat().st_size, 'sha256': digest}


def write_json(path: Path, value: dict) -> None:
    path.write_text(json.dumps(value, indent=2) + '\n', encoding='utf-8')


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base-prepared', type=Path, required=True)
    parser.add_argument('--overlay', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--version', required=True)
    args = parser.parse_args()
    base_pin = pin(args.base_prepared)
    prepared = json.loads(args.base_prepared.read_text(encoding='utf-8-sig'))
    source = Path(prepared['output']).resolve(strict=True)
    output = args.output.resolve()
    if output.exists() or output == source or output.is_relative_to(source):
        raise ValueError('Output must be a new directory outside its source view')
    overlay = {p.name: p for p in args.overlay.iterdir()
               if re.fullmatch(r'[0-9a-f]{16}\.patch_\d+(?:\.stream|\.gpu_resources)?', p.name)}
    if not overlay:
        raise ValueError('No overlay archive triplets found')
    for name in overlay:
        stem = name.split('.patch_')[0] + '.patch_' + name.split('.patch_')[1].split('.')[0]
        if not all(stem + suffix in overlay for suffix in ('', '.stream', '.gpu_resources')):
            raise ValueError('Incomplete overlay triplet: ' + stem)
    original_rows = prepared['selection']['Files']
    if len({r['Name'] for r in original_rows}) != len(original_rows):
        raise ValueError('Ambiguous baseline filenames')
    metadata_before = {name: pin(source / name) for name in ('manifest.json', 'clonedivers-export.json')}
    manifest = json.loads((source / 'manifest.json').read_text(encoding='utf-8-sig'))
    export = json.loads((source / 'clonedivers-export.json').read_text(encoding='utf-8-sig'))
    rows = {r['Name']: copy.deepcopy(r) for r in original_rows}
    output.mkdir(parents=True)
    linked = 0
    for name, row in rows.items():
        if name in overlay:
            continue
        original = source / name
        if original.stat().st_size != row['Size']:
            raise ValueError('Baseline size mismatch: ' + name)
        os.link(original, output / name)
        if not os.path.samefile(original, output / name):
            raise ValueError('Unchanged file is not the expected hardlink: ' + name)
        linked += 1
    copied_pins = []
    for name, path in sorted(overlay.items()):
        shutil.copyfile(path, output / name)
        proof = pin(output / name)
        if proof['sha256'] != pin(path)['sha256']:
            raise ValueError('Overlay copy mismatch: ' + name)
        copied_pins.append(proof)
        row = rows.setdefault(name, {'Name': name, 'Option': None, 'UnlessOption': None,
                                    'Modes': [prepared['selection']['Mode']],
                                    'TextureProfiles': [prepared['selection']['Texture']]})
        row.update(Url='', Size=proof['bytes'], Sha256=proof['sha256'], CandidateLocalOnly=True)
    definition = {'format': 1, 'candidate': args.version, 'basePrepared': base_pin,
                  'baseSelectionManifestSha256': prepared['selection']['ManifestSha256'],
                  'overlays': copied_pins, 'runtimeAccepted': False}
    write_json(output / 'candidate-source.json', definition)
    prepared['selection'].update(Version=args.version, Files=list(rows.values()),
                                 ManifestSha256=pin(output / 'candidate-source.json')['sha256'])
    prepared.update(output=str(output), installChanged=False, networkDownloads=0,
                    candidateLocalOnly=True, runtimeAccepted=False)
    export.update(Selection=copy.deepcopy(prepared['selection']), RuntimeTested=False)
    manifest.update(Name=f"{prepared['selection']['Mode']} {args.version} local review candidate",
                    Description='Reversible local review candidate. Runtime acceptance pending.')
    write_json(output / 'manifest.json', manifest)
    write_json(output / 'clonedivers-export.json', export)
    prepared['exportMetadata'] = {'clonediversExportSha256': pin(output / 'clonedivers-export.json')['sha256'],
                                  'manifestSha256': pin(output / 'manifest.json')['sha256']}
    write_json(output / 'prepared.json', prepared)
    if base_pin != pin(args.base_prepared) or metadata_before != {name: pin(source / name) for name in metadata_before}:
        raise ValueError('Source metadata changed during derivation')
    receipt = {'format': 1, 'noInstalledWrites': True, 'sourceMetadataUnchanged': True,
               'baselineArchiveHashesInherited': True, 'hardlinks': linked,
               'independentCopies': len(overlay), 'runtimeAccepted': False,
               'preparedPack': pin(output / 'prepared.json'),
               'exportManifest': pin(output / 'clonedivers-export.json'),
               'packManifest': pin(output / 'manifest.json'), 'overlayFiles': copied_pins}
    write_json(output / 'view-receipt.json', receipt)
    print(json.dumps(receipt, indent=2))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
