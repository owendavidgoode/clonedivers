"""PCM statistics and report identity must describe the same analyzed bytes."""
import hashlib,importlib.util,io,math
from pathlib import Path
import tempfile,unittest,wave
from unittest.mock import patch
spec=importlib.util.spec_from_file_location('capture_snapshot',Path(__file__).with_name('analyze-frv-audio-capture.py'))
analyzer=importlib.util.module_from_spec(spec);spec.loader.exec_module(analyzer)
def pcm(value):
 output=io.BytesIO()
 with wave.open(output,'wb')as stream:
  stream.setparams((1,2,8000,0,'NONE','not compressed'));stream.writeframes(value.to_bytes(2,'little',signed=True)*8000)
 return output.getvalue()
class CaptureSnapshot(unittest.TestCase):
 def test_replacement_during_analysis_cannot_relabel_old_pcm_with_new_hash(self):
  with tempfile.TemporaryDirectory()as directory:
   wav=Path(directory)/'capture.wav';original=pcm(1000);replacement=pcm(2000);self.assertEqual(len(original),len(replacement));wav.write_bytes(original)
   metadata={'startedUtc':'2026-11-30T20:00:00+00:00','rate':8000,'channels':1,'frames':8000,'status':'failed','error':'preserved partial'}
   stats=analyzer.pcm_stats;changed=[]
   def replacing_stats(samples):
    if not changed:wav.write_bytes(replacement);changed.append(True)
    return stats(samples)
   with patch.object(analyzer,'pcm_stats',side_effect=replacing_stats):
    result=analyzer.analyze(wav,metadata,[],[{'label':'sample','capturedUtc':'2026-11-30T20:00:00.200+00:00'}])
   self.assertEqual(wav.read_bytes(),replacement)
   self.assertAlmostEqual(result['pcm']['peakDbfs'],20*math.log10(1000/32768))
   self.assertEqual(result['sha256'],hashlib.sha256(original).hexdigest(),'Old PCM statistics were relabeled with replacement-file hash')
   self.assertNotEqual(result['sha256'],hashlib.sha256(replacement).hexdigest())
   self.assertEqual(result['recorderStatus'],'failed');self.assertFalse(result['runtimeAudioAccepted'])
if __name__=='__main__':unittest.main()
