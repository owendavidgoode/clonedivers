import ctypes as c
from types import SimpleNamespace
import unittest

from qa_input_receipts import Posted, Header


def value(kind=1):
    return SimpleNamespace(kind=kind, payload=SimpleNamespace(
        key=SimpleNamespace(extra=0), mouse=SimpleNamespace(extra=0)))


class Receipts(unittest.TestCase):
    def setUp(self):
        self.now = 12
        self.p = Posted(lambda: self.now)
        self.v = value()
        self.p.stamp(self.v)
        self.token = self.v.payload.key.extra

    def test_not_a_time_window(self):
        self.assertFalse(self.p.identify(1, False, lambda: 0))
        self.assertFalse(self.p.identify(1, False, lambda: self.token ^ 1))
        self.assertTrue(self.p.identify(1, False, lambda: self.token))
        self.assertFalse(self.p.identify(1, False, self.fail))

    def test_device_and_controller_never_read_payload(self):
        for kind in (0, 1, 2):
            self.assertFalse(self.p.identify(kind, True, self.fail))
        self.assertFalse(self.p.identify(2, False, self.fail))
        self.assertFalse(self.p.identify(0, False, self.fail))

    def test_old_tag_refused(self):
        self.now += 1
        self.assertFalse(self.p.identify(1, False, self.fail))
        with self.assertRaises(ValueError):
            self.p.stamp(self.v)

    def test_opaque_receipt_is_last_word(self):
        for kind in (0, 1):
            v = value(kind)
            self.p.stamp(v)
            tag = v.payload.key.extra if kind else v.payload.mouse.extra
            h = c.sizeof(Header)
            length = h+(16 if kind else 24)

            def read(handle, what, output, size, header):
                self.assertEqual(header, h)
                raw = bytes(Header(kind, length, None, 1))
                if what == 0x10000003:
                    raw += bytes(length-h-4) + tag.to_bytes(4, "little")
                c.memmove(output, raw, len(raw))
                return len(raw)

            self.assertTrue(self.p.owns(SimpleNamespace(GetRawInputData=read), 1))

    def test_failed_header_stops(self):
        self.assertFalse(self.p.owns(SimpleNamespace(GetRawInputData=lambda *a: -1), 1))


if __name__ == "__main__":
    unittest.main()
