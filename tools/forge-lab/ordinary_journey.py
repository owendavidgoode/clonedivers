"""A reviewed extension of A03. Importing the module never opens or activates a window."""
from __future__ import annotations

import ctypes
from contextlib import contextmanager
import hashlib
import json
import math
from pathlib import Path
import time
import uuid

import ordinary_actions as ordinary
from ordinary_actions import require, save, utc
from ordinary_windows import Windows, harness_root, require_private


def _initial_gate(target, validate, foreground, request, *, clock=time.monotonic, sleep=time.sleep):
    """One ordinary foreground request at most. Never retry a lost focus."""
    validate()
    before = foreground()
    require(target and before, "no visible window or foreground desktop")
    asked = False
    result = None
    if target != before and request is not None:
        validate()
        require(foreground() == before, "foreground changed before initial request")
        result = bool(request(target))
        asked = True
    # A denied request may still be followed by a normal game activation.
    deadline = clock() + (10 if asked and not result else 2)
    consecutive = 0
    while clock() < deadline:
        validate()
        current = foreground()
        if current == target:
            consecutive += 1
            if consecutive >= 3:
                return dict(requested=asked, returned=result, foreground=True)
        else:
            require(consecutive == 0 and current == before, "initial focus lost or another window activated")
        sleep(.05)
    raise RuntimeError("game foreground not granted, no input sent")


def initial_foreground(paths, manifest, guard, *, request=False):
    """Only for the supervisor's fresh ship boundary, never for a resumed attempt."""
    from idle_desktop import IdleGuard
    require(isinstance(guard, IdleGuard) and guard() is True, "armed desktop idle guard required")
    require(type(request) is bool, "invalid initial request policy")
    ordinary.check_manifest(manifest)
    root = harness_root().resolve()
    ordinary.verify_harness(root)
    import holistic_qa as qa
    ordinary.verify_harness(root)
    require(qa.HARNESS.resolve() == root and paths.target == "hellforge" and
            paths.profile == manifest["profile"] and
            paths.hellforge.resolve() == Path(manifest["hellforge_root"]).resolve() and
            Path(manifest["run"]).resolve().parent == paths.runs.resolve(), "unexpected harness fixture")
    pid = manifest["pid"]
    run = Path(manifest["run"])
    # Refuse an old in-progress case even if it originally used the same PID.
    require(not any((run / name).exists() for name in
                    ("player-input.jsonl", "accepted-mission-start.reserved", "accepted-mission-start.json")),
            "initial activation already past the input boundary")
    game = qa.capture.game_window(pid)
    require(game, "game window unavailable")
    user = qa.winapi.user32

    def validate():
        require(guard() is True, "operator pause")
        with qa.winapi.Process(pid) as proc:
            require(proc.creation_time() == manifest["created"], "PID reused")
        current = qa.State(paths.state).load()
        require(current and qa.session._session_identity(current) == qa.session._session_identity(manifest),
                "session changed")
        ordinary.check_manifest(current)
        image = qa.winapi.image_path(pid)
        require(image and Path(image).resolve() == (paths.game/"bin/helldivers2.exe").resolve(),
                "unexpected executable")
        state = qa.session.live_reads(pid, qa.builds.KNOWN[ordinary.BUILD])
        require_private(current, state)
        require(state.get("state") == 3, "initial focus requires private ship")
        owner = ctypes.c_ulong()
        require(qa.capture.game_window(pid) == game and user.IsWindowVisible(game) and
                not user.IsIconic(ctypes.c_void_p(game)) and
                user.GetWindowThreadProcessId(game, ctypes.byref(owner)) and owner.value == pid,
                "game window changed, hidden or minimized")
        require(guard() is True, "operator pause")

    validate()
    Windows(paths, manifest, guard).audit_controls()
    record = run / "ordinary-initial-focus.json"
    record.touch(exist_ok=False)
    data = dict(pid=pid, created=manifest["created"], startedUtc=utc(), foreground=False,
                requestAllowed=request)
    try:
        def offer(hwnd):
            require(guard() is True, "pause before initial request")
            return user.SetForegroundWindow(ctypes.c_void_p(hwnd))
        data.update(_initial_gate(game, validate, user.GetForegroundWindow, offer if request else None))
        return data
    except BaseException as exc:
        data["error"] = str(exc)
        raise
    finally:
        save(record, dict(data, finishedUtc=utc()))

