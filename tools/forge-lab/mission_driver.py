"""Closed-loop lab movement/combat using read-only telemetry and player input.

This driver does not complete objectives by writing mission state. Arrival,
shooting, or surviving a waypoint never counts as mission completion.
"""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
import hashlib
import json
import math
import os
from pathlib import Path
import time
import uuid

import holistic_qa as qa
from operation_receipt import MissionEnded
from hd2h.controls import Controls
from hd2h.player_input import PlayerInput


def bearing(vector: list[float]) -> tuple[float, float]:
    return math.degrees(math.atan2(vector[0], vector[1])), math.degrees(
        math.atan2(vector[2], math.hypot(vector[0], vector[1])))


def wrapped(degrees: float) -> float:
    return (degrees + 180) % 360 - 180


def terminal_approach(landmark: dict, stand_off: float = 2) -> tuple[float, float]:
    """Stand at the beacon's console face, not its center or a nearby item pod."""
    if landmark.get('resource') != 'acc611541cd839db':
        raise ValueError('Expected the qualified extraction-beacon resource')
    position, forward = landmark['position'], landmark['forward']
    if len(position) != 3 or len(forward) != 3 or not all(
            math.isfinite(v) for v in (*position, *forward, stand_off)):
        raise ValueError('Invalid beacon pose')
    length = math.hypot(forward[0], forward[1])
    if not .9 <= length <= 1.1 or not .5 <= stand_off <= 3:
        raise ValueError('Invalid beacon facing or approach distance')
    return (position[0] + stand_off*forward[0]/length,
            position[1] + stand_off*forward[1]/length)


class MissionTrace:
    """Bind an ordinary Ready to one append-only, accepted backend lifecycle."""
    START = '/Operation/Mission/Start'
    END = '/Operation/Mission/end'

    def __init__(self, path: Path):
        self.path = path
        self.prefix = path.read_bytes()
        if self.prefix and not self.prefix.endswith(b'\n'):
            raise RuntimeError('incomplete backend record before Ready')
        self.offset = len(self.prefix)
        self.identity = path.stat().st_ino
        self.after = datetime.now(timezone.utc)
        self.accepted = None

    def read(self):
        raw = self.path.read_bytes()
        if self.path.stat().st_ino != self.identity or not raw.startswith(self.prefix):
            raise RuntimeError('backend trace replaced or truncated')
        for line in raw[len(self.prefix):].splitlines(keepends=True):
            if not line.endswith(b'\n'):
                break
            event = json.loads(line)
            # Never consume a terminal boundary on error. A second poll of this
            # Ready cursor must not make a discarded mission actionable again.
            if event.get('path') == self.END:
                raise MissionEnded(self)
            if event.get('path') == '/Operation/Abandon' and self.accepted is not None:
                raise RuntimeError('operation abandoned or changed during observation')
            if event.get('path') != self.START:
                self.prefix += line
                continue
            if self.accepted is not None:
                raise RuntimeError('another mission started')
            if (event.get('status') != 200 or event.get('method') != 'POST'
                    or event.get('outcome') != 'mission_started'
                    or event.get('authorization') != 'session_known'
                    or event.get('mode') != 'LocalSession'):
                raise RuntimeError('Mission/Start not accepted')
            stamp = datetime.fromisoformat(event['timeUtc'].replace('Z', '+00:00'))
            if stamp.tzinfo is None or not self.after <= stamp <= datetime.now(timezone.utc):
                raise RuntimeError('Mission/Start outside Ready window')
            self.prefix += line
            self.accepted = dict(event, readyOffset=self.offset,
                                 prefixSha256=hashlib.sha256(raw[:self.offset]).hexdigest())
        return self.accepted


def mission_ended(manifest: dict) -> bool:
    """Stop input during extraction/debrief even if the avatar still looks live.

    The accepted backend lifecycle is authoritative here. Ignore unrelated
    requests and an unfinished last JSONL line while the backend appends it.
    """
    folder = manifest.get('hellforge_run')
    if not folder:
        return False
    trace = Path(folder) / 'backend/requests.jsonl'
    if not trace.exists():
        return False
    ended = abandoned = started = False
    for line in trace.read_text(encoding='utf-8-sig').splitlines(keepends=True):
        if not line.endswith('\n'):
            break
        try:
            event = json.loads(line)
        except json.JSONDecodeError:
            continue
        if event.get('status') != 200:
            continue
        if event.get('path') == '/Operation/Mission/Start':
            started, ended, abandoned = True, False, False
        elif event.get('path') == '/Operation/Mission/end':
            ended = True
        elif event.get('path') == '/Operation/Abandon' and started and not ended:
            abandoned = True
    if abandoned:
        # An acknowledgement carries no operation ID. Stop controls rather
        # than treating an ambiguous board change as a successful debrief.
        raise RuntimeError('operation abandoned or changed during mission')
    return ended


