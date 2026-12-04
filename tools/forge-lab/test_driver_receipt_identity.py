"""Repeated driver-label evidence preservation using only fake adapters."""
import importlib.util
import json
from pathlib import Path
import sys
import tempfile
from types import ModuleType
import unittest
from unittest.mock import Mock, patch

class DriverReceipts(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory();self.addCleanup(self.temp.cleanup)
        self.root=Path(self.temp.name)
        qa=ModuleType('holistic_qa');qa.active=Mock(return_value={'run':str(self.root)})
        qa.save=lambda path,data:Path(path).write_text(json.dumps(data))
        qa.snapshot=Mock()
        controls=ModuleType('hd2h.controls');controls.Controls=Mock()
        player=ModuleType('hd2h.player_input');player.PlayerInput=Mock()
        with patch.dict(sys.modules,{'holistic_qa':qa,'hd2h.controls':controls,'hd2h.player_input':player}):
            spec=importlib.util.spec_from_file_location('receipt_driver',Path(__file__).with_name('mission_driver.py'))
            self.d=importlib.util.module_from_spec(spec);spec.loader.exec_module(self.d)
        self.d._drive=Mock(side_effect=[{'status':'arrived','witness':1},{'status':'timeout','witness':2}])

    def saved(self):
        return [json.loads(p.read_text()) for p in self.root.glob('driver-*.result.json')]

    def test_same_label_preserves_both_attempt_results(self):
        self.d.drive(1,2,3,'route')
        original=(self.root/'driver-route.result.json').read_bytes()
        self.d.drive(1,2,3,'route')
        self.assertEqual((self.root/'driver-route.result.json').read_bytes(),original)
        self.assertEqual({r['witness'] for r in self.saved()},{1,2})
        labels=[c.args[3] for c in self.d._drive.call_args_list]
        self.assertEqual(len(set(labels)),2)

    def test_existing_trace_without_result_is_not_reused(self):
        trace=self.root/'driver-route.jsonl';trace.write_text('historical trace\n')
        self.d.drive(1,2,3,'route')
        self.assertNotEqual(self.d._drive.call_args.args[3],'route')
        self.assertEqual(trace.read_text(),'historical trace\n')

    def test_failed_repeat_preserves_old_success_and_separate_error(self):
        self.d.drive(1,2,3,'route')
        self.d._drive.side_effect=RuntimeError('new attempt refused')
        with self.assertRaisesRegex(RuntimeError,'new attempt refused'):self.d.drive(1,2,3,'route')
        rows=self.saved();self.assertEqual(len(rows),2)
        self.assertEqual({r['status'] for r in rows},{'arrived','error'})

    def test_an_in_progress_reservation_already_blocks_reuse(self):
        label,receipt=self.d._reserve_receipt(self.root,'route')
        original=receipt.read_bytes()
        self.d.drive(1,2,3,'route')
        self.assertEqual(receipt.read_bytes(),original)
        self.assertNotEqual(self.d._drive.call_args.args[3],label)

    def test_failed_reservation_never_starts_driver(self):
        with patch.object(self.d,'_reserve_receipt',side_effect=OSError('disk unavailable')):
            with self.assertRaises(OSError):self.d.drive(1,2,3,'route')
        self.d._drive.assert_not_called()

if __name__=='__main__':unittest.main()
