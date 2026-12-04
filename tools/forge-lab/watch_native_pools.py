"""Record native physics-pool occupancy during loading without calling the game."""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import time

import holistic_qa as qa
from hd2h import builds, session, winapi


def watch(seconds: int, output: Path) -> None:
    manifest = qa.active()
    build = builds.KNOWN[manifest['facts']['build']]
    if build.build != '25480438':
        raise ValueError('Pool layout is qualified only for build 25480438')
    deadline = time.monotonic() + seconds
    with winapi.Reader(manifest['pid']) as reader, output.open('x', encoding='utf-8') as stream:
        exe = reader.image_base(build.exe_timestamp)
        if not exe:
            raise RuntimeError('Pinned engine image is absent')
        while time.monotonic() < deadline and manifest['pid'] in session.running():
            row = {'utc': datetime.now(timezone.utc).isoformat()}
            try:
                # Engine 0.1.58's difficulty_diag.c / NoteMissionMap uses this
                # same read-only mission-world physics table and count layout.
                physics = reader.pointer(exe + 0x27BA890 + 0xB0 * 2)
                if physics:
                    row.update(physics=hex(physics),
                               capacity=reader.u32(physics + 0x40) & 0x3fffffff,
                               used=reader.u32(physics + 0x4c),
                               highest=reader.u32(physics + 0x50))
            except winapi.WinError as error:
                row['readError'] = str(error)
            stream.write(json.dumps(row)+'\n')
            stream.flush()
            time.sleep(.2)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--seconds', type=int, default=180)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    if not 1 <= args.seconds <= 3600:
        parser.error('seconds must be 1..3600')
    watch(args.seconds, args.output)


if __name__ == '__main__':
    main()
