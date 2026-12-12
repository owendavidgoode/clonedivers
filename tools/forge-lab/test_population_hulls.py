import unittest
from population_hulls import association, load_samples


class HullReview(unittest.TestCase):
    def setUp(self):
        lines=[]
        for n,time in enumerate(('23:59:58.00','00:00:00.00','00:00:02.00')):
            prefix=f'{time} QA_EMPIRE '
            fields=f'n={n} state=4 gen=3'
            lines.append(prefix+f'SAMPLE {fields} a=1/4/4 camera=3,4,5')
            for i in range(1,5):
                lines.append(prefix+f'ROW {fields} serial={i} label=a continuous=1 pos={i*10},4,40')
        self.samples=load_samples(lines)

    def result(self):
        return association(self.samples,'2026-12-12T00:00:00.05Z')

    def test_midnight(self):
        reply=self.result()
        self.assertEqual(reply['samples'],[0,1,2])
        self.assertEqual(reply['dt_ms'],-50)
        self.assertEqual(len(reply['aim']),4)
        self.assertEqual(reply['reason'],'manual review only')

    def test_missing_or_changed(self):
        for field,new in [('gen','4'),('a','0/0/0'),('t',10),('camera','nan,2,3'),
                          ('state','3'),('camera','140,4,5')]:
            with self.subTest(field=field):
                old=self.samples[2][field]
                self.samples[2][field]=new
                self.assertNotIn('aim',self.result())
                self.samples[2][field]=old
        del self.samples[0]
        self.assertNotIn('aim',self.result())

    def test_replacement_or_unstable(self):
        for field,new in [('continuous','0'),('serial','2'),('serial','7'),
                          ('pos','1,20,42'),('pos','20,4,40'),('pos','1,2')]:
            with self.subTest(field=field):
                row=self.samples[0]['rows'][0]
                old=row[field]
                row[field]=new
                self.assertNotIn('aim',self.result())
                row[field]=old
