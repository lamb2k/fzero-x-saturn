#!/usr/bin/env python3
"""Score the race-start audio (docs/RACE_AUDIO.md) from Ymir runs of tools/engine_gate/scripts/race-start.txt. EMULATOR tier, MODELLED timing.

    race_audio_score.py EVIDENCE_DIR            # EVIDENCE_DIR/runs/<run>/{audio.wav,fields.txt,result.txt}

Runs it reads (all one scenes image with sound on, the script above; "data" = the data-only CUE, "ship" = the shipping mixed-mode disc):
    rs-base-data rs-new-data rs-base-ship rs-new-ship      base = the image before the change, new = the change
    rs-ctl1-data rs-ctl2-ship rs-ctl3-data                 the controls (ENG_SND_RACE_TEST 1, 2, 3): each must make its check fail

The effects are checked on the data-only discs: the new run's audio minus the base run's (aligned to the sample) holds only what the change
added, so the four cues show as four bursts, each starting a few fields after the physics tick of its timer value. The music is checked on the
shipping discs: the shipping run's audio minus the same image's data-only run holds only the CD audio (the fanfare, then the course piece).
Race timing: the base and new runs must show the same scene, phase, tick count and picture hash on every field.
Writes score.md in EVIDENCE_DIR and exits 0 only when every check passes and every control fails its check.
"""
import sys
import wave
from pathlib import Path

import numpy as np

CUE_TICKS = (240, 300, 360, 420)       # 460 - the timer values 220, 160, 100, 40
MUSIC_TICK = 459                       # the timer reaches 1
LATENCY_FIELDS = (1, 5)                # a cue's onset after its tick: the present pipeline (measured 3)
GO_FIELDS = (92, 106)                  # the GO gate, 100 fields
BEEP_MAX_FIELDS = 60
ACTIVE_RMS = 150.0                     # a field of the difference signal above this holds a cue (the emulator's own noise floor is about 60)
SOFT_ATTACK_MAX = 10                   # fields a burst's soft start may reach back


def load(ev, run):
    w = wave.open(str(ev / 'runs' / run / 'audio.wav'), 'rb')
    x = np.frombuffer(w.readframes(w.getnframes()), dtype='<i2').reshape(-1, w.getnchannels()).astype(np.int32)
    rows = [l.split() for l in (ev / 'runs' / run / 'fields.txt').read_text().splitlines() if l.strip()]
    fr = np.array([int(r[0]) for r in rows])
    return dict(x=x, rows=rows, frames=fr, spf=len(x) / fr[-1], total=int(fr[-1]))


def race_frame(r, tick):
    """The emulated frame of the first field of the race scene with at least `tick` physics ticks."""
    for row in r['rows']:
        if row[1] == '4' and int(row[7]) >= tick:
            return int(row[0])
    return None


def same_timing(a, b):
    ra = [[x[k] for k in (1, 2, 3, 4, 5, 7, 8)] for x in a['rows']]
    rb = [[x[k] for k in (1, 2, 3, 4, 5, 7, 8)] for x in b['rows']]
    bad = [i for i in range(min(len(ra), len(rb))) if ra[i] != rb[i]]
    return len(ra) == len(rb) and not bad, len(ra), bad[:3]


def aligned_diff(a, b, tick=12, span=8):
    """b - a over the race, b shifted to a: the shift is searched around the frame offset, on engine-only fields just after the race starts."""
    fa, fb = race_frame(a, tick), race_frame(b, tick)
    spf = a['spf']
    lo, hi = int((fa + 1) * spf), int((fa + 1 + span) * spf)
    exp = int(round((fb - fa) * spf))
    best = min((float(np.abs(a['x'][lo:hi] - b['x'][lo + s:hi + s]).mean()), s) for s in range(exp - 40, exp + 41))
    s = best[1]
    if s < 0:
        # b's race starts earlier than a's (the load of b took a field less): the first -s samples of a have no counterpart, a zero prefix keeps the
        # difference counted from the start of a's own run, as the callers read it. (A negative slice start wrapped from the end of b.)
        m = min(len(a['x']), len(b['x']) - s)
        d = np.zeros((m, a['x'].shape[1]), dtype=a['x'].dtype)
        hi = min(m, len(b['x']) - s)
        d[-s:hi] = b['x'][:hi + s] - a['x'][-s:hi]
        return d, best, fa
    n = min(len(a['x']), len(b['x']) - s)
    return b['x'][s:s + n] - a['x'][:n], best, fa


