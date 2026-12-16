#!/usr/bin/env python3
"""Offline regression tests for Track 7 selection, RIFF bounds and v154 routing."""
import importlib
import struct
import unittest

import numpy as np

G = importlib.import_module('verify-voices-v25')
E = importlib.import_module('build-empire-voices-v25')
F = importlib.import_module('build-voice-fill')


def chunk(tag: bytes, data: bytes) -> bytes:
    return tag + struct.pack('<I',len(data)) + data


def bank(extra: bytes = b'') -> bytes:
    def obj(kind: int, identity: int, body: bytes) -> bytes:
        return struct.pack('<BII', kind, len(body)+4, identity) + body

    sound = struct.pack('<IBI',0x40001,2,91)+bytes(9)
    hirc = (struct.pack('<I',4)+obj(2,10,sound)+obj(2,11,sound)
            +obj(3,12,struct.pack('<HI',0x403,10))+obj(4,13,struct.pack('<BI',1,12)))
    blob = chunk(b'BKHD',struct.pack('<I',154 ^ 0x9211bcac))+chunk(b'HIRC',hirc)+extra
    return struct.pack('<IIQ',0,len(blob),0)+blob


class VoiceTests(unittest.TestCase):
    def test_shared_sound_codec_and_event(self):
        converted = G.rebase(bank(),{91})
        rows, events, sounds = G.routes(converted)
        self.assertEqual((events,sounds), (1,2))
        self.assertEqual(rows[91], dict(plugin=65537,sounds=[10,11],events=[13]))
        self.assertEqual(sum(x!=y for x,y in zip(converted,bank())),2)
        self.assertEqual(G.rebase(converted,{91}),converted)

    def test_missing_didx_media(self):
        with self.assertRaises((ValueError,KeyError)):
            G.routes(bank(chunk(b'DIDX',struct.pack('<III',91,0,12))))

    def test_truncated_hirc(self):
        with self.assertRaises(ValueError):
            G.routes(bank()[:-1])

    def test_loudness_and_reproducibility(self):
        x = .3*np.sin(np.arange(12000)*.2)
        for dsp in ['preserve','stormtrooper_helmet_comm','orbital_comm']:
            encoded = G.render(x,24000,dsp)
            rate, out = G.wem(encoded,65537)
            self.assertEqual(len(out),24000)
            self.assertAlmostEqual(G.measure(out,rate)['lufs'],-19,places=2)
            self.assertEqual(encoded,G.render(x,24000,dsp))

    def test_bad_audio(self):
        silence = np.zeros(48000)
        data = G.pcm(silence)
        with self.assertRaises(ValueError):
            G.render(silence,48000)
        with self.assertRaises(ValueError):
            G.measure(silence,48000)
        with self.assertRaises(ValueError):
            G.wem(data,0x40001)
        with self.assertRaises(ValueError):
            G.wem(data[:-2],65537)
        with self.assertRaises(ValueError):
            G.wem(data[:60]+struct.pack('<I',100000)+data[64:],65537)

    def test_vorbis_bounds(self):
        fmt = bytearray(66)
        struct.pack_into('<HHI',fmt,0,0xffff,1,48000)
        struct.pack_into('<I',fmt,24,48000)
        struct.pack_into('<I',fmt,44,1)
        data = chunk(b'RIFF',b'WAVE'+chunk(b'fmt ',fmt)+chunk(b'data',b'\0\x10\0ab'))
        with self.assertRaises(ValueError):
            G.wem(data,0x40001)
        with self.assertRaises(ValueError):
            G.wem(data,65537)

    def test_mode_isolation(self):
        self.assertNotEqual(G.output('commandos').parent,G.output('clonedivers').parent)
        self.assertNotEqual(G.stream(71,G.SEAF),G.stream(71,G.EFFORT))

    def test_no_unrelated_cues(self):
        for text in ('Right.', 'Down.', "I've got you!", 'No!', 'North.', '50 meters.', None):
            self.assertEqual(E.choose(text,{E.norm(text or ''):[1]}),('',[]))
        self.assertEqual(E.choose('Enemy spotted!',{'enemy spotted':[7]}),('literal',[7]))
        self.assertEqual(E.choose('Enemy spotted!',{}),('contact',[]))

    def test_deep_intents(self):
        pool = {'get down':[1], 'call it off':[2], 'i need a second':[3],
                'i copy you':[4], 'got it':[5], 'enemy above us':[6],
                'reloading':[7], 'form up on me':[8], 'im hit':[9]}
        for text, expected in [('Grenade!',1), ('Sending in an Eagle!',1),
                               ('Cancel that.',2), ('Out of ammo!',3),
                               ('Sample acquired.',5), ('Drop ships!',6),
                               ('Reloading!',7), ('Follow me!',8)]:
            self.assertIn(expected,E.choose(text,pool)[1],text)
        for text in ['Thank you.', 'Requesting supplies.', 'Requesting objective equipment.',
                     'Affirmative target.', 'Entering shuttle.']:
            self.assertFalse(E.choose(text,pool)[1])
        self.assertNotIn(7,E.choose('Sample acquired.',pool)[1])

    def test_reviewed_seaf_groups(self):
        positions = [p for spans in E.SQUAD.values() for lo,hi in spans for p in range(lo,hi)]
        self.assertEqual(len(set(positions)),len(positions))
        self.assertTrue(all(0<=p<2040 for p in positions))
        cast = [i for group in E.CAST.values() for i in group]
        self.assertEqual(len(set(cast)),len(cast))
        self.assertNotIn(1736,cast)  # power to shields
        self.assertEqual(E.CAST['secure'][2075],'Secure the area!')
        self.assertEqual(E.CAST['rally'][1436],'For Empire and Emperor!')

    def test_effort_groups_and_envelope(self):
        self.assertNotIn('20',E.PLAYER_EFFORT)
        self.assertNotIn('18',E.PLAYER_EFFORT)
        self.assertEqual(E.PLAYER_EFFORT['15'],'death')
        self.assertTrue(set(E.EFFORTS['death']).isdisjoint(E.EFFORTS['hit']))
        x = np.linspace(0,1,9600)
        np.testing.assert_allclose(E.shape(x),E.shape(.15*x))
        self.assertFalse(np.allclose(E.shape(x),E.shape(x[::-1])))

    def test_v2_outputs_and_caption_length(self):
        for mode in G.MODES:
            self.assertIn('_v2',str(G.output(mode).relative_to(G.OUT)))
        self.assertNotEqual(G.stream(71,G.STANDARD),G.stream(71,G.SEAF))
        data = G.render(np.sin(np.arange(11025)*.3),11025)
        self.assertEqual(len(data),96064)

    def test_character_first(self):
        for slot in range(1,5):
            for pool in F.VARIANTS[slot].values():
                self.assertTrue(set(pool)<=F.DONORS.keys())
            self.assertGreater(len(F.variants(slot,'reload','Reloading!',0)),1)
            self.assertEqual(F.variants(slot,'vehicle_request','Requesting vehicle.',962961642),
                             (962961642,))
        self.assertEqual(F.variants(2,'low_visibility','Visibility decreasing.',0),(432893217,))
        self.assertEqual(F.variants(3,'item_ping','Package.',0),(926220819,))
        self.assertEqual(F.variants(1,'health','Out of stems.',0),(254308352,))
        self.assertEqual(F.variants(2,'walker_ping','Walker.',0),(1034584449,))

    def test_tactical_categories(self):
        cases = {'First one.':'target_ping','Walker.':'walker_ping','Loadout confirmed.':'ready',
                 'Rare sample acquired.':'pickup','Found something.':'found_something',
                 'Nice!':'nice','Supplies!':'supplies_ping','Support weapon!':'equipment_ping',
                 'Intel.':'item_ping','Local fauna.':'wildlife','Visibility decreasing.':'low_visibility',
                 'Fortifications.':'fortifications','Objective located.':'objective',
                 'Reloading.':'reload','Throwing grenade!':'grenade','Reinforcing!':'reinforce'}
        for slot in range(1,5):
            for text,category in cases.items():
                actual, donor = F.select_take(text,slot)
                self.assertEqual(actual,category,text)
                self.assertIn(donor,F.DONORS)
            for text in ('50 meters.','East.','Three.','Entering shuttle.',None):
                self.assertIsNone(F.select_take(text,slot)[1])


if __name__=='__main__':
    unittest.main()
