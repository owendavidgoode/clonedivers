"""Run with python -B -m unittest test_population_d10_d12_scale from forge-lab."""

from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import subprocess
import unittest

import population_d10_d12_scale as sim

SDK_HEADER_SHA256 = {
    "hellforge_mod.h": "91005938101737c189366b311ba5cebb979eacd23ccc6e92d2131085de5464cf",
    "hellforge_components.h": "7836aef6ae1e9ed5120adc579290d02961c1354b95868f0293dc8a3a1f234b57",
    "hellforge_content.h": "e2661f6f043848085a9c472b6340b468e19b650fafb379f5422ca4a6eaa22b3a",
    "hellforge_customization.h": "472b4aa6c08affae8d7ad64f5f4925b8f2a2f4c222b2ff2faa98c5cb51d940a0",
    "hellforge_functions.h": "a9a8a82439e9d9fe5149d57035b13554518ff587092abfa910b41debae74c1bf",
    "hellforge_globals.h": "52186d59ad75a5e0f6cfa601d9bfc9faa5e8a6e9542d2e4992ff9ec2c6bf4df0",
    "hellforge_net.h": "555fcb24f2639cb08f836633922a5165af16326395d1f2fa2e60d37ca98f07ee",
    "hellforge_overlay.h": "6079087dcc76701fb17279c46634327e83724e79920af7abbcadd688706c75b5",
    "hellforge_ui.h": "697fbba1a9f8dc615d315ec235c711e7a261d3d0d935dc8fd916637e566002dc",
}
DEFAULT_SDK_DIRS = (
    Path(r"C:\Users\goode\Clonedivers-QA\qa\r22-24\HellForge\app\sdk"),
    Path(r"C:\Users\goode\Clonedivers-QA\project\HellForge\app\sdk"),
    Path(r"D:\ClaudeWork\hellforge-0.5-probe\hf05\app\sdk"),
)
INCLUDE_RE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*"([^"\r\n]+)"', re.MULTILINE)


class Statistics(unittest.TestCase):
    def test_grid_is_balanced_and_paired(self) -> None:
        grid = sim.cases(300)
        self.assertEqual(len(grid), 108000)
        self.assertEqual(len(set(grid)), 108000)
        counts = Counter(c[:-1] for c in grid)
        self.assertEqual(len(counts), 360)
        self.assertEqual(set(counts.values()), {300})
        self.assertEqual(sum(c[6] == 2400 for c in grid), 54000)
        self.assertFalse(any(c[4] == 1 and c[5] for c in grid))
        for i in range(0, len(grid), 3):
            self.assertEqual(tuple(c[1] for c in grid[i:i+3]), sim.LEVELS)
            self.assertEqual(len({c[:1] + c[2:] for c in grid[i:i+3]}), 1)

    def test_nearest_rank(self) -> None:
        self.assertEqual(sim.describe(list(range(20, 0, -1))),
                         dict(n=20, min=1, p10=2, p50=10, mean=10.5, p90=18, p95=19, max=20))
        self.assertIsNone(sim.describe([])["p95"])
        self.assertEqual(sim.describe([4])["p10"], 4)

    def test_proportionality_requires_growth(self) -> None:
        for values, monotone, proportional in [((10, 15, 22.5), True, True),
                                                ((10, 11, 20), True, False),
                                                ((10, 10, 11), False, False),
                                                ((10, 9, 8), False, False)]:
            levels = [{k: {"mean": x} for k in sim.MEASURES} for x in values]
            row = sim.score(levels)["live"]
            self.assertEqual(row["monotone"], monotone)
            self.assertEqual(row["proportional"], proportional)


