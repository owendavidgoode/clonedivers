"""Build the r72 US Armory bank without shipping any retired debug suffixes."""
from __future__ import annotations

from pathlib import Path
import importlib
import re
import struct

import r70_assets as A
from r70_assets import P, V, require
from r70_roster import protected

BANK = (0x7C7587B563F10985, P.TEXT)
parse_strings = importlib.import_module("rc-voice-labels").parse_strings

# Most body and helmet pairs share three keys. IX-VOIDWALKER has only an uppercase and a description.
CHANGES = {
    "fd456de0": ("501st Imperial Clone Trooper (Phase II)",
                 "The clones of Vader's Fist kept the blue markings of the 501st on their Phase II armor."),
    "01c2a674": ("Purge Clone Trooper",
                 "Black Phase II clone armor with the crimson markings of the Inquisitorius."),
    "f8fadb6c": ("Purge Clone Trooper (Airborne)",
                 "A compact drop pack and a monocular sight distinguish the airborne variant of the Purge clone's armor."),
    "6478678e": ("Imperial TIE Pilot Helmet",
                 "A sealed TIE pilot helmet with a black ribbed neck guard."),
    "7fa97f66": (None, "White riot armor with a yellow chest stripe and a matching stripe across the helmet."),
    "55fd699b": ("Imperial Biker Scout",
                 "A wide visor, white armor and a black flightsuit for speeder patrols. "
                 "Twin pouches sit over a quilted cummerbund."),
    "16e1b9d3": ("Imperial Biker Scout",
                 "Biker Scout reconnaissance armor and amber-visored flight helmet for Imperial patrol teams."),
    "d2c578e1": ("KX-Series Security Droid",
                 "An Imperial KX-series security droid chassis with reinforced joints and forward photoreceptors."),
    "fde8f657": ("Imperial Shadow Guard",
                 "Black-armored robes and dark-visored ceremonial helm of the Emperor's elite Shadow Guard."),
    "677bee02": (None, "A white Imperial Security Bureau cuirass with a rank plaque and a black field helmet."),
    "5f075dc5": (None, "A high collar and a waxed rain cape protect a Mimban sapper on long marches."),
}

# Accept these five superseded strings, with or without their original suffix.
PREVIOUS_OVERRIDES = {
    0xaac8a758: "Amber optics and a vented Scout respirator for Imperial drop teams.",
    0x5e5c841d: "An Imperial security chassis with reinforced joints and a pair of forward-facing photoreceptors.",
    0x6e80edd5: "KX-SERIES SECURITY DROID",
    0xeca42a1f: "KX-Series Security Droid",
    0x90041851: "A high collar and a waxed rain cape protect a sapper's armor on long marches.",
}
SUFFIX = re.compile(rb" (?:\(Replaces [^\0\r\n]+\)|\[Vanilla: [^\0\r\n]+\])(?=\0)")


def clean_pool(source: bytes, fields: dict[int, int]) -> bytes:
    """Clear suffixes in place, including superseded pool strings with no remaining pointer."""
    start = max(fields.values()) + 4
    require(min(A.u(source, at) for at in fields.values()) >= start, "Overlapping TEXT pool")
    return source[:start] + SUFFIX.sub(lambda m: bytes(len(m[0])), source[start:])


def empire_headers(overrides: Path) -> str:
    """Read Empire runtime localization headers without scanning kSwClonesCuratedOverrides."""
    chunks = []
    for path in sorted(overrides.glob("*.h")):
        text = path.read_text("utf-8")
        if "kSwClonesCuratedOverrides" in text:
            text = text.split("kSwClonesCuratedOverrides", 1)[0]
        chunks.append(text)
    return "\n".join(chunks)


