"""One bounded, evidence-recorded ordinary-input QA step. No automatic firing.

Requires --trial with pid, run, landedUtc and observationBudgetSeconds.
Example: manual_qa_step.py --trial TRIAL.json drive 12 -34 --seconds 5
"""
from __future__ import annotations

import argparse
from datetime import UTC, datetime
import hashlib
import json
import math
from pathlib import Path
import time
import uuid


ALLOWED_KEYS = frozenset(('W', 'A', 'S', 'D', 'SHIFT', 'SPACE', 'E', 'R', 'V',
                          'CTRL', 'UP', 'DOWN', 'LEFT', 'RIGHT', '1', '2', '3', '4', '5'))


class Refused(RuntimeError):
    pass


def validate_request(command: str, *, x: float = 0, y: float = 0,
                     seconds: float = .1, keys: tuple[str, ...] = ()) -> None:
    if command not in ('observe', 'face', 'drive', 'input', 'capture', 'codes'):
        raise Refused('Unknown command')
    if not all(math.isfinite(v) for v in (x, y, seconds)):
        raise Refused('Coordinates and duration must be finite')
    limit = {'drive': 10, 'input': 3, 'capture': 20}.get(command)
    if limit is not None and not .03 <= seconds <= limit:
        raise Refused(f'{command} duration must be .03..{limit} seconds')
    if command == 'input' and (not keys or len(keys) != len(set(keys)) or set(keys) - ALLOWED_KEYS):
        raise Refused('Input requires distinct allowed keys; no fire/mouse/console keys')
    if command != 'input' and keys:
        raise Refused('Keys are only valid for input')


def validate_trial(trial: dict, manifest: dict, now: datetime, reserve: float = 0) -> float:
    if trial.get('pid') != manifest.get('pid') or not trial.get('run') or (
            Path(trial['run']).resolve() != Path(manifest['run']).resolve()):
        raise Refused('Trial PID/run does not match the active session')
    if any(trial.get(k) for k in ('stop', 'cleanupEndedUtc', 'restorationVerified', 'returnToShip')):
        raise Refused('Trial already ended or returned to ship')
    try:
        landed = datetime.fromisoformat(trial['landedUtc'])
        budget = trial['observationBudgetSeconds']
        if landed.tzinfo is None or isinstance(budget, bool) or not math.isfinite(budget) or budget <= 0:
            raise ValueError('Invalid timestamp or budget')
        elapsed = (now-landed).total_seconds()
    except (KeyError, TypeError, ValueError) as error:
        raise Refused('Trial needs aware landedUtc and positive observationBudgetSeconds') from error
    if elapsed < 0 or elapsed + reserve >= budget:
        raise Refused('Trial observation budget expired or cannot fit this input')
    return budget-elapsed


class Live:
    """Existing harness adapters; construction/use occurs only from explicit CLI."""
    def __init__(self):
        import holistic_qa as qa
        import mission_driver as driver
        from hd2h.controls import Controls
        from hd2h.player_input import PlayerInput
        self.qa, self.driver = qa, driver
        self.Controls, self.PlayerInput = Controls, PlayerInput

    def active(self):
        return self.qa.active()

    def connect(self, manifest):
        self.controls = self.Controls(self.qa.paths(), manifest)
        self.inputs = self.PlayerInput(manifest)

    def tactical(self):
        return self.controls.call('tactical')

    def ended(self, manifest):
        trace = Path(manifest['hellforge_run']) / 'backend/requests.jsonl'
        if not trace.is_file():
            raise Refused('Backend lifecycle trace is unavailable')
        return self.driver.mission_ended(manifest)

    def crashed(self, manifest):
        from session_report import native_crashes
        folder = Path(manifest['hellforge_run'])
        logs = [p for p in (folder/'modloader.log', folder/'game/modloader.log') if p.is_file()]
        if not logs:
            raise Refused('Native crash logs are unavailable')
        # The shared reporter streams the complete text, including older faults.
        return bool(native_crashes(folder))

    def shoot(self, manifest, path):
        return self.qa.capture.shoot(manifest['pid'], path)

    def face(self, controls, inputs, x, y):
        return self.driver.face_waypoint(controls, inputs, x, y)


