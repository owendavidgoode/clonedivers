#!/usr/bin/env python3
"""Compare pinned supported-build TEXT assets and curated source with the SDK catalogue.

Check the effective US tables, observed fields, offline counterpart index and
optional C loader dumps. Static coverage cannot establish rendered UI behavior.
"""

import argparse
import ast
from collections import Counter, defaultdict
import csv
import hashlib
import importlib.util
import json
from pathlib import Path
import re
import struct
import sys

TEXT = 0x0D972BAB10B40FD3
US_ENGLISH = 0x03F97B57
NATIVE_ARCHIVE = "9ba626afa44a3aa3"
NATIVE_MAIN_SHA256 = "521682b38f01dd6dee4e08af18af01409e7b1796577860ad4b9343eb8d8c224d"
# Cross-check coverage after discovery. Never use these IDs to select resources.
NATIVE_ONLY = {
    0x20A8404BB66605A2: "weapons and rewards",
    0x887C0BDA5E1112AE: "difficulty and stratagem labels",
    0xB002036A5FDEE1AF: "formatting",
    0xB8520E0395D4E51E: "lip-sync",
}
ARMORY = 0x7C7587B563F10985
ROW = struct.Struct("<7Q6I")
SUPPORTED_BUNDLES = "6e3a4e8c89be8d376f34b8118fafe3048756b96b7bdf3f3110306193b7b0945f"


