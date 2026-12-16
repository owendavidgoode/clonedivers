"""Cut the requested short Robot Chicken greeting from the pinned official source.

The runtime greeting plays locally only for a qualified reciprocal two-Stormtrooper salute.
No speech synthesis or substitute recording is used.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import wave

SOURCE_SHA256 = '6dc20c4b0c194e583a17dbc1d50ac6e862b798385cbf2c828c5e72dc2d9ba510'
SOURCE_URL = 'https://www.youtube.com/watch?v=rxzXL3hwUp8'
DEFAULT_OUTPUT = Path(__file__).resolve().parents[2] / 'forge-mods/empire-lego-yoda/audio/stormtrooper-salute.wav'


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', required=True, type=Path)
    parser.add_argument('--ffmpeg', required=True, type=Path)
    parser.add_argument('--output', default=DEFAULT_OUTPUT, type=Path)
    args = parser.parse_args()
    with args.source.open('rb') as handle:
        if hashlib.file_digest(handle, 'sha256').hexdigest() != SOURCE_SHA256:
            raise ValueError('Unexpected source; re-audit timestamps before using another encoding')
    temporary = args.output.with_suffix('.partial.wav')
    args.output.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([str(args.ffmpeg), '-hide_banner', '-loglevel', 'error', '-ss', '40.64',
                    '-i', str(args.source), '-t', '1.2', '-ac', '1', '-ar', '24000', '-c:a', 'pcm_s16le',
                    '-af', 'afade=t=in:d=0.005,afade=t=out:st=1.19:d=0.01', '-y', str(temporary)], check=True)
    with wave.open(str(temporary)) as audio:
        if (audio.getnchannels(), audio.getsampwidth(), audio.getframerate(), audio.getnframes()) != (1, 2, 24000, 28800):
            raise ValueError('Unexpected greeting audio format or duration')
    digest = hashlib.sha256(temporary.read_bytes()).hexdigest()
    temporary.replace(args.output)
    metadata = {'source': SOURCE_URL, 'credit': 'Robot Chicken / Adult Swim UK, Emperor Escalator',
                'sourceSha256': SOURCE_SHA256, 'startSeconds': 40.64, 'durationSeconds': 1.2,
                'sampleRate': 24000, 'channels': 1, 'bits': 16, 'sha256': digest,
                'runtimeEnabled': True,
                'qualification': '0.3.1 requests this clip on the local machine only, for a reciprocal pair: the local player and one other living player, both in reviewed Empire Stormtrooper armor, facing each other within 8.5 m and both saluting. Eight-second cooldown per pair; nothing is broadcast. Offline host tests only; not yet proven on two clients.'}
    args.output.with_suffix('.source.json').write_text(json.dumps(metadata, indent=2)+'\n', encoding='utf-8')
    print(json.dumps(metadata, indent=2))


if __name__ == '__main__':
    main()
