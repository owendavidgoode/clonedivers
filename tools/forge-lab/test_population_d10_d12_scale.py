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

SDK_HEADERS = frozenset({"hellforge_mod.h", "hellforge_components.h", "hellforge_content.h"})
INCLUDE_RE = re.compile(r'^\s*#\s*include\s+"([^"]+)"', re.MULTILINE)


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

    def test_reject_corruption(self) -> None:
        for index in (3, 4, 5, 7, 8, 9, 16, 17, 24, 34, 75):
            with self.subTest(index=index), self.assertRaises(ValueError):
                sim.parse(self.record(index), self.case)
        with self.assertRaises(ValueError):
            sim.parse(self.record(), self.case[:-1] + (9,))

    def test_provenance_verifies_production_sources(self) -> None:
        unrecorded = unrecorded_transitive_includes()
        self.assertIn("forge-mods/chaos-invasions/tests/chaos_test.c", unrecorded)
        self.assertIn("forge-mods/chaos-invasions/tests/physical_sources.inc", unrecorded)
        self.assertIn("forge-mods/shared/clonedivers_em_layout.h", unrecorded)
        current = current_source_provenance()
        assert_source_provenance(self, current)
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


def transitive_local_includes() -> set[str]:
    roots = (sim.MOD / "tests", sim.MOD / "src", sim.MOD.parent / "shared")
    seen: set[str] = set()
    queue = [sim.C_SOURCE.resolve(), sim.LOCK[0].resolve()]
    while queue:
        cur = queue.pop()
        rel = cur.relative_to(sim.ROOT).as_posix()
        if rel in seen:
            continue
        seen.add(rel)
        for inc in INCLUDE_RE.findall(cur.read_text(encoding="utf-8", errors="replace")):
            if Path(inc).name in SDK_HEADERS:
                continue
            cand = next((base / inc for base in (cur.parent, *roots) if (base / inc).is_file()), None)
            if cand is None:
                raise AssertionError(f"unresolved local #include {inc!r} in {rel}")
            queue.append(cand.resolve())
    return seen


def unrecorded_transitive_includes() -> list[str]:
    recorded = {
        sim.C_SOURCE.resolve().relative_to(sim.ROOT).as_posix(),
        *(p.resolve().relative_to(sim.ROOT).as_posix() for p in sim.LOCK),
        *(p.resolve().relative_to(sim.ROOT).as_posix() for p in (sim.MOD / "src").iterdir() if p.is_file()),
    }
    return sorted(transitive_local_includes() - recorded)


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


def assert_source_provenance(
    case: unittest.TestCase,
    run: dict[str, object],
    include_digests: dict[str, str] | None = None,
) -> None:
    expected = current_source_provenance()
    for key in ("simulator_sha256", "runner_sha256", "locked", "production"):
        case.assertIn(key, run)
        case.assertEqual(run[key], expected[key])
    case.assertIn("git", run)
    unrecorded = unrecorded_transitive_includes()
    actual_includes = (
        include_digests
        if include_digests is not None
        else {rel: sim.digest(sim.ROOT / rel) for rel in unrecorded}
    )
    case.assertEqual(actual_includes, git_checked_out_digests(case, run["git"], unrecorded))


@unittest.skipUnless(os.getenv("SCALE_RESULTS"), "set SCALE_RESULTS for compiled integration tests")
class Validation(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.out = Path(os.environ["SCALE_RESULTS"])
        cls.result = json.loads((cls.out / "tuned_summary.json").read_text())

    def test_artifacts_and_controls(self) -> None:
        run = self.result["run"]
        self.assertEqual(run["missions"], 108000)
        self.assertEqual(run["replay_equal"], 24)
        self.assertEqual((self.out / "scale_controls.log").read_text().count("PASS "), 3)
        for metric in sim.MEASURES:
            self.assertEqual(self.result["scorecard"][metric]["paired_d11_d10"]["n"], 36000)
            self.assertTrue(all(row[metric]["paired_d12_d11"]["n"] == 300
                                for row in self.result["comparisons"].values()))
        self.assertEqual(run["raw_sha256"], sim.digest(self.out / "episodes.txt"))
        self.assertEqual(run["exe_sha256"], sim.digest(self.out / (sim.NAME + ".exe")))
        assert_source_provenance(self, run)
        self.assertEqual((self.out / "controls.log").read_text().count("PASS "), 6)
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
        exe = self.out / (sim.NAME + ".exe")
        sample = sim.cases(1)[-12:]
        env = dict(os.environ, APPDATA=str(self.out), LOCALAPPDATA=str(self.out))
        rows = sim.run_batch(exe, env, sample)
        self.assertEqual(rows[::-1], sim.run_batch(exe, env, sample[::-1]))
        with self.assertRaises(RuntimeError):
            sim.run_batch(exe, env, [(0, 9, 0, 0, 1, 0, 900, 50000)])


if __name__ == "__main__":
    unittest.main()