def xyz(vector):
    require(isinstance(vector, list) and len(vector) == 3 and
            all(type(x) in (int, float) and math.isfinite(x) for x in vector), "bad pose vector")
    return vector


def pose(data, avatar, selected):
    require(data.get("ready") is True and data.get("life") == 3 and data.get("state") == 4 and
            data.get("avatar") == avatar and ordinary.slots(data.get("stratagems")) == selected,
            "stale tactical readback")
    forward = xyz(data["camera"]["forward"])
    require(.95 <= math.hypot(*forward) <= 1.05 and math.hypot(*forward[:2]) >= .1,
            "unusable camera direction")
    return dict(position=xyz(data["position"]), camera=xyz(data["camera"]["position"]), forward=forward)


def short_step(current, waypoint):
    """Return one short turn OR one forward step toward a reviewed local map point."""
    require(isinstance(waypoint, list) and len(waypoint) == 2 and
            all(type(x) in (int, float) and math.isfinite(x) for x in waypoint), "invalid waypoint")
    dx, dy = (a-b for a, b in zip(waypoint, current["position"]))
    distance = math.hypot(dx, dy)
    require(2 <= distance <= 35, "waypoint out of local step range")
    fx, fy = current["forward"][:2]
    angle = (math.degrees(math.atan2(dx, dy)-math.atan2(fx, fy))+180) % 360 - 180
    if abs(angle) >= 4:
        return dict(dx=round(max(-480, min(480, angle/.042))), seconds=.06)
    return dict(keys=["W"], seconds=round(min(.8, distance/10), 2))


def field_action(reply, prior, current):
    require(isinstance(reply.get("observed"), str) and reply["observed"].strip(), "missing observation")
    require(math.dist(prior["position"], current["position"]) <= 1.5 and
            math.dist(prior["forward"], current["forward"]) < .12, "reviewed scene moved, recapture")
    action = reply["input"]
    require(type(action) is dict, "one action required")
    if set(action) == {"waypoint"}:
        return short_step(current, action["waypoint"])
    require(set(action) <= {"dx", "dy", "seconds", "keys"}, "unsupported field input")
    seconds = action.get("seconds", .1)
    require(type(seconds) in (int, float) and .03 <= seconds <= 1, "field duration")
    if "keys" in action:
        keys = action["keys"]
        require(set(action) <= {"keys", "seconds"} and type(keys) is list and len(keys) == 1 and
                keys[0] in ("W", "A", "S", "D", "E", "SPACE", "TAB", "UP", "DOWN", "LEFT", "RIGHT"),
                "unapproved field key")
    else:
        require(all(type(action.get(k, 0)) is int and abs(action.get(k, 0)) <= 480 for k in ("dx", "dy"))
                and (action.get("dx") or action.get("dy")), "invalid field camera motion")
    return action


def actor_observation(deployment, nearby):
    """A nearby matching entity is evidence of presence only, never use or damage."""
    if not deployment:
        return None
    item, actor = deployment["item"], deployment["entity"]
    key = ordinary.ITEMS[item][1]
    require(deployment["resource"] == key, "deployment resource mismatch")
    seen = [r for r in nearby if r.get("entity") == actor]
    require(len(seen) <= 1, "duplicate observed entity")
    if not seen:
        return dict(entity=actor, status="not-nearby")
    row = seen[0]
    require(row.get("resource") == key and type(row.get("distance")) in (int, float)
            and 0 <= row["distance"] < 80, "entity changed during field observation")
    return dict(entity=actor, status="nearby", distance=row["distance"], position=xyz(row["position"]))


