"""Review a single, opt-in solo return to ship after an ordinary debrief."""

from __future__ import annotations

import hashlib
import json
from pathlib import Path
import time
import uuid

from idle_desktop import IdleGuard
from operation_lifecycle import assess
from ordinary_actions import require, save, validate_reply
from ordinary_journey import end_seen, stable_terminal, terminal_report

LABEL = "RETURN TO SHIP"
SESSION = ("pid", "created", "session", "run", "hellforge_run")
MENU = (3, 13, 0)
SHIP = (3, 0, 0)
SIZE = (1280, 720)


def classify(view):
    observed = tuple(view.get(k) for k in ("state", "menu", "popup"))
    require(all(type(v) is int for v in observed), "unknown transition state")
    return observed


def decision(packet, answer):
    validate_reply(packet, answer)
    require(
        set(answer)
        == {
            "nonce",
            "sha256",
            "action",
            "observed",
            "button",
            "center",
            "alone",
            "debriefVisible",
            "highlighted",
            "returnToShip",
        },
        "unexpected debrief answer",
    )
    require(
        answer["action"] == "accept"
        and answer["button"] == LABEL
        and all(answer[k] is True for k in ("alone", "debriefVisible", "highlighted", "returnToShip")),
        "explicit solo return confirmation missing",
    )
    point = answer["center"]
    require(
        type(point) is list
        and len(point) == 2
        and all(type(v) is int for v in point)
        and 135 <= point[0] <= 220
        and 629 <= point[1] <= 639,
        "outside reviewed label center",
    )
    return point.copy()


def solo_context(data):
    backend = data["backend"]
    require(
        backend.get("sameRoster") is True
        and type(backend.get("participants")) is int
        and backend["participants"] == 1
        and backend.get("joined") == backend.get("absent") == 0,
        "solo roster required throughout the recorded start and end",
    )
    return dict(
        button=LABEL,
        menu=13,
        soloOnly=True,
        oneClick=True,
        session={k: data["session"][k] for k in SESSION[:4]},
        missionId=backend["missionId"],
        endSha256=backend["end"]["sha256"],
    )


def fingerprint(frame):
    require(
        frame.is_file() and not frame.is_symlink() and frame.stat().st_size <= 16 * 1024 * 1024,
        "untrusted image",
    )
    buf = frame.read_bytes()
    require(
        buf[:16] == b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR"
        and tuple(int.from_bytes(buf[i : i + 4], "big") for i in (16, 20)) == SIZE,
        "wrong PNG dimensions",
    )
    return hashlib.sha256(buf).hexdigest()


