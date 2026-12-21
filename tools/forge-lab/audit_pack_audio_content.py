"""Audit presentation winners against the verified selector stacks. No game or playback."""
from __future__ import annotations

import argparse
from collections import Counter, defaultdict
import csv
from functools import cache
import gzip
import hashlib
import importlib
import json
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
V = importlib.import_module("verify-wwise-audibility")

MOVIE = 0xC4038098EC6384AB, 0x5EE65304478F8DB5
INTRO_AUDIO = 0x27D6E984491581B2, V.STREAM
INTRO_BANK = 0xE8C7DA3561BEE799, V.BANK
RELAY_BANK = 0xE8A04C9D4EC99F36, V.BANK
HMG_BANK = 0x9FBB55F24F28CA7B, V.BANK
CAPTIONS = 0x1C978E745545D8AE, 0x0D972BAB10B40FD3
CAPTION_HASH = {
    False: "07d5d27eaeefcb16a24f0fe50ad1ea93efff298f069b6e968dfbdd83c4010e11",
    True: "3e673bef8d1f0dbd2164e120e8ab72acebe000225895e16297e73c024228270a",
}
PICKER = 0x7C7587B563F10985, 0x0D972BAB10B40FD3
SLOTS = (1849445015, 1048652091, 2441287808, 3149181118)
TUNED = (343577731, 29742087, 16176572, 32541924, 430289425)
MATERIAL = 0xEAC0B497876ADEDF
PARTICLES = 0xA8193123526FAD64
GONK = 0xC6A87C428FD3C7A3, 0xE0A48D0BE9A7453F
GONK_GPU = {"default": "68011b6f086c7ae65bb58dbb6beaff1fbd6cf372ee2f799a1b2038b2b1525efb",
            "potato256": "46067f7b6fb7fdc6e8feb0ae82c07a9377b7c2d2eeae07620f457c20bd24a14b"}