def terminal_report(data, case):
    missions = data["missions"]
    require(len(missions) == 1, "prior or additional mission")
    m = missions[0]
    fixture = case["mission"]
    require(m["start"]["timeUtc"] == case["missionStart"]["timeUtc"] and
            (m["planetIndex"], m["territoryIndex"], m["difficulty"]) ==
            (fixture["planet"], fixture["mission"], fixture["difficulty"]),
            "backend mission does not match reviewed board")
    require(m["state"] == "ended" and m.get("missionId") and m.get("cap"),
            "no identified mission end")
    # The board's mission_type is distinct from the backend type field.
    # Both sources expose race. Never identify the local player by proximity.
    require(type(fixture.get("race")) is int and m.get("race") == fixture["race"],
            "terminal faction differs from reviewed board")
    return m


def stable_terminal(reviewed, final):
    """Only accepted retries and post-end cleanup may append during review."""
    if not isinstance(reviewed, dict) or not isinstance(final, dict):
        return False
    extras = ("retries", "afterEnd")
    fixed = {k: v for k, v in reviewed.items() if k not in extras}
    if fixed != {k: v for k, v in final.items() if k not in extras}:
        return False
    for key in extras:
        old, new = reviewed.get(key), final.get(key)
        if not isinstance(old, list) or not isinstance(new, list) or new[:len(old)] != old:
            return False
        if key == "retries" and any(row["sha256"] != reviewed["end"]["sha256"] for row in new):
            return False
    return True


def end_seen(path, prefix, identity):
    from operation_receipt import END, START, ABANDON, OUTCOMES
    data = path.read_bytes()
    require(path.stat().st_ino == identity and data.startswith(prefix), "backend trace changed")
    seen = False
    for line in data[len(prefix):].splitlines(keepends=True):
        if not line.endswith(b"\n"):
            return False
        row = json.loads(line)
        route = row["path"]
        require(route != START and (route != ABANDON or seen), "mission changed or abandoned")
        if route == END:
            require((row["status"], row["method"], row["mode"], row["authorization"], row["outcome"])
                    == (200, "POST", "LocalSession", "session_known", OUTCOMES[END]),
                    "unaccepted end")
            seen = True
    return seen


