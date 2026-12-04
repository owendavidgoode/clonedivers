"""Recorder evidence tests with a fake device; never opens Windows audio."""
import importlib.util
import json
from pathlib import Path
import sys
import tempfile
import types
import unittest
from unittest import mock
import wave


class RecorderEvidence(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.folder = Path(self.temp.name)
        self.manifest = {'run': str(self.folder), 'session': 'original', 'pid': 10,
                         'hellforge_run': 'original-backend'}
        self.clock = 0.0
        self.payload = b'\x01\x00' * 8
        self.count = 4
        self.device = {'isLoopbackDevice': True, 'name': 'fake output',
                       'defaultSampleRate': 44100, 'maxInputChannels': 2, 'index': 1}
        self.opened = 0
        self.stop_at = None
        self.stream_exited = False
        self.activity_checks = 0
        owner = self
        class Stream:
            def __enter__(self):
                owner.callback(owner.payload, owner.count, {}, 0)
                return self
            def __exit__(self, *args):
                owner.stream_exited = True
                return False
            def is_active(self):
                if owner.stream_exited:
                    raise AssertionError('Stream activity checked after context exit')
                owner.activity_checks += 1
                return owner.stop_at is None or owner.clock < owner.stop_at
        class Host:
            def __enter__(self):
                return self
            def __exit__(self, *args):
                return False
            def get_default_wasapi_loopback(self):
                return owner.device
            def open(self, **kwargs):
                owner.opened += 1
                owner.callback = kwargs['stream_callback']
                return Stream()
        self.pa = types.SimpleNamespace(PyAudio=Host, paInt16=8, paContinue=0, paAbort=2)
        spec = importlib.util.spec_from_file_location('fake_device_recorder', Path(__file__).with_name('record_game_audio.py'))
        self.recorder = importlib.util.module_from_spec(spec)
        with mock.patch.dict(sys.modules, {'pyaudiowpatch': self.pa}):
            spec.loader.exec_module(self.recorder)
        def save(path, value):
            Path(path).write_text(json.dumps(value), encoding='utf-8')
        for patch in (mock.patch.object(self.recorder.qa, 'active', return_value=self.manifest),
                      mock.patch.object(self.recorder.qa, 'save', side_effect=save),
                      mock.patch.object(self.recorder.time, 'monotonic', side_effect=lambda: self.clock),
                      mock.patch.object(self.recorder.time, 'sleep', side_effect=self.advance)):
            patch.start()
            self.addCleanup(patch.stop)

    def advance(self, seconds):
        self.clock += seconds

    def metadata(self):
        return json.loads((self.folder / 'audio/test.json').read_text())

    def test_success_metadata_matches_final_wav(self):
        path = self.recorder.record('test', 1)
        with wave.open(str(path)) as stream:
            self.assertEqual(stream.getnframes(), self.metadata()['frames'])
        self.assertEqual(self.metadata()['status'], 'complete')
        self.assertEqual(self.metadata()['scope'], 'default-output-mix')

    def test_stream_stopping_after_nonzero_samples_fails_with_partial_evidence(self):
        self.stop_at = .25
        with self.assertRaisesRegex(RuntimeError, 'Loopback stream stopped before recording completed'):
            self.recorder.record('test', 1)
        self.assertEqual(self.metadata()['status'], 'failed')
        self.assertIn('Loopback stream stopped', self.metadata()['error'])
        with wave.open(str(self.folder / 'audio/test.wav')) as stream:
            self.assertEqual(stream.getnframes(), 4)
            self.assertEqual(stream.getnframes(), self.metadata()['frames'])

    def test_stop_in_final_poll_interval_is_not_misclassified_complete(self):
        self.stop_at = .9
        with self.assertRaisesRegex(RuntimeError, 'Loopback stream stopped'):
            self.recorder.record('test', 1)
        self.assertEqual(self.metadata()['status'], 'failed')

    def test_normal_context_shutdown_is_not_an_early_stop(self):
        self.recorder.record('test', 1)
        self.assertTrue(self.stream_exited)
        self.assertGreater(self.activity_checks, 0)
        self.assertEqual(self.metadata()['status'], 'complete')

    def test_session_loss_preserves_partial_wav_and_failed_sidecar(self):
        self.recorder.qa.active.side_effect = [self.manifest, self.manifest, RuntimeError('session ended')]
        with self.assertRaisesRegex(RuntimeError, 'session ended'):
            self.recorder.record('test', 1)
        self.assertEqual(self.metadata()['status'], 'failed')
        self.assertIn('session ended', self.metadata()['error'])
        with wave.open(str(self.folder / 'audio/test.wav')) as stream:
            self.assertEqual(stream.getnframes(), 4)

    def test_replacement_session_is_not_attributed_to_original(self):
        changed = dict(self.manifest, session='replacement')
        self.recorder.qa.active.side_effect = [self.manifest] + [changed] * 10
        with self.assertRaisesRegex(RuntimeError, 'session changed'):
            self.recorder.record('test', 1)
        self.assertEqual(self.metadata()['session'], 'original')
        self.assertEqual(self.metadata()['status'], 'failed')

    def test_short_callback_payload_cannot_claim_complete_frames(self):
        self.payload = b'\x00' * 8  # Two actual stereo frames, callback claims four.
        with self.assertRaisesRegex(RuntimeError, 'PCM'):
            self.recorder.record('test', 1)
        self.assertEqual(self.metadata()['status'], 'failed')
        with wave.open(str(self.folder / 'audio/test.wav')) as stream:
            self.assertEqual(stream.getnframes(), self.metadata()['frames'])

    def test_existing_sidecar_is_not_overwritten(self):
        folder = self.folder / 'audio'
        folder.mkdir()
        (folder / 'test.json').write_text('prior evidence')
        with self.assertRaises(ValueError):
            self.recorder.record('test', 1)
        self.assertEqual((folder / 'test.json').read_text(), 'prior evidence')
        self.assertEqual(self.opened, 0)

    def test_non_loopback_device_is_rejected_before_stream_open(self):
        self.device['isLoopbackDevice'] = False
        with self.assertRaisesRegex(RuntimeError, 'non-loopback'):
            self.recorder.record('test', 1)
        self.assertEqual(self.opened, 0)

    def test_final_session_check_cannot_mark_a_switched_recording_complete(self):
        self.recorder.time.sleep.side_effect = lambda _: self.advance(1)
        changed = dict(self.manifest, hellforge_run='new-backend')
        self.recorder.qa.active.side_effect = [self.manifest] * 3 + [changed]
        with self.assertRaisesRegex(RuntimeError, 'session changed'):
            self.recorder.record('test', 1)
        self.assertEqual(self.metadata()['status'], 'failed')
        self.assertEqual(self.metadata()['frames'], 4)

    def test_zero_audio_is_failed_with_metadata(self):
        self.payload, self.count = b'', 0
        with self.assertRaisesRegex(RuntimeError, 'No output audio'):
            self.recorder.record('test', 1)
        self.assertEqual(self.metadata()['status'], 'failed')
        self.assertEqual(self.metadata()['frames'], 0)

    def test_existing_wav_is_not_replaced(self):
        folder = self.folder / 'audio'
        folder.mkdir()
        path = folder / 'test.wav'
        path.write_bytes(b'prior audio')
        with self.assertRaises(ValueError):
            self.recorder.record('test', 1)
        self.assertEqual(path.read_bytes(), b'prior audio')
        self.assertEqual(self.opened, 0)

    def test_invalid_format_and_direct_arguments_refuse_before_stream(self):
        for label, seconds in [('../escape', 1), ('', 1), ('test', 0), ('test', 121)]:
            with self.subTest(label=label, seconds=seconds), self.assertRaises(ValueError):
                self.recorder.record(label, seconds)
        self.device['maxInputChannels'] = 0
        with self.assertRaisesRegex(ValueError, 'PCM format'):
            self.recorder.record('test', 1)
        self.assertEqual(self.opened, 0)


if __name__ == '__main__':
    unittest.main()