class Accounting(unittest.TestCase):
    case = (0, 12, 0, 0, 2, 1, 900, 50001)

    def record(self, change: int | None = None) -> str:
        fields = [9000, 3600, 30, 30, 20, 24, 6, 23, 2, 1, 10, 3, 4, 4, 0, 90]
        fields += [6, 5, 5, 2, 0, 5, 1, 1, 5]
        fields += [0, 0, 0, 121, 1, 1, 91, 1, 0]
        fields += [1] * 20 + [0] * 16 + [900, 2700, 450, 1800, 3600, 900]
        fields += [40, 44, 546, 0]
        if change is not None:
            fields[change] += 1
        return " ".join(map(str, self.case)) + " 3 12 | " + " ".join(map(str, fields))

    def test_reconcile(self) -> None:
        m, series = sim.parse(self.record(), self.case)
        self.assertEqual(m["foreign_pct"], 40)
        self.assertEqual((m["live"], m["near60"], m["near120"], m["duty_pct"]), (10, 1.5, 3.5, 75))
        self.assertEqual((m["popin"], m["visible"], m["non_drop"]), (12, 10, 24))
        self.assertEqual((m["species"], m["starve90"], m["starve120"]), (20, 2, 1))
        self.assertEqual(series["lull_s"], [3, 12])
        self.assertEqual(series["player60"], [1, 2])
        triple = [(0, d, 0, 0, 2, 1, 900, 50001) for d in sim.LEVELS]
        triple_records = [" ".join(map(str, c)) + self.record()[len(" ".join(map(str, self.case))):] for c in triple]
        summary = json.loads(json.dumps(dict(run={"reps": 1}, **sim.analyze(triple_records, triple))))
        reconcile_summary_episodes(self, summary, triple_records, triple)
        tampered = json.loads(json.dumps(summary))
        first_cell = next(iter(tampered["cells"]))
        tampered["cells"][first_cell]["live"]["mean"] += 0.5
        with self.assertRaises(AssertionError):
            reconcile_summary_episodes(self, tampered, triple_records, triple)
        valid_run = {"reps": 300, "missions": 108000, "replay_equal": 24, "controls_passed": 6, "arrival_controls": 4}
        controls_ok = "\n".join(EXPECTED_G04_CONTROLS) + "\n"
        scale_ok = "\n".join(EXPECTED_SCALE_CONTROLS) + "\n"
        self.assertEqual(len(assert_run_controls_and_grid(self, valid_run, controls_ok, scale_ok)), 108000)
        for bad_run in (
            dict(valid_run, reps=10**9),
            dict(valid_run, reps=150),
            dict(valid_run, missions=54000),
            dict(valid_run, controls_passed=5),
            dict(valid_run, arrival_controls=3),
        ):
            with self.subTest(bad_run=bad_run), self.assertRaises(AssertionError):
                assert_run_controls_and_grid(self, bad_run, controls_ok, scale_ok)
        dup_controls = "\n".join((EXPECTED_G04_CONTROLS[0], *EXPECTED_G04_CONTROLS[:-1])) + "\n"
        dup_scale = "\n".join((EXPECTED_SCALE_CONTROLS[0], *EXPECTED_SCALE_CONTROLS[:-1])) + "\n"
        with self.assertRaises(AssertionError):
            assert_run_controls_and_grid(self, valid_run, dup_controls, scale_ok)
        with self.assertRaises(AssertionError):
            assert_run_controls_and_grid(self, valid_run, controls_ok, dup_scale)
        sample_grid = sim.cases(1)[:24]
        sample_records = [" ".join(map(str, c)) + self.record()[len(" ".join(map(str, self.case))):] for c in sample_grid]
        lookup = dict(zip(sample_grid, sample_records, strict=True))
        assert_recorded_replay(self, lambda batch: [lookup[c] for c in batch], sample_grid, sample_records)
        drifted_records = list(sample_records)
        drifted_records[11] = drifted_records[11].replace("| 9000 ", "| 9001 ", 1)
        with self.assertRaises(AssertionError):
            assert_recorded_replay(self, lambda batch: [lookup[c] for c in batch], sample_grid, drifted_records)

    def test_reject_corruption(self) -> None:
        for index in (3, 4, 5, 7, 8, 9, 16, 17, 24, 34, 75):
            with self.subTest(index=index), self.assertRaises(ValueError):
                sim.parse(self.record(index), self.case)
        with self.assertRaises(ValueError):
            sim.parse(self.record(), self.case[:-1] + (9,))

    def test_provenance_verifies_production_sources(self) -> None:
        sdk_dir = resolve_sdk_dir()
        local_deps, sdk_names = transitive_includes(sdk_dir)
        direct_sdk = {"hellforge_mod.h", "hellforge_components.h", "hellforge_content.h"}
        if sdk_dir is not None:
            self.assertEqual(sdk_names, set(SDK_HEADER_SHA256))
        else:
            self.assertEqual(sdk_names, direct_sdk)
        local_without_sdk, sdk_without_sdk = transitive_includes(None)
        self.assertEqual(local_without_sdk, local_deps)
        self.assertEqual(sdk_without_sdk, direct_sdk)
        unrecorded = unrecorded_transitive_includes(local_deps)
        self.assertIn("forge-mods/chaos-invasions/tests/chaos_test.c", unrecorded)
        self.assertIn("forge-mods/chaos-invasions/tests/physical_sources.inc", unrecorded)
        self.assertIn("forge-mods/shared/clonedivers_em_layout.h", unrecorded)
        current = current_source_provenance()
        assert_source_provenance(self, current)
        assert_source_provenance(self, current, sdk_dir=None)
        with self.assertRaises(AssertionError):
            assert_source_provenance(self, current, sdk_dir=None, require_sdk=True)
        modes = ((sdk_dir, sdk_names), (None, sdk_without_sdk)) if sdk_dir is not None else ((None, sdk_without_sdk),)
        for mode_sdk_dir, expected_sdk in modes:
            baseline_sdk = {name: SDK_HEADER_SHA256[name] for name in expected_sdk}
            assert_source_provenance(self, current, sdk_digests=baseline_sdk, sdk_dir=mode_sdk_dir)
            for sdk_hdr in sorted(expected_sdk):
                drifted_sdk = dict(baseline_sdk, **{sdk_hdr: "0" * 64})
                with self.subTest(has_sdk=mode_sdk_dir is not None, sdk_hdr=sdk_hdr), self.assertRaises(AssertionError):
                    assert_source_provenance(self, current, sdk_digests=drifted_sdk, sdk_dir=mode_sdk_dir)
        blank_flood = ("\n" * 50_000) + '  #  include "policy.h"\n#include"nospace.h"\n#include_next "ignored.h"\n'
        self.assertEqual(INCLUDE_RE.findall(blank_flood), ["policy.h", "nospace.h"])
        with self.assertRaises(AssertionError):
            assert_source_provenance(
                self,
                current,
                sdk_digests={name: SDK_HEADER_SHA256[name] for name in direct_sdk},
                require_sdk=True,
            )
        for dep in ("forge-mods/chaos-invasions/tests/chaos_test.c",
                    "forge-mods/chaos-invasions/tests/physical_sources.inc",
                    "forge-mods/shared/clonedivers_em_layout.h"):
            drifted_inc = {rel: ("0" * 64 if rel == dep else sim.digest(sim.ROOT / rel)) for rel in unrecorded}
            with self.subTest(dep=dep), self.assertRaises(AssertionError):
                assert_source_provenance(self, current, include_digests=drifted_inc)
        with self.assertRaises(AssertionError):
            assert_source_provenance(self, dict(current, git="0" * 40))
        with self.assertRaises(AssertionError):
            assert_source_provenance(self, {k: v for k, v in current.items() if k != "git"})
        drifted = dict(current, production=dict(current["production"], **{"policy.h": "0" * 64}))
        with self.assertRaises(AssertionError):
            assert_source_provenance(self, drifted)
        missing_file = dict(current, production={k: v for k, v in current["production"].items() if k != "policy.h"})
        with self.assertRaises(AssertionError):
            assert_source_provenance(self, missing_file)
        extra_file = dict(current, production=dict(current["production"], **{"extra.h": "f" * 64}))
        with self.assertRaises(AssertionError):
            assert_source_provenance(self, extra_file)
        missing_section = {k: v for k, v in current.items() if k != "production"}
        with self.assertRaises(AssertionError):
            assert_source_provenance(self, missing_section)