class Field:
    """Invoked only once A03 has verified ordinary selection, Ready, landing and deployment."""

    def __init__(self, live, case, review, folder, deadline, data):
        self.live, self.case, self.review = live, case, review
        self.folder, self.deadline, self.data = folder, deadline, data
        self.avatar, self.selected = case["avatar"], case["displayedSlots"]
        self.trace = live.cursor
        self.before = self.trace.prefix
        self.n = 0

    def check(self, reserve=0):
        require(time.monotonic()+reserve < self.deadline, "field timeout")
        self.live.check("field", self.case["mission"], self.avatar, self.selected)
        self.live.audit_controls()
        require(not end_seen(self.trace.path, self.before, self.trace.identity), "mission ended")
        # The local service can append complete heartbeat or stats rows while
        # check() reads the avatar and controls. Validate the new suffix through
        # the same cursor once. A torn record or any terminal event still fails.
        if self.trace.path.stat().st_size != len(self.trace.prefix):
            self.trace.read()
            require(self.trace.path.stat().st_size == len(self.trace.prefix), "pending backend request")
        self.live.inputs.foreground()
        require(time.monotonic()+reserve < self.deadline, "field timeout")

    def snapshot(self):
        self.check()
        view = pose(self.live.controls.call("tactical"), self.avatar, self.selected)
        self.check()
        return view

    def log(self, **row):
        with (self.folder/"field.jsonl").open("a", encoding="utf-8") as f:
            print(json.dumps(dict(utc=utc(), step=self.n, **row), allow_nan=False), file=f, flush=True)

    def capture(self, stage, check):
        self.n += 1
        image = self.folder/f"journey-{self.n:04d}-{stage}.png"
        check()
        self.live.capture(image, menu=False, check=check)
        check()
        return dict(frame=str(image), sha256=hashlib.sha256(image.read_bytes()).hexdigest())

    def ask(self, stage, context, check):
        record = self.capture(stage, check)
        nonce = uuid.uuid4().hex
        packet = dict(nonce=nonce, stage=stage, plan=self.case["plan"], **record,
                      inputAllowed=stage == "field", context=context)
        path = self.folder/(nonce+".json")
        save(path, packet)
        save(self.folder/"pending.json", packet)
        self.log(request=path.name, **record)
        limit = min(self.deadline, time.monotonic()+90)
        answer = self.review(path, limit, check)
        check()
        require(time.monotonic() < limit, "field review timeout")
        require(hashlib.sha256(Path(record["frame"]).read_bytes()).hexdigest() == record["sha256"],
                "reviewed frame changed")
        ordinary.validate_reply(packet, answer)
        require(packet["inputAllowed"] or answer["action"] != "input", "terminal input forbidden")
        self.log(reply=answer)
        return answer

    def run(self):
        from hd2h.objective_recipe import objective_recipe
        mission = self.case["mission"]
        self.data.update(mission=mission, recipe=objective_recipe(mission),
                         deployment=self.case.get("deployment"), stage="field")
        save(self.folder/"journey.json", self.data)
        self.before_end_audit()
        while self.n < 400:
            initial = self.snapshot()
            deployed = self.data["deployment"]
            actor = actor_observation(deployed, self.live.nearby()) if deployed and deployed["item"] in (
                10, 27, 88, 91, 23, 73, 115, 121) else None
            context = dict(pose=initial, actor=actor, mission=mission, deployment=self.data["deployment"],
                           mode=self.data["mode"], recipe=self.data["recipe"])
            answer = self.ask("field", context, self.check)
            if answer["action"] == "recapture":
                extra = answer.get("frames", 0)
                require(type(extra) is int and 0 <= extra <= 6, "invalid still count")
                for _ in range(extra):
                    self.log(still=self.capture("series", self.check))
                continue
            if answer["action"] == "accept":
                disposition = answer.get("finish")
                require(disposition in ("observation", "extraction"), "explicit finish required")
                if disposition == "extraction":
                    return self.end()
                self.check()
                self.data.update(stage="observation", observed=answer["observed"])
                return
            action = field_action(answer, initial, self.snapshot())
            final = answer.get("lastStep", False)
            require(type(final) is bool and (not final or action.get("keys") in (["W"], ["E"])),
                    "invalid final boarding step")
            self.log(intent=action, lastStep=final)
            self.live.input(action, self.check)
            if final:
                return self.end()
            self.check()
            self.log(applied=action)

        raise RuntimeError("field review budget exhausted")

    def before_end_audit(self):
        from operation_receipt import ABANDON, END, START
        routes = [row for row in map(json.loads, self.before.splitlines())
                  if row["path"] in (START, END, ABANDON)]
        require(len(routes) == 1 and routes[0]["path"] == START and
                routes[0]["timeUtc"] == self.case["missionStart"]["timeUtc"], "unclean mission history")

    def end(self):
        from operation_lifecycle import assess

        def read_terminal():
            return terminal_report(assess(self.trace.path.parent, include_diagnostics=False), self.case)
        # No input during the whole terminal review. Extraction can remove the initial avatar.
        self.data["stage"] = "awaiting-end"
        save(self.folder/"journey.json", self.data)
        save(self.folder/"pending.json", {"stage": "awaiting-end", "inputAllowed": False})
        until = min(self.deadline, time.monotonic()+240)

        def gate():
            self.live.boundary()
            self.live.audit_controls()
            require(time.monotonic() < until, "terminal timeout")
            self.live.inputs.foreground()

        while True:
            gate()
            if end_seen(self.trace.path, self.before, self.trace.identity):
                break
            time.sleep(.25)

        def terminal():
            gate()
            require(end_seen(self.trace.path, self.before, self.trace.identity), "terminal state changed")

        self.data["stage"] = "debrief"
        self.data["backend"] = read_terminal()
        save(self.folder/"journey.json", self.data)
        while self.n < 420:
            answer = self.ask("debrief", {"backend": self.data["backend"]}, terminal)
            if answer["action"] == "accept":
                require(answer.get("debriefVisible") is True, "debrief unverified")
                updated = read_terminal()
                require(stable_terminal(self.data["backend"], updated), "terminal record changed during review")
                self.data["backend"] = updated
                self.data["observed"] = answer["observed"]
                return
        raise RuntimeError("debrief review budget exhausted")


