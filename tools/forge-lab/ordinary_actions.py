"""A03. Ordinary local Windows QA, with explicit operator review and no unattended launch."""
from __future__ import annotations

from datetime import datetime, timezone
import hashlib
import json
import math
import os
from pathlib import Path
import re
import subprocess
import time
import uuid

BUILD = '25480438'
# This checkout includes local harness fixes outside git. HEAD alone is insufficient.
REVISION = '458e08dae9eabcdc0869c145e5b2addab4872736'
TREE = '6ce3ac2bc6ef8ebb7074cbbf5a3e5ce82512d2969b6fbfb53a266d9b5b0d450e'
CONTROLS = 'e92d5c42c83d79ee48703635c57b8e890473c516bf870a3ef645d1b3d659ab05'
# SDK 20 hellforge_content.h. Match entity resources, not item or projectile keys.
ITEMS = {22: ('FX-12 Shield Generator Relay', 'ed13ddc480ec6910'),
         # Build 25480438 references.json podRacks record 35. Nearby observes the
         # dedicated rack. Its active pickup 2152d5147b0ac418 needs separate equip review.
         32: ('MG-206 Heavy Machine Gun', '0fd8b759412815dd'),
         23: ('A/LAS-98 Laser Sentry', '56070f36cfffa8a8'),
         73: ('AX/AR-23 Guard Dog', 'dfc8b9519169b67a'),
         115: ('AX/LAS-5 Rover', 'af9b683ccb6ddc02'),
         121: ('A/MG-43 Machine Gun Sentry', '37cde43876ba26bb'),
         88: ('EXO-55 Breakthrough Exosuit', '35dbf54f016f3624'),
         91: ('EXO-51 Lumberer Exosuit', '7b2326f6fd9c8069'),
         27: ('EXO-45 Patriot Exosuit', '79e4b3d2da5e45e3'),
         10: ('EXO-49 Emancipator Exosuit', 'c2d449ecf7facab1')}


def require(ok, reason):
    if not ok:
        raise RuntimeError(reason)


def utc():
    return datetime.now(timezone.utc).isoformat()


def verify_harness(root: Path):
    root = root.resolve(strict=True)
    head = subprocess.check_output(['git', '-C', str(root), 'rev-parse', 'HEAD'], text=True).strip()
    require(head == REVISION, 'harness revision changed')
    files = [*root.glob('hd2h/*.py'), *root.glob('agent/*.lua'), *root.glob('agent/*.json'),
             root/'native/lab-controls/harness_controls.dll', root/'native/lab-controls/hellforge-mod.json']
    digest = hashlib.sha256()
    for path in sorted(files, key=lambda p: p.relative_to(root).as_posix()):
        require(path.resolve(strict=True) == path, 'linked harness input')
        digest.update(path.relative_to(root).as_posix().encode()+b'\0'+hashlib.sha256(path.read_bytes()).digest())
    require(digest.hexdigest() == TREE, 'external harness byte pin changed')
    import sys
    for name, module in tuple(sys.modules.items()):
        if name == 'hd2h' or name.startswith('hd2h.'):
            require(Path(module.__file__).resolve() in files, 'loaded harness differs from pin')
    return {'head': head, 'treeSha256': TREE, 'controls': CONTROLS}


def save(path: Path, data):
    tmp = path.with_name(path.name+'.'+uuid.uuid4().hex+'.tmp')
    with tmp.open('x', encoding='utf-8') as handle:
        json.dump(data, handle, indent=2, allow_nan=False, default=str)
        handle.flush()
        os.fsync(handle.fileno())
    tmp.replace(path)


def file_review(request: Path, deadline, check):
    reply = request.with_suffix('.reply.json')
    while not reply.exists():
        check()
        require(time.monotonic() < deadline, 'review timeout')
        time.sleep(.2)
    require(reply.resolve(strict=True) == reply and reply.stat().st_size <= 8192, 'invalid reply path/size')
    return json.loads(reply.read_text(encoding='utf-8-sig'))


def slots(values, item=None):
    require(isinstance(values, list) and len(values) == 4 and
            all(type(v) is int and 0 < v < 2**32 for v in values) and len(set(values)) == 4,
            'four distinct displayed briefing IDs required')
    if item is not None:
        require(item in values, 'requested item absent')
        require(not (item == 22 and 43 in values), 'personal shield 43 confounds FX-12')
        require(not (item == 32 and 144 in values), 'emplacement 144 confounds MG-206')
    return values