def resolve_sdk_dir() -> Path | None:
    env_sdk = os.getenv("HELLFORGE_SDK")
    candidates = (Path(env_sdk), *DEFAULT_SDK_DIRS) if env_sdk else DEFAULT_SDK_DIRS
    return next((d for d in candidates if (d / "hellforge_mod.h").is_file()), None)


def transitive_includes(sdk_dir: Path | None) -> tuple[set[str], set[str]]:
    local_search = (sim.MOD / "src", sim.MOD.parent / "shared")
    seen_local: set[str] = set()
    seen_sdk: set[str] = set()
    queue: list[tuple[Path, bool]] = [(sim.C_SOURCE.resolve(), False), (sim.LOCK[0].resolve(), False)]
    while queue:
        cur, is_sdk = queue.pop()
        if is_sdk:
            if cur.name in seen_sdk:
                continue
            seen_sdk.add(cur.name)
        else:
            rel = cur.relative_to(sim.ROOT).as_posix()
            if rel in seen_local:
                continue
            seen_local.add(rel)
        for inc in INCLUDE_RE.findall(cur.read_text(encoding="utf-8", errors="replace")):
            # Mirror `zig cc -I sdk -I MOD/src -I shared`: the including file's own
            # directory always takes precedence over `-I` directories.
            same_dir = cur.parent / inc
            if same_dir.is_file():
                queue.append((same_dir.resolve(), is_sdk))
                continue
            if sdk_dir is not None and (sdk_dir / inc).is_file():
                queue.append(((sdk_dir / inc).resolve(), True))
                continue
            local_hit = next((base / inc for base in local_search if (base / inc).is_file()), None)
            if local_hit is not None:
                queue.append((local_hit.resolve(), False))
                continue
            inc_name = Path(inc).name
            if sdk_dir is None and inc_name in SDK_HEADER_SHA256:
                seen_sdk.add(inc_name)
                continue
            raise AssertionError(f"unresolved #include {inc!r} in {cur}")
    return seen_local, seen_sdk


