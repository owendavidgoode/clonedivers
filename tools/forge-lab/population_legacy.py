"""Replay archived Dec 6 G04 bands. Never load a prebuilt harness DLL."""
import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
OLD = "f76e3422d7421dd8035fc9d5c94a660ff85b06d6"
FIXTURES = {
    "mc_sim.py": "16968cb8be2fd7dbae9360c10e6552b0549fcea4e7fc3b1b9a328fddfd6c6dc3",
    "chaos_sim_core.c": "b670457368c3cf3c69fcb23e4bc0b5b62f7039c3b560243c4ec3ce4d74309f6d",
    "sim-report.json": "4653de7186feddd7230c4ddf54bb4171fdfe8a5d7649fccea9ad26f5c0bc6576",
    "calibrate.py": "e01c02a71d933ff3ea9888a2329216760fc0f614b8c3b38beaef3fb169ec3a5f",
}
HEADERS = ["forge-mods/chaos-invasions/src/" + h for h in
           ("city_scratch.h", "policy.h", "ultrakill_d12.h", "clonedivers_host_options.h")]
HEADERS.append("forge-mods/shared/clonedivers_em_layout.h")


def digest(data):
    return hashlib.sha256(data).hexdigest()


def replay(archive, out, zig, sdk):
    if out.is_relative_to(ROOT):
        raise ValueError("Place results outside the checkout")
    out.mkdir(parents=True, exist_ok=False)
    for name, expected in FIXTURES.items():
        data = (archive / name).read_bytes()
        if digest(data) != expected:
            raise ValueError(f"unrecognized archive fixture {name} {digest(data)}")
        (out / name).write_bytes(data)
    spec = importlib.util.spec_from_file_location("legacy_model", out / "mc_sim.py")
    model = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(model)
    original = json.loads((out / "sim-report.json").read_bytes())
    if original["compiled_policy_version"] != "0.5.50" or not original["use_compiled_d12_ratio"]:
        raise ValueError("archive identity mismatch")
    result = {"archive": FIXTURES, "git_old": OLD, "seed_range_inclusive": [10000, 10099],
              "scope": "Historical C adapter, Clones, 900 seconds, original calibration and equipment assumptions. "
                       "This does not simulate the current physical scheduler, updated air assets or viewer positions.",
              "compiler": subprocess.check_output([zig, "version"], text=True).strip()}
    for label in ("historical", "current_adapter"):
        run = out / label
        run.mkdir()
        headers = {}
        for path in HEADERS:
            data = (subprocess.check_output(["git", "show", OLD + ":" + path], cwd=ROOT)
                    if label == "historical" else (ROOT / path).read_bytes())
            headers[path] = digest(data)
            (run / Path(path).name).write_bytes(data)
        source = (out / "chaos_sim_core.c").read_text()
        if label == "current_adapter":
            # The old jobs have no delivery IDs or due dates. Preserve all values
            # using designated initializers and provide the new age argument.
            before = "ChaosSpawnQueuePopEligible(&queue, allow_bg, &job)"
            old_job = "ChaosSpawnJob jb = {(uint8_t)chosen, 0u, 1u, 0u, 0u, {0}, {0}, 0.0f};"
            if source.count(before) != 1 or source.count(old_job) != 2:
                raise ValueError("unexpected API drift")
            source = source.replace(before, "ChaosSpawnQueuePopEligible(&queue, allow_bg, (double)t, &job)")
            source = source.replace(old_job, "ChaosSpawnJob jb = {.faction=(uint8_t)chosen, .is_wave_overflow=1u};")
        (run / "chaos_sim_core.c").write_text(source, encoding="utf8")
        model.HERE = run
        model.CHAOS_SRC = model.SHARED_SRC = run
        model.HELLFORGE_SRC_SDK = sdk
        model.find_zig = lambda: zig
        lib = model.load_sim_lib(force_rebuild=True)
        ver = lib.chaos_sim_compiled_policy_version().decode()
        sims = model.run_900_sweep(lib, original["calibration"]["calibrated_hazards"],
                                   model.TUNED_CONSTANTS, use_compiled_d12_ratio=True)
        sims.pop("elapsed_seconds")
        if len(sims["cells"]) != 9 or sims["total_missions"] != 900:
            raise ValueError("incomplete 900-seed matrix")
        if label == "historical":
            frozen = dict(original["tuned_c50"])
            frozen.pop("elapsed_seconds")
            if sims != frozen or ver != "0.5.50":
                (out / "mismatch.json").write_text(json.dumps(sims, indent=2))
                raise ValueError("archived cells or bands not reproduced")
        result[label] = {"version": ver, "headers": headers, "adapter_sha256": digest(source.encode()),
                         "dll_sha256": digest((run / "chaos_sim_core.dll").read_bytes()), **sims}
        print(label, ver, sims["grade"]["passed_count"], "of 8")
    (out / "replay.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf8")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--archive", type=Path, required=True)
    p.add_argument("--out", type=Path, required=True)
    p.add_argument("--zig", type=Path, required=True)
    p.add_argument("--sdk", type=Path, required=True)
    args = p.parse_args()
    sys.dont_write_bytecode = True
    replay(args.archive.resolve(), args.out.resolve(), args.zig.resolve(), args.sdk.resolve())