def validate_plan(plan):
    require(isinstance(plan, dict) and set(plan) <= {'difficulty', 'item', 'slots', 'planet', 'mission', 'mission_type'},
            'unknown plan field')
    require(type(plan.get('difficulty')) is int and 1 <= plan['difficulty'] <= 12, 'invalid difficulty')
    for name in ('planet', 'mission', 'mission_type'):
        if name in plan:
            require(type(plan[name]) is int and plan[name] >= 0, 'invalid '+name)
    if plan.get('item') is not None:
        require(type(plan['item']) is int and plan['item'] in ITEMS, 'unsupported deployment identity')
    if 'slots' in plan:
        slots(plan['slots'], plan.get('item'))


def check_manifest(manifest):
    require(manifest.get('profile') == 'clonedivers-armory' and manifest.get('preset') == 'private'
            and manifest.get('target') == 'hellforge' and manifest.get('privacy') == 'invite'
            and manifest.get('condition') == 'mods' and manifest.get('agent')
            and (manifest.get('facts') or {}).get('build') == BUILD, 'private invite-only lab required')
    require(all(manifest.get(k) for k in ('pid', 'created', 'session', 'run', 'hellforge_run')),
            'missing session identity')
    require(not manifest.get('missions') and not manifest.get('in_mission'),
            'existing or diagnostic mission not admissible')


def validate_reply(request, reply, *, submitting=False):
    require(isinstance(reply, dict) and reply.get('nonce') == request['nonce']
            and reply.get('sha256') == request['sha256'], 'unbound review')
    require(reply.get('action') in ('accept', 'input', 'recapture', 'stop'), 'unknown review action')
    # A stop must reach the waiting supervisor before it raises there.
    if reply['action'] == 'stop' and not submitting:
        raise RuntimeError('reviewer stopped case')
    if reply['action'] == 'accept':
        require(isinstance(reply.get('observed'), str) and reply['observed'].strip(),
                'missing visual rationale')


def new_entity(before, after, item):
    old = {r['entity'] for r in before}
    matches = [r for r in after if r['entity'] not in old and r['resource'] == ITEMS[item][1]]
    require(len(matches) <= 1, 'ambiguous deployment')
    if not matches:
        return None
    entity = matches[0]
    require(type(entity['entity']) is int and entity['entity'] > 0 and
            0 <= entity['distance'] < 80 and len(entity['position']) == 3
            and all(math.isfinite(x) for x in entity['position']), 'invalid deployed entity')
    return entity