def unrecorded_transitive_includes(local_deps: set[str]) -> list[str]:
    recorded = {
        sim.C_SOURCE.resolve().relative_to(sim.ROOT).as_posix(),
        *(p.resolve().relative_to(sim.ROOT).as_posix() for p in sim.LOCK),
        *(p.resolve().relative_to(sim.ROOT).as_posix() for p in (sim.MOD / "src").iterdir() if p.is_file()),
    }
    return sorted(local_deps - recorded)


def git_checked_out_digests(case: unittest.TestCase, git_rev: object, rel_paths: list[str]) -> dict[str, str]:
    case.assertIsInstance(git_rev, str)
    case.assertRegex(git_rev, r"^[0-9a-f]{40}$")
    anc = subprocess.run(["git", "merge-base", "--is-ancestor", git_rev, "HEAD"], cwd=sim.ROOT, capture_output=True)
    case.assertEqual(anc.returncode, 0, f"run git {git_rev} is not an ancestor of HEAD")

    def fetch_one(rel: str) -> tuple[str, str]:
        proc = subprocess.run(["git", "cat-file", "--filters", f"{git_rev}:{rel}"], cwd=sim.ROOT, capture_output=True)
        if proc.returncode != 0:
            raise AssertionError(f"{rel} missing at {git_rev}")
        return rel, sha256(proc.stdout).hexdigest()

    with ThreadPoolExecutor(min(8, max(1, len(rel_paths)))) as pool:
        return dict(pool.map(fetch_one, rel_paths))


def current_source_provenance() -> dict[str, object]:
    head = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=sim.ROOT, text=True).strip()
    return {
        "git": head,
        "simulator_sha256": sim.digest(sim.C_SOURCE),
        "runner_sha256": sim.digest(Path(sim.__file__)),
        "locked": {str(p.relative_to(sim.ROOT)): sim.digest(p) for p in sim.LOCK},
        "production": {p.name: sim.digest(p) for p in (sim.MOD / "src").iterdir() if p.is_file()},
    }


_UNSET = object()


