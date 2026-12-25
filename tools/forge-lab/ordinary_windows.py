"""Thin adapter to the pinned external Windows harness. Importing this sends no input."""
from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor
import ctypes
import json
import math
from pathlib import Path
import sys
import threading
import time

from ordinary_actions import BUILD, CONTROLS, check_manifest, require, slots, verify_harness
from qa_locations import load_locations


def harness_root():
    return load_locations(repo_default=Path(__file__).resolve().parents[2])['harness']


def require_private(manifest, reads):
    require(manifest.get('target') == 'hellforge' and manifest.get('profile') == 'clonedivers-armory'
            and manifest.get('privacy') == 'invite' and manifest.get('preset') == 'private'
            and reads.get('privacy') == 2, 'invite-only lab state lost')


class WindowObstructed(RuntimeError):
    """Focus or hit testing can recover. Owner and coordinate errors cannot."""


def verify_pointer(user, window, *, destination=None, expected=None):
    """A foreground game may still have the system cursor over another app."""
    from ctypes import wintypes as w
    point, rect = w.POINT(), w.RECT()
    hwnd = w.HWND(window)
    if destination is None:
        require(user.GetCursorPos(ctypes.byref(point)), 'cannot check QA pointer')
    else:
        point.x, point.y = destination
        require(user.ClientToScreen(hwnd, ctypes.byref(point)), 'cannot map QA pointer')
    if user.WindowFromPoint(point) != window:
        raise WindowObstructed('pointer does not target the QA window')
    require(user.ScreenToClient(hwnd, ctypes.byref(point)) and user.GetClientRect(hwnd, ctypes.byref(rect)),
            'cannot check QA client bounds')
    require(rect.left <= point.x < rect.right and rect.top <= point.y < rect.bottom,
            'pointer outside QA client')
    if expected is not None:
        require((point.x, point.y) == tuple(expected), 'pointer moved from reviewed target')


