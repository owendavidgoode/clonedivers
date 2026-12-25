"""Reconcile ONE offline HellForge backend capture, without reading a profile."""
import argparse
import hashlib
import json
import re
from datetime import datetime, timezone
from pathlib import Path
from uuid import UUID

CREATE = "/Operation/Create"
START = "/Operation/Mission/Start"
CAP = "/Operation/Mission/SetMaxRewards"
END = "/Operation/Mission/end"
ABANDON = "/Operation/Abandon"
OUTCOMES = {CREATE: "operation_created", START: "mission_started",
            CAP: "acknowledged", END: "mission_ended", ABANDON: "acknowledged"}


class MissionEnded(RuntimeError):
    """A trace boundary. The operation receipt must still prove the result."""

    def __init__(self, cursor):
        super().__init__('mission ended before observation finished')
        self.cursor = cursor


def require(condition, message):
    if not condition:
        raise ValueError(message)


def number(obj, key):
    value = obj.get(key)
    require(type(value) is int, "invalid " + key)
    return value


def identity(obj):
    value = obj.get("missionId")
    require(isinstance(value, str) and str(UUID(value)) == value, "invalid missionId")
    return value


def events(backend):
    # LocalBackend.Requests writes HHmmssfff UTC before handling the request.
    # requests.jsonl records completion and supplies the date. Do not sort filenames
    # across midnight or assume the nth start belongs to the nth completion.
    files = {}
    for path in backend.joinpath("mission-bodies").glob("*-Operation*.json"):
        match = re.fullmatch(r"(\d{9})-(Operation_.*).json", path.name)
        if match and (route := "/" + match[2].replace("_", "/")) in OUTCOMES:
            t = datetime.strptime(match[1], "%H%M%S%f")
            files[path] = (route, ((t.hour * 60 + t.minute) * 60 + t.second) * 1000 + t.microsecond // 1000)
    previous = None
    for line in backend.joinpath("requests.jsonl").read_text(encoding="utf-8-sig").splitlines():
        row = json.loads(line)
        route = row["path"]
        if route not in OUTCOMES:
            continue
        require((row["method"], row["status"], row["outcome"], row["mode"], row["authorization"]) ==
                ("POST", 200, OUTCOMES[route], "LocalSession", "session_known"), "unaccepted " + route)
        t = datetime.fromisoformat(row["timeUtc"].replace("Z", "+00:00"))
        require(t.utcoffset() == timezone.utc.utcoffset(t) and (previous is None or t >= previous),
                "non-UTC or unordered operation trace")
        previous = t
        ms = ((t.hour * 60 + t.minute) * 60 + t.second) * 1000 + t.microsecond // 1000
        matches = [p for p, (kind, stamp) in files.items()
                   if kind == route and (ms - stamp) % 86400000 <= 5000]
        require(len(matches) == 1, "missing or ambiguous body for " + route)
        path = matches[0]
        del files[path]
        raw = path.read_bytes()
        yield route, json.loads(raw), dict(route=route, timeUtc=row["timeUtc"], file=path.name,
                                           sha256=hashlib.sha256(raw).hexdigest())
    require(not files, "orphan operation bodies")


def projection(level, won, objectives):
    # MissionService.Rewards at 2436b974. D12 currently saturates at D11.
    i = min(level, 11)
    xp = (0, 150, 200, 300, 400, 500, 650, 800, 1000, 1200, 1500, 2250)[i]
    medals = (0, 2, 2, 3, 4, 5, 6, 7, 8, 9, 10, 15)[i]
    return dict(experience=(xp if won else xp // 2) + 50 * min(20, sum(x["succeeded"] for x in objectives)),
                medals=medals if won else 0, requisition=200 * i if won else 0)


def receipt(backend, *, through_start=None):
    operations, missions, ends = {}, [], {}
    active = None
    for route, body, event in events(Path(backend)):
        if route == CREATE:
            for operation in body["operations"]:
                op = number(operation, "id")
                require(active is None or active["operationId"] != op, "replaced live operation")
                indexes = [number(m, "index") for m in operation["missions"]]
                require(len(indexes) == len(set(indexes)), "duplicate mission index")
                operations[op] = (number(operation, "planetIndex"), number(operation, "difficulty"), indexes, event)
        elif route == ABANDON:
            for op in body["operationIds"]:
                require(type(op) is int, "invalid abandoned operation")
                operations.pop(op, None)
                if active and op == active["operationId"]:
                    active.update(state="abandoned", abandon=event)
                    active = None
                else:
                    for mission in reversed(missions):
                        if mission["operationId"] == op and mission["state"] == "ended":
                            mission["afterEnd"].append(event)
                            break
        elif route == START:
            require(active is None, "new start without previous result or abandon")
            op = number(body, "operationId")
            require(op in operations, "start missing operation")
            planet, level, indexes, create = operations[op]
            index = number(body, "missionIndex")
            require(planet == number(body, "planetIndex") and index in indexes and 1 <= level <= 12,
                    "start differs from operation")
            for field in ("difficulty", "difficultyType"):
                if field in body:
                    require(number(body, field) == level, "start difficulty differs from operation")
            active = dict(operationId=op, missionIndex=index, planetIndex=planet,
                          territoryIndex=number(body, "territoryIndex"), difficulty=level,
                          create=create, start=event, state="started", afterEnd=[], retries=[])
            missions.append(active)
            if through_start is not None and event["timeUtc"] == through_start:
                # Live Ready can race the next body's write before its request
                # is logged. Only the final reconciliation reads the whole trace.
                break
        elif route == CAP:
            mid = identity(body)
            require(active and mid not in ends and active.get("missionId", mid) == mid, "unexpected cap identity")
            active.update(missionId=mid, cap=event, maxRewards=number(body, "maxRewards"))
        elif route == END:
            mid = identity(body)
            if mid in ends:
                prior = ends[mid]
                require(prior["end"]["sha256"] == event["sha256"], "changed retry")
                prior["retries"].append(event)
                continue
            require(active and active.get("missionId") == mid, "end without matching start and reward cap")
            for field in ("operationId", "missionIndex", "planetIndex", "territoryIndex", "difficultyType"):
                require(number(body, field) == active["difficulty" if field == "difficultyType" else field],
                        "end mismatch " + field)
            won = body["missionSuccess"]
            require(type(won) is bool and isinstance(body["objectives"], list), "invalid mission result")
            objectives = []
            for site in body["objectives"]:
                require(type(site["succeeded"]) is bool, "invalid objective")
                objectives.append(dict(id=number(site, "id"), succeeded=site["succeeded"]))
            players = body["participants"]
            require(isinstance(players, list) and players and all(type(p["extracted"]) is bool for p in players),
                    "invalid extraction")
            active.update(state="ended", end=event, missionSuccess=won, participants=len(players),
                          extracted=sum(p["extracted"] for p in players), objectives=objectives,
                          projectedBaseOnly=projection(active["difficulty"], won, objectives))
            ends[mid] = active
            active = None
    require(missions, "no mission started")
    if through_start is not None:
        require(missions[-1]["start"]["timeUtc"] == through_start, "accepted start not found")
    return dict(schema=1, scope="backend-capture-only", missions=missions, paymentVerified=False,
                uiVerified=False, restartVerified=False, qualified=False)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("backend", type=Path, help="archived hellforge-session/backend directory")
    args = parser.parse_args()
    try:
        print(json.dumps(receipt(args.backend), indent=2))
    except (ValueError, OSError, KeyError, TypeError, AttributeError) as exc:
        parser.error(f"incomplete operation capture ({exc})")


if __name__ == "__main__":
    main()