class Case:
    def __init__(self, live, plan, folder, review, deadline, receipt, guard, mark=None, *, mode=None, record_only=False, visual_only_hmg=False):
        self.mode, self.record_only = mode, record_only
        self.visual_only_hmg = visual_only_hmg
        self.label = None
        self.live, self.plan, self.folder, self.review = live, plan, folder, review
        self.deadline, self.result, self.guard = deadline, receipt, guard
        self.mark = mark
        self.stage = 'ship'
        self.number = 0
        self.avatar = self.selected = self.mission = None

    def event(self, kind, **data):
        record = dict(utc=utc(), stage=self.stage, kind=kind, **data)
        with (self.folder/'events.jsonl').open('a', encoding='utf-8') as stream:
            stream.write(json.dumps(record, allow_nan=False, default=str)+'\n')
            stream.flush()
            os.fsync(stream.fileno())

    def check(self, reserve=0):
        require(self.guard() is not False, 'operator pause or interruption')
        require(time.monotonic()+reserve < self.deadline, 'case timeout')
        self.live.check(self.stage, self.mission, self.avatar, self.selected)
        require(time.monotonic()+reserve < self.deadline, 'case timeout')

    def ask(self, stage, *, allow_input=True, **context):
        self.stage = stage
        self.result['stage'] = stage
        actions = 0
        while True:
            self.check()
            self.number += 1
            name = f'{self.number:04d}-{stage}'
            frame = self.folder/(name+'.png')
            self.live.capture(frame, menu=stage == 'call-menu', check=self.check)
            self.check()
            if self.record_only and stage in ('carousel', 'loadout'):
                context['navigation'] = self.live.navigation(stage, self.plan)
            nonce = uuid.uuid4().hex
            packet = dict(nonce=nonce, stage=stage, frame=str(frame), plan=self.plan,
                          sha256=hashlib.sha256(frame.read_bytes()).hexdigest(),
                          inputAllowed=allow_input, context=context)
            path = self.folder/(nonce+'.json')
            save(path, packet)
            save(self.folder/'pending.json', packet)
            self.event('request', request=path.name, frame=frame.name, sha256=packet['sha256'])
            cutoff = min(self.deadline, time.monotonic()+90)
            answer = self.review(path, cutoff, self.check)
            self.check()
            require(time.monotonic() < cutoff, 'review timeout')
            require(hashlib.sha256(frame.read_bytes()).hexdigest() == packet['sha256'], 'review image changed')
            validate_reply(packet, answer)
            self.event('reply', nonce=nonce, answer=answer)
            if answer['action'] == 'accept':
                require(stage not in ('carousel', 'loadout') or actions > 0,
                        'missing ordinary reviewed input for '+stage)
                return answer
            if answer['action'] == 'input':
                require(allow_input, 'input forbidden during '+stage)
                action = answer['input']
                if stage == 'call-menu':
                    require(self.mark and actions < 3 and isinstance(action, dict) and
                            action and set(action) <= {'dx', 'dy'} and
                            all(type(delta) is int and 1 <= abs(delta) <= 1200 for delta in action.values()) and
                            isinstance(answer.get('observed'), str) and answer['observed'].strip(),
                            'only a reviewed camera adjustment is allowed here')
                    self.live.input(action, self.check)
                elif isinstance(action, dict) and 'arrow' in action:
                    require(self.record_only and stage in ('carousel', 'loadout') and
                            isinstance(answer.get('observed'), str) and answer['observed'].strip(),
                            'arrow sequence requires a reviewed navigation menu')
                    self.live.arrow_sequence(action, stage, context['navigation'], self.check)
                else:
                    self.live.input(action, self.check)
                self.check()
                actions += 1
                self.event('input-complete', nonce=nonce)

    def marker(self, event, item):
        if self.mark:
            self.check()
            require(self.label, 'reviewed item name missing')
            result = self.mark(event, self.label, item)
            self.event('audio-mark', record=result)
            self.check()

    def deploy(self, item):
        name, resource = ITEMS[item]
        labels = {22: ITEMS[22][0], 32: 'FWMB-10K Heavy Repeating Blaster' if self.mode == 'empire'
                  else 'DC-15LE Heavy Repeater'}
        choice = self.ask('call-menu', allow_input=bool(self.mark), name=labels[item] if self.mark else name,
                          resource=resource, confirmLanding=self.record_only, reviewCamera=bool(self.mark))
        if self.record_only:
            require(choice.get('inControl') is True, 'landed view missing')
        if self.mark:
            self.label = choice.get('itemName')
            accepted = {labels[item]}
            if self.mode is None and item == 32:
                accepted.add('FWMB-10K Heavy Repeating Blaster')
            require(self.label in accepted, 'reviewed item name does not match mode')
        code = choice.get('code')
        require(choice.get('item') == item and choice.get('available') is True and
                isinstance(code, str) and re.fullmatch('[WASD]{3,12}', code), 'wrong menu or dial code')
        if item == 22:
            require(code == 'SSADAD', 'wrong FX-12 sequence')
        self.stage = 'delivery'
        self.result['stage'] = self.stage
        self.check()
        prior = self.live.nearby()
        self.check(5)
        self.event('dial-intent', item=item, code=code, before=[r['entity'] for r in prior])
        if item == 22:
            self.marker('identity', item)
        trigger = (lambda: self.marker('trigger', item)) if self.mark and item == 22 else None
        self.live.dial(code, self.check, trigger)
        window = 12 if self.visual_only_hmg else 45
        until = min(self.deadline, time.monotonic()+window)
        while time.monotonic() < until:
            self.check()
            row = new_entity(prior, self.live.nearby(), item)
            if row:
                self.event('new-entity', entity=row)
                if item == 22:
                    self.marker('effect', item)
                    self.marker('stop', item)
                seen = self.ask('deployed', allow_input=False, item=item, name=self.label or name, entity=row)
                require(seen.get('item') == item and seen.get('entity') == row['entity']
                        and seen.get('delivered') is True, 'item delivery not visually confirmed')
                again = new_entity(prior, self.live.nearby(), item)
                require(again and again['entity'] == row['entity'], 'deployment disappeared during review')
                if self.mark and item == 32:
                    self.hmg_sample(row)
                self.result['deployment'] = {'item': item, 'resource': resource, 'entity': row['entity']}
                return
            time.sleep(.3)
        if not self.visual_only_hmg:
            raise TimeoutError('no new matching deployed entity')
        self.check()
        require(item == 32 and self.record_only and self.mark and
                not any(r['resource'] == resource for r in prior),
                'visual-only HMG cannot disambiguate an existing matching item')
        ack = self.ask('visual-drop', allow_input=False, item=item, name=self.label,
                       reason='No new resource in nearby. Recording only. No verified deployment.')
        require(ack.get('item') == item and ack.get('itemName') == self.label and
                ack.get('delivered') is True and ack.get('visualOnly') is True,
                'missing visual-only pickup authorization')
        require(new_entity(prior, self.live.nearby(), item) is None,
                'late matching entity, repeat with full delivery window')
        self.hmg_sample(None)
        self.result['visualOnly'] = dict(item=item, itemName=self.label, deployedEntityVerified=False)

    def hmg_sample(self, row):
        held = self.ask('equipped', item=32, entity=row, name=self.label)
        require(held.get('equipped') is True and held.get('item') == 32
                and held.get('itemName') == self.label and held.get('fireApproved') is True,
                'pickup or test action unverified')
        self.marker('identity', 32)
        self.live.fire_sample(self.check, lambda: self.marker('trigger', 32),
                              lambda: self.marker('effect', 32))
        self.marker('stop', 32)
        fired = self.ask('effect', allow_input=False, item=32)
        require(fired.get('fired') is True, 'effect unverified')

    def execute(self):
        self.live.begin(self.check)
        ship = self.ask('ship', allow_input=False)
        require(ship.get('onShip') is True, 'must begin on ship')
        board = self.ask('carousel')
        require(board.get('difficulty') == self.plan['difficulty'] and board.get('ordinary') is True,
                'ordinary carousel not confirmed')
        self.mission = self.live.fixture(self.plan)
        self.result['mission'] = self.mission
        self.event('fixture', mission=self.mission)
        zone = self.ask('drop-zone')
        require(zone.get('valid') is True and zone.get('cursorVisible') is True, 'invalid zone')
        self.live.confirm_zone(zone['confirm'], self.check)
        loadout = self.ask('loadout')
        require(loadout.get('dropConfirmed') is True and loadout.get('fourVisible') is True,
                'drop or displayed loadout unconfirmed')
        self.selected = slots(loadout.get('slots'), self.plan.get('item'))
        require(self.plan.get('slots', self.selected) == self.selected, 'displayed slots differ from plan')
        self.result['displayedSlots'] = self.selected
        self.stage = self.result['stage'] = 'ready'
        self.check()
        self.event('ready-intent', slots=self.selected)
        start = self.live.ready(self.check, self.deadline)
        require(isinstance(start, dict) and start.get('outcome') == 'mission_started',
                'no accepted ordinary mission start')
        self.result['missionStart'] = start
        self.event('mission-start', backend=start)
        self.stage = self.result['stage'] = 'loading'
        self.avatar = self.live.landing(self.check, self.deadline, self.selected)
        require(type(self.avatar) is int and self.avatar > 0, 'no controllable avatar')
        self.result['avatar'] = self.avatar
        if not self.record_only:
            field = self.ask('landed', allow_input=False)
            require(field.get('inControl') is True, 'landed view missing')
        if self.plan.get('item') is not None:
            self.deploy(self.plan['item'])
        else:
            objective = self.ask('objective')
            require(objective.get('objectiveVisible') is True, 'objective not observed')
        self.check()
        self.result['runtime'] = self.live.finalize(self.selected, self.avatar)
        self.check()
        self.event('observation-complete')