class Guard:
    def __init__(self, live, trial, manifest, deadline, utcnow, monotonic, trial_path, trial_sha256,
                 receipt, save):
        self.live, self.trial, self.manifest = live, trial, manifest
        self.deadline, self.utcnow, self.monotonic = deadline, utcnow, monotonic
        self.trial_path, self.trial_sha256 = trial_path, trial_sha256
        self.receipt, self.save = receipt, save

    def boundary(self, reserve=0):
        try:
            digest = hashlib.sha256(self.trial_path.read_bytes()).hexdigest()
        except OSError as error:
            raise Refused('Trial receipt is no longer readable') from error
        if digest != self.trial_sha256:
            # Even a budget extension or otherwise valid replacement requires a
            # new explicit command; never silently adopt changed authorization.
            raise Refused('Trial receipt changed during the step')
        current = self.live.active()
        if current.get('hellforge_run') != self.manifest.get('hellforge_run'):
            raise Refused('Backend session changed')
        validate_trial(self.trial, current, self.utcnow(), reserve)
        if self.monotonic() + reserve >= self.deadline:
            raise Refused('Step deadline reached')
        if self.live.crashed(current):
            raise Refused('Native crash recorded; no more actions')
        if self.live.ended(current):
            raise Refused('Mission/end recorded; no more actions')
        # Log/session reads may themselves consume the remaining time.
        validate_trial(self.trial, current, self.utcnow(), reserve)
        if self.monotonic() + reserve >= self.deadline:
            raise Refused('Step deadline reached')

    def check(self, reserve=0):
        self.boundary(reserve)
        view = self.live.tactical()
        health = view.get('health') or {}
        if (view.get('state') != 4 or not view.get('ready')
                or not 0 < health.get('current', 0) <= 0x7fffffff):
            # Retain the exact rejected read, including wait_reason, without
            # another tactical query or any relaxation of the refusal.
            self.receipt['rejectedTactical'] = {
                'atUtc': self.utcnow().isoformat(), 'reserveSeconds': reserve,
                'reason': 'Mission avatar is not ready/alive', 'tactical': view}
            try:
                self.save()
            except Exception as error:
                # A diagnostic-write failure must not turn refusal into input
                # or replace its reason. Existing caller finalization still runs.
                self.receipt['rejectedTacticalSaveError'] = f'{type(error).__name__}: {error}'
            raise Refused('Mission avatar is not ready/alive')
        # A slow read must not permit input after expiry or a concurrent stop.
        self.boundary(reserve)
        return view

    def call(self, action):
        if action != 'tactical':
            raise Refused('Only tactical reads allowed')
        return self.check()

    def perform(self, *, keys=(), seconds=.1, dx=0, dy=0):
        if set(keys) - ALLOWED_KEYS or not .03 <= seconds <= 3:
            raise Refused('Driver requested unsupported input')
        # invoke performs the complete guarded read after persisting intent;
        # repeating it here would consume the short activity window twice.
        self.invoke('input', {'keys': keys, 'seconds': seconds, 'dx': dx, 'dy': dy},
                    lambda: self.live.inputs.perform(keys=keys, seconds=seconds, dx=dx, dy=dy, before_send=self.check))

    def invoke(self, kind, arguments, action):
        event = {'kind': kind, **arguments, 'startedUtc': self.utcnow().isoformat(), 'status': 'pending'}
        self.receipt['inputs'].append(event)
        started = False
        try:
            # Never let a receipt/disk failure prevent the mandatory release.
            if kind != 'key_up':
                self.save()
                # Writes may block or race with a stop; authorize again after
                # persisting intent, with no further write before the action.
                self.check(arguments['seconds']+.15 if kind == 'input' else .3)
            event['status'] = 'sending'
            started = True
            action()
            event['status'] = 'sent'
        except BaseException as error:
            event['status'] = 'failed_possible_partial' if started else 'not_sent'
            event['error'] = str(error)
            raise
        finally:
            event['finishedUtc'] = self.utcnow().isoformat()
            self.save()