def aim_at(controls: Controls, inputs: PlayerInput, position: list[float]) -> bool:
    """Re-read after each bounded mouse movement; never fire after a partial turn."""
    for _ in range(4):
        view = controls.call('tactical')
        if not view.get('ready'):
            return False
        vector = [a-b for a,b in zip(position, view['camera']['position'])]
        yaw, pitch = bearing(vector)
        cy, cp = bearing(view['camera']['forward'])
        horizontal, vertical = wrapped(yaw-cy), pitch-cp
        if abs(horizontal) < 3 and abs(vertical) < 3:
            return True
        inputs.perform(dx=round(max(-1800,min(1800,horizontal/.042))),
                       dy=round(max(-700,min(700,-vertical/.042))), seconds=.06)
    return False


def face_waypoint(controls: Controls, inputs: PlayerInput, x: float, y: float) -> bool:
    """Steer the avatar, not the third-person camera's offset position."""
    for _ in range(4):
        view = controls.call('tactical')
        if not view.get('ready'):
            return False
        yaw = math.degrees(math.atan2(x-view['position'][0], y-view['position'][1]))
        cy, cp = bearing(view['camera']['forward'])
        horizontal = wrapped(yaw-cy)
        if abs(horizontal) < 3 and abs(cp) < 3:
            return True
        inputs.perform(dx=round(max(-1800,min(1800,horizontal/.042))),
                       dy=round(max(-700,min(700,cp/.042))), seconds=.06)
    return False


def select_combat_target(targets: list[dict]) -> dict | None:
    """Ignore depleted targets, including unsigned HP from older telemetry."""
    for target in targets:
        health = target.get('health') or {}
        current, maximum = health.get('current', 0), health.get('maximum', 0)
        if (0 < current <= 0x7fffffff and 0 < maximum <= 600
                and health.get('life') in (0, 1) and 0 <= target.get('distance', math.inf) < 40):
            return target
    return None


def recover_waypoint(controls: Controls, inputs: PlayerInput, x: float, y: float,
                     side: str) -> bool:
    """Orient recovery to the route after combat may have turned the camera."""
    if not face_waypoint(controls, inputs, x, y):
        return False
    inputs.perform(keys=(side, 'SHIFT'), seconds=2.5)
    # A death/respawn during the sidestep must not send a blind vault input.
    if not face_waypoint(controls, inputs, x, y):
        return False
    inputs.perform(keys=('W', 'SPACE'), seconds=.7)
    return True


class _DriveStopped(Exception):
    def __init__(self, result: dict) -> None:
        super().__init__(result['status'])
        self.result = result


def _require_session(manifest: dict, result: dict) -> None:
    try:
        current = qa.active()
    except Exception as error:
        result.update(status='session-unavailable', sessionError=str(error))
        raise _DriveStopped(result) from error
    if any(current.get(key) != manifest.get(key) for key in ('pid', 'run', 'hellforge_run')):
        result['status'] = 'session-changed'
        raise _DriveStopped(result)


class _DriveBoundary:
    """Apply the drive's stop boundary inside multi-step aiming and recovery."""
    def __init__(self, controls: Controls, inputs: PlayerInput, manifest: dict,
                 deadline: float, result: dict) -> None:
        self.controls, self.inputs = controls, inputs
        self.manifest, self.deadline, self.result = manifest, deadline, result

    def check(self, reserve: float = 0) -> None:
        _require_session(self.manifest, self.result)
        if time.monotonic() + reserve >= self.deadline:
            self.result['status'] = 'timeout'
            raise _DriveStopped(self.result)
        if mission_ended(self.manifest):
            self.result['status'] = 'mission-ended'
            raise _DriveStopped(self.result)
        _require_session(self.manifest, self.result)
        # The backend trace read may itself consume the remaining budget.
        if time.monotonic() + reserve >= self.deadline:
            self.result['status'] = 'timeout'
            raise _DriveStopped(self.result)

    def call(self, action: str) -> dict:
        self.check()
        view = self.controls.call(action)
        self.check()
        return view

    def perform(self, *, keys: tuple = (), seconds: float = .1,
                dx: int = 0, dy: int = 0) -> None:
        # PlayerInput.perform includes a .15s post-release settle.
        self.check(seconds + .15)
        self.inputs.perform(keys=keys, seconds=seconds, dx=dx, dy=dy, before_send=self.check)

    def fire(self, seconds: float = 1.0) -> None:
        # Raw-mouse fire includes .15s aim preparation plus perform's settle.
        self.check(seconds + .3)
        self.inputs.fire(seconds=seconds, before_send=self.check)