def assert_source_provenance(
    case: unittest.TestCase,
    run: dict[str, object],
    include_digests: dict[str, str] | None = None,
    sdk_digests: dict[str, str] | None = None,
    sdk_dir: Path | None | object = _UNSET,
    require_sdk: bool = False,
) -> None:
    criteria_mod_sha = json.loads(sim.LOCK[2].read_text())["runtime"]["sha256"]["app/sdk/hellforge_mod.h"]
    case.assertEqual(SDK_HEADER_SHA256["hellforge_mod.h"], criteria_mod_sha)
    expected = current_source_provenance()
    for key in ("simulator_sha256", "runner_sha256", "locked", "production"):
        case.assertIn(key, run)
        case.assertEqual(run[key], expected[key])
    case.assertIn("git", run)
    resolved_sdk = resolve_sdk_dir() if sdk_dir is _UNSET else sdk_dir
    local_deps, needed_sdk = transitive_includes(resolved_sdk)
    if require_sdk:
        case.assertIsNotNone(resolved_sdk, "HellForge SDK headers required for provenance verification")
        case.assertEqual(needed_sdk, set(SDK_HEADER_SHA256))
    if sdk_digests is not None:
        actual_sdk = sdk_digests
    elif resolved_sdk is not None:
        actual_sdk = {name: sim.digest(resolved_sdk / name) for name in needed_sdk}
    else:
        actual_sdk = None
    if actual_sdk is not None:
        case.assertEqual(actual_sdk, {name: SDK_HEADER_SHA256[name] for name in needed_sdk})
    unrecorded = unrecorded_transitive_includes(local_deps)
    actual_includes = (
        include_digests
        if include_digests is not None
        else {rel: sim.digest(sim.ROOT / rel) for rel in unrecorded}
    )
    case.assertEqual(actual_includes, git_checked_out_digests(case, run["git"], unrecorded))


RESULT_SECTIONS = ("difficulty", "duration", "scorecard", "comparisons", "cells")
EXPECTED_G04_CONTROLS = (
    "PASS raw, factory moved/vanished/recycled, breach moved/dead/expired/cleared",
    "PASS blocked anchor, pre-touchdown loss, post-touchdown loss and duplicate drain",
    "PASS same-flight 6+2, small 2, no extra cargo/placement, shared loss and per-seat delay",
    "PASS six/seven Bug idle threshold, solo only and alternate excluded",
    "PASS 61/90/7200s NULL, 420/560 saturation, duplicate completion, unissued rollback, map boundary, generation and confirmed resumption",
    "PASS 25000 confirmed retirements, exact generation retained. OPEN finite tombstone limit 49152",
)
EXPECTED_SCALE_CONTROLS = (
    "PASS eight far-side jobs staggered 1.5 s and verified at emergence",
    "PASS strict height, ordinal and LOS boundaries",
    "PASS closed and restored D12 patrol valve",
    "PASS deferred TIMER carrier probe (8-seat and 3-seat) clamps retry to 2 s",
)


def assert_run_controls_and_grid(
    case: unittest.TestCase,
    run: dict[str, object],
    controls_text: str,
    scale_controls_text: str,
) -> list[sim.Case]:
    case.assertEqual(run.get("reps"), 300)
    case.assertEqual(run.get("missions"), 108000)
    case.assertEqual(run.get("replay_equal"), 24)
    case.assertEqual(run.get("controls_passed"), len(EXPECTED_G04_CONTROLS))
    case.assertEqual(run.get("arrival_controls"), len(EXPECTED_SCALE_CONTROLS))
    case.assertEqual(tuple(controls_text.splitlines()), EXPECTED_G04_CONTROLS)
    case.assertEqual(tuple(scale_controls_text.splitlines()), EXPECTED_SCALE_CONTROLS)
    return sim.cases(300)


def replay_indices(grid_len: int) -> list[int]:
    if grid_len < 24:
        raise AssertionError(f"grid too small for 24-case replay: {grid_len}")
    return [*range(11, -1, -1), *range(grid_len - 1, grid_len - 13, -1)]


def assert_recorded_replay(
    case: unittest.TestCase,
    runner,
    grid: list[sim.Case],
    records: list[str],
) -> None:
    case.assertEqual(len(records), len(grid))
    indices = replay_indices(len(grid))
    case.assertEqual(len(indices), 24)
    case.assertEqual(len(set(indices)), 24)
    expected = [records[i] for i in indices]
    case.assertEqual(runner([grid[i] for i in indices]), expected)
    case.assertEqual(runner([grid[i] for i in reversed(indices)]), list(reversed(expected)))


def reconcile_summary_episodes(
    case: unittest.TestCase,
    summary: dict[str, object],
    records: list[str],
    grid: list[sim.Case],
) -> None:
    recomputed = sim.analyze(records, grid)
    for section in RESULT_SECTIONS:
        case.assertIn(section, summary)
        case.assertEqual(summary[section], recomputed[section])