def field_rms(d, spf, f0, f1):
    out = []
    for f in range(f0, f1):
        seg = d[int(f * spf):int((f + 1) * spf)].astype(float)
        out.append(float(np.sqrt((seg ** 2).mean())) if len(seg) else 0.0)
    return np.array(out)


def bursts(rms, f0, gap=2):
    """(first field, last field) of each run of fields above ACTIVE_RMS, runs closer than `gap` fields joined."""
    on = np.where(rms > ACTIVE_RMS)[0]
    out = []
    for i in on:
        if out and i - out[-1][1] <= gap:
            out[-1][1] = i
        else:
            out.append([i, i])
    return [(f0 + a, f0 + b) for a, b in out]


def check_cues(base, new):
    """Four bursts, onsets 1..5 fields after their ticks, the first three short, the GO about 100 fields."""
    d, best, fa = aligned_diff(base, new)
    spf = base['spf']
    race0 = race_frame(base, 1)
    f0 = race0 + 150
    f1 = min(race0 + 570, base['total'] - 2)
    rms = field_rms(d, spf, f0, f1)
    b = bursts(rms, f0)
    # A cue starts softly (the clip's attack): walk each burst's start back over the fields that are already above the silent floor of
    # the difference (it is exactly zero between cues until the first cue ends).
    refined = []
    for s0, e0 in b:
        i = s0 - f0
        while i > 0 and rms[i - 1] > 5.0 and s0 - f0 - i < SOFT_ATTACK_MAX:
            i -= 1
        refined.append((f0 + i, e0))
    b = refined
    notes = []
    ok = len(b) == 4
    for k, (s, e) in enumerate(b[:4] if len(b) >= 4 else b):
        tick_frame = race_frame(base, CUE_TICKS[k]) if k < 4 else None
        lat = s - tick_frame
        length = e - s + 1
        good = LATENCY_FIELDS[0] <= lat <= LATENCY_FIELDS[1] and (GO_FIELDS[0] <= length <= GO_FIELDS[1] if k == 3 else length <= BEEP_MAX_FIELDS)
        ok = ok and good
        notes.append('cue %d: onset +%d fields after tick %d, %d fields long%s' % (k + 1, lat, CUE_TICKS[k], length, '' if good else ' (OUT OF BAND)'))
    if len(b) != 4:
        notes.append('%d bursts found, 4 expected' % len(b))
    return ok, '; '.join(notes) + '; alignment shift %d samples (mean error %.3f)' % (best[1], best[0]), len(b)


def check_music(ship, data, nomusic):
    """The CD audio of the run: the fanfare from the race start, quiet before the timer reaches 1, the course piece after.
    The fanfare is the shipping run minus the same image's data-only run. The course piece is the shipping run minus NOMUSIC, a shipping run of
    an image that differs only in not asking for it (ENG_SND_RACE_TEST=2): the sample-phase residual of the cues (up to about 1,200 rms in a field
    after the GO cue, 2026-12-11 head) is the same in both runs and cancels, where the ship-minus-data difference carried it as loud as the music's start."""
    d, best, _ = aligned_diff(data, ship)
    spf = data['spf']
    race0 = race_frame(data, 1)
    rms = field_rms(d, spf, race0, min(race0 + 565, data['total'] - 2))
    fan = next((i for i in range(0, 40) if rms[i] > 300), None)
    fan_mean = float(rms[60:240].mean())
    music_field = race_frame(data, MUSIC_TICK) - race0
    # aligned where both runs hold the same effects only (late in the quiet stretch before the first cue's end), not at the start where the menu music still fades
    d2, best2, _ = aligned_diff(nomusic, ship, tick=400)
    race0b = race_frame(nomusic, 1)   # d2 counts samples from the start of NOMUSIC's own run
    rms2 = field_rms(d2, nomusic['spf'], race0b, min(race0b + 565, nomusic['total'] - 2))
    before = float(rms2[380:459].max()) if len(rms2) > 459 else 0.0
    course = next((i for i in range(400, len(rms2)) if rms2[i] > 1000), None)
    after = float(rms2[music_field + 5:music_field + 60].mean()) if len(rms2) > music_field + 60 else 0.0
    ok = (fan is not None and 4 <= fan <= 30 and fan_mean > 800 and course is not None
          and music_field <= course <= music_field + 8 and float(rms[330:420].mean()) < 250 and before < 300 and after > 1000)
    return ok, ('fanfare onset +%s fields (race start), mean %.0f over +60..+240; quiet between (mean %.0f over +330..+420); course music (against the image without it) onset +%s '
                '(timer 1 at +%d), residual before it at most %.0f, mean %.0f over the next 55 fields' % (fan, fan_mean, float(rms[330:420].mean()), course, music_field, before, after)), course