def _drive_loop(x: float, y: float, duration: float, label: str, passive: bool = False, hold: bool = False,
          radius: float = 5, travel: bool = False, *, manifest: dict | None = None) -> dict:
    manifest = dict(qa.active()) if manifest is None else dict(manifest)
    result = {'status': 'timeout', 'target': [x, y], 'actions': 0}
    _require_session(manifest, result)
    deadline = time.monotonic() + duration
    inputs = PlayerInput(manifest)
    controls = Controls(qa.paths(), manifest)
    last_stim = 0.0
    last_shot = 0.0
    bursts = 0
    recoveries = 0
    best = math.inf
    progress_at = time.monotonic()
    inputs = controls = _DriveBoundary(controls, inputs, manifest, deadline, result)
    receipt = Path(manifest['run']) / f'driver-{label}.jsonl'
    with receipt.open('a', encoding='utf-8') as stream:
        while time.monotonic() < deadline:
            if mission_ended(manifest):
                result['status'] = 'mission-ended'
                break
            view = controls.call('tactical')
            stream.write(json.dumps({'time': qa.datetime.now(qa.timezone.utc).isoformat(), 'view': view})+'\n')
            stream.flush()
            now = time.monotonic()
            if not view.get('ready'):
                result['last_wait'] = view.get('wait_reason')
                # Respawn/ragdoll can relocate the avatar farther from the target.
                # An old best distance must not trigger recovery while moving.
                best = math.inf
                progress_at = now
                time.sleep(.25)
                continue
            health = view['health']
            if not passive and health['current'] < health['maximum'] * .65 and now-last_stim > 7:
                inputs.perform(keys=('V',), seconds=.1)
                last_stim = now
            position = view['position']
            distance = math.hypot(x-position[0], y-position[1])
            if distance < radius and not hold:
                result.update(status='arrived', distance=distance)
                break
            if distance < best-2:
                best, progress_at = distance, now
            if distance < radius:
                progress_at = now
            if now-progress_at > 7:
                if recoveries >= 3:
                    result.update(status='stuck', distance=distance)
                    break
                # A physical sidestep/vault attempt, never a teleport. Alternate
                # sides and bound retries so an impassable wall is reported.
                side = 'D' if recoveries % 2 == 0 else 'A'
                recovered = recover_waypoint(controls, inputs, x, y, side)
                recoveries += 1
                progress_at = time.monotonic()
                result['recoveries'] = recoveries
                stream.write(json.dumps({'recovery': recoveries, 'side': side, 'inputCompleted': recovered,
                                         'position': position, 'distance': distance})+'\n')
                continue
            targets = view.get('targets') or []
            target = select_combat_target(targets)
            # Keep making ground under fire. Shooting every tick previously
            # stranded the player in an endless loop against incoming waves.
            engage = bool(not passive and not travel and target and now-last_shot > 2.5)
            if hold and distance < radius and not engage:
                time.sleep(.25)
                continue
            if engage:
                aim = [target['position'][0], target['position'][1], target['position'][2]+.9]
            if engage:
                aligned = aim_at(controls, inputs, aim)
                if aligned:
                    inputs.fire(seconds=1.1)
                    bursts += 1
                    if bursts % 3 == 0:
                        inputs.perform(keys=('R',), seconds=.1)
                # Failed aiming also consumes this attempt's cooldown. Otherwise
                # an untrackable enemy can indefinitely starve route movement.
                last_shot = time.monotonic()
            else:
                if not face_waypoint(controls, inputs, x, y):
                    continue
                inputs.perform(keys=('W','SHIFT') if distance > 8 else ('W',),
                               seconds=min(.7,max(.06,(distance-radius)/5)))
            result['actions'] += 1
    return result


