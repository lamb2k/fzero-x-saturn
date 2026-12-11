#!/usr/bin/env python3
"""Score the original front end's mode routes (Practice and Death Race from the mode board), EMULATOR tier (Ymir).

Evidence layout under EV (runs made with tools/engine_gate/scripts/front-*.txt on a scenes image, no audio needed):
  builds/<build>/fzs-engine.sym            the image's symbols
  runs/<run>/{result.txt,<mark>.wram-high,<mark>.wram-low}
Runs: practice (front-practice.txt), death (front-death.txt), vs (front-vs.txt, the sign that must refuse), and the control
runs of the same scripts on an image built with ENG_MODES=0 (practice-off, death-off: the confirm path must refuse the sign).

A route passes when the race it entered is the mode that was picked on the board: the session at race_start holds the mode, the
course, the class and the confirmation; the live field was built for that mode, class and course row (fzx_field_ident words);
the screens were visited in the original order (mode board 7, cup board 10 for Practice, machine grid 11, settings 2, race 4).
Usage: front_modes_score.py EV [--build NAME] [--control-builds practice-off,death-off]. Exit 0 when every check passes and every
control fails as it must."""
import argparse
import struct
import sys
from pathlib import Path

PRACTICE = dict(mode=5, course=8, row=8, cls=1, screens=['board', 'cups', 'rounds2', 'grid', 'settings'], scenes=[7, 10, 10, 11, 2])
DEATH = dict(mode=2, course=54, row=24, cls=3,   # row: the course's place in the select table (Death Race is the 25th)
              screens=['board_death', 'grid', 'settings'], scenes=[7, 11, 2])


def load_syms(path):
    sym = {}
    for line in Path(path).read_text().splitlines():
        p = line.split()
        if len(p) == 3:
            sym.setdefault(p[2].split('.lto_priv.')[0], int(p[0], 16))
    return sym


class Run:
    def __init__(self, ev, name, build):
        self.d = ev / 'runs' / name
        self.sym = load_syms(ev / 'builds' / build / 'fzs-engine.sym')
        self.lines = (self.d / 'result.txt').read_text().splitlines() if (self.d / 'result.txt').exists() else []
        self.marks = {}
        for line in self.lines:
            p = line.split()
            if len(p) >= 4 and p[0] == 'mark':
                self.marks[p[1]] = int(p[3])

    def raw(self, mark, sym, n):
        hi = (self.d / (mark + '.wram-high')).read_bytes()
        lo = (self.d / (mark + '.wram-low')).read_bytes()
        a = self.sym['_' + sym] & 0x07ffffff
        if 0x06000000 <= a < 0x06100000:
            return hi[a - 0x06000000:a - 0x06000000 + n]
        return lo[a - 0x00200000:a - 0x00200000 + n]

    def words(self, mark, sym, n):
        return struct.unpack('>%dI' % n, self.raw(mark, sym, 4 * n))

    def scene(self, mark):
        return self.words(mark, 'fzx_scn_report', 2)[1]


def judge(run, want):
    """(ok, why) for one route against what it should have entered."""
    why = []
    if 'race_start' not in run.marks:
        return False, ['no race_start mark (the route never reached the race)']
    seen = []
    for name, scene in zip(want['screens'], want['scenes']):
        if name not in run.marks:
            why.append('no %s mark' % name)
            continue
        got = run.scene(name)
        seen.append(got)
        if got != scene:
            why.append('%s: scene %d, want %d' % (name, got, scene))
    if run.scene('race_start') != 4:
        why.append('race_start: scene %d, want 4' % run.scene('race_start'))
    ses = struct.unpack('>HBBHBBBBBBI', run.raw('race_start', 'fzx_session', 16))
    version, mode, course, machine, skin, players, diff, cup, pr, conf, slider = ses
    if mode != want['mode']:
        why.append('session mode %d, want %d' % (mode, want['mode']))
    if course != want['course']:
        why.append('session course %d, want %d' % (course, want['course']))
    if diff != want['cls']:
        why.append('session class %d, want %d' % (diff, want['cls']))
    if conf != 1:
        why.append('session not confirmed')
    ident = run.words('race_start', 'fzx_field_ident', 8)
    if ident[0] != 0x46494431:
        why.append('no live field identity (magic %08x)' % ident[0])
    elif (ident[4], ident[5]) != (want['cls'], want['mode']):
        why.append('the field was built for class %d mode %d, want %d / %d' % (ident[4], ident[5], want['cls'], want['mode']))
    row = run.words('race_start', 'fzx_cid_index', 1)[0]
    if row != want['row']:
        why.append('course row %d, want %d' % (row, want['row']))
    info = 'scenes %s, session mode %d course %d class %d machine %d skin %d, field ident mode %d class %d row %d, course row %d' % (
        '>'.join(str(s) for s in seen) + '>4', mode, course, diff, machine, skin, ident[5], ident[4], ident[3], row)
    return not why, why or [info]