def foreground_input(manifest, guard, *, restore_focus=None, focus_timeout=60):
    """Never call the harness focus-acquisition branch, even during a multi-key dial."""
    from hd2h.player_input import PlayerInput
    from hd2h import winapi

    class GuardedUser:
        # PlayerInput polls this function every 50 ms during a hold. Its release
        # path only calls SendInput, so an interruption cannot prevent cleanup.
        def __init__(self, raw):
            self.raw = raw

        def __getattr__(self, name):
            return getattr(self.raw, name)

        def GetForegroundWindow(self):
            require(guard() is not False, 'operator interruption')
            return self.raw.GetForegroundWindow()

        def SetCursorPos(self, x, y):
            require(guard() is not False, 'operator interruption')
            return self.raw.SetCursorPos(x, y)

    class ForegroundOnly(PlayerInput):
        dial_check = None
        throw_mark = None
        pressed_ns = released_ns = None

        def __init__(self, manifest):
            super().__init__(manifest)
            from ctypes import wintypes as w
            self.user.WindowFromPoint.argtypes = [w.POINT]
            self.user.WindowFromPoint.restype = w.HWND
            self.user = GuardedUser(self.user)
            self.expected_click = None
            self.held = 0

        def point(self, x, y):
            self.foreground(pointer=True, destination=(x, y))
            super().point(x, y)
            self.foreground(pointer=True, expected=(x, y))

        def _send(self, value):
            # The Windows cursor can escape the game even when its camera is
            # moving as expected. Check at dispatch. Never block a button-up.
            if value.kind == 0 and value.payload.mouse.flags & (0x0002 | 0x0008 | 0x0800):
                self.foreground(pointer=True, expected=self.expected_click)
            release = (value.kind == 0 and value.payload.mouse.flags in (4, 16)
                       or value.kind == 1 and value.payload.key.flags & 2)
            # Stamp only our own reviewed event, including mandatory releases.
            receipts = getattr(guard, 'receipts', None)
            if receipts is not None:
                receipts.stamp(value)
            if not release:
                require(guard() is not False, 'operator interruption')
            elif self.released_ns is None:
                self.released_ns = time.perf_counter_ns()
            super()._send(value)
            if release:
                self.held = max(0, self.held - 1)
            else:
                if value.kind == 1 or value.payload.mouse.flags in (2, 8):
                    self.held += 1
                self.pressed_ns = time.perf_counter_ns()

        def perform(self, *, before_send=None, **action):
            # The common hold runs from the last press to the first release.
            self.pressed_ns = self.released_ns = None
            self.focus_lost = False
            def gate(reserve):
                callback = before_send or self.dial_check
                if callback is not None:
                    callback(reserve)
                if self.throw_mark and action.get('mouse') == 'left':
                    self.throw_mark()
                self.foreground()
            try:
                super().perform(before_send=gate, **action)
            except RuntimeError as exc:
                if not restore_focus or (not isinstance(exc, WindowObstructed)
                                         and str(exc) != 'Game lost focus during action'):
                    raise
                # PlayerInput has released the action. Never replay a partial
                # press, credit the interrupted burst, or wait with CTRL down.
                if self.held:
                    raise WindowObstructed(str(exc)) from exc
                self.focus_lost = True
                self.foreground(pointer=True)

        def stratagem(self, code, *, throw=True):
            try:
                super().stratagem(code, throw=throw)
            except WindowObstructed as exc:
                if not restore_focus:
                    raise
                self.foreground(pointer=True)
                # The partial dial cannot safely be followed by a throw.
                from idle_desktop import DesktopPause
                raise DesktopPause('focus lost during dial') from exc

        def _foreground(self):
            require(guard() is not False, 'operator interruption')
            owner = ctypes.c_ulong()
            window = self.user.GetForegroundWindow()
            if not restore_focus and window != self.window:
                raise WindowObstructed('lab window lost focus')
            self.user.GetWindowThreadProcessId(ctypes.c_void_p(self.window), ctypes.byref(owner))
            require(owner.value == manifest['pid'], 'foreground PID changed')
            with winapi.Process(manifest['pid']) as proc:
                require(proc.creation_time() == manifest['created'], 'game PID reused')
            if not window or window != self.window:
                raise WindowObstructed('lab window lost focus')

        def foreground(self, *, pointer=False, destination=None, expected=None):
            deadline = None
            while True:
                try:
                    self._foreground()
                    if pointer or deadline is not None:
                        verify_pointer(self.user, self.window, destination=destination, expected=expected)
                        self._foreground()
                    return
                except WindowObstructed as exc:
                    if not restore_focus or self.held:
                        raise
                    if deadline is None:
                        deadline = time.monotonic() + focus_timeout
                    if time.monotonic() >= deadline:
                        from idle_desktop import DesktopPause
                        if getattr(guard, 'interrupted', None) is not None:
                            guard.interrupted.set()
                        raise DesktopPause(f'QA window obstructed for {focus_timeout}s: {exc}') from exc
                    require(guard() is not False, 'operator interruption')
                    restore_focus(manifest['pid'], int(self.window))
                    time.sleep(min(.5, max(0, deadline - time.monotonic())))

        def _focus(self):
            self.foreground()

    return ForegroundOnly(manifest)


def checked_action(action, keys, size):
    require(isinstance(action, dict), 'input object required')
    if set(action) in ({'point'}, {'click'}):
        x, y = next(iter(action.values()))
        require(type(x) is type(y) is int and 0 <= x < size[0] and 0 <= y < size[1],
                'outside reviewed client area')
    elif set(action) == {'wheel'}:
        require(type(action['wheel']) is int and 1 <= abs(action['wheel']) <= 12, 'invalid wheel')
    else:
        require(set(action) <= {'keys','mouse','seconds','dx','dy'} and
                any(action.get(k) for k in ('keys','mouse','dx','dy')), 'unknown or empty input')
        combo = action.get('keys', [])
        require(isinstance(combo, list) and len(set(combo)) == len(combo) and
                all(key in keys and key not in ('ALT','B') for key in combo)
                and not {'SHIFT','TAB'}.issubset(combo), 'unsupported or reserved keys')
        require(action.get('mouse') in (None, 'left', 'right'), 'unsupported mouse')
        duration = action.get('seconds', .1)
        require(type(duration) in (float, int) and math.isfinite(duration) and .03 <= duration <= 2,
                'invalid hold')
        require(all(type(action.get(k, 0)) is int and abs(action.get(k, 0)) <= 2000
                    for k in ('dx', 'dy')), 'invalid movement')


