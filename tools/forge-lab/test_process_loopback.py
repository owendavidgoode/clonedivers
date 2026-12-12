"""Synthetic IAudioClient fixture. No activation, playback, game or desktop access."""
import sys
import unittest
from unittest.mock import Mock, patch

if sys.platform == "win32":
    import process_loopback as backend


@unittest.skipUnless(sys.platform == "win32", "Windows ctypes backend")
class LoopbackTests(unittest.TestCase):
    def test_default_stays_at_100ms_without_capacity_query(self):
        with patch.object(backend, "invoke") as call, patch.object(backend, "method") as query:
            meta = {}
            backend.initialize(None, None, meta, None)
            self.assertEqual(call.call_args.args[5], 1_000_000)
            query.assert_not_called()
            self.assertEqual(meta, {})

    def test_capacity_is_measured_not_assumed(self):
        for result in (0, -2147467263):
            with self.subTest(hr=result):
                def query(client, ptr):
                    ptr._obj.value = 9600
                    return result

                meta = {}
                with patch.object(backend, "invoke") as call, patch.object(backend, "method", return_value=query) as slot:
                    backend.initialize(None, None, meta, 500)
                    self.assertEqual(call.call_args.args[5], 5_000_000)
                    slot.assert_called_once_with(None, 4, backend.P)
                reader = meta["reader"]
                self.assertEqual(reader["requestedBufferMs"], 500)
                self.assertEqual(reader["capacityFrames"], None if result else 9600)
                self.assertEqual(reader["capacityMs"], None if result else 200)
                self.assertIn("QPC", reader["packetClock"])
                self.assertFalse(reader["backgroundThread"])

    def test_not_available_for_unguarded_capture(self):
        for args in [(None, 500), (lambda: True, True), (lambda: True, 1001)]:
            with self.assertRaises(ValueError):
                backend.stream_process(0, None, 1, None, {}, args[0], buffer_ms=args[1])

    def test_contiguous_device_positions_do_not_cover_qpc_gap(self):
        # A three-frame clock wobble remains within the original tolerance.
        # A subsequent four-frame gap and backward step must stay invalid.
        times = iter([(0, 0, 2), (483, 480, 2), (964, 960, 2), (1440, 1440, 2), (1920, 2000, 3)])

        def invoke(client, slot, types, *args):
            if slot == 5:
                args[0]._obj.value = 480
            elif slot == 3:
                frame, pos, flags = next(times)
                for ptr, value in zip(args[1:], [480, flags, pos, 10_000_000 + round(frame*1e7/48000)]):
                    ptr._obj.value = value
            else:
                self.assertEqual(slot, 4)

        sink = Mock()
        meta = dict(startNs=10**9, reader=dict(maxPollIntervalNs=0, anomalyCount=0), anomalies=[])
        clock = [10**9 + t * 10**6 for t in (0, 10, 165, 166, 167)]
        with patch.object(backend, "invoke", invoke), patch.object(backend.time, "perf_counter_ns", side_effect=clock), \
                patch.object(backend, "kernel") as api:
            api.WaitForSingleObject.return_value = 258
            backend.packets(None, None, .05, sink, meta, lambda: True)
        self.assertEqual(meta["reader"]["maxPollIntervalNs"], 155_000_000)
        self.assertEqual(meta["gaps"], [[960, 964]])
        self.assertEqual(meta["discontinuities"], [1444, 1920])
        self.assertEqual(meta["trimmedFrames"], 4)
        self.assertEqual([a["deviceDeltaFrames"] for a in meta["anomalies"]], [0, 0, 80])
        self.assertEqual([a["qpcDeltaFrames"] for a in meta["anomalies"]], [4, -4, 0])
        self.assertEqual(sum(len(c.args[0]) for c in sink.writeframesraw.call_args_list), 2400 * 4)


if __name__ == "__main__":
    unittest.main()
