"""Offline tests for the clean-build single-file bundle comparison."""
import hashlib
import struct
import unittest
import zlib

from verify_published import MARKER, compare_assembly, unpack_name

DLL = b"fixture assembly bytes" * 5
NAME = "fixture.dll"


def bundle(compress=False, *, duplicate=False, bad_offset=False, version=6, bad_kind=False):
    payload = zlib.compress(DLL, wbits=-15) if compress else DLL
    header = 8+len(MARKER)+len(payload)
    entries = [NAME]+[f"{i}.txt" for i in range(10)]
    if duplicate:
        entries[-1] = NAME
    directory = struct.pack("<iii", version, 0, len(entries)) + b"\x01a" + bytes(40)
    for index, name in enumerate(entries):
        length = len(DLL) if index == 0 else 0
        encoded = name.encode()
        directory += struct.pack("<qqqBB", header if bad_offset else 8+len(MARKER), length,
                                 len(payload) if index == 0 and compress else 0,
                                 1 if not bad_kind else 2, len(encoded))+encoded
    return struct.pack("<Q", header)+MARKER+payload+directory


class BundleTests(unittest.TestCase):
    def test_compressed_and_uncompressed(self):
        for compress in [True, False]:
            with self.subTest(compressed=compress):
                self.assertEqual(compare_assembly(bundle(compress), DLL, NAME),
                                 dict(assemblySha256=hashlib.sha256(DLL).hexdigest(),
                                      memberCount=11, bundleFormat=6))

    def test_stale_assembly_of_same_length(self):
        with self.assertRaisesRegex(ValueError, "differs"):
            compare_assembly(bundle(), b"!"+DLL[1:], NAME)

    def test_wrong_candidate(self):
        for wrong in [bundle(duplicate=True), bundle(bad_offset=True), bundle(bad_kind=True),
                      bundle(version=5), bundle()[:-1], bundle()+MARKER, b"other file"]:
            with self.assertRaises(ValueError):
                compare_assembly(wrong, DLL, NAME)
        with self.assertRaisesRegex(ValueError, "missing application"):
            compare_assembly(bundle(), DLL, "absent.dll")

    def test_length_prefix(self):
        self.assertEqual(unpack_name(b"\x82\x01"+b"x"*130, 0), ("x"*130, 132))
        for bad in [b"", b"\0", b"\x09short", b"\xff"*6]:
            with self.assertRaises(ValueError):
                unpack_name(bad, 0)


if __name__ == "__main__":
    unittest.main()
