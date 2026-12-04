"""Session switch controls use fake adapters/time; no live game imports."""
from datetime import datetime, timezone
import importlib.util
import json
from pathlib import Path
import sys
import tempfile
from types import ModuleType, SimpleNamespace
import unittest
from unittest.mock import Mock, patch


class SessionBinding(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory();self.addCleanup(self.temp.cleanup)
        self.root=Path(self.temp.name);self.first=self.root/'first';self.other=self.root/'other'
        self.first.mkdir();self.other.mkdir()
        self.manifest={'pid':11,'run':str(self.first),'hellforge_run':str(self.first/'forge')}
        self.changed={'pid':22,'run':str(self.other),'hellforge_run':str(self.other/'forge')}
        self.active=self.manifest;self.clock=0.0;self.sent=[];self.shots=[]
        qa=ModuleType('holistic_qa');qa.active=Mock(side_effect=lambda:self.active.copy())
        qa.paths=Mock();qa.datetime=datetime;qa.timezone=timezone
        qa.save=lambda path,data:Path(path).write_text(json.dumps(data))
        qa.observation_path=self.stem
        qa.capture=SimpleNamespace(shoot=self.shoot)
        qa.snapshot=self.legacy_snapshot
        controls=ModuleType('hd2h.controls');controls.Controls=Mock(return_value=SimpleNamespace(call=lambda _:self.view()))
        player=ModuleType('hd2h.player_input');player.PlayerInput=self.inputs
        with patch.dict(sys.modules,{'holistic_qa':qa,'hd2h.controls':controls,'hd2h.player_input':player}):
            spec=importlib.util.spec_from_file_location('bound_driver',Path(__file__).with_name('mission_driver.py'))
            self.d=importlib.util.module_from_spec(spec);spec.loader.exec_module(self.d)
        self.qa=qa
        timer=patch.object(self.d.time,'monotonic',side_effect=lambda:self.clock);timer.start();self.addCleanup(timer.stop)
        self.d.mission_ended=Mock(return_value=False)
        self.d.face_waypoint=Mock(return_value=True)
        self.focus_switch=False

    def stem(self,folder,label):
        folder.mkdir(parents=True,exist_ok=True);return folder/label

    def shoot(self,pid,path):
        self.shots.append((pid,str(path)));path.write_bytes(b'fake image');return {'file':str(path)}

    def legacy_snapshot(self,label):
        current=self.qa.active()
        return {'image':self.shoot(current['pid'],self.stem(Path(current['run'])/'observations',label).with_suffix('.png'))}

    def view(self):
        return {'ready':True,'state':4,'health':{'current':100,'maximum':100},'position':[0,0,0],'targets':[]}

    def inputs(self,manifest):
        def perform(**kw):
            if self.focus_switch:self.active=self.changed
            kw['before_send'](kw['seconds']+.15)
            self.sent.append(manifest.copy());self.clock+=1
        return SimpleNamespace(perform=perform)

    def test_outer_to_inner_switch_sends_no_input_or_wrong_run_evidence(self):
        reserve=self.d._reserve_receipt
        def changed(*args):
            out=reserve(*args);self.active=self.changed;return out
        with patch.object(self.d,'_reserve_receipt',side_effect=changed):
            result=self.d.drive(20,0,1,'switch',travel=True)
        self.assertEqual(result['status'],'session-changed')
        self.assertFalse(self.sent);self.assertFalse(self.shots)
        self.assertFalse(list(self.other.iterdir()))
        self.assertEqual(json.loads((self.first/'driver-switch.result.json').read_text())['pid'],11)

    def test_session_change_during_focus_stops_before_press(self):
        self.focus_switch=True
        result=self.d.drive(20,0,1,'focus',travel=True)
        self.assertEqual(result['status'],'session-changed')
        self.assertFalse(self.sent);self.assertFalse(self.shots)

    def test_switch_before_final_snapshot_is_not_associated_with_first_run(self):
        def finished(*args,**kwargs):self.active=self.changed;return {'status':'arrived'}
        with patch.object(self.d,'_drive',side_effect=finished):
            result=self.d.drive(20,0,1,'end')
        self.assertFalse(self.shots)
        self.assertIn('snapshotError',result)
        self.assertEqual(result['pid'],11)
        self.assertFalse(list(self.other.iterdir()))

    def test_stable_session_sends_and_captures_only_pinned_identity(self):
        result=self.d.drive(20,0,1,'stable',travel=True)
        self.assertEqual(result['status'],'timeout')
        self.assertEqual([m['pid'] for m in self.sent],[11])
        self.assertEqual([s[0] for s in self.shots],[11])
        self.assertEqual(result['pid'],11)

    def test_changed_session_after_telemetry_never_moves(self):
        def changed(_):self.active=self.changed;return self.view()
        self.d.Controls.return_value.call=changed
        result=self.d.drive(20,0,1,'telemetry',travel=True)
        self.assertEqual(result['status'],'session-changed')
        self.assertFalse(self.sent);self.assertFalse(self.shots)

    def test_snapshot_session_change_keeps_pinned_pid_but_marks_unqualified(self):
        original=self.qa.capture.shoot
        def changed(*args):
            result=original(*args);self.active=self.changed;return result
        self.qa.capture.shoot=changed
        result=self.d.drive(20,0,1,'capture',travel=True)
        self.assertEqual([s[0] for s in self.shots],[11])
        self.assertNotIn('snapshot',result);self.assertIn('snapshotError',result)
        record=json.loads((self.first/'observations/capture.json').read_text())
        self.assertEqual(record['status'],'unqualified');self.assertEqual(record['pid'],11)
        self.assertFalse(list(self.other.iterdir()))

if __name__=='__main__':unittest.main()
