"""Private, offline verification of corrected lines, previews and pilot fallback. No audio output."""
import argparse
from collections import Counter
import csv
import gzip
import hashlib
import importlib
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
V = importlib.import_module("verify-wwise-audibility")
REPAIR = importlib.import_module("repair-extraction-voices")
SOURCES = (
    ("patch_1032", "p1032_streams", "patches/shared/9ba626afa44a3aa3.patch_1032", 154),
    ("patch_1033", "p1033_streams", "patches/shared/9ba626afa44a3aa3.patch_1033", 27),
    ("clones_patch_33_overlay", "clones_p33_streams", "clones-voices-r26-overlay/9ba626afa44a3aa3.patch_47", 49),
)


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def digest(path):
    with path.open("rb") as fp:
        return hashlib.file_digest(fp, "sha256").hexdigest()


def voice_sources(root, manifest):
    summary = root/"voices_r55_summary.json"
    require(digest(summary) == "9a5257b550378f17c6b5fbd15c6d8e5847bd102a9c0f153527db346da3f67508"
            and digest(manifest) == "32f871bc656dbde60d8c164d0301c669d289bb2ef1e8229eccad37521d8e4aa5",
            "Unknown donor metadata")
    original = json.loads(summary.read_bytes())
    actors = json.loads(manifest.read_bytes())
    fourth = {key.split(".")[0] for key in actors["slot4_clean_sources"]}
    previews = {row["streamKey"].split(".")[0] for rows in actors["armory_preview_map"].values() for row in rows}
    require(len(fourth) == 785 and len(previews) == 103 and len(fourth & previews) == 28, "Preview inventory changed")
    changes = {"empire": {}, "clones": {}}
    for key, field, relative, total in SOURCES:
        data = original[key]
        main, stream = root/relative, root/(relative+".stream")
        require(digest(main) == data["main_sha256"] and digest(stream) == data["stream_sha256"],
                "Donor archive changed")
        jobs = {sid: job for job in original["jobs"] for sid in job[field]}
        require(len(jobs) == total, "Wrong number of corrected recordings")
        empire = key.startswith("patch_")
        updates = changes["empire" if empire else "clones"]
        wanted = set(jobs)
        if empire:
            wanted |= fourth if key == "patch_1033" else previews-fourth
        with stream.open("rb") as fp:
            for row in V.parse_directory(main):
                sid = f"{row[0]:016x}"
                if row[1] != V.STREAM or sid not in wanted:
                    continue
                fp.seek(row[3])
                raw = fp.read(row[8])
                require(len(raw) == row[8] and sid not in updates, "Bad donor media extent")
                job = jobs.get(sid, {})
                updates[sid] = dict(sha256=hashlib.sha256(raw).hexdigest(), donor=key,
                                    review=job.get("reasons", []), job=job.get("job_id"),
                                    preview=empire and sid in previews, slot4=empire and sid in fourth)
        require(wanted <= updates.keys(), "Missing donor stream")
    return changes


def verify_list(rows, mode, sources):
    changes = sources["empire" if mode == "empire" else "clones"]
    fallback = {f"{sid:016x}": digest for _, sid, digest in REPAIR.TARGETS.values()}
    found, pilot = set(), []
    for row in rows:
        sid = row["stream"]
        if sid in changes:
            src = changes[sid]
            require(row["sha256"] == src["sha256"] and row["state"] == "CUST_AUD",
                    f"{mode} changed or shadowed voice {sid}")
            if src["slot4"]:
                require(row["streamOwner"].endswith(".patch_1033"), "Unverified fourth voice source")
            found.add(sid)
        if row["bank"].endswith(("/Radio_Shuttle_Pilot_VO", "/Radio_Extraction_Pilot_VO")):
            if sid in fallback and mode != "empire":
                require(row["sha256"] == fallback[sid] and row["state"] == "VAN_AUD"
                        and row["streamOwner"] == "native", "Missing original extraction recording")
            else:
                require(row["state"] == "CUST_AUD" and int(row["peakPCM16"]) > 512, "Pilot neighbor changed")
            pilot.append(row)
    require(found == changes.keys(), f"Unrouted voice streams in {mode}")
    require(len(pilot) == 44 and all(sum(r["stream"] == key for r in pilot) == 2 for key in fallback),
            "Expected three abort calls in both pilot banks")
    return dict(mode=mode, covered=len(found), pilotStates=dict(Counter(r["state"] for r in pilot)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("content", "r55", "manifest", "out"):
        parser.add_argument("--"+flag, type=Path, required=True)
    args = parser.parse_args()
    require(not args.out.exists(), "Supply a fresh local receipt path")
    sources = voice_sources(args.r55, args.manifest)
    content = json.loads((args.content/"content.json").read_bytes())
    results = {}
    for pack in content["packs"].values():
        for name in pack["voiceInventory"]:
            require(name == Path(name).name, "Invalid inventory location")
            with gzip.open(args.content/name, "rt", encoding="utf-8") as fp:
                rows = list(csv.DictReader(fp))
            mode, = {row["mode"] for row in rows}
            results[name] = verify_list(rows, mode, sources)
    require(len(results) == 9, "Incomplete voice coverage")
    jobs = {r["job"] for pack in sources.values() for r in pack.values() if r["job"]}
    require(len(jobs) == 170, "Incomplete correction list")
    report = dict(inventory=results, correctionJobs=len(jobs), sources=sources, listeningAccepted=False)
    with args.out.open("x", encoding="utf-8") as fp:
        json.dump(report, fp, indent=2)
    print("170 revisions, 103 preview streams and 785 fourth-slot sources verified across nine inventories")


if __name__ == "__main__":
    main()