def run_journey(*, fixture, plan, output, guard, mode, request_focus=False,
                timeout=1800, mark=None, review=ordinary.file_review, record_only=False, visual_only_hmg=False,
                review_ship_return=False):
    """Drive only through the existing private A03 fixture. No diagnostic mode."""
    from idle_desktop import IdleGuard
    require(isinstance(guard, IdleGuard) and guard() is True, "armed desktop idle guard required")
    require(mode in ("clonedivers", "empire") and plan.get("difficulty") in (11, 12),
            "D11/D12 appearance case required")
    require(type(request_focus) is bool, "invalid initial focus policy")
    require(type(record_only) is bool, "invalid recording policy")
    require(type(review_ship_return) is bool and
            (not review_ship_return or not (record_only or visual_only_hmg or mark is not None)),
            "return review requires a separate ordinary journey")
    folder = Path(output).resolve()
    require(not folder.exists(), "use fresh output")
    data = dict(mode=mode, modeSource="operator declaration", plan=plan, startedUtc=utc(), stage="preflight", status="running",
                qualified=False, paymentVerified=False, ordinaryObservation=False,
                reviewShipReturn=review_ship_return)

    complete = False

    @contextmanager
    def adapter(paths, manifest, current_guard):
        nonlocal complete
        data["session"] = {k: manifest[k] for k in ("pid", "created", "session", "run")}
        data["stage"] = "initial-foreground"
        save(folder/"journey.json", data)
        data["activation"] = initial_foreground(paths, manifest, current_guard, request=request_focus)
        data["stage"] = "ordinary"
        save(folder/"journey.json", data)
        with Windows(paths, manifest, current_guard) as live:
            deadline = time.monotonic()+timeout
            yield live
            case = json.loads((folder/"ordinary-case.json").read_bytes())
            require(case.get("observationComplete") and case["session"]["session"] == manifest["session"]
                    and case["mission"]["difficulty"] == plan["difficulty"], "ordinary setup incomplete")
            if record_only:
                require(case.get("route") == "record-only", "recording route mismatch")
                data.update(recordingOnly=True, mission=case["mission"])
                if case.get("visualOnly"):
                    require(visual_only_hmg and case["visualOnly"]["item"] == plan["item"] == 32
                            and "deployment" not in case, "invalid visual-only evidence")
                    data.update(stage="visual-only", visualOnly=case["visualOnly"])
                else:
                    require(case.get("deployment", {}).get("item") == plan["item"], "missing recorded deployment")
                    data.update(stage="observation", deployment=case["deployment"])
            else:
                field = Field(live, case, review, folder, deadline, data)
                field.run()
                if review_ship_return:
                    from ordinary_return import review_after_end
                    require(data["stage"] == "debrief", "expected a reviewed debrief before return")
                    data["shipReturn"] = review_after_end(field)
            live.audit_controls()
            live.inputs.foreground()
        complete = True

    try:
        result = ordinary._run(fixture, plan, folder, guard, review, timeout, adapter, harness_root(), mark,
                               mode=mode, record_only=record_only, visual_only_hmg=visual_only_hmg)
        if complete and data["stage"] == "visual-only":
            require(result.get("status") == "visual-only" and result.get("qualified") is False,
                    "missing visual-only disclaimer")
            data.update(status="visual-only")
            return data
        require(complete and data["stage"] in ("observation", "debrief") and result.get("qualified") is True,
                "incomplete field review")
        data.update(status="observed", ordinaryObservation=True)
        return data
    except BaseException as exc:
        data.update(status="failed", error=f"{type(exc).__name__}: {exc}")
        raise
    finally:
        if "session" in data:
            data.update(finishedUtc=utc(), restoration=getattr(fixture, "restoration", None))
            save(folder/"journey.json", data)
