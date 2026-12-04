"""Loadout selection contract, with no live adapters or game imports."""
import importlib.util
from pathlib import Path
import sys
from types import ModuleType, SimpleNamespace
import unittest
from unittest.mock import Mock, patch


class LoadoutReview(unittest.TestCase):
    def setUp(self):
        qa=ModuleType('holistic_qa');qa.active=Mock(return_value={'pid':1,'run':'r','hellforge_run':'f'})
        qa.paths=Mock();qa.snapshot=Mock(side_effect=lambda label:{'image':{'file':label+'.png'}})
        controls=ModuleType('hd2h.controls');controls.Controls=Mock(return_value=SimpleNamespace(call=Mock(return_value={'stratagems':[118,92,115,27]})))
        player=ModuleType('hd2h.player_input');player.PlayerInput=Mock()
        with patch.dict(sys.modules,{'holistic_qa':qa,'mission_driver':ModuleType('mission_driver'),
                                    'hd2h.controls':controls,'hd2h.player_input':player}):
            spec=importlib.util.spec_from_file_location('loadout_subject',Path(__file__).with_name('combat_soak.py'))
            self.subject=importlib.util.module_from_spec(spec);spec.loader.exec_module(self.subject)
        self.qa=qa;self.inputs=SimpleNamespace(perform=Mock());self.controls=controls
        self.sleep=patch.object(self.subject.time,'sleep');self.sleep.start();self.addCleanup(self.sleep.stop)

    def test_persisted_matching_slots_without_visual_review_never_sends(self):
        with self.assertRaisesRegex(RuntimeError,'visual'):
            self.subject.select_combat_loadout(self.inputs,'test')
        self.inputs.perform.assert_not_called()
        self.controls.Controls.assert_not_called()

    def test_closed_or_wrong_entry_menu_stops_before_selection_keys(self):
        review=Mock(return_value=False)
        with self.assertRaisesRegex(RuntimeError,'visual'):
            self.subject.select_combat_loadout(self.inputs,'test',review=review)
        self.assertEqual(self.inputs.perform.call_count,1)
        self.assertEqual(self.inputs.perform.call_args.kwargs['keys'],('2',))
        self.controls.Controls.assert_not_called()

    def test_empty_final_slots_refuse_despite_matching_persisted_values(self):
        review=Mock(side_effect=[True,False])
        with self.assertRaisesRegex(RuntimeError,'visual'):
            self.subject.select_combat_loadout(self.inputs,'test',review=review)
        self.assertEqual(review.call_count,2)
        self.assertNotIn(('B',),[c.kwargs['keys'] for c in self.inputs.perform.call_args_list])

    def test_explicit_entry_and_final_review_return_supplemental_values(self):
        stages=[]
        def review(stage,image,expected):
            stages.append((stage,expected));self.assertIn('image',image);return True
        result=self.subject.select_combat_loadout(self.inputs,'test',review=review)
        self.assertEqual(result,[118,92,115,27])
        self.assertEqual(stages,[('loadout-menu-open',None),('four-populated-slots',[118,92,115,27])])

    def test_changed_session_during_review_stops_before_more_input(self):
        def review(*args):
            self.qa.active.return_value={'pid':2,'run':'other','hellforge_run':'other'};return True
        with self.assertRaisesRegex(RuntimeError,'session'):
            self.subject.select_combat_loadout(self.inputs,'test',review=review)
        self.assertEqual(self.inputs.perform.call_count,1)

    def test_soak_without_review_refuses_before_any_session_work(self):
        with self.assertRaisesRegex(RuntimeError,'visual'):
            self.subject.run(1,1)
        self.qa.active.assert_not_called()

    def test_review_exceeding_bound_stops_before_more_input(self):
        clock=[0.0]
        def review(*args):
            clock[0]=121.0;return True
        with patch.object(self.subject.time,'monotonic',side_effect=lambda:clock[0]):
            with self.assertRaisesRegex(RuntimeError,'deadline'):
                self.subject.select_combat_loadout(self.inputs,'test',review=review)
        self.assertEqual(self.inputs.perform.call_count,1)

if __name__=='__main__':unittest.main()