def run_case(*, fixture, plan, output, guard, review=file_review, timeout=600, mark=None):
    """The context owns session setup/stop and must publish restoration after exiting."""
    from ordinary_windows import Windows, harness_root
    return _run(fixture, plan, Path(output), guard, review, timeout, Windows, harness_root(), mark)


def _run(fixture, plan, folder, guard, review, timeout, adapter, root, mark=None, *, mode=None, record_only=False, visual_only_hmg=False):
    folder = folder.resolve()
    folder.mkdir(parents=True, exist_ok=False)
    receipt = {'status': 'running', 'qualified': False, 'plan': plan, 'startedUtc': utc(),
               'stage': 'preflight', 'successfulMissionCompletionClaimed': False,
               'events': str(folder/'events.jsonl')}
    destination = folder/'ordinary-case.json'
    (folder/'events.jsonl').touch(exist_ok=False)
    save(destination, receipt)
    try:
        validate_plan(plan)
        require(type(visual_only_hmg) is bool and
                (not visual_only_hmg or (record_only and plan.get('item') == 32)),
                'visual fallback only for a short HMG recording')
        if record_only:
            require(mode in ('empire', 'clonedivers') and plan.get('item') in (22, 32) and callable(mark)
                    and plan['difficulty'] in (11, 12) and {'planet','mission_type'} <= plan.keys(),
                    'short recording requires D11/D12 planet, mission type, item and recorder')
            receipt.update(route='record-only', allowVisualOnlyHmg=visual_only_hmg)
        require(mark is None or (callable(mark) and plan.get('item') in (22, 32)),
                'optional audio marks require a supported item')
        require(callable(guard) and callable(review), 'guard and review required')
        require(math.isfinite(timeout) and 0 < timeout <= 7200, 'invalid timeout')
        receipt['harness'] = verify_harness(root)
        require(guard() is not False, 'operator interrupted before setup')
        complete = False
        with fixture as (paths, manifest):
            check_manifest(manifest)
            receipt['session'] = {k: manifest[k] for k in ('session','pid','created','run','hellforge_run')}
            receipt['trace'] = str(Path(manifest['hellforge_run'])/'backend/requests.jsonl')
            save(destination, receipt)
            with adapter(paths, manifest, guard) as live:
                case = Case(live, plan, folder, review, time.monotonic()+timeout, receipt, guard, mark,
                            mode=mode, record_only=record_only, visual_only_hmg=visual_only_hmg)
                try:
                    case.execute()
                    receipt['observationComplete'] = complete = True
                except BaseException as exc:
                    receipt['observationError'] = f'{type(exc).__name__}: {exc}'
                    case.event('failure', reason=receipt['observationError'])
                    raise
                finally:
                    save(destination, receipt)
        require(complete, 'fixture suppressed a case failure')
        restoration = fixture.restoration
        require(all(restoration.get(k) is True for k in ('sessionClean','profilesRestored','settingsRestored')),
                'unverified session/profile/settings cleanup')
        require(restoration.get('guardAssistedQuit') is False, 'unassisted shutdown unverified')
        require(verify_harness(root) == receipt['harness'], 'harness changed during observation')
        if receipt.get('visualOnly'):
            receipt.update(status='visual-only', qualified=False)
        else:
            receipt.update(status='observed', qualified=True)
        return receipt
    except BaseException as exc:
        receipt.update(status='failed', error=f'{type(exc).__name__}: {exc}')
        raise
    finally:
        receipt.update(finishedUtc=utc(), restoration=getattr(fixture, 'restoration', None))
        save(folder/'pending.json', {'closed': True, 'status': receipt['status']})
        save(destination, receipt)