class Windows:
    def __init__(self, paths, manifest, guard):
        self.paths, self.manifest, self.guard = paths, dict(manifest), guard
        self.reader = self.cursor = self.size = None
        self.last_inspect = 0

    def __enter__(self):
        root = harness_root().resolve()
        verify_harness(root)
        import holistic_qa as qa
        from hd2h import controls, player_input
        require(qa.HARNESS.resolve() == root and all(
            Path(module.__file__).resolve().is_relative_to(root/'hd2h')
            for name, module in sys.modules.items() if name == 'hd2h' or name.startswith('hd2h.')),
            'loaded harness differs from pin')
        self.qa, self.keys, self.controls_type = qa, player_input.KEYS, controls.Controls
        require(self.paths.profile == self.manifest['profile'] and self.paths.target == 'hellforge'
                and self.paths.hellforge.resolve() == Path(self.manifest['hellforge_root']).resolve()
                and Path(self.manifest['run']).resolve().parent == self.paths.runs.resolve(),
                'fixture and installation roots disagree')
        self.inputs = foreground_input(self.manifest, self.guard)
        self.boundary()
        return self

    def __exit__(self, *exc):
        if self.reader is not None:
            self.reader.close()

    def boundary(self):
        qa, manifest = self.qa, self.manifest
        self.inputs.foreground()
        current = qa.State(self.paths.state).load()
        require(current and qa.session._session_identity(current) == qa.session._session_identity(manifest),
                'active session changed')
        check_manifest(current)
        require(qa.winapi.image_path(manifest['pid']) and
                Path(qa.winapi.image_path(manifest['pid'])).resolve() ==
                (self.paths.game/'bin/helldivers2.exe').resolve(), 'game executable identity changed')
        reads = qa.session.live_reads(manifest['pid'], qa.builds.KNOWN[BUILD])
        require_private(current, reads)
        return reads

    def begin(self, check):
        require(self.boundary().get('state') == 3, 'start at the ordinary ship')
        _, _, self.reader, self.driver = self.qa.mission._context(self.paths, self.manifest, self.qa.log)
        require(not self.driver.probe.loadout(), 'diagnostic or pre-existing briefing')
        self.controls = self.controls_type(self.paths, self.manifest)
        require(self.controls.revision == CONTROLS, 'agent controls revision mismatch')
        check()

    def audit_controls(self):
        trace = Path(self.manifest['run'])/'controls.jsonl'
        if not trace.exists():
            return
        for line in trace.read_text(encoding='utf-8').splitlines():
            row = json.loads(line)
            require(row.get('revision') == CONTROLS and row.get('action') in ('inspect','nearby','tactical')
                    and not row.get('error'), 'diagnostic action or controls error')

    def check(self, stage, fixture, avatar, selected):
        state = self.boundary().get('state')
        if self.cursor:
            self.cursor.read()
        if stage == 'loading':
            require(state in (3, 4, 6), 'unexpected transition')
            return
        if avatar is not None:
            require(state == 4, 'mission state changed')
            view = self.driver.view()
            require(self.qa.mission.in_control(view) and view.get('mission_type') == self.runtime_type
                    and view['control'].get('avatar') == avatar, 'control, avatar or level changed')
            # The read-only probe runs on every poll. Avoid a mailbox round trip
            # for every frame while still rechecking item identity before actions.
            if time.monotonic()-self.last_inspect > .75:
                self.inspect(4, selected, avatar)
            return
        require(state == 3, 'unexpected departure from ship')
        if fixture is not None:
            self.driver.verify_current_fixture(fixture)
            loadout = self.driver.probe.loadout() or {}
            require(loadout.get('phase') == 0 and not any(loadout.get(k) for k in ('launching','exiting','aborted')),
                    'briefing no longer idle')
            if stage in ('loadout', 'ready'):
                require(self.driver.view().get('drop') == 1, 'invalid drop zone')
            if stage == 'ready':
                self.inspect(3, selected)
                self.audit_controls()

    def inspect(self, state, selected, avatar=None):
        observed = self.controls.call('inspect')
        require(observed.get('state') == state and observed.get('life') == 3 and observed.get('avatar'),
                'stale ship readback, death or missing avatar')
        require(slots(observed.get('stratagems')) == selected, 'readback differs from displayed slots')
        if avatar is not None:
            require(observed['avatar'] == avatar, 'avatar changed during observation')
        self.last_inspect = time.monotonic()
        return observed

    def menu_identity(self):
        view = self.driver.view()
        return {k: view.get(k) for k in ('menu', 'popup', 'stack', 'drop', 'transition')}

    def navigation(self, stage, plan):
        result = {'view': self.menu_identity()}
        if stage == 'carousel':
            board = self.driver.probe.board()
            result['board'] = {k: board.get(k) for k in (
                'ready', 'host', 'sel_planet', 'sel_view_planet', 'op_array_planet',
                'sel_difficulty', 'sel_op', 'sel_mission')}
            # Only enumerate the already-focused planet. Never select or reroll.
            if board.get('host') and board.get('ready') and board.get('op_array_planet') == plan['planet']:
                result['candidates'] = [
                    {key: row[key] for key in ('planet', 'operation_index', 'mission', 'mission_type')}
                    for row in self.driver.catalogue(plan['planet'], plan['difficulty'])
                    if row['mission_type'] == plan['mission_type']
                    and ('mission' not in plan or row['mission'] == plan['mission'])]
        return result

    def arrow_sequence(self, action, stage, navigation, check):
        require(stage in ('carousel','loadout') and set(action) == {'arrow','count'}
                and action['arrow'] in ('LEFT','RIGHT','UP','DOWN')
                and type(action['count']) is int and 1 <= action['count'] <= 4,
                'one to four ordinary arrow taps required')
        view = navigation['view']
        require(view.get('menu') and view.get('popup') == 0 and not view.get('transition'),
                'expected stable navigation menu')
        for _ in range(action['count']):
            check(.6)
            require(self.menu_identity() == view, 'navigation screen changed')
            self.input({'keys': [action['arrow']]}, check)

    def fixture(self, plan):
        self.driver.wait_for_briefing(timeout=2)
        board = self.driver.probe.board()
        require(board.get('host') and board.get('sel_difficulty') == plan['difficulty'],
                'not local host or wrong difficulty')
        matches = [row for row in self.driver.catalogue(board['sel_planet'], plan['difficulty'])
                   if row['mission'] == board['sel_mission'] and row['operation_index'] == board['sel_op']
                   and all(k not in plan or row[k] == plan[k] for k in ('planet','mission','mission_type'))]
        require(len(matches) == 1, 'selected mission not unique in current catalogue')
        self.driver.verify_current_fixture(matches[0])
        return matches[0]

    def capture(self, frame, *, menu, check):
        def shoot():
            self.inputs.foreground()
            shot = self.qa.capture.shoot(self.manifest['pid'], frame)
            self.inputs.foreground()
            require(shot['detail'] > 0, 'blank capture')
            self.size = shot['size']
        if menu:
            # Observe the actual code while the key is held. Never detach a
            # background input thread or swallow an input/cleanup exception.
            started = threading.Event()
            def gate(reserve):
                check(reserve)
                started.set()
            check(2)
            with ThreadPoolExecutor(max_workers=1) as pool:
                task = pool.submit(self.inputs.perform, keys=('CTRL',), seconds=1.6, before_send=gate)
                if not started.wait(2):
                    task.result()
                    raise TimeoutError('menu did not open')
                time.sleep(.6)
                shoot()
                task.result()
        else:
            shoot()

    def client_size(self):
        """Recheck the foreground client after a review, including a resize during that review."""
        from ctypes import wintypes as w
        self.inputs.foreground()
        rect = w.RECT()
        require(self.inputs.user.GetClientRect(w.HWND(self.inputs.window), ctypes.byref(rect)),
                "unknown QA client rectangle")
        self.inputs.foreground()
        return rect.right-rect.left, rect.bottom-rect.top

    def input(self, action, check):
        checked_action(action, self.keys, self.size)
        check(.6)
        if 'point' in action or 'click' in action:
            require(not self.manifest.get('lab_keyboard_mouse'), 'mouse remapped on this fixture')
            self.inputs.point(*next(iter(action.values())))
            if 'click' in action:
                self.inputs.expected_click = action['click']
                try:
                    self.inputs.perform(mouse='left', before_send=check)
                finally:
                    self.inputs.expected_click = None
        elif 'wheel' in action:
            self.inputs.scroll(action['wheel'])
        else:
            self.inputs.perform(before_send=check, **action)
        time.sleep(.18)

    def confirm_zone(self, action, check):
        require(action in ({'keys': ['ENTER']}, {'mouse': 'left'}), 'ordinary cursor confirmation required')
        require(self.driver.view().get('drop') == 0, 'drop already confirmed')
        self.input(action, check)
        require(self.driver.view().get('drop') == 1, 'landing zone refused')

    def ready(self, check, deadline):
        _, _, self.cursor = self.qa.ordinary_ready(self.manifest, inputs=self.inputs,
                                                   check=check, deadline=deadline)
        return self.cursor.accepted

    def landing(self, check, deadline, selected):
        limit = min(deadline, time.monotonic()+300)
        samples = 0
        while time.monotonic() < limit:
            check()
            view = self.driver.view()
            if self.qa.mission.in_control(view):
                # Mode 2 at runtime can represent catalogue mission type 125.
                # Bind the two domains separately and require stable samples.
                mode = view.get('mission_type')
                require(type(mode) is int, 'missing runtime mission type')
                if not samples:
                    self.runtime_type = mode
                require(mode == self.runtime_type, 'runtime mission changed while landing')
                samples += 1
                if samples == 4:
                    avatar = self.inspect(4, selected)['avatar']
                    require(avatar == view['control'].get('avatar'), 'landing avatar mismatch')
                    return avatar
            else:
                samples = 0
            time.sleep(.25)
        raise TimeoutError('control not established')

    def finalize(self, selected, avatar):
        self.inspect(4, selected, avatar)
        self.audit_controls()
        self.cursor.read()
        require(self.cursor.path.stat().st_size == len(self.cursor.prefix),
                'incomplete backend lifecycle at observation boundary')
        return {'missionType': self.runtime_type, 'avatar': avatar, 'slots': selected}

    def nearby(self):
        rows = self.controls.call('nearby')
        if rows == {}:  # empty Lua table
            return []
        require(isinstance(rows, list), 'nearby unavailable')
        return rows

    def fire_sample(self, check, trigger, effect):
        started = threading.Event()
        def gate(reserve):
            check(reserve)
            trigger()
            started.set()
        with ThreadPoolExecutor(max_workers=1) as pool:
            task = pool.submit(self.inputs.perform, mouse='left', seconds=1.2, before_send=gate)
            if not started.wait(3):
                task.result()
                raise TimeoutError('sample never began')
            time.sleep(.35)
            require(not task.done(), 'sample ended early')
            effect()
            task.result()

    def dial(self, code, check, trigger=None):
        self.audit_controls()
        check(5)
        self.inputs.throw_mark = trigger
        self.inputs.dial_check = check
        try:
            self.inputs.stratagem(code, throw=True)
        finally:
            self.inputs.dial_check = self.inputs.throw_mark = None
        check()
