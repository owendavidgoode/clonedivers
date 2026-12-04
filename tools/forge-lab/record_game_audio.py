"""Record the default Windows output loopback during an isolated lab scenario.

Requires PyAudioWPatch. This captures the output mix, not a microphone or an
application-isolated stream; unrelated output must be excluded during review.
"""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import time
import wave

import pyaudiowpatch as pa

import holistic_qa as qa


def record(label: str, seconds: int) -> Path:
    if not label or any(c not in 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_' for c in label):
        raise ValueError('Invalid recording label')
    if isinstance(seconds, bool) or not isinstance(seconds, int) or not 1 <= seconds <= 120:
        raise ValueError('Recording duration must be 1..120 seconds')
    manifest = qa.active()
    output = Path(manifest['run'])/'audio'
    output.mkdir(exist_ok=True)
    path = output/(label+'.wav')
    sidecar = path.with_suffix('.json')
    if path.exists() or sidecar.exists():
        raise ValueError('Recording already exists')
    frames, statuses, callback_errors = 0, [], []
    started = datetime.now(timezone.utc).isoformat()
    started_clock = time.monotonic()
    metadata = {'startedUtc': started, 'session': manifest['session'],
                'scope': 'default-output-mix', 'requestedSeconds': seconds,
                'status': 'recording', 'frames': 0, 'callbackStatuses': statuses,
                'callbackErrors': callback_errors}
    # Reserve the evidence name before opening a device; never replace an orphan
    # sidecar or another recorder's WAV. A failed recording retains both artifacts.
    with sidecar.open('x', encoding='utf-8') as output_metadata:
        json.dump(metadata, output_metadata)

    def check_session() -> None:
        current = qa.active()
        if any(current.get(key) != manifest.get(key)
               for key in ('session', 'pid', 'run', 'hellforge_run')):
            raise RuntimeError('Recording session changed')

    try:
        with pa.PyAudio() as host:
            device = host.get_default_wasapi_loopback()
            if not device.get('isLoopbackDevice'):
                raise RuntimeError('Refusing a non-loopback recording device')
            rate, channels = int(device['defaultSampleRate']), int(device['maxInputChannels'])
            if rate <= 0 or channels <= 0 or rate != device['defaultSampleRate'] or channels != device['maxInputChannels']:
                raise ValueError('Invalid loopback PCM format')
            metadata.update(device=device['name'], rate=rate, channels=channels)
            with path.open('xb') as output_wave, wave.open(output_wave, 'wb') as wav:
                wav.setparams((channels, 2, rate, 0, 'NONE', 'not compressed'))
                def callback(data, count, timing, status):
                    nonlocal frames
                    try:
                        if not isinstance(count, int) or count < 0 or not isinstance(data, bytes) or len(data) != count*channels*2:
                            raise RuntimeError('PCM callback byte count differs from frame count')
                        wav.writeframesraw(data)
                        frames += count
                        if status:
                            statuses.append(status)
                        return None, pa.paContinue
                    except Exception as error:
                        callback_errors.append(f'{type(error).__name__}: {error}')
                        return None, pa.paAbort
                check_session()
                metadata['streamOpenRequestedUtc'] = datetime.now(timezone.utc).isoformat()
                with host.open(format=pa.paInt16, channels=channels, rate=rate,
                               input=True, input_device_index=device['index'],
                               frames_per_buffer=1024, stream_callback=callback) as stream:
                    def check_stream() -> None:
                        if callback_errors:
                            raise RuntimeError('PCM callback failed: ' + callback_errors[0])
                        if not stream.is_active():
                            raise RuntimeError('Loopback stream stopped before recording completed')
                    print(f'Recording output loopback for {seconds}s: {path}', flush=True)
                    end = time.monotonic()+seconds
                    while time.monotonic() < end:
                        check_session()
                        check_stream()
                        time.sleep(min(.25, max(0, end-time.monotonic())))
                    # Include the final poll interval; exiting the context will
                    # normally stop the stream, so do not check activity after it.
                    check_stream()
            # Streams and WAV headers have finalized before success is declared.
            check_session()
            if callback_errors:
                raise RuntimeError('PCM callback failed: ' + callback_errors[0])
            if frames == 0:
                raise RuntimeError('No output audio was captured')
            with wave.open(str(path), 'rb') as saved:
                if saved.getnframes() != frames:
                    raise RuntimeError('Final WAV frame count differs from captured PCM')
        check_session()
        metadata['status'] = 'complete'
    except BaseException as error:
        metadata.update(status='failed', error=f'{type(error).__name__}: {error}')
        raise
    finally:
        metadata.update(frames=frames, finishedUtc=datetime.now(timezone.utc).isoformat(),
                        elapsedMonotonicSeconds=time.monotonic()-started_clock)
        if metadata.get('rate'):
            metadata['capturedSeconds'] = frames/metadata['rate']
        qa.save(sidecar, metadata)
    return path


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('label')
    parser.add_argument('--seconds', type=int, default=30)
    args = parser.parse_args()
    if not args.label or any(c not in 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_' for c in args.label):
        parser.error('Invalid recording label')
    if not 1 <= args.seconds <= 120:
        parser.error('Recording duration must be 1..120 seconds')
    print(record(args.label, args.seconds))