ATMOSPHERE = {
    1035: "75d1c00b5c56d62fece16eb37016078c5fbde09fcb7e75496be8a3a6d6f1a1ad",
    1048: "64cd27dbe3e56486d6a5e9ebf34b21136c46a2d4a55e26af4971626c5ade50eb",
}
EWEB = 0xB77455620B3FE7ED, PARTICLES
EWEB_LOADOUT = 0x68E80476C1C602F5, 0xAD9C6D9ED1E5E77A
SHARED_GREEN = 0x0534FF3653CC0CEE, PARTICLES
# MAIN extents required together by empire-tie-switch/src/asset_gate.h.
EWEB_ASSETS = {
    SHARED_GREEN: "f0e602df9b25cf35f80c7dd3c07739d572f3bcc2f99d14aaf39a391f984be8f6",
    EWEB: "20c746fddd887a9cbcb47ecd5e24326997d0d69dfc85bbac8039add29300059b",
    EWEB_LOADOUT: "7e9c0e41bf5b7c158ed23a70e0e1678bb8070bcdff05288e2d207073194ff0c0",
    (0x0E977C49DB7604F9, 0xE0A48D0BE9A7453F): "cb6b995dcbeed6fecc3e985d173dc56fb654f421537b74b30f5aa3df0a9e2e16",
    (0xDB66F264F91DA01F, MATERIAL): "71e5a8a213efee63aca5d3c620a2b9d9062d84f3d825b63ae67f22b0d6a56678",
    (0x1E07DC31D7A517C5, MATERIAL): "5c1c94813299b441f2933bb73a9346f5dc2b7918ce2b35cce34b74270bf81c2b",
}
# The old particle and materials also pass the dominant-channel tint test.
RELAY_R61 = {
    (0xBDAB1D123CB4B577, PARTICLES): "b54fb5a550136c1a8e0e2adced4ddcb9aab119d08ba191a7c86e57c484d1992e",
    (0x616A7DD97B32A9D9, MATERIAL): "e5f48e01bab63cdb7386308f934ff1b37d3fc8d985aaf6f821b41514fad6604c",
    (0x93C73A6607B67D67, MATERIAL): "feb1b18615543dd8ded0d788158c23efdc0da09fb927511a3dfc51bbdcfc91dc",
}
# Archive identity only. No assertion about live shell color, event timing or release status.
RELAY_R60 = {
    (0xBDAB1D123CB4B577, PARTICLES): "e74439d2aea0f63058f2ad245e524fed73bfe473c9350f798f285d9c967b5379",
    (0x616A7DD97B32A9D9, MATERIAL): "58c0139e8ae2e6d0275d0daa769dfa4485da26eb414e5531bb3f730391a43bf7",
    (0x93C73A6607B67D67, MATERIAL): "0a78e0c764919e2f4c9f531417d8cbfc364553ba176aec3be8d6b41e7e7a525b",
}
SHELL_SHARED = {
    (0x7ED1F941859987B4, 0xAD9C6D9ED1E5E77A): "67538478e3dd2c1a997f7fb3eae49907993050e1838351dfa627048896c8e4d5",
    (0x89D9029BD76599E6, 0xC4F0F4BE7FB0C8D6): "bc4ae5f48de1116ba1782a9dc9bc01cbb5c673396a3547492b2290dbe30368f0",
    (0xE78CA94F259277D9, MATERIAL): "57959071e0a619485279092e1cdfd5555a87fbca488c3e1602b4460ee74320b0",
}
SHELL_PINS = {
    "r62": SHELL_SHARED | {
        (0x274D3F4191C8320C, 0xE0A48D0BE9A7453F): "a483f9a895a24a5f31b009ca5bce365f0f56890fa7ac93170771388bc8f61ce3",
    },
    "r63": SHELL_SHARED | {
        (0x046D4441A6DAE0A9, 0xAD9C6D9ED1E5E77A): "6cf08f404800f56d2db65400318adbed68d443a3387264e8c273e225608d1084",
        (0xC6E942A840EF3E09, 0xE0A48D0BE9A7453F): "1320f14099fa434d258e79c0c737c22b672c597415c0942c86d06444805551fb",
    },
}
# Both r65 variants retain the sphere03 mesh. At 512 and 256 the two
# packages and material use the reduced aliases already in the pack.
R65_LOW_PINS = SHELL_PINS["r63"] | {
    (0x046D4441A6DAE0A9, 0xAD9C6D9ED1E5E77A): "b07e1fd99b50acc286caa7551403bf6de64777bdaea294b24b83b5d59dc8d7b6",
    (0x7ED1F941859987B4, 0xAD9C6D9ED1E5E77A): "bf0d5e58c555b774f68041e8a01b28c21e4e31fb4517d80c80cabb2ab1e186cc",
    (0xE78CA94F259277D9, MATERIAL): "73212309e90fef7921369a8db7106cab0f441679ff0702fccf94050fe28a8ac3",
}
R65_LOW_MAIN = 58512, "173d923cfd5db7ce72c7ea510a2454f13eee93dc34a4dbccda3c72925a67fe04"
SHELL_KEYS = set().union(*SHELL_PINS.values(), R65_LOW_PINS)
SHELL_MAIN = {
    "r62": (31040, "d8d0ebb41858e96f64779fb3b9942da27c1af1c2a5a1d0c8e70af54fce00b9b0"),
    "r63": (58448, "0cafb01c1ec2bdf18129a17891e2239228ba66c5bad98cf53c37b3d615116080"),
}
SHELL_GPU = 317056, "08385919db7c498de4b162a74ac3fb14f4d15e237bf31132460d1a9e6beb9db2"
SHELL_ARCHIVE = "9ba626afa44a3aa3.patch_1051"
DOME = {
    0x438301BC21965F45: (1772, {12092: 0x4D66532712E63799, 23328: 0x2186E5B4FC0374BE, 26064: 0x2186E5B4FC0374BE}),
    0xBDAB1D123CB4B577: (1264, {8036: 0x288933897138A1F0, 5784: 0x7AA7D0DDCF913278}),
}
TINTS = {0x4D66532712E63799: 1484, 0x2186E5B4FC0374BE: 1292, 0x288933897138A1F0: 704, 0x7AA7D0DDCF913278: 712}
CRIMSON = {k: V.murmur64(f"content/empire_r58/fx12/materials/{k:016x}_crimson") for k in TINTS}
FX12_PACKAGE = 0xFE0DB34AC2B9AC61, 0xAD9C6D9ED1E5E77A
TEXTURE = 0xCD4238C6A0C69E32
FX12_TEXTURES = {
    0x4D66532712E63799: (0xC50E6CB73384E90A, 0xB08A6CA79C87B378, 0xE079507242AA556A),
    0x2186E5B4FC0374BE: (0x3516EACAE65D8D75, 0xE06923386F98966A, 0xF71196DB27B52A25, 0xC985B6D27A2CF931),
    0x288933897138A1F0: (0x300A2845E596815E, 0xBBB618745407CFB6),
    0x7AA7D0DDCF913278: (0x3B954D48597D6083, 0xDCB13BA86714ED32),
}
PRIVATE_TEX = {key: V.murmur64(f"content/empire_r58/fx12/textures/{key:016x}")
               for textures in FX12_TEXTURES.values() for key in textures}