@unittest.skipUnless(os.getenv("SCALE_RESULTS"), "set SCALE_RESULTS for compiled integration tests")
class Validation(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.out = Path(os.environ["SCALE_RESULTS"])
        cls.result = json.loads((cls.out / "tuned_summary.json").read_text())

    def test_artifacts_and_controls(self) -> None:
        run = self.result["run"]
        grid = assert_run_controls_and_grid(
            self,
            run,
            (self.out / "controls.log").read_text(encoding="utf-8"),
            (self.out / "scale_controls.log").read_text(encoding="utf-8"),
        )
        for metric in sim.MEASURES:
            self.assertEqual(self.result["scorecard"][metric]["paired_d11_d10"]["n"], 36000)
            self.assertTrue(all(row[metric]["paired_d12_d11"]["n"] == 300
                                for row in self.result["comparisons"].values()))
        episodes_path = self.out / "episodes.txt"
        self.assertEqual(run["raw_sha256"], sim.digest(episodes_path))
        reconcile_summary_episodes(
            self,
            self.result,
            episodes_path.read_text(encoding="ascii").splitlines(),
            grid,
        )
        self.assertEqual(run["exe_sha256"], sim.digest(self.out / (sim.NAME + ".exe")))
        assert_source_provenance(self, run, require_sdk=True)
        self.assertEqual((self.out / "tuned_report.md").read_text(encoding="utf-8"), sim.report(self.result))

    def test_pressure(self) -> None:
        for name in sim.MEASURES:
            score = self.result["scorecard"][name]
            self.assertEqual(score["strict_cells"], 120)
            self.assertTrue(score["proportional"])
            for step in ("d11_d10", "d12_d11"):
                self.assertTrue(1.35 <= score[step] <= 1.55)
        levels = self.result["difficulty"]
        self.assertLessEqual(levels["D11"]["lull_s"]["p95"], levels["D10"]["lull_s"]["p95"])

    def test_distributions(self) -> None:
        self.assertEqual(len(self.result["cells"]), 360)
        self.assertEqual(len(self.result["comparisons"]), 120)
        for key, cell in self.result["cells"].items():
            _, d, _, _, n, _, _ = map(int, key.split(","))
            self.assertEqual(cell["live"]["n"], 300)
            self.assertEqual(cell["player60"]["n"], 300*n)
            self.assertLessEqual(cell["near60"]["mean"], cell["near120"]["mean"])
            for name in ("high", "overflow", "outpost_unoccluded_apron_popin", "cap_fault"):
                self.assertEqual(cell[name]["max"], 0)
            if d < 12:
                self.assertEqual(cell["promoted"]["max"], 0)
                self.assertLessEqual(cell["chaos"]["max"], 3600 if d == 10 else 10000)
        d12 = self.result["difficulty"]["D12"]
        self.assertGreater(d12["promoted"]["mean"], 0)
        for faction in sim.FACTIONS:
            for i in range(12):
                self.assertGreater(d12[f"{faction}_slot_{i}"]["max"], 0)

    def test_mixed_order_and_bad_input(self) -> None:
        run = self.result["run"]
        exe = self.out / (sim.NAME + ".exe")
        grid = assert_run_controls_and_grid(
            self,
            run,
            (self.out / "controls.log").read_text(encoding="utf-8"),
            (self.out / "scale_controls.log").read_text(encoding="utf-8"),
        )
        assert_source_provenance(self, run, require_sdk=True)
        self.assertEqual(run["exe_sha256"], sim.digest(exe))
        episodes_path = self.out / "episodes.txt"
        self.assertEqual(run["raw_sha256"], sim.digest(episodes_path))
        records = episodes_path.read_text(encoding="ascii").splitlines()
        env = {k: v for k, v in os.environ.items() if not k.upper().startswith("CHAOS_")}
        env.update(APPDATA=str(self.out), LOCALAPPDATA=str(self.out))
        assert_recorded_replay(self, lambda batch: sim.run_batch(exe, env, batch), grid, records)
        with self.assertRaises(RuntimeError):
            sim.run_batch(exe, env, [(0, 9, 0, 0, 1, 0, 900, 50000)])


if __name__ == "__main__":
    unittest.main()
