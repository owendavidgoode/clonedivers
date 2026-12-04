"""Map a parsed FX-12 bank's events to decoded media without changing bank bytes."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import xml.etree.ElementTree as ET


def fields(node: ET.Element, name: str) -> list[str]:
    return [f.attrib["value"] for f in node.iter("field") if f.get("name") == name]


def first(node: ET.Element, name: str) -> int:
    values = fields(node, name)
    return int(values[0]) if values else 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("xml", type=Path)
    parser.add_argument("decoded", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    root = ET.parse(args.xml).getroot()
    parents = {child: parent for parent in root.iter() for child in parent}
    nodes = {
        int(identity.attrib["value"]): node
        for node in root.iter("object")
        if node.get("name", "").startswith("CAk")
        and (identity := node.find("./field[@name='ulID']")) is not None
    }
    decoded = {row["id"]: row for row in json.loads(args.decoded.read_text())["results"]}
    forward_names = {"idExt", "ulActionID", "ulChildID", "ulPlayID", "NodeID", "ulNodeID", "ulAssociatedChildID"}
    graph = {
        identity: sorted({int(f.attrib["value"]) for f in node.iter("field")
                          if f.get("name") in forward_names and int(f.attrib["value"]) in nodes})
                  if node.get("name") not in {"CAkActionStop", "CAkActionSetGameParameter"} else []
        for identity, node in nodes.items()
    }
    node_reports: dict[int, dict] = {}
    for identity, node in nodes.items():
        properties = []
        for prop in node.iter("object"):
            key, value = prop.find("./field[@name='pID']"), prop.find("./field[@name='pValue']")
            if key is not None and value is not None:
                ancestors = []
                ancestor = prop
                while ancestor in parents:
                    ancestors.append(ancestor)
                    ancestor = parents[ancestor]
                state = next((n for n in ancestors if n.get("name") == "AkState"), None)
                group = next((n for n in ancestors if n.get("name") == "AkStateGroupChunk"), None)
                properties.append({"property": key.get("valuefmt"), "value": value.get("value"),
                                   "scope": "state" if state is not None else "initial",
                                   "stateGroup": first(group, "ulStateGroupID") if group is not None else None,
                                   "state": first(state, "ulStateID") if state is not None else None})
        rtpcs = []
        for curve in node.iter("object"):
            if curve.get("name") == "RTPC":
                parameter = curve.find("./field[@name='ParamID']")
                rtpcs.append({"rtpc": first(curve, "RTPCID"), "parameter": parameter.get("valuefmt") if parameter is not None else None,
                              "from": fields(curve, "From"), "to": fields(curve, "To")})
        node_reports[identity] = {
            "type": node.get("name"), "children": graph[identity],
            "parent": first(node, "DirectParentID"), "bus": first(node, "OverrideBusId"),
            "source": first(node, "sourceID"), "plugin": first(node, "ulPluginID"),
            "actionType": fields(node, "ulActionType"), "properties": properties, "rtpcs": rtpcs,
            "actionTarget": first(node, "idExt"),
            "switchGroup": first(node, "ulGroupID"), "defaultSwitch": first(node, "ulDefaultSwitch"),
            "switchBranches": [{"switch": first(branch, "ulSwitchID"), "nodes": fields(branch, "NodeID")}
                               for branch in node.iter("object") if branch.get("name") == "CAkSwitchPackage"],
        }
    events = []
    for identity, node in nodes.items():
        if node.get("name") != "CAkEvent":
            continue
        seen: set[int] = set()
        pending = [identity]
        while pending:
            current = pending.pop()
            if current in seen:
                continue
            seen.add(current)
            pending.extend(graph[current])
        sources = sorted({first(nodes[n], "sourceID") for n in seen if first(nodes[n], "sourceID")})
        events.append({
            "event": identity, "actionIDs": fields(node, "ulActionID"), "reachableNodes": sorted(seen),
            "media": [{"id": source, "seconds": decoded[source]["seconds"], "rms": decoded[source]["rms"],
                       "wav": str(args.decoded.parent / f"{source}.wav")} for source in sources if source in decoded],
            "nonEmbeddedSources": [source for source in sources if source not in decoded],
        })
    args.output.write_text(json.dumps({"parserXml": str(args.xml), "events": events, "nodes": node_reports}, indent=2) + "\n")
    print(json.dumps({"objects": len(nodes), "events": len(events), "emptyEvents": [e["event"] for e in events if not e["actionIDs"]]}))
    for event in events:
        print(f"event={event['event']} media={len(event['media'])} ids=" + ",".join(str(m["id"]) for m in event["media"]))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
