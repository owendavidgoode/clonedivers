"""Production G36 reproduction/negative tests, ordinary offline asset reads only."""
import functools
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

spec=importlib.util.spec_from_file_location('stud_production_test',Path(__file__).with_name('build-lego-stud-blaster-production.py'))
p=importlib.util.module_from_spec(spec)
spec.loader.exec_module(p)


class ProductionAsset(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        root=Path('D:/HellForge/game/data')
        p.B.H.verify_native_build(root)
        cls.index=json.loads(Path('D:/ClaudeWork/empire-forge/native-index-25480438.json').read_text(encoding='utf-8'))
        native=p.B.N.NativeSlim(root)
        native.chunk=functools.lru_cache(maxsize=2)(native.chunk)
        def stock(identity,kind):
            provider=cls.index[f'{identity:016x}.{kind:016x}'][0]['archive']
            return native.resource(provider,identity,kind)[1]
        cls.inputs=(stock(p.B.UNIT,p.B.P.UNIT),stock(p.M.NATIVE_MATERIAL,p.B.V.MATERIAL),
                    stock(p.M.NATIVE_LUT,p.M.TEXTURE),stock(p.M.NATIVE_PARENT,p.B.V.MATERIAL))
        provider=cls.index[f'{p.B.UNIT:016x}.{p.B.P.UNIT:016x}'][0]['archive']
        cls.header=native.read(provider,0,72)
        cls.resources,cls.report=p.compose(*cls.inputs)

    def test_composition_never_opens_qa_or_other_paths(self):
        with patch.object(Path,'open',side_effect=AssertionError('Pure authoring opened a path')):
            resources,report=p.compose(*self.inputs)
        self.assertFalse(report['sourceArtifactDependency'])
        self.assertEqual({k:v.parts() for k,v in resources.items()},
                         {k:v.parts() for k,v in self.resources.items()})

    def test_two_caller_slots_reproduce_exact_v2_archive_hashes(self):
        with tempfile.TemporaryDirectory() as directory:
            for slot in (1048,1199):
                output=Path(directory)/str(slot)
                files=p.write_candidate(output,slot,self.header,self.resources)
                self.assertEqual({x['sha256'] for x in files.values()},set(p.V2_ARCHIVE_SHA))
                self.assertIn(f'9ba626afa44a3aa3.patch_{slot}',files)

    def test_existing_output_and_invalid_slots_fail_before_writes(self):
        for slot in (-1,999,10000,True,'1048'):
            with self.subTest(slot=slot),self.assertRaises(ValueError):p.archive_name(slot)
        with tempfile.TemporaryDirectory() as directory:
            out=Path(directory);marker=out/'keep';marker.write_bytes(b'original')
            with self.assertRaises(FileExistsError):p.write_candidate(out,1048,self.header,self.resources)
            self.assertEqual(marker.read_bytes(),b'original')
            self.assertEqual(list(out.iterdir()),[marker])

    def test_changed_native_source_is_refused(self):
        inputs=list(self.inputs)
        raw,stream,gpu=inputs[0]
        inputs[0]=(raw[:-1]+bytes([raw[-1]^1]),stream,gpu)
        with self.assertRaisesRegex(ValueError,'native payload differs'):p.compose(*inputs)

    def test_missing_dependency_and_private_identity_collision_are_refused(self):
        external=self.report['externalResourceKeys']
        dependencies=p.verify_closure(self.resources,external,self.index)
        self.assertEqual(len(dependencies),len(external))
        small={f'{i:016x}.{t:016x}':[{'archive':'native'}] for i,t in external}
        missing=dict(small);missing.pop(next(iter(missing)))
        with self.assertRaisesRegex(ValueError,'Missing supported native dependency'):
            p.verify_closure(self.resources,external,missing)
        identity,kind=next(k for k in self.resources if k!=(p.B.UNIT,p.B.P.UNIT))
        small[f'{identity:016x}.{kind:016x}']=[{'archive':'collision'}]
        with self.assertRaisesRegex(ValueError,'collides with native'):
            p.verify_closure(self.resources,external,small)


if __name__=='__main__':unittest.main()
