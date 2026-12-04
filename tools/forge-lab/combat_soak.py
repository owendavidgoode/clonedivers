"""Repeated normal deployment and physical combat traversal for memory QA.

This is a bounded failure-path soak, not proof of successful mission completion.
It neither completes objectives nor changes health, ammo, timers or rewards.
"""
from __future__ import annotations

import argparse
from collections.abc import Callable
from pathlib import Path
import time

import holistic_qa as qa
import mission_driver as driver
from hd2h.controls import Controls
from hd2h.player_input import PlayerInput


def fixture_mission_index(opened: list, *, difficulty: int, mission_type: int,
                          mission_id: int | None = None) -> int:
    """Select the declared fixture, never whichever outdoor mission is first.

    Mission seeds/layouts can still vary; callers must record the selected
    record and inspect the landing zone. This does not qualify a safe drop.
    """
    matches = [index for index, (_, record) in enumerate(opened)
               if record.get('difficulty') == difficulty and record.get('type') == mission_type
               and (mission_id is None or record.get('mission') == mission_id)]
    if len(matches) != 1:
        raise RuntimeError(f'Expected one D{difficulty}/type{mission_type} fixture'
                           f' (mission={mission_id}); observed {len(matches)} matches')
    return matches[0]


LoadoutReview = Callable[[str, dict, list[int] | None], bool]


def select_combat_loadout(inputs: PlayerInput, prefix: str, *,
                          review: LoadoutReview | None = None) -> list[int]:
    """Attempt the saved route, requiring current visual menu and slot review.

    Inspect reports persisted stratagem choices even when briefing slots are
    empty. It is supplemental evidence only. The reviewer must inspect each
    supplied fresh screenshot, returning exactly True for the named condition.
    No Ready is sent here; missing/negative review stops the route.
    """
    if review is None:
        raise RuntimeError('Current visual loadout review callback required; no input sent')
    manifest = qa.active()
    deadline = time.monotonic()+120

    def boundary(reserve: float = 0) -> None:
        current = qa.active()
        if any(current.get(k) != manifest.get(k) for k in ('pid', 'run', 'hellforge_run')):
            raise RuntimeError('Loadout session changed')
        if time.monotonic()+reserve >= deadline:
            raise RuntimeError('Bounded loadout visual review deadline reached')

    def checkpoint(stage: str, expected: list[int] | None) -> None:
        boundary()
        image = qa.snapshot(prefix+'-'+stage)
        boundary()
        accepted = review(stage, image, expected)
        boundary()
        if accepted is not True:
            raise RuntimeError('Current visual loadout review refused: '+stage)

    inputs.perform(keys=('2',), seconds=.1, before_send=boundary)
    time.sleep(.5)
    checkpoint('loadout-menu-open', None)
    sequence = (['J', 'J', 'C', 'RIGHT', 'RIGHT', 'RIGHT', 'J']
                + ['DOWN'] * 10 + ['LEFT', 'LEFT', 'J', 'DOWN', 'DOWN', 'LEFT', 'J'])
    for key in sequence:
        boundary(.22)
        inputs.perform(keys=(key,), seconds=.07, before_send=boundary)
        time.sleep(.16)
    checkpoint('four-populated-slots', [118, 92, 115, 27])
    observed = Controls(qa.paths(), qa.active()).call('inspect')['stratagems']
    boundary()
    if observed != [118, 92, 115, 27]:
        raise RuntimeError(f'Unexpected loadout {observed}; Ready was not pressed')
    return observed


def run(cycles: int, difficulty: int, *, review: LoadoutReview | None = None) -> None:
    if review is None:
        raise RuntimeError('Soak requires current visual loadout review; unattended CLI is unqualified')
    manifest = qa.active()
    inputs = PlayerInput(manifest)
    _, _, reader, deployer = qa.mission._context(qa.paths(), manifest, qa.log)
    folder = Path(manifest['run']) / ('combat-soak-' + qa.datetime.now(qa.timezone.utc).strftime('%H%M%S'))
    folder.mkdir()
    try:
        for cycle in range(cycles):
            prefix = f'soak-{folder.name}-{cycle+1}'
            receipt = {'kind': 'combat-traversal-soak', 'successfulMissionCompletionClaimed': False,
                       'cycle': cycle+1, 'startedUtc': qa.datetime.now(qa.timezone.utc).isoformat()}
            try:
                view = deployer.view()
                if view.get('state') != 3 or view.get('menu') not in (None, 0):
                    raise RuntimeError(f'Soak requires the idle ship, observed {view}')
                receipt['selection'] = deployer.select(difficulty, faction='automaton', mission_pick=cycle+2)
                receipt['briefing'] = deployer.brief_and_seat()
                receipt['drop'] = deployer.drop()
                receipt['observedStratagems'] = select_combat_loadout(inputs, prefix, review=review)
                receipt['launch'] = deployer.launch(ready=lambda: qa.ordinary_ready(manifest))
                receipt['control'] = deployer.wait_control()
                deadline = time.monotonic()+720
                leg = 0
                waypoints = ((120,-100),(220,-100),(180,80),(0,0),(-100,-100))
                while not driver.mission_ended(manifest) and time.monotonic()<deadline:
                    x,y=waypoints[leg%len(waypoints)]
                    result=driver.drive(x,y,45,prefix+f'-leg-{leg}',travel=True)
                    qa.log(f'{prefix} leg {leg}: {result["status"]}')
                    leg+=1
                receipt['naturalMissionEnd'] = driver.mission_ended(manifest)
                if not receipt['naturalMissionEnd']:
                    receipt['boundedAbandon'] = deployer.leave()
                else:
                    # Wait for the real debrief; do not click while level loading.
                    deadline=time.monotonic()+120
                    while time.monotonic()<deadline:
                        view=deployer.view()
                        if view.get('state')==3 and view.get('menu')==13:
                            break
                        time.sleep(1)
                    else:
                        raise RuntimeError('Mission ended but debrief did not arrive')
                    time.sleep(2)
                    qa.snapshot(prefix+'-debrief')
                    inputs.perform(keys=('ESC',), seconds=.1)
                deadline=time.monotonic()+30
                while time.monotonic()<deadline:
                    view=deployer.view()
                    if view.get('state')==3 and view.get('menu') in (None,0):break
                    time.sleep(.5)
                else:raise RuntimeError('Ship did not settle after the cycle')
                receipt['shipFleet'] = qa.Mailbox(qa.paths().mailbox).call(
                    "local f=ClonediversCisFleet;return f and {count=f.count,status=f.status} or 'missing'")
                receipt['status']='cycle-complete'
                qa.log(f'{prefix}: normal lifecycle complete; success remains determined by backend evidence')
            except BaseException as error:
                receipt['error']=str(error)
                raise
            finally:
                receipt['endedUtc']=qa.datetime.now(qa.timezone.utc).isoformat()
                qa.save(folder/f'cycle-{cycle+1}.json',receipt)
    finally:
        reader.close()


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cycles',type=int,default=2)
    parser.add_argument('--difficulty',type=int,default=12)
    args=parser.parse_args()
    if not 1<=args.cycles<=4 or not 1<=args.difficulty<=12:parser.error('cycles 1..4, difficulty 1..12')
    run(args.cycles,args.difficulty)