def review_after_end(field, *, clock=time.monotonic, pause=time.sleep):
    """The ordinary field must already have accepted the matching end and reviewed its debrief."""
    data, case, live, trace = field.data, field.case, field.live, field.trace
    require(
        data.get("stage") == "debrief"
        and data.get("observed")
        and data.get("backend", {}).get("state") == "ended"
        and data.get("qualified") is False
        and data.get("mode") in ("empire", "clonedivers"),
        "reviewed ordinary end required",
    )
    require(
        case.get("observationComplete") is True
        and not case.get("visualOnly")
        and case.get("route") is None
        and case.get("mission", {}).get("difficulty") in (11, 12)
        and case.get("plan") == data.get("plan")
        and not live.manifest.get("lab_keyboard_mouse"),
        "ordinary D11/D12 review required",
    )
    require(isinstance(live.guard, IdleGuard) and live.guard() is True, "armed idle monitor required")
    context = solo_context(data)
    original = tuple(case["session"][k] for k in SESSION)
    require(all(original) and Path(case["trace"]) == trace.path and live.cursor is trace, "wrong trace")
    cutoff = min(field.deadline, clock() + 60)
    folder = field.folder
    result = dict(
        status="pending",
        qualified=False,
        ordinaryAccepted=False,
        dispatchAttempted=False,
        uiReturnObserved=False,
        rewardVerified=False,
    )
    # Consume the one attempt even on failure. Never reuse the frame or the operator response.
    with (folder / "return-once.lock").open("x", encoding="ascii", newline="\n") as lock:
        lock.write("operator review only\n")

    def gate(reserve=0, *, after=False):
        require(live.guard() is True and clock() + reserve < cutoff, "idle interrupt or deadline")
        require(
            tuple(live.manifest[k] for k in SESSION) == original
            and tuple(case["session"][k] for k in SESSION) == original
            and tuple(data["session"][k] for k in SESSION[:4]) == original[:4],
            "session identity changed",
        )
        reads = live.boundary()
        live.audit_controls()
        live.inputs.foreground()
        require(live.client_size() == SIZE, "client dimensions changed")
        require(reads.get("privacy") == 2 and reads.get("state") == 3, "wrong private ship state")
        state = classify(live.driver.view())
        require(state == MENU or (after and state == SHIP), "unexpected menu or popup")
        require(
            live.cursor is trace and end_seen(trace.path, field.before, trace.identity),
            "backend end no longer current",
        )
        require(live.guard() is True and clock() + reserve < cutoff, "idle interrupt or deadline")
        live.inputs.foreground()
        return state

    def verify_terminal():
        updated = terminal_report(assess(trace.path.parent, include_diagnostics=False), case)
        require(stable_terminal(data["backend"], updated), "debrief terminal changed")
        data["backend"] = updated

    def wait_stable(*, after):
        begin = None
        while True:
            if gate(after=after) == (SHIP if after else MENU):
                if begin is None:
                    begin = clock()
                if clock() - begin >= 0.5:
                    return
            else:
                begin = None
            pause(0.15)

    try:
        gate()
        verify_terminal()
        wait_stable(after=False)
        frame = folder / "return-visible.png"
        require(not frame.exists() and not frame.is_symlink(), "existing frame")
        live.capture(frame, menu=False, check=gate)
        gate()
        require(tuple(live.size) == SIZE, "unknown client geometry")
        cutoff = min(cutoff, clock() + 35)
        nonce = uuid.uuid4().hex
        packet = dict(
            stage="confirm-return-to-ship",
            inputAllowed=False,
            nonce=nonce,
            frame=str(frame),
            sha256=fingerprint(frame),
            plan=case["plan"],
            context=context,
        )
        request = folder / (nonce + ".json")
        require(not request.exists(), "request collision")
        save(request, packet)
        save(folder / "pending.json", packet)
        result.update(request=request.name, frame=frame.name, sha256=packet["sha256"])
        answer = field.review(request, cutoff, gate)
        gate()
        point = decision(packet, answer)
        submitted = request.with_suffix(".reply.json")
        require(
            submitted.resolve(strict=True) == submitted and json.loads(submitted.read_bytes()) == answer,
            "no matching submitted reply",
        )
        verify_terminal()
        require(tuple(live.size) == SIZE and fingerprint(frame) == packet["sha256"], "reviewed frame changed")
        result.update(dispatchAttempted=True, answer=answer)
        save(folder / "return-observation.json", result)

        def before_send(reserve=0):
            gate(reserve)
            verify_terminal()
            gate(reserve)

        before_send(0.6)
        live.input({"click": point}, before_send)
        cutoff = min(field.deadline, clock() + 12)
        wait_stable(after=True)
        verify_terminal()
        require(gate(after=True) == SHIP, "ship not stable")
        result.update(status="observed", uiReturnObserved=True)
        return result
    except BaseException as exc:
        result.update(status="failed", reason=f"{type(exc).__name__}: {exc}")
        raise
    finally:
        save(folder / "pending.json", dict(closed=True, status=result["status"]))
        save(folder / "return-observation.json", result)


def verify_archive(folder, file, journey, nonces):
    """Read only local evidence and reject unpaired attempts, frames or replies."""
    import re

    lock = folder / "return-once.lock"
    result = journey.get("shipReturn")
    requested = journey.get("reviewShipReturn", False)
    require(type(requested) is bool, "invalid archived return policy")
    if not requested:
        require(
            "shipReturn" not in journey
            and not lock.exists()
            and not (folder / "return-observation.json").exists(),
            "unrequested return evidence",
        )
        return False
    require(
        journey["stage"] == "debrief"
        and isinstance(result, dict)
        and file(lock.name) == b"operator review only\n"
        and result == json.loads(file("return-observation.json")),
        "missing one-shot return review",
    )
    require(
        result.get("status") == "observed"
        and result.get("uiReturnObserved") is True
        and result.get("dispatchAttempted") is True
        and result.get("qualified") is False
        and result.get("rewardVerified") is False
        and result.get("ordinaryAccepted") is False,
        "unverified return or unsupported qualification",
    )
    name = result["request"]
    require(re.fullmatch(r"[0-9a-f]{32}\.json", name), "invalid return request")
    packet = json.loads(file(name))
    nonce = packet["nonce"]
    require(
        nonce not in nonces
        and name == nonce + ".json"
        and packet["stage"] == "confirm-return-to-ship"
        and packet["inputAllowed"] is False
        and packet["plan"] == journey["plan"]
        and packet["context"] == solo_context(journey),
        "wrong return request",
    )
    frame = result["frame"]
    require(
        frame == "return-visible.png"
        and frame == Path(packet["frame"]).name
        and packet["sha256"] == result["sha256"] == fingerprint(folder / frame),
        "return image changed",
    )
    require(json.loads(file(nonce + ".reply.json")) == result["answer"], "return reply changed")
    decision(packet, result["answer"])
    nonces.add(nonce)
    return True
