"""Failed/legacy capture evidence must remain distinguishable from completion."""
import importlib.util
from pathlib import Path
import tempfile
import unittest
import wave

spec=importlib.util.spec_from_file_location('capture_status',Path(__file__).with_name('analyze-frv-audio-capture.py'))
analyzer=importlib.util.module_from_spec(spec);spec.loader.exec_module(analyzer)

class CaptureStatus(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory();self.addCleanup(self.temp.cleanup)
        self.wav=Path(self.temp.name)/'partial.wav'
        with wave.open(str(self.wav),'wb') as f:
            f.setparams((1,2,8000,0,'NONE','not compressed'));f.writeframes(b'\x01\x00'*800)
        self.metadata={'startedUtc':'2026-11-30T20:00:00+00:00','rate':8000,'channels':1,
            'frames':800,'callbackStatuses':[],'requestedSeconds':90}

    def test_identical_partial_pcm_keeps_failed_status_and_reason(self):
        complete=analyzer.analyze(self.wav,{**self.metadata,'status':'complete'},[],[])
        failed=analyzer.analyze(self.wav,{**self.metadata,'status':'failed',
            'error':'RuntimeError: Loopback stream stopped before recording completed',
            'callbackErrors':['stream callback aborted']},[],[])
        self.assertNotEqual(failed,complete,'Failed recording became indistinguishable from complete recording')
        self.assertEqual(failed['recorderStatus'],'failed')
        self.assertIn('Loopback stream stopped',failed['recorderError'])
        self.assertEqual(failed['callbackErrors'],['stream callback aborted'])
        self.assertFalse(failed['recorderReportedComplete'])
        self.assertFalse(failed['runtimeAudioAccepted'])

    def test_legacy_missing_status_stays_unknown(self):
        legacy=analyzer.analyze(self.wav,self.metadata,[],[])
        self.assertEqual(legacy['recorderStatus'],'unknown')
        self.assertFalse(legacy['recorderReportedComplete'])
        self.assertEqual(legacy['requestedSeconds'],90)
        self.assertAlmostEqual(legacy['durationSeconds'],.1)

if __name__=='__main__':unittest.main()
