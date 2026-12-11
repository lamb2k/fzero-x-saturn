#!/usr/bin/env python3
"""gp_cups.py [--check]: the Grand Prix cup scripts of the engine gate (tools/engine_gate/scripts/cup-*.txt).

One script per cup (Jack, Queen, King, Joker): title, mode board (Grand Prix), cup board (RIGHT to the cup), machine grid, settings, then R (the first paint scheme), X (balance 0, the setting of the HOST references, as the gate's course scripts) and six
rounds. Each round pokes the driver that finishes that course (the scenes-gp image, ENG_GATE_DRV_POKE: the R03 look-ahead driver by default, or the
R01 driver with the gains and lateral target of the course's documented variant, saturn/engine/COURSES.md and the matrix's courses), races to RESULTS,
and marks roundN_start / roundN_results / roundN_standings (the dump names tools/gp_order.py reads); A moves on. The last round continues to the
ending screen (scene 9) and the title (scene 1). `--check` fails when the files on disk differ from what this tool writes.
Round 1 of each cup is driven for real; later rounds end WAIT fields in with the player classified at a chosen place (fzx_gate_place, PLACES),
so the points, standings, reversed grid and ending are known. cup-notfirst.txt is a Jack Cup the player does not win (no cup clear).
ctl-cup-retire.txt is the King Cup with round 1 forced to retire (fzx_scn_force_end): the cup must then fail its checks.

Pad words (ymir-gate): 0400 A, 0800 START, 4000 LEFT, 8000 RIGHT, 0100 B. Scene numbers: engine_scenes.h (3 LOAD, 4 RACE, 5 RESULTS, 7 MODES,
9 ENDING, 10 CUPS, 11 MACHINE_GRID)."""
import struct, sys
from pathlib import Path

OUT = Path(__file__).resolve().parent / 'engine_gate' / 'scripts'
CUPS = ['jack', 'queen', 'king', 'joker']
# The player's finishing place per round (None: a real-driven round, whatever the engine's field gives). A poked round ends at WAIT fields after its start with
# the player classified at that place (ENG_GATE_DRV_POKE's fzx_gate_place): the cup flow (points, standings, reversed grid, ending) is what these rows test;
# driving is the per-course rows' job. Round 1 of every cup is driven for real (the course's documented driver finishes it from the cup grid).
PLACES = {
    'jack': [None, 1, 3, 1, 2, 1],
    'queen': [None, 2, 1, 3, 1, 1],
    'king': [None, 1, 1, 2, 1, 3],
    'joker': [None, 3, 1, 1, 1, 2],
    'notfirst': [None, 8, 12, 5, 20, 9],     # a Jack Cup the player does not win: its cup clear must not be marked
}
WAIT = 700   # fields after the start mark; the poke then waits for drive tick 480 (the field is racing) in the engine
# course index -> (kl, kh, target) of the R01 driver; absent: the R03 look-ahead driver (finishes Jack, White Land 1 and Mute City 3 in a cup).
R01 = {
    12: (0.006, 3.0, -120.0),    # Fire Field (in a cup the nominal gains fall off at tick 3600: this finishes at tick 6900)
    15: (0.008, 3.5, -30.0),     # Red Canyon 2 (scenes-drv-rc2)
    19: (0.004, 3.5, 0.0),       # Devil's Forest 3 (the nominal gains retire from the cup grid at tick 1800)
    20: (0.004, 3.5, 30.0),      # Space Plant (scenes-drv-sp)
    22: (0.004, 3.5, -90.0),     # Port Town 2 (scenes-drv-pt2)
}
DEFAULT_R01 = (0.004, 2.5, 0.0)   # the nominal R01 driver
R03 = {0, 1, 2, 3, 4, 5, 9, 11, 17}   # 9: Mute City 2 retires under the nominal R01 gains from the cup grid


def fhex(x):
    return '0x%08x' % struct.unpack('>I', struct.pack('>f', x))[0]


def driver_for(course):
    if course in R03:
        return None
    return R01.get(course, DEFAULT_R01)


def script(cup, retire=False, name=None):
    name = name or CUPS[cup]
    places = PLACES.get(name, [None] * 6)
    o = ['# Grand Prix %s Cup, six rounds to the ending (scenes-gp image; tools/gp_cups.py writes this file).' % CUPS[cup].title()]
    if retire:
        o.append('# Control: round 1 is forced to retire (fzx_scn_force_end); the cup must fail.')
    o.append('until 1 1 3000\nwait 4\nmark title\nwait 220\npad 0800 2\nuntil 7 1 1200\nwait 20\nmark board\npad 4000 2\nwait 8\nmark board_gp\n'
             'pad 0400 2\nuntil 10 1 1600\nwait 20\nmark cups')
    for _ in range(cup):
        o.append('pad 8000 2\nwait 8')
    o.append('mark cups_sel\npad 0400 2\nuntil 11 1 1600\nwait 20\nmark grid\npad 0400 2\nuntil 2 1 1600\nwait 4\nmark settings\npad 0080 2\nwait 6\npad 0040 3\nwait 6\nmark settings_x\npad 0400 2')
    for r in range(1, 7):
        course = cup * 6 + r - 1
        d = driver_for(course)
        pl = places[r - 1]
        o.append('until 3 1 3000\nmark round%d_load' % r)
        if d is None:
            o.append('poke _fzx_e1_driver 2')
        else:
            o.append('poke _fzx_e1_driver 1\npoke _fzx_gate_drv %s\npoke _fzx_gate_drv+4 %s\npoke _fzx_gate_drv+8 %s' % tuple(fhex(v) for v in d))
        o.append('until 4 1 4000\nmark round%d_start' % r)
        if retire and r == 1:
            o.append('wait %d\npoke _fzx_scn_force_end 2' % WAIT)
        elif pl is not None:
            o.append('wait %d\npoke _fzx_gate_place %d' % (WAIT, pl))
        o.append('until 5 1 16000\nwait 6\nmark round%d_results\npad 0400 2\nwait 40\nmark round%d_standings' % (r, r))
        if r < 6:
            o.append('pad 0400 2')
        else:
            o.append('pad 0400 2\nuntil 9 1 400\nwait 20\nmark ending\npad 0400 2\nuntil 1 1 400\nwait 20\nmark title_after')
    return '\n'.join(o) + '\n'


def files():
    f = {'cup-%s.txt' % n: script(i) for i, n in enumerate(CUPS)}
    f['cup-notfirst.txt'] = script(0, name='notfirst')
    f['ctl-cup-retire.txt'] = script(2, retire=True)
    return f


if __name__ == '__main__':
    bad = []
    for name, text in files().items():
        p = OUT / name
        if '--check' in sys.argv:
            if not p.exists() or p.read_text() != text:
                bad.append(name)
        else:
            p.write_text(text, newline='\n')
    if bad:
        sys.exit('stale: %s (run tools/gp_cups.py)' % ', '.join(bad))
