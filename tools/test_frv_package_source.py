"""Package-source guard tests; no real asset rebuild or installation."""
import importlib.util
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

SPEC = importlib.util.spec_from_file_location('frv_package_builder', Path(__file__).with_name('build-frv-hover-audio.py'))
FRV = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(FRV)


class BuilderReached(Exception):
    pass


class PackageSourceTests(unittest.TestCase):
    def test_supported_source_is_passed_explicitly(self):
        with tempfile.TemporaryDirectory() as folder:
            candidate = Path(folder)/'candidate'
            calls = []
            def builder(**kwargs):
                calls.append(kwargs)
                raise BuilderReached()
            stub = SimpleNamespace(_load_tool_module=lambda *args: None, ClonesR26Builder=builder)
            with patch.dict(sys.modules, {'build_clones_r26': stub}):
                with self.assertRaises(BuilderReached): FRV.package(candidate)
            self.assertEqual(calls, [{'steam_data': Path('D:/HellForge/game/data')}])
            self.assertFalse(candidate.exists())

    def test_changed_and_missing_catalogue_refuse_before_builder(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder); candidate = root/'candidate'; native = root/'native'; native.mkdir()
            calls = []
            stub = SimpleNamespace(_load_tool_module=lambda *args: calls.append(args))
            with patch.dict(sys.modules, {'build_clones_r26': stub}):
                with self.assertRaises(FileNotFoundError): FRV.package(candidate, native)
                (native/'bundles.nxa').write_bytes(b'unsupported catalogue')
                with self.assertRaisesRegex(ValueError, 'Unsupported FRV'): FRV.package(candidate, native)
            self.assertEqual(calls, [])
            self.assertFalse(candidate.exists())

    def test_newer_steam_catalogue_is_rejected(self):
        candidate = Path('D:/ClaudeWork/qa/v230-holistic/frv-package-guard-no-output')
        self.assertFalse(candidate.exists())
        with self.assertRaisesRegex(ValueError, 'Unsupported FRV'):
            FRV.package(candidate, Path('C:/Program Files (x86)/Steam/steamapps/common/Helldivers 2/data'))
        self.assertFalse(candidate.exists())


if __name__ == '__main__':
    unittest.main()