def digest(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def parse_text(blob: bytes) -> dict[int, str]:
    if len(blob) < 16:
        raise ValueError("Truncated TEXT header")
    count, language = struct.unpack_from("<II", blob, 8)
    if language != US_ENGLISH or 16 + count * 8 > len(blob):
        raise ValueError("Expected bounded US English TEXT table")
    keys = struct.unpack_from(f"<{count}I", blob, 16)
    offsets = struct.unpack_from(f"<{count}I", blob, 16 + count * 4)
    if len(set(keys)) != count:
        raise ValueError("Duplicate TEXT key")
    result = {}
    for key, offset in zip(keys, offsets):
        if offset < 16 + count * 8 or offset >= len(blob):
            raise ValueError("Invalid TEXT offset")
        result[key] = blob[offset:blob.index(0, offset)].decode("utf-8")
    return result


def archive_text(source: Path | bytes) -> dict[int, bytes]:
    data = source if isinstance(source, bytes) else source.read_bytes()
    magic, types, count = struct.unpack_from("<III", data)
    start, end = 72 + 32 * types, 72 + 32 * types + 80 * count
    if magic != 0xF0000011 or end > len(data):
        raise ValueError("Invalid bounded archive")
    result = {}
    for row in ROW.iter_unpack(data[start:end]):
        if row[1] != TEXT:
            continue
        if row[0] in result or row[2] < end or row[2] + row[7] > len(data):
            raise ValueError("Duplicate or out-of-bounds TEXT resource")
        result[row[0]] = data[row[2]:row[2] + row[7]]
    return result


def native_main(data: Path) -> bytes:
    """Unpack the original logical MAIN for both independent directory readers."""
    if digest(data / "bundles.nxa") != SUPPORTED_BUNDLES:
        raise ValueError("Native data differs from the supported-build bundles pin")
    module_path = Path(__file__).with_name("hd2-native-archives.py")
    spec = importlib.util.spec_from_file_location("localization_native_assets", module_path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    reader = module.NativeSlim(data)
    main = reader.read(NATIVE_ARCHIVE, 0, reader.archives[NATIVE_ARCHIVE]["size"])
    if hashlib.sha256(main).hexdigest() != NATIVE_MAIN_SHA256:
        raise ValueError("Unexpected build 25480438 native MAIN")
    return main


def native_tables(data: Path) -> tuple[dict[int, dict[int, str]], dict]:
    """Walk the logical MAIN directory before looking at any visual pack."""
    blobs = archive_text(native_main(data))
    # This build has one zero-entry TEXT header with no language word.
    if blobs.pop(0xAC8972D50565FE0A, None) != bytes.fromhex("aef3853e0000000000000000"):
        raise ValueError("Unexpected empty native TEXT record")
    tables, info = {}, []
    for key, blob in blobs.items():
        if len(blob) < 16:
            raise ValueError(f"Truncated native TEXT {key:016x}")
        if struct.unpack_from("<I", blob, 12)[0] != US_ENGLISH:
            continue
        tables[key] = parse_text(blob)
        info.append({"table": f"{key:016x}", "count": len(tables[key]),
                     "sha256": hashlib.sha256(blob).hexdigest()})
    if len(tables) != 18 or sum(map(len, tables.values())) != 24735 or len(flatten(tables)) != 24735:
        raise ValueError("Expected 18 native US tables with 24,735 distinct string IDs")
    return tables, {"nativeArchive": NATIVE_ARCHIVE, "nativeMainSha256": NATIVE_MAIN_SHA256,
                    "nativeTextResources": len(blobs) + 1, "nativeTables": info}


def curated(source: str, mode: str) -> dict[int, str]:
    section = source.split("kSw" + mode.title() + "CuratedOverrides", 1)[1].split("};", 1)[0]
    result = {}
    for identity, raw in re.findall(r'\{\s*0x([0-9A-Fa-f]+)u,\s*((?:"(?:\\.|[^"\\])*"\s*)+)\}', section):
        key = int(identity, 16)
        if key in result:
            raise ValueError("Duplicate curated key")
        result[key] = b"".join(ast.literal_eval("b" + part) for part in re.findall(r'"(?:\\.|[^"\\])*"', raw)).decode("utf-8")
    if not result or len(result) != section.count("{ 0x") or list(result) != sorted(result):
        raise ValueError("Unparsed or unordered curated entries")
    return result


def flatten(tables: dict[int, dict[int, str]]) -> dict[int, str]:
    result = {}
    for table in tables.values():
        for key, value in table.items():
            if key in result and result[key] != value:
                raise ValueError("Conflicting string IDs across TEXT tables")
            result[key] = value
    return result


def normalize(text: str) -> str:
    return re.sub(r"[^a-z0-9]", "", text.casefold())


# Separate split display keys and direct stable IDs from fuzzy label guesses.
# A row here is covered only if its exact native title still exists.
TITLE_ALIASES = {
    "StA-11 SMG": {0x2C16E5AD: "StA-11"},
    "StA-52 Assault Rifle": {0x786F94E3: "StA-52"},
    "StA-X3 W.A.S.P. Launcher": {0x7BFC1300: "StA-X3", 0x40B9C879: "W.A.S.P. LAUNCHER",
                                0xA7DB8476: "W.A.S.P. Launcher"},
    "Dropoff Hellbomb": {0xEDC80AFC: "HELLBOMB", 0xEF0D2866: "HELLBOMB", 0x0772BEDB: "Hellbomb"},
    "Dropoff SEAFSquad": {0x566465C9: "SEAF Squad"},
    "Hellbomb Backpack": {0x3356D1C1: "PORTABLE HELLBOMB", 0x8979F1FC: "Portable Hellbomb"},
    "Bug Thumper": {0x0466EBAE: "THUMPER", 0x72A0172C: "Thumper"},
}
# Remaining build-25480438 SDK identifiers. Grouping explains the lack of literal
# title matches, without asserting a particular in-game string or hiding them.
UNRESOLVED = {
    "reward variant": {20, 37, 69, 82, 90, 109, 143},
    "tutorial or beacon variant": {40, 93, 98, 111, 124},
    "mission action or cargo": {11, 29, 36, 71, 72, 76, 78, 79, 84, 85, 94, 102, 123, 128, 138},
    "reload variant": {47, 60, 95},
    "internal support or equipment label": {15, 28, 35, 77, 86, 146},
}


# One supported-build Commandos observation. The numeric key projection omits
# session IDs, paths, credentials and game text. Its digest covers the SDK name
# as well as the type and all three fields so that alias drift is detectable.
OBSERVATION = "2ba6faa0e11620bb6ffb2fe72d2e2821d6ba8c6ca71c5508945788cfa8912c20"
KEYS_PIN = "dd6c91e21240bd5da0ab0f64c4f75bb7150da78d093379e7149d4236b97abf52"
KEY_ROLES = ("upper", "cased", "description")


def title_keys(catalog, path=None):
    if path is None:
        path = Path(__file__).with_name("title-fields-25480438.json")
    doc = json.loads(path.read_bytes())
    rows = doc["rows"]
    canonical = json.dumps(rows, ensure_ascii=True, separators=(",", ":")).encode()
    if (doc.get("build") != "25480438" or catalog["build"] != doc["build"] or
            doc.get("source") != "Commandos full" or doc.get("receipt") != OBSERVATION or
            doc.get("columns") != ["type", "sdkName", "stable", *KEY_ROLES] or
            hashlib.sha256(canonical).hexdigest() != KEYS_PIN):
        raise ValueError("Unexpected title key observation")
    names = catalog["stratagems"]
    if (len(names) != len(rows) or [x[0] for x in rows] != list(range(1, 150)) or
            len({x[2] for x in rows}) != len(rows)):
        raise ValueError("Incomplete SDK identities")
    for kind, name, stable, *fields in rows:
        ident = names.get(name, {}).get("id")
        if (type(ident) not in (int, str) or str(kind) != str(ident) or len(fields) != 3 or
                not all(type(n) is int and 0 < n <= 0xffffffff for n in (stable, *fields))):
            raise ValueError(f"SDK identity differs for {name}")
    return rows


# Hash only the data rows. These preserve the reviewed 0.2.25 original names,
# including aliases that cannot be derived by matching the SDK display string.
CATALOG_PIN = "c094a06b6633e7652cb079e8f5e81708bf176f58754041e6a46931a91b9464fa"
COUNTERPART_PIN = "bd406b4005519f9932a62a8a1ab3887235db15e6554486baa9029be5106d9441"
ROLES = ("model", *KEY_ROLES, "model2", "cased2", "description2")


def counterpart_index(path, catalog, observed):
    lines = [s.strip() for s in path.read_text(encoding="ascii").splitlines()
             if s.strip().startswith(("SW_ORIGINAL(", "SW_BIND("))]
    if hashlib.sha256("\n".join(lines).encode()).hexdigest() != COUNTERPART_PIN:
        raise ValueError("Original labels or their assigned keys differ from build 25480438")
    originals, bindings = {}, {}
    for line in lines:
        macro, args = line[:-2].split("(", 1)
        row = next(csv.reader([args], skipinitialspace=True))
        if macro == "SW_ORIGINAL":
            key, label = row
            originals[int(key, 16)] = label
            continue
        kind, number, name, *keys = row
        fields = {r: int(k, 16) for r, k in zip(ROLES, keys, strict=True) if k != "0"}
        identity = kind, int(number, 16), name
        if identity in bindings:
            raise ValueError(f"Duplicate identity {identity}")
        bindings[identity] = fields
        if kind.startswith("missing_"):
            continue
        label = originals[fields["description"]]
        if "description2" in fields and originals[fields["description2"]] != label:
            raise ValueError(f"Inconsistent alternate description for {identity}")
    expected = {(kind, int(entry["id"]), name) for kind in ("item", "stratagem", "booster")
                for name, entry in catalog[kind + "s"].items()}
    if {i for i in bindings if i[2]} != expected or len(originals) != 602 or len(bindings) != 748:
        raise ValueError("Incomplete SDK or Armory index")
    for kind, name, _, *keys in observed:
        if [bindings["stratagem", kind, name][r] for r in KEY_ROLES] != keys:
            raise ValueError(f"Wrong observed fields for {name}")
    return originals, bindings


def empire_kits(overrides, bindings):
    """Read c1's literal data without executing the Empire build pipeline."""
    source = Path(__file__).with_name("empire-forge") / "r70_labels.py"
    tree = ast.parse(source.read_text(encoding="utf-8"))
    changes, = [ast.literal_eval(n.value) for n in tree.body if isinstance(n, ast.Assign)
                and any(isinstance(t, ast.Name) and t.id == "CHANGES" for t in n.targets)]
    kits = {num: fields for (_, num, sdk), fields in bindings.items() if not sdk}
    checked, edits = {}, {}
    for kit, (name, description) in changes.items():
        fields = kits[int(kit, 16)]
        expected = {"description": description}
        if name:
            expected["upper"] = name.upper()
            if kit != "6478678e":  # IX-VOIDWALKER has no cased key in the input pack.
                expected["cased"] = name
        for role, text in expected.items():
            key = fields[role]
            if key in edits or overrides.get(key) != text:
                raise ValueError(f"Empire kit {kit} differs at {role} {key:08x}")
            edits[key] = text
        checked[kit] = {role: f"{fields[role]:08x}" for role in expected}
    if len(checked) != 11 or len(edits) != 26:
        raise ValueError("Expected 26 distinct r72 fields across eleven kits")
    return checked, edits



def observed_fields(native, effective, keys, mode, originals):
    """Keep exact fields separate from the legacy name index and rendered UI coverage."""
    fields = {}
    uses = defaultdict(list)
    for kind, name, _, *values in keys:
        fields[kind] = dict(zip(KEY_ROLES, values, strict=True))
        for role, value in fields[kind].items():
            uses[value].append([kind, role])
    result = []
    unresolved = set()
    for kind, name, stable, *values in keys:
        binding = fields[kind]
        title = [binding[r] for r in ("upper", "cased")]
        missing = [r for r, k in binding.items() if not native.get(k) or not effective.get(k)]
        unresolved.update(binding[r] for r in missing)
        changed = [role for role in ("upper", "cased") if role not in missing and
                   normalize(native[binding[role]]) != normalize(effective[binding[role]])]
        desc = binding["description"]
        verified = desc in originals and bool(effective.get(desc))
        status = "shared-title" if desc in title else "supplied" if missing else "resolved"
        effective_missing = [r for r, k in binding.items() if not effective.get(k)]
        result.append(dict(type=kind, stable=stable, name=name, status=status,
                           effectiveMissing=effective_missing,
                           suppliedDescription="description" in missing and bool(effective.get(desc)),
                           counterpart=originals.get(desc), counterpartVerified=verified,
                           missing=missing, renamed=changed, descriptionIsTitle=desc in title,
                           fields={role: dict(key=f"{k:08x}", native=native.get(k), effective=effective.get(k))
                                   for role, k in binding.items()}))
    return dict(source="Commandos full", projection=mode, observationSha256=OBSERVATION,
                directObservation=mode == "commandos", rendered=False, releaseQualified=False,
                distinctKeys=len(uses), resolvedDistinct=len(uses)-len(unresolved),
                missingKeys=[f"{k:08x}" for k in sorted(unresolved)],
                aliases={f"{k:08x}": v for k, v in sorted(uses.items()) if len(v) > 1},
                counts=dict(Counter(row["status"] for row in result)), rows=result)


def coverage(native: dict[int, str], effective: dict[int, str], catalog: dict, bindings, originals) -> dict:
    names = defaultdict(list)
    for key, value in native.items():
        if len(value) < 100:
            names[normalize(value)].append(key)
    rows = []
    for category in ("items", "stratagems", "boosters"):
        for name, identity in catalog[category].items():
            variants = {normalize(name)}
            # Keep both the original name-only result and the reviewed title pins.
            if re.match(r"^[A-Z0-9/-]+ ", name):
                variants.add(normalize(name.split(" ", 1)[1]))
            keys = sorted({key for variant in variants for key in names.get(variant, [])})
            basis = "normalized title" if keys else "unresolved"
            if not keys and name in TITLE_ALIASES:
                aliases = TITLE_ALIASES[name]
                if all(native.get(k) == v for k, v in aliases.items()):
                    keys = sorted(aliases)
                    basis = "reviewed native keys"
            if not keys and category == "stratagems":
                basis = next((label for label, ids in UNRESOLVED.items() if int(identity["id"]) in ids), basis)
            fields = bindings[category[:-1], int(identity["id"]), name]
            desc = fields["description"]
            rows.append({"category": category, "name": name, "sdkIdentity": identity,
                         "status": "mapped" if originals.get(desc) and effective.get(desc) else "missing",
                         "basis": basis, "titles": [{"id": f"{k:08x}", "native": native[k],
                             "effective": effective.get(k)} for k in keys],
                         "nameKeys": [f"{key:08x}" for key in keys],
                         "observedKeys": {r: f"{k:08x}" for r, k in fields.items()},
                         "effectiveTitle": effective.get(fields["cased"]), "counterpart": originals.get(desc)})
    return {"statusCounts": dict(Counter(row["status"] for row in rows)), "rows": rows}


# Exact 0.2.25 cue sequences include the pre-existing repairs to native timings
# and the Empire voice takes. A count alone would miss a shifted boundary.
TIMING_PINS = {
    "empire": "49ffb0c409792f33e99d804560de7646abf9cb1f151dd80388a87431c7e99798",
    "clones": "fffee831606305f36325f2d29cccd70c82d05288871366ac752cf58e4ea16390",
}
TOKEN = re.compile(r"#[a-zA-Z0-9_]+")
NAMED = re.compile(r"#[A-Z][A-Z0-9_]*")
TAG = re.compile(r"</?[A-Za-z][^>]*>")
CUE = re.compile(r"\{\d+\.\d\d->\d+\.\d\d\}")
MARKUP = re.compile(TAG.pattern + "|" + CUE.pattern)
CITATION = re.compile(r"\(\s*replaces\s+|\[\s*vanilla\s*:", re.I)
PROVIDER_SUFFIX = re.compile(r" (?:\(Replaces (.+)\)|\[Vanilla: (.+)\])\s*$")
REPEAT = re.compile(r"\b([a-z0-9]+(?:[-/][a-z0-9]+)*(?:\s+[a-z0-9]+(?:[-/][a-z0-9]+)*){0,4})\s+\1\b", re.I)
SIMPLE_REPEAT = re.compile(r"\b([a-z]{2,})\s+\1\b", re.I)
# Single words use boundaries (e.g. Bug versus buggy or debug). Unit names
# are supplemented by every native singular/plural pair in the name table.
STOCK = (
    r"super[\s.-]*(?:of )?earth|hell[\s.-]*(?:diver|divers2|dive|drop|pod|bomb|bot)|diver|"
    r"your first dive|ready to dive|live to dive|dive to the surface|dive, dive again|"
    r"s[. -]?e[. -]?a[. -]?f|s[. -]?e[. -]?s|sest|d\.?s\.?s|(?:to|of) se(?!-\w)|"
    r"ministr(?:y|ies)|(?:un)?democra\w*|liberty|freedom|coretta|kelly|brasch|federation|"
    r"truth enforcer|truth whisperer|martian|new mombasa|exosuit|super destroyer|pelican|eagle|"
    r"frv|lav|bastion tank|seismic probe|tactical video camera|sos beacon|liberator|a the galactic|"
    r"bot|automaton|cyborg|borg|devastator|berserker|hulk|strider|commissar|marauder|raider|brawler|"
    r"dropship|gunship|detector tower|stratagem jammer|bio[- ]?processor|orbital cannon|fabricator|"
    r"jet brigade|incineration corps|vox engine|megafactor(?:y|ies)|bug|terminid|bile titan|charger|"
    r"impaler|stalker|shrieker|brood commander|alpha commander|warrior|hunter|pouncer|scavenger|"
    r"spewer|bile spitter|hive guard|hive lord|spore lung|termicide|tcs|(?:e(?:lement)?[ -]?71[01])|"
    r"gloom|dragonroach|illuminate|squid|voteless|overseer|watcher|harvester|warp (?:ship|gate)|"
    r"cognitive disruptor|monolith|dark fluid|fleshmob|leviathan|overship|exospire|exostorm|gazer|"
    r"meridian?|sssd|star of peace|seer of truth|supercolon(?:y|ies)|super uranium|super ?store|"
    r"hell commander|super private|c-01|gater|strohmann|permacura|divemaster|galactic war|"
    r"l-a-v|f-r-v|m\.o\.d|i\.c\.e|icbm|prospecting drill|data jack|aquifer drill|hive breaker|"
    r"placeholder|not (?:yet )?implemented|citizen score|swift disassembly|malevelon creek|cyberstan|"
    r"heeth|fenrir iii|erata prime|sol system|deep mantle forge|milky way|prosperity city|new hope city|"
    r"old kiruna|new havenites|great york conundrum|stratagem hero|ship master|loyalty officer|voragon|"
    r"altra|xenoentomology|dissident danny|robot|(?:panzer|phalanx|assault) division|great host|"
    r"planetary defense cannon|great expedition|fusion (?:smelter beam|repeater|cannon|autocannon|"
    r"carbine|assault gun|flak gun)|sr005 rocket|quantum staff|requisition slips"
)


def stock_pattern(names):
    labels = set(names.values())
    units = {x for x in labels if any(x + s in labels for s in ("s", "es", "S", "ES"))}
    # Trooper also names the player. Check the enemy keys individually.
    forms = units | {x + s for x in units for s in ("s", "es", "S", "ES")}
    keys = {k for k, x in names.items() if x in forms}
    units.remove("Trooper")
    extra = "|".join(re.escape(x) for x in sorted(units))
    return re.compile(r"\b(?:" + STOCK + "|" + extra + r")(?:es|s)?\b", re.I), keys


def problems(text, stock):
    found = set()
    for visible in {text, MARKUP.sub(" ", text), MARKUP.sub("", text)}:
        if CITATION.search(visible):
            found.add("citation")
        if match := stock.search(" ".join(visible.split())):
            found.add("stock:" + match[0].lower())
        if match := REPEAT.search(visible) or SIMPLE_REPEAT.search(visible):
            found.add("doubled phrase" if len(match[1].split()) > 1 else "doubled word")
    return sorted(found)


def verify_scanner(stock):
    """Fail even on clean inputs if either half of the scanner stops working."""
    examples = (
        "{0.00->1.56}Bot Outpost destroyed.", "ELIMINATE DEVASTATOR", "Deva<i=1>stator</i>",
        "Automaton", "Terminids", "Illuminate", "Factory Strider", "Bile Titan", "Super Destroyer",
        "Ministry of Truth", "SES #SHIP_NAME", "Bug Breach", "E-{0.74->2.22}710", "L-A-V",
        "Squids", "I.C.E.", "Eagle-1", "Pelican", "Hellpods", "Cyborgs", "Stratagem Jammer",
        "the Milky Way", "Prosperity City", "Loyalty {5.18->7.37}Officers", "Robot scum!", "PANZER DIVISION",
        "HELLDIVE", "SUPER HELLDIVE", "HEAVY FUSION REPEATER", "SR005 Rocket", "Quantum Staff",
        "Imperial Inquisitorius Zealot", "Helldivers2", "Your first dive", "Live to dive",
    )
    for text in examples:
        if not any(p.startswith("stock:") for p in problems(text, stock)):
            raise ValueError(f"Undetected regression: {text}")
    controls = (("Pilot [Vanilla: Source]", "citation"), ("Flag (Replaces Name)", "citation"),
                ("AT-ST AT-ST", "doubled word"), ("Droid <i=1>Post</i> Droid Post", "doubled phrase"))
    for text, reason in controls:
        if reason not in problems(text, stock):
            raise ValueError(f"Undetected {reason} in {text}")
    if problems("debug buggy robotics Bottom Botelho seafood dive to the ground", stock):
        raise ValueError("False positive on unrelated English words")
    return len(examples) + len(controls) + 1


def projection_hash(values):
    sha = hashlib.sha256()
    for k, s in sorted(values.items()):
        sha.update(struct.pack("<I", k) + s.encode() + b"\0")
    return sha.hexdigest()


# Pin the reviewed key + original provider bytes + curated text. A newly
# masked provider change or a new override needs review even if it scans clean.
EMPIRE_OVERRIDE_PINS = {
    "patch_1063": "ce33bd2831d1ba088a9ea5509c3afbfc6f09b081d474f98b010bca3e355d558f",
    "patch_1075": "de3b98fc8695887a88e6e2115801ff7b8667804b0db383b62d6078ddc86370cf",
}


def empire_alignment(banks: dict[str, dict[int, str]], overrides: dict[int, str],
                     bindings: dict, edits: dict[int, str]) -> dict:
    """Compare each raw provider independently, before whole-table precedence."""
    kits = defaultdict(list)
    for (slot, number, sdk), fields in bindings.items():
        if not sdk and not slot.startswith("missing_"):
            for role, key in fields.items():
                kits[key].append(f"{slot}:{number:08x}:{role}")
    result = {}
    for patch, bank in banks.items():
        changed = {k: s for k, s in bank.items() if k in overrides and overrides[k] != s}
        signature = projection_hash({k: s + "\0" + overrides[k] for k, s in changed.items()})
        rows = {}
        for k, raw in sorted(changed.items()):
            clean = PROVIDER_SUFFIX.sub("", raw)
            if k in edits:
                reason = "r72 Armory field"
            elif k in {0x2D6CFB8B, 0x90D5F96F, 0x522264C5}:
                reason = "IE-57 shared Inquisitorius Cultist copy avoids the native enemy name Zealot"
            elif clean == overrides[k]:
                reason = "retired citation only"
            else:
                reason = "curated Armory copy" if k in kits else "curated Empire copy"
            rows[f"{k:08x}"] = dict(providerText=clean, citationRemoved=raw != clean,
                                    effectiveText=overrides[k], reason=reason, kitFields=kits.get(k, []))
        result[patch] = dict(rawFields=len(bank), intentionalOverrideCount=len(rows), overrides=rows,
                             overrideSha256=signature, matchesReview=signature == EMPIRE_OVERRIDE_PINS[patch])
    if "patch_1075" in banks:
        bank = banks["patch_1075"]
        mismatch = [f"{k:08x}" for k, expected in edits.items() if bank.get(k) != expected]
        result["r72"] = dict(fields=len(edits), matched=len(edits)-len(mismatch), mismatches=mismatch,
                             keys=[f"{k:08x}" for k in sorted(edits)], projectionSha256=projection_hash(edits))
        if "patch_1063" in banks:
            expected = {k: PROVIDER_SUFFIX.sub("", s) for k, s in banks["patch_1063"].items()} | edits
            result["r72"]["unexpectedChanges"] = [f"{k:08x}" for k in sorted(bank.keys() | expected.keys())
                                                  if bank.get(k) != expected.get(k)]
    return result


def valid_cues(text):
    previous = 0
    for segment in text.split("{")[1:]:
        marker, _, body = segment.partition("}")
        start, end = (int(t.replace(".", "")) for t in marker.split("->"))
        if not previous <= start < end or not TAG.sub("", body).strip():
            return False
        previous = end
    return True


# Purchases, prices and two spoken store tutorials must name the actual
# currency. These are classifications, never exemptions from the full scan.
STORE_CREDITS = {
    0x246CCF47, 0x2CE16182, 0x2EA7DFD5, 0x2EFEB825, 0x365A11B5, 0x45959E9D,
    0x4F6FCA2E, 0x56D3BD14, 0x5B043A3F, 0x9C524C54, 0xA1490676, 0xA9A92F7C,
    0xB6D7C950, 0xC8C088ED, 0xCBCC99C1, 0xE99CA12E, 0xECF5FCD6,
}
STORE_TERM = re.compile(r"\bsuper[\s.-]*credits?\b", re.I)
COMMERCIAL_TERMS = {0xA7D3757B, 0xD2E741A5}
NOTICE = re.compile(r"\b(?:privacy policy|copyright|terms of service|EULA|Sony Interactive Entertainment|"
                    r"Commercial Transactions Act|user agreement|data collected from your account)\b", re.I)
PLATFORM = re.compile(r"\b(?:PlayStation|PSN|(?<!losing )Steam|Xbox|PlayFab|Microsoft|account link\w*|"
                      r"link account|account not linked)\b", re.I)


def protected_fields(native: dict[int, str], effective: dict[int, str]) -> dict:
    groups = {
        "storeCurrency": STORE_CREDITS,
        "nativeCommercialTermsLinks": COMMERCIAL_TERMS,
        "paymentAndRewardLabels": {0x9E9454F7, 0xD597BA8B, 0x0DB4B7F3},
        "legalAndPrivacy": {k for k, s in native.items() if NOTICE.search(s)},
        "platformAndAccount": {k for k, s in native.items() if PLATFORM.search(s)},
    }
    return {name: {"keys": [f"{k:08x}" for k in sorted(keys)],
                   "projectionSha256": projection_hash({k: effective[k] for k in keys})}
            for name, keys in groups.items()}


def scan(native, effective, mode, stock, unit_keys):
    cues, issues, formats, tags = {}, [], [], []
    counts = Counter()
    for k, text in effective.items():
        before = native.get(k, "")
        if Counter(TOKEN.findall(text)) != Counter(TOKEN.findall(before)) or \
                Counter(NAMED.findall(text)) != Counter(NAMED.findall(before)):
            formats.append(f"{k:08x}")
        if TAG.findall(text) != TAG.findall(before):
            tags.append(f"{k:08x}")
        # Only the literal fragment in the two byte-identical PlayStation
        # notices is a legal URL, never a display name. Scan the rest normally.
        notice = k in COMMERCIAL_TERMS and text == before and "/##helldivers2)" in text
        flags = problems(text.replace("/##helldivers2)", "/)") if notice else text, stock)
        if k in COMMERCIAL_TERMS and not notice:
            flags.append("changed commercial terms link")
        if bool(STORE_TERM.search(MARKUP.sub("", text))) != (k in STORE_CREDITS):
            flags.append("unexpected store currency")
        if k in unit_keys and normalize(before) == normalize(text):
            flags.append("unchanged enemy key")
        if not text.strip() and (before or k not in native):
            flags.append("empty")
        if markers := CUE.findall(text):
            cues[k] = "".join(markers)
            if not valid_cues(text):
                flags.append("invalid timing")
        if flags:
            issues.append({"id": f"{k:08x}", "text": text, "problems": flags})
            counts.update(flags)
    timing = projection_hash(cues)
    return {
        "effectiveStringCount": len(effective), "projectionSha256": projection_hash(effective),
        "protectedFields": protected_fields(native, effective),
        "issues": issues, "stockTermCounts": {k[6:]: v for k, v in counts.items() if k.startswith("stock:")},
        "stockStringCount": sum(any(p.startswith("stock:") for p in r["problems"]) for r in issues),
        "citationStringCount": counts["citation"], "doubledWords": counts["doubled word"],
        "doubledPhrases": counts["doubled phrase"], "checkedEnemyKeys": len(unit_keys),
        "placeholderDifferencesForReview": formats, "markupDifferences": tags,
        "namedPlaceholders": sum(len(NAMED.findall(s)) for s in effective.values()),
        "allTokens": sum(len(TOKEN.findall(s)) for s in effective.values()),
        "tags": sum(len(TAG.findall(s)) for s in effective.values()),
        "timedStrings": len(cues), "cueCount": sum(s.count("{") for s in cues.values()),
        "timingSha256": timing, "timingMatchesPrevious": timing == TIMING_PINS[mode],
    }


def check_bindings(bindings, originals, native, effective, stock):
    joins, armory, missing = set(), [], []
    for k in originals:
        if not effective.get(k):
            missing.append(f"{k:08x}")
    aliases = {42: "NUX-223 Hellbomb", 93: "Reinforcement Beacon", 116: "SEAF Squad"}
    for (kind, number, name), fields in bindings.items():
        absent = kind.startswith("missing_")
        for k in fields.values():
            if (k in effective if absent else not effective.get(k)):
                missing.append(f"{k:08x}")
        if not absent:
            # These three labels come from shared or split fields. All others
            # must be evidenced by the SDK name, model or native title here.
            native_names = [native.get(fields.get(role), "") for role in ("upper", "cased", "model")]
            candidates = [name, *native_names, *(native_names[2] + " " + v for v in native_names[:2])]
            if kind == "stratagem" and number in aliases:
                candidates.append(aliases[number])
            label = originals[fields["description"]]
            if normalize(label) not in map(normalize, candidates):
                missing.append(f"{kind} {number}: counterpart {label}")
            title = effective.get(fields["cased"], "")
            if "upper" in fields and effective.get(fields["upper"]) != title.upper():
                missing.append(f"{kind} {number}: uppercase title")
            if effective.get(fields.get("cased2"), title) != title:
                missing.append(f"{kind} {number}: alternate title")
            if normalize(title) == normalize(native.get(fields["cased"], "")):
                missing.append(f"{kind} {number}: stock title")
        if not name:
            armory.append({"kitId": f"{number:08x}", "slot": kind.removeprefix("missing_"),
                           "fields": {r: f"{k:08x}" for r, k in fields.items()},
                           "status": "no TEXT" if absent else "mapped",
                           "counterpart": originals.get(fields["description"]),
                           "effectiveTitle": effective.get(fields["cased"])})
        if "model" in fields:
            for suffix in ("", "2"):
                joins.add((fields.get("model" + suffix, fields["model"]), fields["upper"],
                           fields.get("cased" + suffix, fields["cased"])))
    pattern = effective.get(0x3614D9C0)
    if pattern != "#PREFIX #NAME" or len(joins) != 184:
        raise ValueError("Missing runtime title template or model/name pairs")
    failures = []
    for prefix, upper, cased in sorted(joins):
        for k in (upper, cased):
            s = pattern.replace("#PREFIX", effective.get(prefix, "")).replace("#NAME", effective.get(k, ""))
            if problems(s, stock):
                failures.append({"prefix": f"{prefix:08x}", "name": f"{k:08x}", "text": s})
    return {"armory": armory, "armoryCounts": dict(Counter(r["status"] for r in armory)),
            "counterpartFieldErrors": sorted(set(missing)), "permitJoins": len(joins),
            "permitFailures": failures}


def read_dump(path):
    """The C loader writes an unsigned little-endian key and a UTF-8 C string per row."""
    buf = path.read_bytes()
    pos, values = 0, {}
    while pos < len(buf):
        key, = struct.unpack_from("<I", buf, pos)
        end = buf.index(0, pos + 4)
        if key in values:
            raise ValueError(f"Duplicate loader key {key:08x}")
        values[key] = buf[pos+4:end].decode()
        pos = end + 1
    return values


# These two sentences mix lore with pricing. Pin the localized copy independently
# of the C bridge. The eight currency-only strings must equal the provider bytes.
FORGE_COPY = {
    "empire": {0x176BA008: "516b79623c10f7db58c0cc81a2421cc554ff53dc8d9785614ef1b259e341fe06",
               0xA37CF22C: "ec99bc51c691600043f4c874d21e64acbfde903e9c3625bfa60d5c20bd56782f"},
    "clones": {0x176BA008: "bf4d12527049ea63cfe857d5f3fddf37ad0853aa1313d474e2399631882bfeb6",
               0xA37CF22C: "9c32c64487f069d26a8ade503c9b55b053fd030dc03f559fadd69b5052e12e11"},
}


def compare_dumps(folder, mode, effective, forge, stock):
    plain = read_dump(folder / f"{mode}.bin")
    fc = read_dump(folder / f"{mode}-fc.bin")
    wanted = effective | {k: s for k, s in forge.items() if "forge credit" in s.lower()}
    mixed = FORGE_COPY["empire" if mode == "empire" else "clones"]
    for k, pin in mixed.items():
        if hashlib.sha256(fc[k].encode()).hexdigest() != pin:
            raise ValueError(f"Wrong {mode} mixed Forge Credits string {k:08x}")
        wanted[k] = fc[k]
    changed = {k: s for k, s in fc.items() if s != effective.get(k)}
    if (plain != effective or fc != wanted or len(changed) != 10 or
            any(problems(s, stock) or TOKEN.search(s) or MARKUP.search(s) for s in changed.values())):
        raise ValueError(f"Loader dump mismatch or unsafe currency overlay in {mode}")
    return {"standardSha256": projection_hash(plain), "forgeSha256": projection_hash(fc),
            "standardKeys": len(plain), "forgeKeys": len(fc), "changed": [f"{k:08x}" for k in sorted(changed)],
            "differences": 0}


def read_layer(path, overrides, originals, *, forge=False):
    blobs = archive_text(path)
    if forge:  # patch_69 also carries non-US tables.
        blobs = {k: b for k, b in blobs.items() if b[12:16] == struct.pack("<I", US_ENGLISH)}
    tables = {k: parse_text(b) for k, b in blobs.items()}
    tagged = set()
    for k, s in flatten(tables).items():
        if CITATION.search(s):
            match = PROVIDER_SUFFIX.search(s)
            if (not match or (match[1] or match[2]).casefold() != originals.get(k, "").casefold()
                    or k not in overrides or CITATION.search(overrides[k])):
                raise ValueError(f"Unmapped or unmasked provider citation {k:08x}")
            tagged.add(k)
    # Inspect the whole pool as well, including superseded strings without keys.
    pool_citations = sum(len(re.findall(CITATION.pattern.encode(), b, re.I)) for b in blobs.values())
    return tables, {"archive": str(path), "sha256": digest(path), "citationStringCount": len(tagged),
                    "poolCitationCount": pool_citations,
                    "tables": [{"table": f"{k:016x}", "sha256": hashlib.sha256(blobs[k]).hexdigest(),
                                "count": len(t)} for k, t in tables.items()]}


def probes(mode):
    empire = mode == "empire"
    return {
        0x8FE280CF: "{0.00->1.56}" + ("Droid" if empire else "Separatist") + " Outpost destroyed.",
        0x2493D364: "ELIMINATE B2 SUPER BATTLE DROID",
        0x296924A5: "ELIMINATE B2 SUPER BATTLE DROIDS",
        0x392F5284: "ISD" if empire else "RSD",
        0x3B1F0FBB: "of Imperial Might" if empire else "of Republic Valor",
        0x038184C2: "PALACE DISTRICT" if empire else "SENATE DISTRICT",
        0x4679780C: "Deck Officer #NAME",
        0x35189938: "AAT BATTALION",
        0x3FC95D02: "PLANETARY TURBOLASER ARMED",
        0x02694B60: ("Imperial" if empire else "Republic") + " Artillery: Explosive",
        0xAB3FD5D6: "COMBAT DROP",
        0xFD771327: "COMBAT DROP",
        0x7FC1819E: "EXTREME COMBAT DROP",
        0x6A31A1BB: "YOUR FIRST DROP",
        0x7B63D01C: "DIVE",
        0x22C9405C: "Droid Cutting Beam" if empire else "Separatist Cutting Beam",
        0xE28A4378: "Electrostaff",
        0x9E9454F7: "Credit card",
        0xD597BA8B: "Medal",
        **({
            0x522264C5: "IMPERIAL INQUISITORIUS CULTIST",
            0x90D5F96F: "Imperial Inquisitorius Cultist",
            0x2D6CFB8B: "Crimson markings distinguish the obsidian armor of an Imperial Inquisitorius Cultist.",
        } if empire else {}),
    }



def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--clones-archive", type=Path, required=True)
    parser.add_argument("--empire-archive", type=Path, required=True)
    parser.add_argument("--commandos-archive", type=Path)
    parser.add_argument("--empire-picker-archive", type=Path, help="Empire patch_1063")
    parser.add_argument("--empire-armory-archive", type=Path, help="Empire patch_1075")
    parser.add_argument("--forge-credits-archive", type=Path, help="Forge Credits patch_69")
    parser.add_argument("--loader-dumps", type=Path, help="Directory written by SW_LOC_DUMP_DIR")
    parser.add_argument("--native-data", type=Path, required=True)
    parser.add_argument("--catalog", type=Path, required=True, help="Raw SDK catalogue or w2_loc_audit.json")
    parser.add_argument("--curated", type=Path, required=True)
    parser.add_argument("--strict", action="store_true", help="Require full overlays and fail on any effective issue")
    parser.add_argument("--require-complete-fields", action="store_true",
                        help="Also reject missing native and shared-role keys, even if supplied by the bridge")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    if args.strict and not (args.empire_picker_archive and args.empire_armory_archive):
        parser.error("--strict requires both Empire patches 1063 and 1075")
    if args.loader_dumps and not args.forge_credits_archive:
        parser.error("--loader-dumps requires --forge-credits-archive")
    catalog = json.loads(args.catalog.read_bytes())
    if "catalogueAudit" in catalog:
        catalog = catalog["catalogueAudit"]["sdkCatalogue"]
    if hashlib.sha256(json.dumps(catalog, sort_keys=True, separators=(",", ":")).encode()).hexdigest() != CATALOG_PIN:
        raise ValueError("SDK catalogue differs from the build 25480438 pin")
    observed = title_keys(catalog)
    sidecar = args.curated.with_name("loc_counterparts.h")
    originals, bindings = counterpart_index(sidecar, catalog, observed)
    native, native_info = native_tables(args.native_data)
    baseline = flatten(native)
    stock, unit_keys = stock_pattern(native[0x62E20C40739E2DEC])
    source = args.curated.read_text(encoding="utf-8")
    packages = {"clones": {"patch_38": args.clones_archive}, "empire": {"patch_1042": args.empire_archive}}
    if args.empire_picker_archive:
        packages["empire"]["patch_1063"] = args.empire_picker_archive
    if args.empire_armory_archive:
        packages["empire"]["patch_1075"] = args.empire_armory_archive
    if args.commandos_archive:
        packages["commandos"] = {"patch_38": args.commandos_archive}
    report = {"build": "25480438", "nativeData": str(args.native_data), "nativeBundlesSha256": SUPPORTED_BUNDLES,
              **native_info, "nativeStringCount": len(baseline), "scannerControls": verify_scanner(stock),
              "catalogSha256": CATALOG_PIN, "curatedSourceSha256": digest(args.curated),
              "counterparts": {"dataSha256": COUNTERPART_PIN, "sourceSha256": digest(sidecar),
                               "labels": {f"{k:08x}": v for k, v in originals.items()},
                               "identities": dict(Counter(k[0] for k in bindings))},
              "modes": {}}
    if args.forge_credits_archive:
        tables, report["forgeCredits"] = read_layer(args.forge_credits_archive, {}, originals, forge=True)
        forge = flatten(tables)
        if len(tables) != 3 or len(forge) != 7130 or forge.get(0xF8AD8A16) != "WARBOND LOCKED":
            raise ValueError("Unexpected Forge Credits tables")
    failures = []
    for mode, paths in packages.items():
        family = "clones" if mode == "commandos" else mode
        overrides = curated(source, family)
        pack, layers, banks = {}, [], {}
        for patch, path in paths.items():
            layer, info = read_layer(path, overrides, originals)
            info["patch"] = patch
            if (not pack and len(layer) != 14) or (pack and set(layer) != {ARMORY}):
                raise ValueError(f"Unexpected {mode} US tables in {patch}")
            if any(k not in native or table.keys() != native[k].keys() for k, table in layer.items()):
                raise ValueError(f"Native and {mode} {patch} table key sets differ")
            if pack:
                banks[patch] = layer[ARMORY]
                if patch == "patch_1075" and info["poolCitationCount"]:
                    failures.append("empire: r72 patch_1075 contains a retired citation")
            pack.update(layer)  # Higher patches replace the whole matching TEXT resource.
            layers.append(info)
        packed = flatten(pack)
        fallbacks = {k: table for k, table in native.items() if k not in pack}
        inherited = flatten(fallbacks)
        if fallbacks.keys() != NATIVE_ONLY.keys() or len(inherited) != 4429 or len(packed) != 20306:
            raise ValueError(f"Unexpected {mode} pack coverage")
        effective = flatten(native | pack) | overrides
        # Only the weapon and requisition labels and the duplicate difficulty
        # label change. All other fallback bytes must reach the player intact.
        localized = (fallbacks[0x20A8404BB66605A2].keys() - {0x9E9454F7, 0xD597BA8B}) | {0xAB3FD5D6}
        if {k for k, s in inherited.items() if effective[k] != s} != localized:
            failures.append(f"{mode}: unexpected native-only changes")
        fallback_info = {
            f"{key:016x}": {
                "role": NATIVE_ONLY[key], "count": len(table),
                "overrides": {f"{k:08x}": effective[k] for k in table if k in overrides},
                "effectiveSha256": projection_hash({k: effective[k] for k in table}),
            } for key, table in fallbacks.items()
        }
        data = report["modes"][mode] = {
            "layers": layers, "nativeStringCount": len(baseline), "packStringCount": len(packed),
            "usTables": len(native), "nativeOnlyStringCount": len(inherited),
            "nativeOnlyTables": fallback_info,
            "curatedCount": len(overrides), "missingNativeKeys": sorted(baseline.keys() - effective.keys()),
            "suppliedKeys": [f"{k:08x}" for k in sorted(effective.keys() - baseline.keys())],
            "observedFields": observed_fields(baseline, effective, observed, mode, originals),
            **coverage(baseline, effective, catalog, bindings, originals),
            **scan(baseline, effective, family, stock, unit_keys),
            **check_bindings(bindings, originals, baseline, effective, stock),
        }
        if args.loader_dumps:
            data["loader"] = compare_dumps(args.loader_dumps, mode, effective, forge, stock)
        if family == "empire":
            data["empireKits"], edits = empire_kits(overrides, bindings)
            alignment = data["armoryAlignment"] = empire_alignment(banks, overrides, bindings, edits)
            for patch in banks:
                if not alignment[patch]["matchesReview"]:
                    failures.append(f"empire: unreviewed overrides for {patch}")
            r72 = alignment.get("r72", {})
            if r72.get("mismatches") or r72.get("unexpectedChanges"):
                failures.append("empire: r72 patch_1075 differs from the 26 reviewed Armory fields")
        else:
            mg_keys = {0xc43ffcdf: "DC-15LE", 0x64a0a14d: "HEAVY REPEATER", 0x7a3258e4: "Heavy Repeater"}
            for key in (*mg_keys, 0x7b142870, 0x5e7b2f83, 0xbd3ec2f6):
                text = effective.get(key, "")
                data.setdefault("mg206", {})[f"{key:08x}"] = text
                correct = text == mg_keys[key] if key in mg_keys else "DC-15LE Heavy Repeater" in text
                if not correct or "DC-15A" in text:
                    failures.append(f"{mode}: inconsistent MG-206 key {key:08x}")
        for k, text in probes(mode).items():
            if effective.get(k) != text:
                failures.append(f"{mode}: regression at {k:08x}")
        data["probes"] = {f"{k:08x}": effective.get(k) for k in (*probes(mode), 0x4A31736D)}
        for field in ("missingNativeKeys", "issues", "counterpartFieldErrors", "permitFailures",
                      "placeholderDifferencesForReview", "markupDifferences"):
            if data[field]:
                failures.append(f"{mode}: {field} ({len(data[field])})")
        if len(effective) != 24815 or len(data["suppliedKeys"]) != 80 or not data["timingMatchesPrevious"]:
            failures.append(f"{mode}: incomplete projection or changed subtitle timings")
        observed_rows = data["observedFields"]["rows"]
        for row in data["rows"]:
            if row["basis"] == "unresolved" or row["status"] != "mapped":
                failures.append(f"{mode}: {row['name']}")
        data["sdkJoin"] = {
            "entries": len(data["rows"]), "observedStratagems": len(observed_rows),
            "namedItemsAndBoosters": sum(r["category"] != "stratagems" and bool(r["nameKeys"])
                                         for r in data["rows"]),
        }
        data["effectiveCoverage"] = {
            "completeDistinctRoles": sum(not r["effectiveMissing"] and not r["descriptionIsTitle"]
                                         for r in observed_rows),
            "suppliedDescriptions": [r["type"] for r in observed_rows if r["suppliedDescription"]],
            "sharedTitleAndDescription": [r["type"] for r in observed_rows if r["descriptionIsTitle"]],
        }
        for row in observed_rows:
            if row["effectiveMissing"] or not row["counterpartVerified"]:
                failures.append(f"{mode} type {row['type']}: missing effective field or counterpart")
            if args.require_complete_fields and (row["missing"] or row["descriptionIsTitle"]):
                failures.append(f"{mode} type {row['type']}: unresolved or shared-role fields")
        data["basisCounts"] = dict(Counter(r["basis"] for r in data["rows"]))
    report["failures"] = failures
    report["status"] = "FAIL" if failures else "PASS"
    report["verificationTier"] = "static checks only"
    report["strict"] = args.strict
    report["limitations"] = [
        "Commandos observed field IDs are projected across modes. No rendering or audio qualification.",
        "Scrambler uses the same title and description key. The bridge supplies missing native fields.",
        "Thirty-three Armory probe IDs lack all three TEXT fields. Each absence is checked independently.",
        "The SDK name index is distinct from the assigned sidecar key and can miss internal aliases.",
    ]
    args.out.write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    fields = ("effectiveStringCount", "curatedCount", "citationStringCount", "stockStringCount", "statusCounts")
    print(json.dumps({mode: {k: data[k] for k in fields} for mode, data in report["modes"].items()}))
    if failures:
        print("\n".join(failures), file=sys.stderr)
    return int((args.strict or args.require_complete_fields) and bool(failures))


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        sys.exit(130)