# Hash the logical BINK and WEM extents, excluding alignment and adjacent assets.
FILM = {
    False: ("df091b53441b89214c294f9c043a04ba87745a7ac73816fe1776e1fa5ffe2368",
            "00789904829540e7039af011c627f3a84ee4034f890f2a7b08386950acc867d8"),
    True: ("90fc8df0abfee0891ed6329b0ee2c3fd6e9ebf5b33b97d4ca498e9b742ec849e",
           "b05caa1f74ece061ba042caa6e00ef46c1b3c4683ee26230014e0c1e21387af2"),
}


def require(value, message):
    if not value:
        raise ValueError(message)


def voice_list(proof, peaks, destination, mode):
    """Keep event aliases, native fallbacks and distinct silent states visible to reviewers."""
    counts = Counter()
    with gzip.open(destination, "wt", encoding="utf-8", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(("mode", "bank", "owner", "sound", "media", "eventIds", "bus", "stream", "streamOwner",
                         "state", "sha256", "peakPCM16", "listening"))
        for key, bank in proof["banks"].items():
            name = bank["name"]
            if not (V.is_vo_or_exertion_bank(name, int(key, 16)) or "seaf" in name.lower()):
                continue
            events = defaultdict(list)
            for event, row in bank["events"].items():
                for oid in row["sounds"]:
                    events[oid].append(event)
            for oid, sound in bank["sounds"].items():
                if sound["state"] == "NON_MEDIA":
                    continue
                counts[sound["state"]] += 1
                digest = sound["sha256"]
                writer.writerow((mode, name, bank["winner"], oid, sound["source"], " ".join(map(str, events[int(oid)])),
                                 json.dumps(sound["bus"]), sound.get("stream"), sound.get("owner"),
                                 sound["state"], digest, peaks[digest], "pending"))
    return counts


def hmg_events(bank, empire):
    chunks = V.A.chunks(bank)
    graph = V.B.parse_hirc_v154(chunks[b"HIRC"])
    media = V.A.media(chunks)
    ids = [*TUNED, 780946295]
    aliases = {mid: {key for key, raw in media.items() if raw == media[mid]} for mid in ids}
    events = defaultdict(list)
    direct = defaultdict(list)
    for eid in graph["events"]:
        leaves = V.B.event_media_sounds(eid, graph["events"], graph["play_actions"],
                                         graph["children_of"], graph["sounds_by_oid"])
        mids = {graph["sounds_by_oid"][oid]["src_id"] for oid in leaves}
        for mid in ids:
            if mid in mids:
                direct[mid].append(f"{eid:08x}")
            if mids & aliases[mid]:
                events[mid].append(f"{eid:08x}")
    if not empire:
        require(all(direct[mid] == ["825e6711"] for mid in TUNED), "Tuned HMG event changed")
        require(direct[780946295] == ["91cfe70a"], "Separate HMG event changed")
        require(sum(len(aliases[k]) for k in TUNED) == 21, "HMG variant alias count changed")
    return {mid: dict(sha256=V.sha256_bytes(media[mid]), directEvents=direct[mid], sharedWaveformEvents=events[mid],
                      aliases=sorted(aliases[mid])) for mid in ids}


def validate_dome(resources, empire):
    colors = {}
    for particle, (offset, links) in DOME.items():
        raw = resources[particle, PARTICLES]
        colors[f"{particle:016x}"] = struct.unpack_from("<3f", raw, offset)
        for off, material in links.items():
            target = CRIMSON[material] if empire else material
            require(struct.unpack_from("<Q", raw, off)[0] == target, f"Wrong dome material {particle:x}/{off}")
            colors[f"{target:016x}"] = struct.unpack_from("<3f", resources[target, MATERIAL], TINTS[material])
    for key, (red, green, blue) in colors.items():
        require(red > max(blue, green) if empire else blue > max(red, green), f"Wrong dome tint {key}")
    return colors


def relay_textures(resources, empire):
    if empire:
        package = resources[FX12_PACKAGE]
        require(V.sha256_bytes(package) == "708fa3d02f82d449024d359866cadf880ddfce4609593642396d9fd1ca53c210",
                "Unreviewed FX-12 package")
        entries = set(struct.iter_unpack("<QQ", package[16:]))
        expected = {(PARTICLES, k) for k in DOME} | {(MATERIAL, k) for k in CRIMSON.values()}
        expected.update((TEXTURE, k) for k in PRIVATE_TEX.values())
        require(expected | {RELAY_BANK[::-1]} <= entries, "Missing FX-12 visual or audio dependency")
    else:
        require(FX12_PACKAGE not in resources and not any((k, MATERIAL) in resources for k in CRIMSON.values()),
                "Unexpected Empire FX-12 override in Clones")
    textures = {}
    for material, keys in FX12_TEXTURES.items():
        data = resources[CRIMSON[material] if empire else material, MATERIAL]
        count, = struct.unpack_from("<I", data, 64)
        mapped = tuple(PRIVATE_TEX[k] if empire else k for k in keys)
        require(count == len(mapped) and struct.unpack_from(f"<{count}Q", data, 136+4*count) == mapped,
                "FX-12 texture bindings changed")
        for original, key in zip(keys, mapped):
            parts = resources[key, TEXTURE]
            require(parts[0][192:196] == b"DDS " and parts[2], "Missing FX-12 texture data")
            textures[f"{original:016x}"] = [V.sha256_bytes(p) for p in parts]
    return textures


def intro_summary(resources, empire):
    movie, audio = resources[MOVIE], resources[INTRO_AUDIO]
    require((V.sha256_bytes(movie), V.sha256_bytes(audio)) == FILM[empire], "Movie/audio pair changed")
    frames, num, den = struct.unpack_from("<I", movie, 8)[0], *struct.unpack_from("<II", movie, 28)
    graph = V.B.parse_hirc_v154(V.A.chunks(resources[INTRO_BANK])[b"HIRC"])
    intro = graph["sounds_by_oid"][628788775]
    require(intro["src_id"] == 193288922 and intro["bits"] & 1 and intro["stype"] in (1, 2),
            "Intro sound route changed")
    require(movie[:4] == b"KB2n" and struct.unpack_from("<I", movie, 4)[0] + 8 == len(movie)
            and struct.unpack_from("<2I", movie, 20) == (1920, 1080) and num == 24 and den == 1
            and frames == (912 if empire else 1824), "Wrong Bink movie timing")
    require(V.sha256_bytes(resources[INTRO_BANK]) == "1121100ad0ee7c49ce4bbb3f8e5dcba916d96bc54d76ae8770d7007b5512abf8"
            and V.murmur64("content/audio/us/193288922") == INTRO_AUDIO[0]
            and 628788775 in V.B.event_media_sounds(212772244, graph["events"], graph["play_actions"],
                                                     graph["children_of"], graph["sounds_by_oid"]),
            "Intro Wwise event no longer reaches its soundtrack")
    seconds = V.voice_seconds(audio)
    require(seconds and abs(seconds - frames*den/num) < den/num, "Movie and WEM lengths differ")
    captions = resources[CAPTIONS]
    n, lang = struct.unpack_from("<II", captions, 8)
    require(lang == 0x03F97B57 and n <= (len(captions)-16)//8, "Wrong caption table")
    ids = struct.unpack_from(f"<{n}I", captions, 16)
    require(ids.count(0xE7E443A0) == 1, "Missing or duplicate recruitment key")
    offset, = struct.unpack_from("<I", captions, 16+4*(n+ids.index(0xE7E443A0)))
    caption = captions[offset:captions.index(b"\0", offset)]
    require(V.sha256_bytes(caption) == CAPTION_HASH[empire], "Unexpected underlying timed caption")
    return dict(movieSeconds=frames*den/num, filmPair=FILM[empire], frames=frames, fps=num/den,
                wemSeconds=seconds, eventId=212772244, soundId=628788775, mediaId=193288922,
                recruitmentTextPresent=True, captionSha256=CAPTION_HASH[empire],
                liveCaptionSuppressionVerified=False)


def selection_summary(resources, empire):
    data = resources[PICKER]
    n, lang = struct.unpack_from("<II", data, 8)
    require(lang == 0x03F97B57, "Wrong text language")
    keys = struct.unpack_from(f"<{n}I", data, 16)
    offsets = struct.unpack_from(f"<{n}I", data, 16+4*n)
    text = {k: data[o:data.index(b"\0", o)].decode("utf-8") for k, o in zip(keys, offsets)}
    labels = [text[k] for k in SLOTS]
    require(V.sha256_bytes(resources[RELAY_BANK]) == "f2aec2edce8c9f35cc02a8dc053d58080d236820fecb1a742a01e183cd37c4de",
            "Relay calibration bank changed")
    return dict(**intro_summary(resources, empire), domeRGB=validate_dome(resources, empire),
                relayTextures=relay_textures(resources, empire), archiveVoicePicker=labels, needsSlot4Bridge=empire and "death trooper" in labels[3].lower(),
                hmg=hmg_events(resources[HMG_BANK], empire))


def shell_payload(revision, tier):
    if revision == "r65":
        if tier in ("reduced512", "potato256"):
            return R65_LOW_PINS, R65_LOW_MAIN
        require(tier in ("full", "lighter", "reduced1024"), "Unknown r65 texture profile")
        revision = "r63"
    elif revision in ("r66", "r67", "r68", "r69", "r70", "r71", "r72"):
        if tier == "potato256":
            return R65_LOW_PINS, R65_LOW_MAIN
        require(tier in ("full", "lighter", "reduced1024", "reduced512"), f"Unknown {revision} texture profile")
        revision = "r63"
    return SHELL_PINS.get(revision, {}), SHELL_MAIN.get(revision)


def shell_selection(by_name, chosen, revision, tier=None):
    pins, main = shell_payload(revision, tier)
    require(main, "Unreviewed relay shell")
    for suffix, pin in (("", main), (".stream", (0, hashlib.sha256(b"").hexdigest())),
                        (".gpu_resources", SHELL_GPU)):
        f = by_name.get(SHELL_ARCHIVE + suffix)
        require(f and (f["size"], f["sha256"]) == pin, "Wrong relay shell archive")
    require(SHELL_KEYS.intersection(chosen) == pins.keys()
            and all(chosen[k][1] == SHELL_ARCHIVE for k in pins), "Wrong relay shell owner")


def check_effects(raw, empire, version, tier=None):
    revision = version.rsplit("-", 1)[-1]
    shell = shell_payload(revision, tier)[0] if empire else {}
    require(SHELL_KEYS.intersection(raw) == shell.keys(), "Unexpected relay shell providers")
    if not empire or version.endswith("-r59"):
        require(EWEB not in raw and EWEB_LOADOUT not in raw, "Unexpected private E-Web appearance")
        return False
    require(revision in ("r60", "r61", "r64") or shell, "Unreviewed Empire effect revision")
    pins = EWEB_ASSETS | (RELAY_R61 if revision == "r61" else {})
    if revision == "r64" or shell:
        pins.update(RELAY_R60)
    if shell:
        pins.update(shell)
        pins[(0xBF6C75E150316E2A, MATERIAL)] = "3fe757c9e0534c67feac15be2ea3c8ca9bc41a7a3c2ee95726c0dae973706818"
    for key, digest in pins.items():
        require(key in raw and V.sha256_bytes(raw[key]) == digest, f"Effect dependency changed: {key[0]:016x}")
    return True


def catalog_content(entry, roots, peaks, out):
    path = Path(entry["catalog"])
    require(V.sha256_bytes(path.read_bytes()) == entry["catalogSha256"], "Changed catalog")
    pack = json.loads(path.read_bytes())["pack"]
    empire = any("empire" in f["modes"] for f in pack["files"])
    prefix = "empire" if empire else "clones"
    wanted = {MOVIE, INTRO_AUDIO, INTRO_BANK, RELAY_BANK, HMG_BANK, PICKER, CAPTIONS}
    wanted.update((k, PARTICLES) for k in DOME)
    wanted.add(FX12_PACKAGE)
    wanted.update((k, TEXTURE) for k in (*PRIVATE_TEX, *PRIVATE_TEX.values()))
    wanted.update((k, MATERIAL) for k in (*CRIMSON.values(), *TINTS))
    mains = {f["sha256"]: f["size"] for f in pack["files"] if f["name"].split("_")[-1].isdigit()}
    paths = V.resolve_blob_index(mains, roots)
    cover = set()
    require(entry["version"] == pack["version"], "Catalog version mismatch")
    if empire:
        for sha in ATMOSPHERE.values():
            require(sha in paths, "Missing atmospheric palette")
            cover.update(r[:2] for r in V.parse_directory(paths[sha]) if r[1] in (PARTICLES, MATERIAL))
    wanted.update(cover)
    wanted.add(GONK)
    wanted.update(EWEB_ASSETS)
    wanted.update(SHELL_KEYS)
    wanted.update(RELAY_R61)
    revision = pack["version"].rsplit("-", 1)[-1]
    has_shell = empire and (revision in SHELL_PINS or revision in ("r65", "r66", "r67", "r68", "r69", "r70", "r71", "r72"))
    tables = {}
    for sha in mains:
        p = paths[sha]
        with p.open("rb") as file:
            require(hashlib.file_digest(file, "sha256").hexdigest() == sha, f"MAIN changed: {sha}")
        tables[sha] = [r for r in V.parse_directory(p) if r[:2] in wanted]

    selectors, streams, stack_index = {}, {}, {}
    for tier, mode, opts in V.enumerate_180_selectors(empire):
        selector = f"{tier}/{mode}/{','.join(sorted(opts))}"
        files = V.selection_entries(pack, tier, mode, opts)
        require(V.selection_digest(files) == entry["selectionHashes"][selector], f"Changed selection {selector}")
        by_name = {f["name"]: f for f in files}
        chosen = {}
        for f in sorted((f for f in files if f["name"].split("_")[-1].isdigit()),
                        key=lambda x: int(x["name"].split("_")[-1])):
            for row in tables[f["sha256"]]:
                key = row[:2]
                if key[1] == TEXTURE:
                    if empire and key[0] not in PRIVATE_TEX.values():
                        continue
                    require((key[0] in PRIVATE_TEX.values()) == empire, "Wrong mode for FX-12 texture")
                    parts = []
                    for i, suffix in enumerate(("", ".stream", ".gpu_resources")):
                        src = by_name[f["name"] + suffix]
                        if row[7+i]:
                            streams[src["sha256"]] = src["size"]
                            parts.append((src["sha256"], row[2+i], row[7+i]))
                        else:
                            parts.append(None)
                    ref = tuple(parts)
                elif key == GONK:
                    src = by_name[f["name"] + ".gpu_resources"]
                    streams[src["sha256"]] = src["size"]
                    ref = src["sha256"], row[4], row[9]
                elif key in (MOVIE, INTRO_AUDIO):
                    src = by_name[f["name"] + ".stream"]
                    streams[src["sha256"]] = src["size"]
                    ref = src["sha256"], row[3], row[8]
                else:
                    ref = f["sha256"], row[2], row[7]
                chosen[key] = ref, f["name"]
        if empire:
            if has_shell:
                shell_selection(by_name, chosen, revision, tier)
                streams[SHELL_GPU[1]] = SHELL_GPU[0]
            owners = Counter(int(chosen[k][1].split("_")[-1]) for k in cover)
            require(owners == {1035: 174, 1048: 46, 1049: 2}, "Unexpected atmospheric effect winner")
            require(all(by_name[chosen[k][1]]["sha256"] == ATMOSPHERE[i]
                        for k in cover if (i := int(chosen[k][1].split("_")[-1])) in ATMOSPHERE),
                    "Changed atmospheric patch")
        sig = tuple(sorted(chosen.items()))
        key = stack_index.setdefault(sig, len(stack_index))
        selectors[selector] = {"content": key}
    paths.update(V.resolve_blob_index(streams, roots))
    if has_shell:
        gpu = paths[SHELL_GPU[1]].read_bytes()
        require((len(gpu), V.sha256_bytes(gpu)) == SHELL_GPU, "Wrong relay shell geometry")

    @cache
    def read_extent(sha, offset, count):
        with paths[sha].open("rb") as f:
            f.seek(offset)
            data = f.read(count)
        require(len(data) == count, f"Truncated extent {sha}")
        return data

    evidence = {}
    for sig, key in stack_index.items():
        raw = {k: (tuple(read_extent(*p) if p else b"" for p in ref) if k[1] == TEXTURE else read_extent(*ref))
               for k, (ref, owner) in sig}
        tiers = {s.split("/")[0] for s, row in selectors.items() if row["content"] == key}
        require(tiers, "No selectors for this effect stack")
        for tier in sorted(tiers):
            require_delta = check_effects(raw, empire, pack["version"], tier)
            require(V.sha256_bytes(raw[GONK]) == GONK_GPU.get(tier, GONK_GPU["default"]),
                    "Wrong Gonk geometry")
        sources = {f"{k[0]:016x}": {"patch": owner, "sha256": V.sha256_bytes(b"".join(raw[k]) if k[1] == TEXTURE else raw[k])}
                   for k, (ref, owner) in sig}
        evidence[key] = dict(selection_summary(raw, empire), winners=sources, privateEweb=require_delta,
                             atmosphereOwners=owners if empire else {}, gonkGeometry=V.sha256_bytes(raw[GONK]))
    coverage = {}
    for i, stack in enumerate(entry["stackReports"]):
        modes = {s.split("/")[1] for s in stack["selectors"]}
        require(len(modes) == 1, "Mode ambiguous for voice evidence")
        mode = modes.pop()
        name = f"{prefix}-{mode}-{i}-voices.csv.gz"
        with gzip.open(stack["routing"]["file"]) as file:
            proof = json.load(file)
        # Recreate integer HIRC keys before canonical serialization.
        for table in ("duplicateEvents", "differentEmbeddedMedia", "mixedSilence"):
            proof[table] = {int(k): v for k, v in proof[table].items()}
        for bank in proof["banks"].values():
            integer_keys = ("events", "sounds")
            for table in integer_keys:
                bank[table] = {int(k): v for k, v in bank[table].items()}
        require(V.R.fingerprint(proof) == stack["routing"]["sha256"], "Routing evidence changed")
        coverage[name] = voice_list(proof, peaks, out / name, mode)
        for selector in stack["selectors"]:
            selectors[selector]["lineList"] = name
    require(len(selectors) == 180 and all("lineList" in x for x in selectors.values()), "Missing selector evidence")
    return dict(selectors=selectors, variants=evidence, voiceInventory=coverage,
                catalogSha256=entry["catalogSha256"],
                lineListSha256={name: V.sha256_bytes((out/name).read_bytes()) for name in coverage})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--audit", type=Path, required=True)
    parser.add_argument("--peak-cache", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--blob-root", type=Path, action="append", required=True)
    args = parser.parse_args()
    audit = json.loads(args.audit.read_bytes())
    require(audit["passed"] and audit["selectionCompared"] and audit["routesCompared"]
            and len(audit["catalogs"]) == 2, "Run the complete pinned routing gate first")
    args.out.mkdir(parents=True, exist_ok=False)
    peaks = json.loads(args.peak_cache.read_bytes())
    reports = {}
    for catalog in audit["catalogs"]:
        report = catalog_content(catalog, args.blob_root, peaks, args.out)
        reports[catalog["version"]] = report
        print(catalog["version"], len(report["selectors"]), "selectors", len(report["variants"]), "variants", flush=True)
    by_tier = {}
    for pack in reports.values():
        for selector, row in pack["selectors"].items():
            tier = selector.split("/")[0]
            textures = pack["variants"][row["content"]]["relayTextures"]
            require(by_tier.setdefault(tier, textures) == textures, f"FX-12 texture mismatch at {tier}")
    (args.out / "content.json").write_text(json.dumps({"packs": reports, "runtimeAccepted": False}, indent=2),
                                           encoding="utf-8")


if __name__ == "__main__":
    main()