def _drive(x: float, y: float, duration: float, label: str, passive: bool = False, hold: bool = False,
           radius: float = 5, travel: bool = False, *, manifest: dict | None = None) -> dict:
    try:
        return _drive_loop(x, y, duration, label, passive, hold, radius, travel, manifest=manifest)
    except _DriveStopped as stopped:
        return stopped.result


def _reserve_receipt(run: Path, label: str) -> tuple[str, Path]:
    """Reserve one attempt before inputs; never reuse an older result or trace."""
    if not label or any(c not in 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_' for c in label):
        raise ValueError('Invalid driver label')
    for attempt in range(10):
        chosen = label if attempt == 0 else label+'-'+uuid.uuid4().hex[:12]
        trace = run/f'driver-{chosen}.jsonl'
        if trace.exists() or trace.is_symlink():
            continue
        receipt = run/f'driver-{chosen}.result.json'
        try:
            with receipt.open('x', encoding='utf-8') as stream:
                json.dump({'status': 'reserved', 'requestedLabel': label, 'attemptLabel': chosen}, stream)
                stream.flush()
                os.fsync(stream.fileno())
        except FileExistsError:
            continue
        return chosen, receipt
    raise RuntimeError('Could not reserve a unique driver receipt')


def _snapshot_for_session(manifest: dict, label: str) -> dict:
    """Capture the original PID/run, without snapshot() rereading another session."""
    record = {key: manifest.get(key) for key in ('pid', 'run', 'hellforge_run')}
    _require_session(manifest, record)
    stem = qa.observation_path(Path(manifest['run'])/'observations', label)
    try:
        _require_session(manifest, record)
        record['image'] = qa.capture.shoot(manifest['pid'], stem.with_suffix('.png'))
        record['capturedUtc'] = qa.datetime.now(qa.timezone.utc).isoformat()
        _require_session(manifest, record)
        record['status'] = 'captured'
    except BaseException as error:
        record.update(status='unqualified', error=f'{type(error).__name__}: {error}')
        qa.save(stem.with_suffix('.json'), record)
        raise
    qa.save(stem.with_suffix('.json'), record)
    return record


def drive(x: float, y: float, duration: float, label: str, passive: bool = False, hold: bool = False,
          radius: float = 5, travel: bool = False) -> dict:
    manifest = dict(qa.active())
    attempt_label, receipt = _reserve_receipt(Path(manifest['run']), label)
    result = {'status': 'error', 'target': [x, y]}
    try:
        result = _drive(x, y, duration, attempt_label, passive, hold, radius, travel, manifest=manifest)
        return result
    except BaseException as error:
        result['error'] = f'{type(error).__name__}: {error}'
        raise
    finally:
        result.update(receipt=str(receipt), requestedLabel=label, attemptLabel=attempt_label)
        result.update({key: manifest.get(key) for key in ('pid', 'run', 'hellforge_run')})
        qa.save(receipt, result)
        try:
            result['snapshot'] = _snapshot_for_session(manifest, attempt_label)
        except Exception as error:
            result['snapshotError'] = str(error)
        finally:
            qa.save(receipt, result)


def main() -> None:
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('x',type=float);parser.add_argument('y',type=float)
    parser.add_argument('--seconds',type=float,default=40)
    parser.add_argument('--label',required=True)
    parser.add_argument('--passive', action='store_true', help='Carry objectives without firing or changing held items')
    parser.add_argument('--hold', action='store_true', help='Defend the waypoint for the bounded duration')
    parser.add_argument('--travel', action='store_true', help='Keep moving and stimming without stopping to fire')
    parser.add_argument('--radius', type=float, default=5, help='Arrival tolerance in metres (.25..10)')
    args=parser.parse_args()
    if not all(math.isfinite(v) for v in (args.x,args.y,args.seconds)) or not 1 <= args.seconds <= 60:
        parser.error('Coordinates must be finite and duration 1..60 seconds')
    if any(c not in 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_' for c in args.label):
        parser.error('Invalid label')
    if not math.isfinite(args.radius) or not .25 <= args.radius <= 10:
        parser.error('Arrival radius must be .25..10 metres')
    print(drive(args.x,args.y,args.seconds,args.label,args.passive,args.hold,args.radius,args.travel),flush=True)


if __name__=='__main__':
    main()