def submit(folder: Path, nonce: str, answer: dict):
    """Bind a review to precisely one image. This process does not access the game."""
    folder = folder.resolve(strict=True)
    request = json.loads((folder/'pending.json').read_text(encoding='utf-8'))
    require(re.fullmatch('[a-f0-9]{32}', nonce) and request.get('nonce') == nonce, 'stale request')
    require(isinstance(answer, dict) and not {'nonce', 'sha256'} & answer.keys(), 'invalid answer')
    frame = Path(request['frame']).resolve(strict=True)
    require(frame.parent == folder and hashlib.sha256(frame.read_bytes()).hexdigest() == request['sha256'],
            'review image changed')
    answer = dict(answer, nonce=nonce, sha256=request['sha256'])
    validate_reply(request, answer, submitting=True)
    require(request['inputAllowed'] or answer['action'] != 'input', 'input forbidden')
    tmp = folder/(uuid.uuid4().hex+'.tmp')
    try:
        save(tmp, answer)
        require(tmp.stat().st_size <= 8192, 'oversize reply')
        os.link(tmp, folder/(nonce+'.reply.json'))
    finally:
        tmp.unlink(missing_ok=True)


if __name__ == '__main__':
    import argparse
    parser = argparse.ArgumentParser(description='Submit one bound screenshot review')
    parser.add_argument('command', choices=['reply'])
    parser.add_argument('folder', type=Path)
    parser.add_argument('nonce')
    parser.add_argument('answer', type=Path)
    args = parser.parse_args()
    submit(args.folder, args.nonce, json.loads(args.answer.read_text(encoding='utf-8-sig')))
