"""Recheck archived ordinary journey evidence. Does not load Windows, accounts or the game."""
from collections import Counter
import argparse
import hashlib
import json
from pathlib import Path
import re

from ordinary_actions import BUILD, ITEMS, REVISION, TREE, CONTROLS, require, validate_reply
from ordinary_journey import stable_terminal, terminal_report


def read(folder):
    folder = Path(folder).resolve(strict=True)

    def file(name):
        require(name and Path(name).name == name, "expected local artifact")
        p = folder / name
        require(p.resolve(strict=True) == p, "external evidence link")
        return p.read_bytes()

    case = json.loads(file("ordinary-case.json"))
    journey = json.loads(file("journey.json"))
    require(case.get("status") == journey.get("status") == "observed" and
            case.get("qualified") is True and journey.get("ordinaryObservation") is True and
            journey.get("stage") in ("observation", "debrief"), "not a completed ordinary observation")
    require(case["harness"] == dict(head=REVISION, treeSha256=TREE, controls=CONTROLS), "unknown harness")
    require(case["plan"] == journey["plan"] and case["mission"] == journey["mission"] and
            case["mission"]["difficulty"] == case["plan"]["difficulty"] in (11, 12) and
            journey["mode"] in ("clonedivers", "empire"), "mission mismatch")
    require(all(case["session"][k] == journey["session"][k] for k in ("pid", "created", "session", "run")),
            "case and route disagree")
    restore = journey["restoration"]
    require(restore == case["restoration"] and all(restore.get(k) is True for k in
            ("sessionClean", "profilesRestored", "settingsRestored")) and
            restore.get("guardAssistedQuit") is False, "missing clean restoration")
    stages, stills, nonces = [], 0, set()
    inputs = Counter()
    accepted = {}
    reviewed_terminal = None
    for log in ("events.jsonl", "field.jsonl"):
        pending = None
        for line in file(log).splitlines():
            row = json.loads(line)
            if "still" in row:
                record = row["still"]
                image = file(Path(record["frame"]).name)
                require(hashlib.sha256(image).hexdigest() == record["sha256"], "changed still")
                stills += 1
            if "request" in row:
                require(pending is None and re.fullmatch(r"[0-9a-f]{32}\.json", row["request"]),
                        "overlapping reviews")
                pending = json.loads(file(row["request"]))
                nonce = pending["nonce"]
                require(nonce not in nonces and row["request"] == nonce+".json", "stale review")
                nonces.add(nonce)
                frame = Path(pending["frame"]).name
                require(frame == Path(row["frame"]).name and pending["sha256"] == row["sha256"] ==
                        hashlib.sha256(file(frame)).hexdigest(), "changed review image")
                require(pending["plan"] == case["plan"], "unrelated plan")
            reply = row.get("reply") if log == "field.jsonl" else row.get("answer")
            if reply is None:
                continue
            require(pending is not None, "unpaired reply")
            validate_reply(pending, reply)
            stage = pending["stage"]
            if reply["action"] == "accept":
                stages.append(stage)
                accepted[stage] = reply
                if stage == "debrief":
                    reviewed_terminal = pending["context"]["backend"]
            if reply["action"] == "input":
                require(pending["inputAllowed"] and stage != "debrief", "unexpected input")
                inputs[stage] += 1
            pending = None
        require(pending is None, "unreviewed request")
    require(stages[:5] == ["ship", "carousel", "drop-zone", "loadout", "landed"] and
            inputs["carousel"] and inputs["loadout"] and accepted["carousel"].get("ordinary") is True and
            accepted["carousel"]["difficulty"] == case["plan"]["difficulty"] and
            accepted["loadout"]["slots"] == case["displayedSlots"], "ordinary carousel evidence missing")
    deployment = case.get("deployment")
    item = case["plan"].get("item")
    if item is not None:
        require(deployment and deployment == journey.get("deployment") and deployment["item"] == item and
                deployment["resource"] == ITEMS[item][1] and
                accepted["deployed"]["entity"] == deployment["entity"], "deployment evidence mismatch")
    else:
        require("objective" in stages and accepted["objective"].get("objectiveVisible"), "objective not reviewed")
    terminal = None
    if journey["stage"] == "debrief":
        require(stages[-1] == "debrief" and accepted["debrief"]["debriefVisible"] is True,
                "no debrief review")
        m = terminal_report({"missions": [journey["backend"]]}, case)
        require(stable_terminal(reviewed_terminal, m), "debrief differs from reviewed result")
        terminal = dict(missionSuccess=m["missionSuccess"], extracted=m["extracted"],
                        sameRoster=m["sameRoster"], extractionOfStarters=m["extractionOfStarters"],
                        objectives=m["objectives"], retries=len(m["retries"]))
    else:
        require(stages[-1] == "field" and accepted["field"]["finish"] == "observation",
                "missing field review")
    from ordinary_return import verify_archive
    returned = verify_archive(folder, file, journey, nonces)
    if returned:
        inputs["confirm-return-to-ship"] += 1
    return dict(build=BUILD, session=case["session"]["session"], declaredMode=journey["mode"],
                shipReturnObserved=returned,
                difficulty=case["mission"]["difficulty"], mission=case["mission"],
                deployment=deployment, reviewedFrames=len(nonces), otherStills=stills,
                reviewedInputs=dict(inputs), terminal=terminal, qualified=False, paymentVerified=False)


def coverage(folders):
    records = [read(folder) for folder in folders]
    require(len(set(r["session"] for r in records)) == len(records), "duplicate session")
    matrix = {}
    for mode in ("clonedivers", "empire"):
        for difficulty in (11, 12):
            runs = [r for r in records if (r["declaredMode"], r["difficulty"]) == (mode, difficulty)]
            ended = [r["terminal"] for r in runs if r["terminal"]]
            matrix[f"{mode}-d{difficulty}"] = dict(ordinaryObservations=len(runs), reviewedEnds=len(ended),
                reportedSuccessfulWithExtraction=sum(m["missionSuccess"] is True and m["extracted"] > 0 for m in ended),
                successfulWithStarterExtraction=sum(m["missionSuccess"] is True and m["sameRoster"] is True
                    and m["extractionOfStarters"] > 0 for m in ended))
    return dict(scope="archived review chain only", qualified=False, matrix=matrix, observations=records)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("folders", type=Path, nargs="+")
    print(json.dumps(coverage(cli.parse_args().folders), indent=2))
