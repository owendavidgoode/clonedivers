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
