"""Saved loopback phase timing uses the best recorded request anchor, never exact sample time."""
import importlib.util
from pathlib import Path
import tempfile
import unittest
import wave

spec=importlib.util.spec_from_file_location('capture_timeline',Path(__file__).with_name('analyze-frv-audio-capture.py'))
analyzer=importlib.util.module_from_spec(spec);spec.loader.exec_module(analyzer)

class CaptureTimeline(unittest.TestCase):
    def setUp(self):
        temp=tempfile.TemporaryDirectory();self.addCleanup(temp.cleanup)
        self.wav=Path(temp.name)/'synthetic.wav'
        with wave.open(str(self.wav),'wb') as stream:
            stream.setparams((1,2,8000,0,'NONE','not compressed'))
            stream.writeframes(b'\x01\x00'*8000)
        self.metadata={'startedUtc':'2026-11-30T20:00:00+00:00',
            'streamOpenRequestedUtc':'2026-11-30T20:00:03+00:00',
            'rate':8000,'channels':1,'frames':8000,'status':'failed',
            'error':'preserved partial recording','callbackErrors':['partial'],
            'requestedSeconds':90}

    def test_setup_delay_cannot_assign_later_pcm_to_preopen_evidence(self):
        observations=[{'label':'during-device-setup','capturedUtc':'2026-11-30T20:00:00.200+00:00'},
                      {'label':'after-stream-request','capturedUtc':'2026-11-30T20:00:03.200+00:00'}]
        inputs=[{'time':row['capturedUtc'],'name':row['label']}for row in observations]
        result=analyzer.analyze(self.wav,self.metadata,inputs,observations)
        self.assertEqual([row['label']for row in result['observations']],['after-stream-request'])
        self.assertAlmostEqual(result['observations'][0]['offsetSecondsApproximate'],.2)
        self.assertEqual([row['receipt']['name']for row in result['actions']],['after-stream-request'])
        self.assertEqual(result['timelineAnchorField'],'streamOpenRequestedUtc')
        self.assertEqual(result['timelineAnchorUtc'],self.metadata['streamOpenRequestedUtc'])
        self.assertEqual(result['deviceSetupSecondsBeforeRequest'],3)
        self.assertFalse(result['firstSampleTimeKnown'])
        self.assertEqual(result['recorderStatus'],'failed')
        self.assertEqual(result['recorderError'],'preserved partial recording')
        self.assertFalse(result['recorderReportedComplete'])
        self.assertFalse(result['runtimeAudioAccepted'])

    def test_legacy_capture_keeps_explicit_less_precise_anchor(self):
        metadata=dict(self.metadata);metadata.pop('streamOpenRequestedUtc')
        result=analyzer.analyze(self.wav,metadata,[],[{'label':'legacy','capturedUtc':'2026-11-30T20:00:00.200+00:00'}])
        self.assertEqual(result['timelineAnchorField'],'startedUtc')
        self.assertIsNone(result['deviceSetupSecondsBeforeRequest'])
        self.assertFalse(result['firstSampleTimeKnown'])
        self.assertAlmostEqual(result['observations'][0]['offsetSecondsApproximate'],.2)

    def test_invalid_request_anchor_is_refused_not_silently_fallback(self):
        for stamp in ('2026-11-30T20:00:03','2026-11-30T19:59:59+00:00','bad',''):
            with self.subTest(stamp=stamp),self.assertRaises(ValueError):
                analyzer.analyze(self.wav,{**self.metadata,'streamOpenRequestedUtc':stamp},[],[])

if __name__=='__main__':unittest.main()