def updates(pack: A.Archive, kits: dict, overrides: Path | None = None) -> dict:
    ref = pack[BANK]
    require(ref.path.name.endswith(".patch_1063"), "Check effective TEXT owner")
    source = V.cpu(ref)
    bank = parse_strings(source)[0]
    headers = empire_headers(overrides or (A.TOOLS.parent / "forge-mods/starwars-localization/src"))
    frozen = protected(kits)
    pairs = []
    entries = {}
    for kit, (name, description) in CHANGES.items():
        row = kits[kit]
        field_ids = [("description_key", description)]
        standalone = kit == "6478678e"
        if name:
            field_ids.append(("name_upper", name.upper()))
            if standalone:
                require(row["name_cased"] not in bank and row["kind"] == 1, "New IX name key")
            else:
                field_ids.append(("name_cased", name))
        ids = sorted(k for k, r in kits.items() if r["name_upper"] == row["name_upper"])
        require(len(ids) == (1 if standalone else 2) and not frozen.intersection(ids), "Unexpected name sharing")
        changed = {}
        for field, text in field_ids:
            key = row[field]
            users = sorted(k for k, r in kits.items() if r[field] == key)
            require(users == ids and key in bank, f"Unexpected TEXT field {field}")
            hexkey = f"0x{key:08x}"
            require(hexkey not in entries, "Duplicate localization key")
            entries[hexkey] = dict(id=key, old=bank[key], new=text, kitIds=ids, field=field)
            for match in re.finditer(rf"0x{key:08x}(?:u|ul|ull)?\b", headers, re.I):
                literal = re.match(r'\s*,\s*"([^"]*)"\s*}', headers[match.end():])
                current, previous = {text}, set()
                if key in PREVIOUS_OVERRIDES:
                    previous.add(PREVIOUS_OVERRIDES[key])
                # Permit the exact pre-merge description, never an unrelated kit or a changed title.
                if field == "description_key":
                    replaced = "CPG-48 Sapper" if kit == "5f075dc5" else row["name"]
                    current.add(f"{text} (Replaces {replaced})")
                    if key in PREVIOUS_OVERRIDES:
                        previous.add(f"{PREVIOUS_OVERRIDES[key]} (Replaces {row['name']})")
                require(literal and literal[1] in current | previous, f"Unexpected runtime text override {hexkey}")
                if literal[1] in previous:
                    entries[hexkey]["runtimeOverride"] = literal[1]
            changed[field] = hexkey
        pairs.append(dict(baseKit=row["name"], armor=next((k for k in ids if kits[k]["kind"] == 0), None),
                          helmet=next(k for k in ids if kits[k]["kind"] == 1),
                          display=name or row["display"] or row["title"], keys=changed))
    require(len(bank) == 3246 and len(entries) == 26, "Unexpected US bank or Armory key count")
    return dict(target="EmpireDivers 2026.12.20-r72", language="US", sourcePatch=ref.path.name,
                patch=V.BUNDLE + "1075", resource="%016x.%016x" % BANK, sourceMainSha256=P.sha(source),
                instruction="Patch 1075 supplies these labels in all profiles. Reconcile any listed "
                            "runtimeOverride in the curated US header.", pairs=pairs, updates=entries)


def verify_bank(source: bytes, edited: bytes, report: dict) -> dict:
    """Check every key, every original byte and all appended string boundaries."""
    before, fields = parse_strings(source)
    after, offsets = parse_strings(edited)
    rows = report["updates"]
    expected = {r["id"]: r["new"] for r in rows.values()}
    require(len(before) == 3246 and len(rows) == len(expected) == 26 and expected.keys() <= before.keys()
            and P.sha(source) == report["sourceMainSha256"]
            and all(before[r["id"]] == r["old"] for r in rows.values()), "Wrong US TEXT source")
    cleaned = clean_pool(source, fields)
    clean_strings = parse_strings(cleaned)[0]
    require(fields == offsets and after == clean_strings | expected, "Armory TEXT mismatch")
    require(b"(Replaces" not in edited and b"[Vanilla:" not in edited, "Debug suffix in US TEXT")
    original = bytearray(edited[:len(source)])
    end = len(source)
    changed = 0
    for key, value in expected.items():
        if clean_strings[key] == value:
            continue
        at = fields[key]
        require(A.u(edited, at) == end, "Unexpected TEXT string pointer")
        end += len(value.encode("utf-8")) + 1
        original[at:at + 4] = source[at:at + 4]
        changed += 1
    require(original == cleaned and end == len(edited), "Unrelated TEXT bytes changed")
    modified = sum(value != after[key] for key, value in before.items())
    return dict(strings=len(after), matched=len(expected), changed=changed, modified=modified,
                stripped=sum(value != clean_strings[key] for key, value in before.items()),
                preserved=len(before) - modified, sha256=P.sha(edited))


def resource(pack: A.Archive, report: dict) -> P.Generated:
    source, stream, gpu = pack[BANK].parts()
    require(not stream and not gpu, "External TEXT payload")
    _, fields = parse_strings(source)
    edited = bytearray(clean_pool(source, fields))
    before = parse_strings(bytes(edited))[0]
    for row in report["updates"].values():
        key, value = row["id"], row["new"]
        if before[key] != value:
            struct.pack_into("<I", edited, fields[key], len(edited))
            edited.extend(value.encode("utf-8") + b"\0")
    data = bytes(edited)
    verify_bank(source, data, report)
    return P.Generated((data, b"", b""))