def score(ev, prefix='rs-', alias=None):
    """(rows, controls) of the race-start audio: rows [(name, ok, value)], controls [(key, failed_as_required, value)].
    prefix goes before base-data, new-data, base-ship, new-ship, ctl1-data, ctl2-ship, ctl3-data (the gate's prefix is raudio-).
    alias maps a run to another that is the same image and script (the gate has no ctl1-data run: ctl1 is the base arm's image)."""
    ev = Path(ev)
    alias = alias or {}
    rows, controls = [], []

    def run(n):
        return prefix + alias.get(n, n)

    def have(*runs):
        return all((ev / 'runs' / run(r) / 'fields.txt').exists() and (ev / 'runs' / run(r) / 'audio.wav').exists() for r in runs)

    if have('base-data', 'new-data'):
        a, b = load(ev, run('base-data')), load(ev, run('new-data'))
        ok, n, bad = same_timing(a, b)
        rows.append(('timing: scene, phase, ticks, picture identical on every field (data-only discs)', ok, '%d fields%s' % (n, '' if ok else ', first differing rows %s' % bad)))
        ok, v, _ = check_cues(a, b)
        rows.append(('cues: four bursts at the countdown ticks (new minus base, data-only discs)', ok, v))
    if have('base-ship', 'new-ship'):
        a, b = load(ev, run('base-ship')), load(ev, run('new-ship'))
        ok, n, bad = same_timing(a, b)
        rows.append(('timing: scene, phase, ticks, picture identical on every field (shipping discs)', ok, '%d fields%s' % (n, '' if ok else ', first differing rows %s' % bad)))
    if have('new-ship', 'new-data', 'ctl2-ship'):
        ok, v, _ = check_music(load(ev, run('new-ship')), load(ev, run('new-data')), load(ev, run('ctl2-ship')))
        rows.append(('music: fanfare at the start, course music at timer 1 (shipping minus data-only disc)', ok, v))
    if have('base-data', 'ctl1-data'):
        ok, v, _ = check_cues(load(ev, run('base-data')), load(ev, run('ctl1-data')))
        controls.append(('ctl-cue', not ok, 'no cue posted fails the cues check: %s' % v))
    if have('base-data', 'ctl3-data'):
        ok, v, _ = check_cues(load(ev, run('base-data')), load(ev, run('ctl3-data')))
        controls.append(('ctl-late', not ok, 'cues 20 timer values late fail the cues check: %s' % v))
    if have('ctl2-ship', 'new-data'):
        # the image that does not ask for the course music, judged as if it did: its own run is the reference, so nothing is added at timer 1
        ok, v, _ = check_music(load(ev, run('ctl2-ship')), load(ev, run('new-data')), load(ev, run('ctl2-ship')))
        controls.append(('ctl-music', not ok, 'no course music at timer 1 fails the music check: %s' % v))
    return rows, controls


def main():
    ev = Path(sys.argv[1])
    rows, controls = score(ev)
    lines = ['# Race audio score (EMULATOR, Ymir; timing MODELLED)', '', '| Check | Result | Value |', '| --- | --- | --- |']
    allok = bool(rows)
    for name, ok, v in rows:
        lines.append('| %s | %s | %s |' % (name, 'PASS' if ok else 'FAIL', v))
        allok = allok and ok
    for name, failed, v in controls:
        lines.append('| %s | %s | %s |' % (name, 'FAILS AS REQUIRED' if failed else 'DID NOT FAIL', v))
        allok = allok and failed
    (ev / 'score.md').write_text('\n'.join(lines) + '\n')
    print('\n'.join(lines))
    sys.exit(0 if allok else 1)


if __name__ == '__main__':
    main()
