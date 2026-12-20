"""String-key handoff for the owner of Empire's shared US TEXT bank."""
from __future__ import annotations

import importlib
import re

import r70_assets as A
from r70_assets import P, V, require
from r70_roster import protected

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
    "fde8f657": ("KX-Series Security Droid",
                 "An Imperial security chassis with reinforced joints and a pair of forward-facing photoreceptors."),
    "9f3f8a17": (None, "Amber optics and a vented Scout respirator for Imperial drop teams."),
    "677bee02": (None, "A white Imperial Security Bureau cuirass with a rank plaque and a black field helmet."),
    "5f075dc5": (None, "A high collar and a waxed rain cape protect a sapper's armor on long marches."),
}


def updates(pack: A.Archive, kits: dict) -> dict:
    bank_id = 0x7c7587b563f10985
    ref = pack[bank_id, P.TEXT]
    require(ref.path.name.endswith(".patch_1063"), "Check effective TEXT owner")
    source = V.cpu(ref)
    bank = importlib.import_module("rc-voice-labels").parse_strings(source)[0]
    overrides = (A.TOOLS.parent / "forge-mods/starwars-localization/src")
    headers = "\n".join(path.read_text("utf-8") for path in sorted(overrides.glob("*.h")))
    frozen = protected(kits)
    pairs = []
    entries = {}
    for kit, (name, description) in CHANGES.items():
        row = kits[kit]
        field_ids = [("description_key", description + " (Replaces " + row["name"] + ")")]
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
            require(users == ids and key in bank and bank[key] != text, f"Unexpected TEXT field {field}")
            require(not re.search(rf"0x{key:08x}(?:u|ul|ull)?\b", headers, re.I), f"Runtime text override {key:08x}")
            hexkey = f"0x{key:08x}"
            require(hexkey not in entries, "Duplicate localization key")
            entries[hexkey] = dict(id=key, old=bank[key], new=text, kitIds=ids, field=field)
            changed[field] = hexkey
        pairs.append(dict(baseKit=row["name"], armor=next((k for k in ids if kits[k]["kind"] == 0), None),
                          helmet=next(k for k in ids if kits[k]["kind"] == 1),
                          display=name or row["display"] or row["title"], keys=changed))
    return dict(target="EmpireDivers 2026.12.20-r70", language="US", patch=ref.path.name,
                resource=f"{bank_id:016x}.{P.TEXT:016x}", r69MainSha256=P.sha(source),
                instruction="Apply by unsigned string ID to the merged US bank after checking the old values. "
                            "The visual shards contain no TEXT replacement.", pairs=pairs, updates=entries)
