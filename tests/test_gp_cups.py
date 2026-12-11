"""HOST: the Grand Prix cup scripts of the gate are what tools/gp_cups.py writes, one per cup in cup order, with each cup's courses (6 x cup + round)
under a documented driver; the retire control differs from the King Cup's script only at Fire Field."""
from pathlib import Path
import re
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
SCRIPTS = ROOT / 'tools' / 'engine_gate' / 'scripts'


class GpCupScripts(unittest.TestCase):
    def test_scripts_are_current(self):
        r = subprocess.run([sys.executable, str(ROOT / 'tools' / 'gp_cups.py'), '--check'], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)

    def test_each_cup_has_six_rounds_and_an_ending(self):
        for name, press in (('jack', 0), ('queen', 1), ('king', 2), ('joker', 3)):
            t = (SCRIPTS / ('cup-%s.txt' % name)).read_text()
            self.assertEqual(len(re.findall(r'^mark round\d_start$', t, re.M)), 6, name)
            self.assertEqual(len(re.findall(r'^mark round\d_standings$', t, re.M)), 6, name)
            head = t.split('mark cups_sel')[0].split('mark cups')[1]
            self.assertEqual(head.count('pad 8000 2'), press, name)       # RIGHT once per cup before the board's A
            self.assertIn('mark ending', t)
            self.assertTrue(t.rstrip().endswith('mark title_after'))

    def test_red_canyon_2_is_king_cup_round_4(self):
        t = (SCRIPTS / 'cup-king.txt').read_text()
        rounds = t.split('mark round4_load')[1].split('mark round4_start')[0]
        self.assertIn('poke _fzx_gate_drv', rounds)                      # round 4 = course 15 = Red Canyon 2: its R01 variant is poked

    def test_retire_control_forces_round_1_to_retire(self):
        a = (SCRIPTS / 'cup-king.txt').read_text().splitlines()
        b = (SCRIPTS / 'ctl-cup-retire.txt').read_text().splitlines()
        self.assertTrue(any('poke _fzx_scn_force_end 2' in l for l in b))
        self.assertFalse(any('_fzx_scn_force_end' in l for l in a))

    def test_poked_rounds_set_the_planned_places(self):
        import importlib.util
        spec = importlib.util.spec_from_file_location('gp_cups', ROOT / 'tools' / 'gp_cups.py')
        mod = importlib.util.module_from_spec(spec); spec.loader.exec_module(mod)
        for name, places in mod.PLACES.items():
            t = (SCRIPTS / ('cup-%s.txt' % name)).read_text()
            got = [int(x) for x in re.findall(r'^poke _fzx_gate_place (\d+)$', t, re.M)]
            self.assertEqual(got, [p for p in places if p], name)
            self.assertIsNone(places[0], name)                           # round 1 is a real-driven round

if __name__ == '__main__':
    unittest.main()
