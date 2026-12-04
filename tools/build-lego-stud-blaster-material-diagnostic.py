#!/usr/bin/env python3
"""Prepare a material-only G36 diagnostic, never install or accept it."""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
QA = Path('D:/ClaudeWork/qa/v230-holistic')
spec = importlib.util.spec_from_file_location('stud_diagnostic_check', ROOT/'tools/validate-lego-stud-blaster-candidate.py')
check = importlib.util.module_from_spec(spec)
sys.modules[spec.name] = check
spec.loader.exec_module(check)
V1_MAIN_SHA = 'b3340da871d9471130799907d53c00ae87bacb1188b6dcaa4a1aac374897b1b5'
V1_GPU_SHA = '248729cd989bfe44854e99a2c7cd70a7fbf1b55d612ad0bb64cc506d734522df'
STOCK_SHA = '33dd97e509e0351ca74789efb932e94bff0af74ec4c1cab9a7094f5e93f4abd3'


def sha(blob: bytes) -> str:
    return hashlib.sha256(blob).hexdigest()


def native_bindings(candidate: bytes, stock: bytes) -> tuple[bytes, list[dict]]:
    """Restore native material table and per-mesh keys; change no geometry data."""
    result = bytearray(candidate)
    edits = []
    def replace(offset: int, value: bytes, reason: str) -> None:
        old = bytes(result[offset:offset+len(value)])
        if old != value:
            edits.append({'offset': offset, 'beforeHex': old.hex(), 'afterHex': value.hex(), 'reason': reason})
            result[offset:offset+len(value)] = value
    replace(112, stock[112:116], 'native material map pointer')
    meshes, originals = check.V.pointers(candidate, 100), check.V.pointers(stock, 100)
    if len(meshes) != len(originals):
        raise ValueError('Mesh count changed')
    for index, (mesh, original) in enumerate(zip(meshes, originals, strict=True)):
        count, offset = struct.unpack_from('<2I', candidate, mesh+104)
        native_count, native_offset = struct.unpack_from('<2I', stock, original+104)
        if count != native_count:
            raise ValueError('Native material slot count differs')
        replace(mesh+offset, stock[original+native_offset:original+native_offset+4*count],
                f'mesh {index} native draw material keys')
    return bytes(result), edits


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    if args.out.exists():
        raise FileExistsError('Choose a new diagnostic directory')
    archive = QA/'lego-stud-blaster-candidate-v1/9ba626afa44a3aa3.patch_1100'
    if sha(archive.read_bytes()) != V1_MAIN_SHA or sha(archive.with_name(archive.name+'.gpu_resources').read_bytes()) != V1_GPU_SHA:
        raise ValueError('Original v1 archive pins differ')
    resources = {row[:2]: check.P.Resource(archive, row, tuple(archive.with_name(archive.name+s)
                  for s in check.P.SUFFIXES)).parts() for row in check.P.directory(archive)}
    original, stream, gpu = resources[check.UNIT, check.P.UNIT]
    stock = (QA/'lego-stud-blaster-source/redeemer-native.main').read_bytes()
    if sha(stock) != STOCK_SHA:
        raise ValueError('Native UNIT pin differs')
    materials = {key[0]: value for key, value in resources.items() if key[1] == check.V.MATERIAL}
    shader = ((QA/'lego-stud-blaster-source/70cd11d0bb7dbd9e.material').read_bytes(), b'', next(iter(materials.values()))[2])
    baseline, _ = check.inspect(original, gpu, stock, materials, shader)
    diagnostic, edits = native_bindings(original, stock)
    reverted = bytearray(diagnostic)
    for edit in edits:
        value = bytes.fromhex(edit['beforeHex'])
        reverted[edit['offset']:edit['offset']+len(value)] = value
    if bytes(reverted) != original or check.V.material_map(diagnostic) != check.V.material_map(stock):
        raise ValueError('Diagnostic differs beyond native material bindings')
    if not check.P.unit_safe((diagnostic, stream, gpu), stock):
        raise ValueError('Native preservation check failed')
    args.out.mkdir(parents=True)
    target = args.out/'9ba626afa44a3aa3.patch_1101'
    check.P.write_archive(target, archive.read_bytes()[:72],
                          {(check.UNIT, check.P.UNIT): check.P.Generated((diagnostic, stream, gpu))})
    directory = check.P.directory(target)
    if len(directory) != 1 or directory[0][:2] != (check.UNIT, check.P.UNIT):
        raise ValueError('Diagnostic resource directory differs')
    readback = check.P.Resource(target, directory[0], tuple(target.with_name(target.name+s)
                 for s in check.P.SUFFIXES)).parts()
    if readback != (diagnostic, stream, gpu):
        raise ValueError('Diagnostic archive readback differs')
    files = {target.name+s: {'size': target.with_name(target.name+s).stat().st_size,
                            'sha256': sha(target.with_name(target.name+s).read_bytes()),
                            'previousSha256': None} for s in check.P.SUFFIXES}
    overlay = {'format': 1, 'mode': 'empire', 'gameBuild': '25480438',
               'baseManifestSha256': 'c39cde4845eab07be5c0c952ed080bba0b601e8780efe2f6d7290c81815483ae',
               'main': target.name, 'allowedResources': [{'id': f'{check.UNIT:016x}', 'type': f'{check.P.UNIT:016x}'}],
               'files': files, 'diagnosticOnly': True,
               'preimageRequirement': 'No patch_1101 preimage; root must confirm via normal staging preflight after cleanup.'}
    overlay_path = args.out/'overlay.json'
    overlay_path.write_text(json.dumps(overlay, indent=2)+'\n')
    report = {'status': 'DIAGNOSTIC_ONLY_NOT_ACCEPTED', 'installed': False,
              'baseline': str(archive), 'baselineMainSha256': V1_MAIN_SHA, 'baselineGpuSha256': V1_GPU_SHA,
              'nativeMainSha256': STOCK_SHA, 'unitGpuExactToV1': True,
              'unitGpuSha256': sha(gpu), 'unitMainBeforeSha256': sha(original),
              'unitMainAfterSha256': sha(diagnostic), 'exactUnitMainEdits': edits,
              'allOtherUnitBytesExact': True, 'nativeMaterialMapExact': True,
              'baselineGeometryReadback': baseline, 'archiveRoundTripExact': True,
              'resources': [{'id': f'{check.UNIT:016x}', 'type': f'{check.P.UNIT:016x}'}],
              'files': files, 'overlaySha256': sha(overlay_path.read_bytes()),
              'interpretation': ['Only native material bindings replace v1 private bindings; authored geometry, rig, palettes and GPU bytes unchanged.',
                  'Native material slot order is preserved; appearance/opacity/colors are diagnostic, not final black/red styling.',
                  'If geometry becomes visible, material/shader/dependency path is implicated; this does not distinguish those mechanisms.',
                  'If still invisible, source of failure remains unresolved; no blind iteration or corrected-candidate claim.',
                  'Native materials remain supplied by normal game dependencies; no native material resource is overwritten.']}
    (args.out/'diagnostic-report.json').write_text(json.dumps(report, indent=2)+'\n')
    print(json.dumps({'status': report['status'], 'files': files, 'edits': len(edits),
                      'overlaySha256': report['overlaySha256']}, indent=2))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
