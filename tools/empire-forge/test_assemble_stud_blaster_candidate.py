"""Focused JSON assembly boundaries; no native builder imports or asset builds.

Run with unittest from this directory. Temporary files use the caller's TEMP;
the separate accepted-artifact smoke test is recorded outside the repository.
"""
from __future__ import annotations

from copy import deepcopy
import json
from pathlib import Path
import tempfile
import unittest

import assemble_stud_blaster_candidate as candidate


PREFIX = "https://example.invalid/unpublished/"


class CandidateAssemblyTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.validator = staticmethod(candidate.load_validator(
            Path(candidate.__file__).with_name("stage_and_verify_r55.py")))

    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory(prefix="g36-json-test-")
        self.addCleanup(self.temp.cleanup)
        self.folder = Path(self.temp.name)
        self.baseline = {"version": "unchanged", "policy": {"choice": ["existing"]},
                         "pack": {"files": candidate.addition_rows(1000, PREFIX)}}

    def test_contiguous_append_preserves_all_baseline_values(self) -> None:
        original = deepcopy(self.baseline)
        slot = candidate.choose_slot(self.baseline, self.validator, 1001)
        proposed = candidate.propose(self.baseline, slot, PREFIX)
        result = candidate.validate_extension(proposed, self.baseline, slot, PREFIX, self.validator)
        self.assertEqual(result, {"combinationsChecked": 180, "passed": True})
        self.assertEqual(self.baseline, original)
        self.assertEqual(proposed["pack"]["files"][:-3], original["pack"]["files"])
        self.assertEqual(proposed["policy"], original["policy"])
        self.assertEqual(proposed["pack"]["files"][-2]["url"], "")

    def test_selected_profile_or_option_gap_is_refused(self) -> None:
        for restriction in ({"textureProfiles": ["full"]}, {"option": "commandos"}):
            baseline = deepcopy(self.baseline)
            baseline["pack"]["files"].extend(candidate.addition_rows(1001, PREFIX))
            for row in baseline["pack"]["files"][-3:]:
                row.update(restriction)
            slot = candidate.choose_slot(baseline, self.validator)
            with self.assertRaisesRegex(ValueError, "Non-contiguous"):
                candidate.validate_extension(candidate.propose(baseline, slot, PREFIX),
                                             baseline, slot, PREFIX, self.validator)

    def test_collision_gap_companion_and_expected_slot_refuse(self) -> None:
        with self.assertRaisesRegex(ValueError, "collides"):
            candidate.propose(self.baseline, 1000, PREFIX)
        with self.assertRaisesRegex(ValueError, "Expected slot"):
            candidate.choose_slot(self.baseline, self.validator, 1002)
        missing = deepcopy(self.baseline)
        missing["pack"]["files"].pop()
        with self.assertRaisesRegex(ValueError, "Missing companion"):
            candidate.choose_slot(missing, self.validator)
        gap = candidate.propose(self.baseline, 1002, PREFIX)
        with self.assertRaisesRegex(ValueError, "Non-contiguous"):
            candidate.validate_extension(gap, self.baseline, 1002, PREFIX, self.validator)

    def test_policy_metadata_and_added_row_substitutions_refuse(self) -> None:
        for key, value in (("sha256", "0" * 64), ("size", 1), ("modes", ["clones"]),
                           ("textureProfiles", ["full"]), ("option", "commandos")):
            changed = candidate.propose(self.baseline, 1001, PREFIX)
            changed["pack"]["files"][-3][key] = value
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, "exact reviewed"):
                candidate.validate_extension(changed, self.baseline, 1001, PREFIX, self.validator)
        for key, value in (("version", "promoted"), ("policy", {})):
            changed = candidate.propose(self.baseline, 1001, PREFIX)
            changed[key] = value
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, "exact reviewed"):
                candidate.validate_extension(changed, self.baseline, 1001, PREFIX, self.validator)

    def test_validator_pin_refuses_before_executing_top_level(self) -> None:
        source = self.folder / "untrusted.py"
        source.write_text("raise AssertionError('must not execute')\n", encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "source pin"):
            candidate.load_validator(source)

    def test_bad_baseline_or_artifact_creates_no_output(self) -> None:
        baseline_path = self.folder / "baseline.json"
        raw = json.dumps(self.baseline).encode()
        baseline_path.write_bytes(raw)
        artifacts = [self.folder / name for name in ("main", "stream", "gpu")]
        for path, (_, size, _) in zip(artifacts, candidate.PARTS, strict=True):
            path.write_bytes(bytes(size))
        for baseline_sha in ("0" * 64, candidate.digest(raw)):
            output = self.folder / "candidate"
            with self.subTest(baseline_sha=baseline_sha), self.assertRaises(ValueError):
                candidate.assemble(baseline_path, baseline_sha, artifacts, PREFIX, output)
            self.assertFalse(output.exists())
        self.assertEqual(baseline_path.read_bytes(), raw)

    def test_existing_output_and_duplicate_artifact_refuse(self) -> None:
        with self.assertRaisesRegex(FileExistsError, "Fresh"):
            candidate.assemble(self.folder / "absent", "0" * 64, [], PREFIX, self.folder)
        file = self.folder / "one"
        file.write_bytes(b"")
        with self.assertRaisesRegex(ValueError, "distinct"):
            candidate.verify_artifacts([file, file, file])

    def test_no_credential_or_query_url_and_no_boolean_slot(self) -> None:
        for prefix in ("http://example.invalid/", "https://user:secret@example.invalid/",
                       "https://example.invalid/?token=x", "https://example.invalid/no-slash"):
            with self.subTest(prefix=prefix), self.assertRaises(ValueError):
                candidate.addition_rows(1001, prefix)
        with self.assertRaises(ValueError):
            candidate.addition_rows(True, PREFIX)

    def split_baseline(self) -> dict:
        result = deepcopy(self.baseline)
        rows = candidate.addition_rows(1001, PREFIX)
        for row in rows:
            row["option"] = "droids"
        result["pack"]["files"].extend(rows)
        return result

    def test_derived_split_selects_one_triplet_for_none_droids_and_mixed(self) -> None:
        baseline = self.split_baseline()
        with self.assertRaisesRegex(ValueError, "varies"):
            candidate.derive_bindings(baseline, self.validator)
        bindings = candidate.derive_bindings(baseline, self.validator, "droids")
        self.assertEqual(bindings, [{"slot": 1001, "unlessOption": "droids"},
                                    {"slot": 1002, "option": "droids"}])
        proposed = deepcopy(baseline)
        added = candidate.binding_rows(bindings, PREFIX)
        proposed["pack"]["files"].extend(added)
        self.assertEqual(candidate.validate_bound_extension(proposed, baseline, bindings, PREFIX,
                         self.validator, "droids")["combinationsChecked"], 180)
        match = self.validator.__globals__["entry_matches"]
        for options, slot in (({"empire"}, 1001), ({"empire", "droids"}, 1002),
                              ({"empire", "droids", "mixed-droids"}, 1002)):
            for profile in candidate.PROFILES:
                selected = [r for r in added if match(r, profile, options)]
                self.assertEqual(len(selected), 3)
                self.assertTrue(all(f"patch_{slot}" in r["name"] for r in selected))

    def test_split_substitution_collision_gap_and_overlap_refuse(self) -> None:
        baseline = self.split_baseline()
        bindings = candidate.derive_bindings(baseline, self.validator, "droids")
        for bad_slot in (1000, 1003):
            bad = deepcopy(bindings)
            bad[0]["slot"] = bad_slot
            proposed = deepcopy(baseline)
            proposed["pack"]["files"].extend(candidate.binding_rows(bad, PREFIX))
            with self.subTest(slot=bad_slot), self.assertRaisesRegex(ValueError, "Bindings differ"):
                candidate.validate_bound_extension(proposed, baseline, bad, PREFIX, self.validator, "droids")
        proposed = deepcopy(baseline)
        proposed["pack"]["files"].extend(candidate.binding_rows(bindings, PREFIX))
        del proposed["pack"]["files"][-6]["unlessOption"]
        with self.assertRaisesRegex(ValueError, "mutually exclusive"):
            candidate.validate_bound_extension(proposed, baseline, bindings, PREFIX, self.validator, "droids")
        with self.assertRaisesRegex(ValueError, "Duplicate manifest selection"):
            self.validator(proposed, proposed)

    def test_split_refuses_other_option_or_profile_dependent_next_slot(self) -> None:
        for restriction in ({"option": "commandos"}, {"textureProfiles": ["full"]}):
            baseline = self.split_baseline()
            rows = candidate.addition_rows(1002, PREFIX)
            for row in rows:
                row.update({"option": "droids", **restriction})
            # Restrict the entire droids tail by a profile; alternatively add a
            # commandos-only tail to a uniform baseline, keeping baseline valid.
            if "option" in restriction:
                baseline = deepcopy(self.baseline)
                rows = candidate.addition_rows(1001, PREFIX)
                for row in rows:
                    row.update(restriction)
            baseline["pack"]["files"].extend(rows)
            with self.assertRaisesRegex(ValueError, "varies"):
                candidate.derive_bindings(baseline, self.validator, "droids")

    def test_opt_in_lego_arcade_leaves_standard_selections_unchanged_and_validates_opt_in(self) -> None:
        baseline = deepcopy(self.baseline)
        baseline["pack"]["options"] = [{"id": "lego-size", "default": True}]
        proposed, bindings = candidate.propose_opt_in(baseline, self.validator, PREFIX)
        self.assertEqual(bindings, [{"slot": 1001, "option": "lego-arcade"}])
        self.assertFalse(proposed["pack"]["options"][-1]["default"])
        result = candidate.validate_opt_in_extension(proposed, baseline, PREFIX, self.validator)
        self.assertEqual(result["standardCombinationsChecked"], 180)
        self.assertEqual(result["optInCombinationsChecked"], 180)
        self.assertEqual(result["combinationsChecked"], 360)
        self.assertTrue(result["standardSelectionsUnchanged"])

        # Turning default=True or dropping option gate on added rows must fail closed
        forced_on = deepcopy(proposed)
        forced_on["pack"]["options"][-1]["default"] = True
        with self.assertRaisesRegex(ValueError, "default=False"):
            candidate.validate_opt_in_extension(forced_on, baseline, PREFIX, self.validator)
        ungated = deepcopy(proposed)
        del ungated["pack"]["files"][-3]["option"]
        with self.assertRaisesRegex(ValueError, "default=False"):
            candidate.validate_opt_in_extension(ungated, baseline, PREFIX, self.validator)

    def test_opt_in_lego_arcade_against_repo_empire_r72_manifest(self) -> None:
        repo_r72 = Path(candidate.__file__).resolve().parents[2] / "Clonedivers/Resources/hellforge-empire-r72.json"
        if not repo_r72.is_file():
            self.skipTest("Repo hellforge-empire-r72.json not present")
        baseline = json.loads(repo_r72.read_text(encoding="utf-8-sig"))
        proposed, bindings = candidate.propose_opt_in(baseline, self.validator, PREFIX)
        self.assertEqual(bindings, [{"slot": 1087, "option": "lego-arcade"}])
        result = candidate.validate_opt_in_extension(proposed, baseline, PREFIX, self.validator)
        self.assertEqual(result["combinationsChecked"], 360)
        self.assertTrue(result["standardSelectionsUnchanged"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
