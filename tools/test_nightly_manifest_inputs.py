"""Offline regression fixtures for nightly manifest discovery; no HTTP requests."""

import os
from pathlib import Path
import tempfile
import textwrap
import unittest
from unittest.mock import patch
import xml.etree.ElementTree as ET

from nightly_manifest_inputs import RESOURCE_NAMES, embedded_manifests


class NightlyManifestInputsTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.projects: list[Path] = []
        for name in ("Clonedivers", "Clonedivers.Linux"):
            folder = self.root / name
            folder.mkdir()
            project = folder / f"{name}.csproj"
            project.write_text("<Project><ItemGroup /></Project>", encoding="utf-8")
            self.projects.append(project)
        self.write_revision(17)

    def write_revision(self, revision: int) -> None:
        for project in self.projects:
            tree = ET.parse(project)
            group = tree.getroot().find("ItemGroup")
            assert group is not None
            group.clear()
            for index, logical in enumerate(RESOURCE_NAMES):
                filename = f"resource-{index}-r{revision}.json"
                (self.root / "Clonedivers" / filename).write_text("{}", encoding="utf-8")
                include = filename if project.parent.name == "Clonedivers" else f"../Clonedivers/{filename}"
                ET.SubElement(group, "EmbeddedResource", Include=include, LogicalName=logical)
            tree.write(project, encoding="utf-8")

    def test_follows_revision_without_selecting_stale_files(self) -> None:
        self.write_revision(18)
        gameplay, packs = embedded_manifests(self.root)
        self.assertEqual(gameplay, "Clonedivers/resource-0-r18.json")
        self.assertEqual(packs, [f"Clonedivers/resource-{i}-r18.json" for i in (1, 2)])

    def test_missing_resource_refuses(self) -> None:
        (self.root / "Clonedivers/resource-1-r17.json").unlink()
        with self.assertRaisesRegex(ValueError, "missing or outside"):
            embedded_manifests(self.root)

    def test_duplicate_resource_refuses(self) -> None:
        tree = ET.parse(self.projects[0])
        group = tree.getroot().find("ItemGroup")
        assert group is not None
        group.append(ET.Element("EmbeddedResource", Include="resource-0-r17.json", LogicalName=RESOURCE_NAMES[0]))
        tree.write(self.projects[0], encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "duplicate resource"):
            embedded_manifests(self.root)

    def test_platform_disagreement_refuses(self) -> None:
        tree = ET.parse(self.projects[1])
        next(tree.getroot().iter("EmbeddedResource")).set("Include", "../Clonedivers/resource-1-r17.json")
        tree.write(self.projects[1], encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "disagree"):
            embedded_manifests(self.root)

    def test_workflow_uses_current_project_resources_offline(self) -> None:
        root = Path(__file__).resolve().parents[1]
        workflow = (root / ".github/workflows/nightly-link-check.yml").read_text(encoding="utf-8")
        # Execute only initialization before functions/network work, from the actual job.
        body = workflow.split("python3 - <<'PY'\n", 1)[1].split("\n          PY", 1)[0]
        compile(textwrap.dedent(body), "nightly-link-check job", "exec")
        prefix = textwrap.dedent(body).split("def check_no_hf_mod", 1)[0]
        namespace: dict[str, object] = {}
        with patch.dict(os.environ, REPORT_PATH=str(self.root / "unused-report.json")):
            previous = Path.cwd()
            try:
                os.chdir(root)
                exec(compile(prefix, "nightly-link-check initialization", "exec"), namespace)
            finally:
                os.chdir(previous)
        gameplay, packs = embedded_manifests(root)
        self.assertEqual(namespace["GAMEPLAY_CATALOG"], gameplay)
        self.assertEqual(namespace["PACK_MANIFESTS"], packs)


if __name__ == "__main__":
    unittest.main()