def execute(trial_path: Path, command: str, *, x=0.0, y=0.0, seconds=.1, keys=(),
            live=None, utcnow=lambda: datetime.now(UTC), monotonic=time.monotonic,
            sleep=time.sleep) -> dict:
    """Write a unique receipt even on refusal; caller-supplied fakes enable offline tests."""
    live = live if live is not None else Live()
    manifest = live.active()
    folder = Path(manifest['run']) / 'manual-qa' / (utcnow().strftime('%Y%m%dT%H%M%S')+'-'+uuid.uuid4().hex[:12])
    folder.mkdir(parents=True, exist_ok=False)
    receipt = {'command': command, 'pid': manifest['pid'], 'run': manifest['run'],
               'trial': str(trial_path.resolve()), 'startedUtc': utcnow().isoformat(),
               'arguments': {'x': x, 'y': y, 'seconds': seconds, 'keys': keys},
               'playerFire': False, 'samples': [], 'inputs': [], 'status': 'starting',
               'phase': 'setup', 'actionCompleted': False, 'postObservationComplete': False,
               'receipt': str(folder/'receipt.json')}
    def save():
        (folder/'receipt.json').write_text(json.dumps(receipt, indent=2)+'\n', encoding='utf-8')
    save()
    try:
        validate_request(command, x=x, y=y, seconds=seconds, keys=keys)
        raw = trial_path.read_bytes()
        trial = json.loads(raw)
        receipt['trialSha256'] = hashlib.sha256(raw).hexdigest()
        validate_trial(trial, manifest, utcnow())
        duration = seconds+8 if command in ('drive', 'input', 'capture') else (10 if command == 'face' else 8)
        overall_deadline = monotonic()+duration
        receipt['timingLimits'] = {'setupSeconds': 5, 'totalSeconds': duration,
                                   'activitySeconds': seconds if command in ('drive', 'capture') else None,
                                   'maxPhysicalInputSeconds': 3, 'postObservationAllowanceSeconds': 3}
        guard = Guard(live, trial, manifest, min(overall_deadline, monotonic()+5), utcnow, monotonic,
                      trial_path, receipt['trialSha256'], receipt, save)
        # Check lifecycle/crash before connecting the existing Controls adapter.
        guard.boundary()
        live.connect(manifest)
        def sample():
            view = guard.check()
            entry = {'atUtc': utcnow().isoformat(), 'tactical': view}
            receipt['samples'].append(entry)
            save()
            entry['image'] = live.shoot(manifest, folder/f'{len(receipt["samples"]):03d}.png')
            save()
            return view
        initial_sample_started = monotonic()
        sample()
        initial_sample_seconds = monotonic()-initial_sample_started
        receipt['phase'] = 'action'
        guard.deadline = min(overall_deadline, monotonic()+seconds) if command == 'drive' else overall_deadline
        if command == 'face':
            receipt['aligned'] = live.face(guard, guard, x, y)
            if not receipt['aligned']:
                raise Refused('Waypoint facing did not converge')
        elif command == 'drive':
            receipt['travel'] = True
            receipt['arrivalRadius'] = 2
            while monotonic() < guard.deadline:
                view = guard.check()
                distance = math.hypot(x-view['position'][0], y-view['position'][1])
                receipt['distance'] = distance
                if distance <= 2:
                    receipt['arrived'] = True
                    break
                if not live.face(guard, guard, x, y):
                    raise Refused('Waypoint facing did not converge')
                guard.perform(keys=('W', 'SHIFT') if distance > 8 else ('W',), seconds=.3)
                sample()
        elif command == 'input':
            guard.perform(keys=keys, seconds=seconds)
        elif command == 'capture':
            # The requested capture window is a scheduling boundary, not a
            # lifecycle refusal. Keep the Guard's separate overall deadline and
            # trial/session/fault checks active through every completed read.
            capture_started = monotonic()
            capture_deadline = min(overall_deadline, capture_started+seconds)
            sample_reserve = max(.05, initial_sample_seconds)
            receipt['captureWindowSeconds'] = seconds
            receipt['captureStopReason'] = 'no-room-for-another-complete-sample'
            while True:
                guard.boundary()
                if monotonic()+.3+sample_reserve >= capture_deadline:
                    break
                sleep(.3)
                if monotonic()+sample_reserve >= capture_deadline:
                    break
                began = monotonic()
                view = guard.check()
                # Telemetry/lifecycle reads can take longer than the estimate.
                # Never begin a final screenshot after the requested window.
                if monotonic() >= capture_deadline:
                    receipt['captureStopReason'] = 'window-ended-during-telemetry'
                    break
                entry = {'atUtc': utcnow().isoformat(), 'tactical': view}
                entry['image'] = live.shoot(manifest, folder/f'{len(receipt["samples"])+1:03d}.png')
                receipt['samples'].append(entry)
                save()
                # A blocking image capture cannot be interrupted safely. It may
                # finish past the sampling window; report that duration, while
                # still refusing actual lifecycle/trial/overall-limit failures.
                guard.boundary()
                sample_reserve = max(sample_reserve, monotonic()-began)
            # A final sleep may exhaust the window without another sample.
            # Validate lifecycle/trial changes before declaring completion.
            guard.boundary()
            receipt['captureElapsedSeconds'] = monotonic()-capture_started
            receipt['captureWindowOverrunSeconds'] = max(0, monotonic()-capture_deadline)
        elif command == 'codes':
            guard.check(.3)
            try:
                live.inputs._focus()
                guard.check(.3)
                guard.invoke('key_down', {'key': 'CTRL'}, lambda: live.inputs._send(live.inputs._key('CTRL')))
                sleep(.2)
                sample()
            finally:
                # Release even if key-down, telemetry or screenshot raises.
                guard.invoke('key_up', {'key': 'CTRL'}, lambda: live.inputs._send(live.inputs._key('CTRL', True)))
        receipt['actionCompleted'] = True
        if command in ('face', 'input'):
            receipt['phase'] = 'post_observation'
            guard.deadline = min(overall_deadline, monotonic()+3)
            sample()
        receipt['postObservationComplete'] = True
        receipt['status'] = 'completed'
    except Exception as error:
        may_have_sent = any(event['kind'] != 'key_up' and event['status'] in
                            ('sending', 'sent', 'failed_possible_partial') for event in receipt['inputs'])
        receipt['status'] = 'partial' if may_have_sent else ('refused' if isinstance(error, Refused) else 'error')
        receipt['error'] = f'{type(error).__name__}: {error}'
    finally:
        receipt['inputActionsSent'] = sum(event['status'] == 'sent' and event['kind'] != 'key_up'
                                           for event in receipt['inputs'])
        receipt['inputMayHaveOccurred'] = any(event['kind'] != 'key_up' and event['status'] in
                                              ('sending', 'sent', 'failed_possible_partial')
                                              for event in receipt['inputs'])
        receipt['finishedUtc'] = utcnow().isoformat()
        save()
    return receipt


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--trial', type=Path, required=True)
    sub = parser.add_subparsers(dest='command', required=True)
    for name in ('observe', 'codes'):
        sub.add_parser(name)
    for name in ('face', 'drive'):
        item = sub.add_parser(name)
        item.add_argument('x', type=float)
        item.add_argument('y', type=float)
        if name == 'drive':
            item.add_argument('--seconds', type=float, required=True)
    for name in ('input', 'capture'):
        item = sub.add_parser(name)
        item.add_argument('--seconds', type=float, required=True)
        if name == 'input':
            item.add_argument('keys', nargs='+', choices=sorted(ALLOWED_KEYS))
    args = vars(parser.parse_args())
    result = execute(args.pop('trial'), **args)
    print(json.dumps({key: result.get(key) for key in (
        'status', 'receipt', 'phase', 'actionCompleted', 'postObservationComplete',
        'inputActionsSent', 'inputMayHaveOccurred', 'error')}))
    return 0 if result['status'] == 'completed' else 2


if __name__ == '__main__':
    raise SystemExit(main())
