"""Build/test/package the isolated compatibility candidate from a pinned upstream ZIP."""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import zipfile

UPSTREAM = '5fbbd10e5bca3fe7e1ac226dbb5a2501833eb4adc81c924d1d5dccace49322a8'
PRIOR = 'df3d643b9c4b97b3edeee6b349333405948163ac0eebb820b060a23100a299d9'
DLL = '420d881fd496acbc6fa630b9d8af6b3e8ee1bc2d5f2c9ee7fab0066892024e1b'


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--upstream', type=Path, required=True)
    parser.add_argument('--zig', type=Path, required=True)
    parser.add_argument('--sdk', type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parent
    build = root/'build'; build.mkdir(exist_ok=True)
    data = args.upstream.read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    if digest not in (UPSTREAM, PRIOR):
        raise ValueError('Unqualified upstream/prior compatibility ZIP')
    prefix = 'vpm-compat/' if digest == PRIOR else ''
    with zipfile.ZipFile(args.upstream) as archive:
        vendor = archive.read(prefix + ('vendor/' if prefix else '') + 'vanilla_plus_megapack.dll')
        license_text = archive.read(prefix+'LICENSE')
        upstream_readme = archive.read(prefix+('UPSTREAM-README.md' if prefix else 'README.md'))
        manifest = json.loads(archive.read(prefix+'hellforge-mod.json'))
        icon = archive.read(prefix+manifest['icon'])
    if hashlib.sha256(vendor).hexdigest() != DLL:
        raise ValueError('Unqualified upstream DLL')
    original = build/'original.dll'; original.write_bytes(vendor)
    base = [str(args.zig), 'cc', '-std=c11', '-target', 'x86_64-windows-gnu',
            '-O2', '-Wall', '-Wextra', '-Werror', '-I', str(args.sdk), '-I', str(root/'src')]
    patch = str(root/'src/layout_patch.c')
    for name, extra, command_args in [('layout_patch_test', [], []),
                                      ('startup_retry_test', ['-lbcrypt'], []),
                                      ('hash_file_test', ['-lbcrypt'], [str(original)]),
                                      ('colors_disable_test', [], [str(original)])]:
        output = build/(name+'.exe')
        subprocess.run(base+[str(root/'tests'/f'{name}.c'), patch]+extra+['-o',str(output)], check=True)
        subprocess.run([str(output)]+command_args, check=True)
    dll = build/'vpm_compat.dll'
    subprocess.run(base+['-shared','-s',str(root/'src/vpm_compat.c'),patch,'-lbcrypt','-o',str(dll)],check=True)
    manifest['version']='0.2.1-clonedivers.4'
    manifest['description'] += ' Clonedivers entity relocation compatibility; Match Your Colors v1.5 disabled before initialization.'
    manifest['code']={'dll':'vpm_compat.dll','sdk':20,'prebuilt':True,'game':'25480438'}
    files={'hellforge-mod.json':(json.dumps(manifest,indent=2)+'\n').encode(),
           'vpm_compat.dll':dll.read_bytes(), 'vendor/vanilla_plus_megapack.dll':vendor,
           'LICENSE':license_text,'UPSTREAM-README.md':upstream_readme,
           manifest['icon']:icon,
           'README.md':(root/'README.md').read_bytes()}
    for path in sorted((root/'src').glob('*')):
        files['src/'+path.name]=path.read_bytes()
    dist=root/'dist';dist.mkdir(exist_ok=True)
    output=dist/'vpm-compat-0.2.1-clonedivers.4.zip'
    with zipfile.ZipFile(output,'w',compression=zipfile.ZIP_DEFLATED) as archive:
        for name, content in sorted(files.items()):
            entry=zipfile.ZipInfo('vpm-compat/'+name,date_time=(2026,1,1,0,0,0))
            entry.compress_type=zipfile.ZIP_DEFLATED
            archive.writestr(entry,content)
    report={'path':str(output),'sha256':hashlib.sha256(output.read_bytes()).hexdigest(),
            'bytes':output.stat().st_size,'upstreamSha256':DLL,'qualified':False}
    (build/'report.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report))


if __name__=='__main__':
    main()
