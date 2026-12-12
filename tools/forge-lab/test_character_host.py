"""Local fixture checks only, with no game, device or installed-profile lookup."""
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import audit_character_audio as audit


class OfflineHostTests(unittest.TestCase):
    def test_zip_inputs_without_repository_or_installation(self):
        data = {audit.GREETING: b"test",
                audit.PREFIX + "src/assets.h": b"0x0000000000abcdefull",
                audit.PREFIX + "yoda-torsos.json": b'{"torsos":[{"unit":"0x1234"}]}'}

        class Fixture:
            read = staticmethod(data.__getitem__)

        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            self.assertEqual(audit.fixture_assets(Fixture(), root), {0xabcdef, 0x1234})
            self.assertEqual((root/"audio/stormtrooper-salute.wav").read_bytes(), b"test")
            self.assertEqual((root/"yoda-torsos.json").read_bytes(), data[audit.PREFIX + "yoda-torsos.json"])
            with self.assertRaises(FileExistsError):
                audit.fixture_assets(Fixture(), root)

    def test_never_inherit_live_opt_in(self):
        with patch.dict(os.environ, {"yoda_test_live_mod_dir": "ignored", "PRESERVE": "1"}), \
                patch.object(audit.subprocess, "run") as run:
            audit.offline_host(["fake"], Path("isolated"))
            kwargs = run.call_args.kwargs
            self.assertEqual(kwargs["cwd"], Path("isolated"))
            self.assertEqual(kwargs["env"]["PRESERVE"], "1")
            self.assertNotIn("YODA_TEST_LIVE_MOD_DIR", {k.upper() for k in kwargs["env"]})
            self.assertEqual(os.environ["yoda_test_live_mod_dir"], "ignored")


if __name__ == "__main__":
    unittest.main()
