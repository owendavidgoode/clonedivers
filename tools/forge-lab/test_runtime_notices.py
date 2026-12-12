import json
from pathlib import Path
import tempfile
import unittest

from runtime_notices import NOTICES, resolve, stage


class Notices(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.packages = self.root/"packages"
        self.assets = self.root/"project.assets.json"
        self.out = self.root/"out"
        self.out.mkdir()
        self.deps = []
        for selected in NOTICES.values():
            for name, files in selected.items():
                self.deps.append({"name": name.upper(), "version": "[8.0.34, 8.0.34]"})
                for version in ("8.0.34", "10.0.11"):
                    directory = self.packages/name/version
                    directory.mkdir(parents=True)
                    for leaf in files:
                        (directory/leaf).write_bytes(f"{name} {version} {leaf}".encode())
        self.save()

    def save(self):
        self.assets.write_text(json.dumps({"packageFolders": {str(self.packages): {}},
                                           "project": {"frameworks": {"net8.0": {"downloadDependencies": self.deps}}}}))

    def test_platform_files_come_from_restored_version(self):
        for platform, count in [("linux", 2), ("windows", 3)]:
            hashes = stage(self.assets, platform, self.out)
            self.assertEqual(len(hashes), count)
            for file in hashes:
                self.assertIn("8.0.34", (self.out/file).read_text())
            with self.assertRaises(FileExistsError):
                stage(self.assets, platform, self.out)

    def test_no_fallback_to_latest(self):
        next(iter(resolve(self.assets, "linux").values())).unlink()
        with self.assertRaisesRegex(ValueError, "Missing runtime notice"):
            resolve(self.assets, "linux")

    def test_version_conflicts_and_ranges(self):
        for version in ("[8.0.33, 8.0.33]", "[8.0.34,8.0.35)", "8.0.34"):
            self.deps.append({**self.deps[0], "version": version})
            self.save()
            with self.assertRaises(ValueError):
                resolve(self.assets, "windows")
            self.deps.pop()


if __name__ == "__main__":
    unittest.main()
