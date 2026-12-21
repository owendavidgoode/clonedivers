"""Offline stratagem binding checks. No game files or user profile required."""

import copy
import importlib.util
import json
import struct
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

TOOLS = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("catalogue", TOOLS / "audit-localization-catalogue.py")
audit = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(audit)


class TitleTests(unittest.TestCase):
    def setUp(self):
        self.keys = json.loads((TOOLS / "title-fields-25480438.json").read_bytes())
        self.catalog = {
            "build": "25480438",
            "stratagems": {row[1]: {"id": str(row[0])} for row in self.keys["rows"]},
        }

    def test_projection(self):
        rows = audit.title_keys(self.catalog)
        self.assertEqual(len(rows), 149)
        report = audit.observed_fields({}, {}, rows, "empire", {})
        self.assertEqual(report["distinctKeys"], 403)
        self.assertEqual(len(report["missingKeys"]), 403)
        self.assertFalse(report["directObservation"] or report["releaseQualified"] or report["rendered"])
        self.assertEqual(report["aliases"]["4d998f8e"], [[11, "description"], [85, "description"]])
        self.assertTrue(report["rows"][107]["descriptionIsTitle"])
        self.assertNotEqual(report["rows"][41]["fields"], report["rows"][30]["fields"])
        self.assertEqual(report["rows"][30]["fields"], report["rows"][119]["fields"])
        self.assertEqual(report["rows"][115]["effectiveMissing"], ["upper", "cased", "description"])
        self.assertFalse(report["rows"][115]["counterpartVerified"])

    def test_identity_drift(self):
        for value in ("2", "01", False, 1.0, "1.0", None):
            with self.subTest(value=value), self.assertRaises(ValueError):
                catalog = copy.deepcopy(self.catalog)
                catalog["stratagems"][self.keys["rows"][0][1]]["id"] = value
                audit.title_keys(catalog)

    def test_mutation(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder) / "other.json"
            for i in range(6):
                with self.subTest(index=i), self.assertRaises(ValueError):
                    altered = copy.deepcopy(self.keys)
                    altered["rows"][1][i] = altered["rows"][0][i]
                    p.write_text(json.dumps(altered), encoding="utf-8")
                    audit.title_keys(self.catalog, p)
            for key in ("source", "columns", "build", "receipt"):
                with self.subTest(key=key), self.assertRaises(ValueError):
                    p.write_text(json.dumps({**self.keys, key: ""}), encoding="utf-8")
                    audit.title_keys(self.catalog, p)

    def join(self, native, effective, keys=None, originals=None):
        return audit.observed_fields(
            native, effective, keys or [[11, "Raise Flag", 31, 1, 2, 3]], "commandos", originals or {}
        )

    def test_counterpart_uses_description_key_only(self):
        native = {1: "RED FLAG", 2: "Red flag", 3: "Raise the flag.", 4: "Unrelated"}
        effective = {**native, 2: "Green flag", 4: "(Replaces Red flag)"}
        row = self.join(native, effective, originals={4: "Red flag"})["rows"][0]
        self.assertEqual(row["renamed"], ["cased"])
        self.assertFalse(row["counterpartVerified"])
        result = self.join(native, effective, originals={3: "Red flag"})
        self.assertTrue(result["directObservation"])
        self.assertEqual(result["rows"][0]["counterpart"], "Red flag")
        self.assertTrue(result["rows"][0]["counterpartVerified"])

    def test_unresolved_description(self):
        old = {1: "RED", 2: "Red"}
        report = self.join(old, {1: "GREEN", 2: "Green", 3: "New text"})
        self.assertTrue(report["rows"][0]["suppliedDescription"])
        self.assertFalse(report["rows"][0]["counterpartVerified"])
        self.assertEqual(report["missingKeys"], ["00000003"])
        missing = self.join(old, old, originals={3: "Red"})["rows"][0]
        self.assertFalse(missing["counterpartVerified"])

    def test_empty_not_match(self):
        report = self.join({1: "RED", 2: "Red", 3: "Text"}, {1: "", 2: "", 3: "Text"})
        self.assertEqual(report["rows"][0]["effectiveMissing"], ["upper", "cased"])
        self.assertFalse(report["rows"][0]["renamed"])

    def test_alias_requires_triple(self):
        keys = [[1, "Parent", 11, 1, 2, 3], [2, "Variant", 12, 1, 2, 3], [3, "Other", 13, 4, 5, 3]]
        native = {1: "RED", 2: "Red", 3: "Text", 4: "BLUE", 5: "Blue"}
        report = self.join(native, {**native, 2: "Green", 5: "White"}, keys, {3: "Red"})
        parent, variant, other = report["rows"]
        self.assertEqual(parent["fields"], variant["fields"])
        self.assertEqual(parent["fields"]["description"], other["fields"]["description"])
        self.assertNotEqual(parent["fields"], other["fields"])
        self.assertEqual(other["fields"]["cased"]["effective"], "White")

    def test_provider_citations_require_exact_binding_and_clean_override(self):
        def layer(text, overrides):
            bank = struct.pack("<QIIII", 0, 1, 0x03F97B57, 3, 24) + text.encode() + b"\0"
            with patch.object(audit, "archive_text", return_value={1: bank}):
                return audit.read_layer(Path(__file__), overrides, {3: "Red"})[1]

        for value in ("Text. (Replaces RED)", "Text. [Vanilla: Red]"):
            with self.subTest(value=value):
                self.assertEqual(layer(value, {3: "Text."})["citationStringCount"], 1)
                for overrides in ({4: "Text."}, {3: value}):
                    with self.assertRaisesRegex(ValueError, "Unmapped or unmasked"):
                        layer(value, overrides)
        for value in ("Text. (Replaces Red) (Replaces Blue)", "Text. (Replaces Dark Red)"):
            with self.subTest(value=value), self.assertRaisesRegex(ValueError, "Unmapped or unmasked"):
                layer(value, {3: "Text."})


if __name__ == "__main__":
    unittest.main()