def judge_refused(run, board_mark, from_scene=7):
    """The sign must refuse: the board is still the scene after the press, no race was entered."""
    why = []
    if 'race_start' in run.marks:
        why.append('the route entered a race')
    if board_mark not in run.marks:
        return False, ['no %s mark' % board_mark]
    if run.scene(board_mark) != from_scene:
        why.append('after the press the scene is %d, want %d (still on the board)' % (run.scene(board_mark), from_scene))
    return not why, why or ['refused: still on the mode board (scene %d), no race' % from_scene]


def score(ev, build='fe', off_build='fe-off', prefix=''):
    """(checks, controls) for the three routes and their five controls, for the engine gate and the command line.
    checks: [(subject, ok, detail)]; controls: [(key, failed_as_required, detail)] (a control whose run is missing did not fail as required).
    prefix: put before the run names (the gate's runs are front-practice, front-death, front-vs, front-practice-off, front-death-off)."""
    ev = Path(ev)
    checks = []
    rows = [('practice', prefix + 'practice', build, lambda r: judge(r, PRACTICE)),
            ('death', prefix + 'death', build, lambda r: judge(r, DEATH)),
            ('vs', prefix + 'vs', build, lambda r: judge_refused(r, 'vs_refused'))]
    for subject, run, b, fn in rows:
        try:
            ok, why = fn(Run(ev, run, b))
        except (OSError, KeyError, struct.error) as e:
            ok, why = False, ['run missing or unreadable: %s' % e]
        checks.append((subject, ok, '; '.join(why)))
    # Controls: each must fail as it should.
    ctl = [('practice-as-death', prefix + 'practice', build, lambda r: judge(r, DEATH), 'the Practice route judged as Death Race'),
           ('death-as-practice', prefix + 'death', build, lambda r: judge(r, PRACTICE), 'the Death Race route judged as Practice'),
           ('practice-off', prefix + 'practice-off', off_build, lambda r: judge(r, PRACTICE), 'the Practice script on an ENG_MODES=0 image'),
           ('death-off', prefix + 'death-off', off_build, lambda r: judge(r, DEATH), 'the Death Race script on an ENG_MODES=0 image'),
           ('vs-as-entered', prefix + 'vs', build, lambda r: judge(r, PRACTICE), 'the VS sign judged as a route that must enter a race')]
    controls = []
    for name, run, b, fn, how in ctl:
        try:
            ok, why = fn(Run(ev, run, b))
        except (OSError, KeyError, struct.error) as e:
            controls.append((name, False, '%s: control run missing or unreadable: %s' % (how, e)))
            continue
        controls.append((name, not ok, '%s: %s' % (how, '; '.join(why)[:200])))
    return checks, controls


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('ev')
    ap.add_argument('--build', default='fe')
    ap.add_argument('--off-build', default='fe-off')
    ap.add_argument('--prefix', default='', help='put before the run names')
    a = ap.parse_args()
    checks, controls = score(a.ev, a.build, a.off_build, a.prefix)
    print('| check | subject | status | value |')
    bad = 0
    for subject, ok, why in checks:
        bad += not ok
        print('| front | %s | %s | %s |' % (subject, 'PASS' if ok else 'FAIL', why))
    for name, failed, why in controls:
        bad += not failed
        print('| ctl-front-%s | %s | %s |' % (name, 'PASS' if failed else 'FAIL', why))
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
