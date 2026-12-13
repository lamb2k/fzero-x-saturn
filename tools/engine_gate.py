#!/usr/bin/env python3
"""Engine gate: the gate matrix of AGENTS.md (Workflow) for one engine commit, with a pass/fail table and a JSON receipt.

Every lane and the integrator run this one script (docs/RETRO_PLAN_20261120.md, Start doing 1). It builds the images in
a private WSL stage, runs them under the one Ymir harness (ymir-gate), scores them and writes a receipt. Tiers: HOST
(fzx-phys), EMULATOR (Ymir); every timing is MODELLED. Hardware is never run here. See tools/ENGINE_GATE.md.

    python tools/engine_gate.py --quick                    # lanes: Mute City, sound on, about 10 minutes
    python tools/engine_gate.py --full --controls          # integrator: the whole matrix and every control
    python tools/engine_gate.py --full --rev HEAD --base origin/engine --label my-lane

Exit status: 0 when every check passes (and, with --controls, every control fails as it should); 1 otherwise.
Nothing ROM-derived leaves the stage or the evidence folder: the receipt holds hashes, counts and timings only.
"""
import argparse, collections, concurrent.futures as cf, copy, datetime, hashlib, json, os, re, shutil, struct, subprocess, sys, time
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
TOOLS = REPO / 'tools'
GATE = TOOLS / 'engine_gate'
# Local paths: environment first, then <evidence root>/host/tools/ymir-gate/local.json (outside git), then defaults
# relative to the evidence root ($FZX_EVIDENCE, else ~/fzx-evidence) and to this checkout.
EV_ROOT = Path(os.environ.get('FZX_EVIDENCE') or Path.home() / 'fzx-evidence')
HARNESS_DIR = EV_ROOT / 'host' / 'tools' / 'ymir-gate'
LOCAL = json.loads((HARNESS_DIR / 'local.json').read_text()) if (HARNESS_DIR / 'local.json').exists() else {}


def local(env, key, default):
    return Path(os.environ.get(env) or LOCAL.get(key) or default)


DEF_EVIDENCE = local('FZX_GATE_EVIDENCE', 'evidence', EV_ROOT / 'host' / 'claude-gate')
DEF_RECEIPTS = local('FZX_GATE_RECEIPTS', 'receipts', EV_ROOT / 'host' / 'gate-receipts')
DEF_HARNESS = local('FZX_GATE_HARNESS', 'harness', HARNESS_DIR / 'ymir-gate.exe')
DEF_BIOS = local('FZX_GATE_BIOS', 'bios', HARNESS_DIR / 'bios.bin')
DEF_SH2ZAM = local('FZX_GATE_SH2ZAM', 'sh2zam', REPO.parent / 'SH2ZAM')
DEF_DEATH = local('FZX_GATE_DEATH', 'death_ref', EV_ROOT / 'host' / 'death-ref' / 'death-s1.json')
DEF_PRACTICE = local('FZX_GATE_PRACTICE', 'practice_expected', EV_ROOT / 'host' / 'practice-expected' / 'practice-expected.json')
DEF_MUSIC = local('FZX_GATE_MUSIC', 'music', EV_ROOT / 'host' / 'claude-snd' / 'music-all')
DISTRO = os.environ.get('FZX_GATE_DISTRO', 'Ubuntu-24.04')
FIELD_MS = 1000.0 / 59.94
PAINT = 0xa55aa55a


def log(msg):
    print('[%s] %s' % (time.strftime('%H:%M:%S'), msg), flush=True)


def wslpath(p):
    p = str(Path(p).resolve())
    return '/mnt/%s%s' % (p[0].lower(), p[2:].replace('\\', '/'))


def pct(a, q):
    b = sorted(a)
    return b[min(len(b) - 1, int(q * len(b)))] if b else 0.0


def margin_ok(p99, lim):
    """ENGINE_PLAN 5 gate 9: the unrounded critical-path p99 times the margin stays within the budget (33.3 ms x 1.36).
    Exact rational arithmetic on the measured value and the matrix's decimal limits, so the boundary does not depend on
    float rounding (C-127 finding 1: 24.49 ms is 33.3064 ms and fails). Returns (ok, product in ms)."""
    from fractions import Fraction
    prod = Fraction(p99) * Fraction(repr(lim['critical_margin']))
    return prod <= Fraction(repr(lim['critical_budget_ms'])), float(prod)


def mean(a):
    return sum(a) / len(a) if a else 0.0


def sha256(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def git(*args):
    return subprocess.run(['git', '-C', str(REPO)] + list(args), check=True, capture_output=True, text=True).stdout.strip()


# ---------------------------------------------------------------------------------------------------------------------
# Reading an image's memory and its frame rows
# ---------------------------------------------------------------------------------------------------------------------

def load_syms(path):
    sym = {}
    for line in Path(path).read_text().splitlines():
        p = line.split()
        if len(p) == 3:
            sym.setdefault(p[2].split('.lto_priv.')[0], int(p[0], 16))
    return sym


def iso_root_files(iso):
    """(file names, decal pack names, records ending exactly on a sector boundary) of an ISO 9660 image's root directory.
    The scenes image keeps this list in RAM (saturn/texture_cd.c, saturn/iso_root.h); the rootdir check compares them."""
    with open(iso, 'rb') as f:
        f.seek(16 * 2048)
        pvd = f.read(2048)
        if pvd[0] != 1 or pvd[1:6] != b'CD001':
            raise ValueError('%s: no primary volume descriptor' % iso)
        lba, size = struct.unpack('<I', pvd[158:162])[0], struct.unpack('<I', pvd[166:170])[0]
        f.seek(lba * 2048)
        d = f.read(size)
    names, edge, i = [], 0, 0
    while i < len(d):
        n = d[i]
        if n == 0:
            i = (i // 2048 + 1) * 2048
            continue
        nl = d[i + 32]
        nm = d[i + 33:i + 33 + nl]
        if not (nl == 1 and nm[0] <= 1) and not d[i + 25] & 2:
            names.append(nm.decode('latin1').split(';')[0])
        i += n
        edge += i % 2048 == 0
    return names, [n for n in names if re.fullmatch(r'RGAD\d+\.PAK', n)], edge


def iso_read(iso, name):
    """The bytes of one root-directory file of an ISO 9660 image (None when it is not there)."""
    with open(iso, 'rb') as f:
        f.seek(16 * 2048)
        pvd = f.read(2048)
        if pvd[0] != 1 or pvd[1:6] != b'CD001':
            raise ValueError('%s: no primary volume descriptor' % iso)
        lba, size = struct.unpack('<I', pvd[158:162])[0], struct.unpack('<I', pvd[166:170])[0]
        f.seek(lba * 2048)
        d = f.read(size)
        i = 0
        while i < len(d):
            n = d[i]
            if n == 0:
                i = (i // 2048 + 1) * 2048
                continue
            nl = d[i + 32]
            if not d[i + 25] & 2 and d[i + 33:i + 33 + nl].decode('latin1').split(';')[0] == name:
                at, length = struct.unpack('<I', d[i + 2:i + 6])[0], struct.unpack('<I', d[i + 10:i + 14])[0]
                f.seek(at * 2048)
                return f.read(length)
            i += n
    return None


class Mem:
    """Work RAM from a harness dump pair (NAME.wram-high at 0x06000000, NAME.wram-low at 0x00200000)."""

    def __init__(self, run_dir, name, sym):
        self.hi = (Path(run_dir) / (name + '.wram-high')).read_bytes()
        self.lo = (Path(run_dir) / (name + '.wram-low')).read_bytes()
        self.sym = sym

    def raw(self, a, n):
        a &= 0x07ffffff
        if 0x06000000 <= a < 0x06100000:
            return self.hi[a - 0x06000000:a - 0x06000000 + n]
        return self.lo[a - 0x00200000:a - 0x00200000 + n]

    def words(self, s, n):
        return struct.unpack('>%dI' % n, self.raw(self.sym['_' + s], 4 * n))

    def has(self, s):
        return '_' + s in self.sym

    def master_stack_unused(self):
        lo, hi = self.words('fzx_sky_stack_start', 1)[0], self.words('fzx_sky_stack_end', 1)[0]
        a = lo
        while a < hi and struct.unpack('>I', self.raw(a, 4))[0] == PAINT:
            a += 4
        return a - lo


WAIT_WORD = 5   # the row's wait-for-the-track word (row_t.wait_road_ticks, a 16-bit FRT difference), its place among the unpacked fields
WAIT_OFFSET = 16   # ... and its byte offset in the row (three 32-bit words, then 16-bit words)


def wait_value(v, signed=True):
    """The wait word as the row records it: a 16-bit FRT difference, which is negative when the wait ended before the
    clock it was measured from (2026-12-10: 65431 read unsigned was a 93.77 ms critical maximum on Sand Ocean 1; it is -105 ticks)."""
    return v - 65536 if signed and v >= 32768 else v


def patch_wait(mem, window_tick, value):
    """A copy of MEM whose middle row of the window has its wait word set to VALUE (a control's input: the 2026-12-10 word)."""
    rep = mem.words('fzx_e0_report', 16)
    field, drive = mem.has('fzx_field_report'), mem.has('fzx_e1_report')
    rw = 60 if field else 48 if drive else 36
    rows = [struct.unpack('>3I', mem.raw(rep[3] + rw * i, 12))[0] for i in range(rep[1])]
    idx = [i for i, t in enumerate(rows) if t >= window_tick] if drive else list(range(len(rows)))
    a = (rep[3] + rw * idx[len(idx) // 2] + WAIT_OFFSET) & 0x07ffffff
    out = copy.copy(mem)
    out.hi, out.lo = bytearray(mem.hi), bytearray(mem.lo)
    buf, base = (out.hi, 0x06000000) if 0x06000000 <= a < 0x06100000 else (out.lo, 0x00200000)
    buf[a - base:a - base + 2] = struct.pack('>H', value)
    return out


def frame_rows(mem, window_tick, stall_row=None, signed_wait=True, window_end=None):
    """The engine's frame rows (fzx_e0_report: rows at [3], count at [1], FRT ticks per field at [12]).
    Returns per-row timings in ms over the window (from tick window_tick on drive images, every row on E0).
    The wait word is signed (signed_wait=False is the reader before 2026-12-11, kept for the control that shows its failure)."""
    field = mem.has('fzx_field_report')
    drive = mem.has('fzx_e1_report')
    rw, fmt = (60, '>3I16H2h3H2B2H') if field else (48, '>3I16H2h') if drive else (36, '>3I12H')
    rep = mem.words('fzx_e0_report', 16)
    ms = FIELD_MS / rep[12] if rep[12] else 0.0
    rows = [struct.unpack(fmt, mem.raw(rep[3] + rw * i, rw)) for i in range(rep[1])]
    idx = [i for i, x in enumerate(rows) if x[0] >= window_tick and (window_end is None or x[0] < window_end)] if drive else list(range(len(rows)))
    balrows = None
    if mem.has('fzx_bal_rows'):
        balrows = struct.unpack('>6144H', mem.raw(mem.sym['_fzx_bal_rows'], 2 * 6144))
    stall_gap = None
    if stall_row is not None and 2 <= stall_row <= len(rows):
        before, after = rows[stall_row-2:stall_row]
        if before[0] >= window_tick and 0 < before[2] < after[2]:
            stall_gap = after[2] - before[2]
    iv, prev = [], None
    for i in idx:
        x = rows[i]
        if x[2]:
            if prev is not None:
                iv.append(x[2] - prev)
            prev = x[2]
    sel = [rows[i] for i in idx]
    if field:
        busy = [(x[15] + x[4] + x[22] + x[23] + x[18]) * ms for x in sel]
    elif drive:
        busy = [(x[15] + x[4] + x[16] + x[18]) * ms for x in sel]
    else:
        busy = [x[4] * ms for x in sel]
    clouds = [((balrows[i] & 0x7fff) if balrows and i < 6144 and balrows[i] & 0x8000 else 0) * ms for i in idx]
    slave = [x[6] * ms + c for x, c in zip(sel, clouds)]
    crit = [b + wait_value(x[WAIT_WORD], signed_wait) * ms for b, x in zip(busy, sel)]
    vdp1 = [x[13] * ms for x in sel if x[2]]
    hist = collections.Counter(min(v, 3) for v in iv)
    return dict(rows=len(rows), window=len(sel), intervals=len(iv), stall_gap=stall_gap, h1=hist[1], h2=hist[2], h3=hist[3],
                over_two=sum(1 for v in iv if v > 2), worst=max(iv) if iv else 0,
                fps=round(59.94 * len(iv) / max(1, sum(iv)), 2),
                master=[round(mean(busy), 2), round(pct(busy, .99), 2), round(max(busy, default=0), 2)],
                slave=[round(mean(slave), 2), round(pct(slave, .99), 2), round(max(slave, default=0), 2)],
                critical=[round(mean(crit), 2), round(pct(crit, .99), 2), round(max(crit, default=0), 2)],
                critical_max_raw=max(crit, default=0), negative_waits=sum(1 for x in sel if wait_value(x[WAIT_WORD]) < 0),
                critical_p99_raw=pct(crit, .99),   # unrounded: the margin judge (gate 9) uses this
                vdp1_p99=round(pct(vdp1, .99), 2), road_cmds_max=rep[9])


# ---------------------------------------------------------------------------------------------------------------------
# Harness outputs
# ---------------------------------------------------------------------------------------------------------------------

def read_result(run_dir):
    p = Path(run_dir) / 'result.txt'
    return p.read_text().splitlines() if p.exists() else []


def result_kv(lines, prefix=''):
    """'NAME value' lines (optionally under a mark prefix) as a dict; checkpoints as an ordered list."""
    kv, chk = {}, []
    for line in lines:
        p = line.split()
        if prefix:
            if not p or p[0] != prefix:
                continue
            p = p[1:]
        if len(p) >= 3 and p[0] == 'chk':
            chk.append((int(p[1]), p[2]))
        elif len(p) == 2:
            kv[p[0]] = p[1]
    return kv, chk


def marks(lines):
    out = {}
    for line in lines:
        p = line.split()
        if len(p) >= 4 and p[0] == 'mark':
            out[p[1]] = int(p[3])
    return out


def error_text(run_dir):
    p = Path(run_dir) / 'error.txt'
    return p.read_text().splitlines()[0] if p.exists() else ''


def host_ref(path):
    chk, achk, final, finish, retire, pl = [], [], None, None, None, None
    for line in Path(path).read_text().splitlines():
        p = line.split()
        if p and p[0] == 'pl' and len(p) == 7:   # fzx-atk (--gate 1): "pl side A spin B hits H", the player's own attacks
            pl = dict(side=int(p[2]), spin=int(p[4]), hits=int(p[6]))
        elif p and p[0] == 'chk':
            chk.append((int(p[1]), p[2]))
        elif p and p[0] == 'achk':   # fzx-atk (--gate 1): the attack and field words, as fzx_atk_chk
            achk.append((int(p[1]), p[2]))
        elif p and p[0] == 'ticks':
            final = p[3]
        elif p and p[0] == 'finish_ms':
            finish = None if p[1] == '-' else int(p[1])
            retire = None if p[3] == '-' else int(p[3])
    return dict(chk=chk, achk=achk, final=final, finish_ms=finish, retire_tick=retire, pl=pl)


# ---------------------------------------------------------------------------------------------------------------------
# The gate
# ---------------------------------------------------------------------------------------------------------------------

def check_controls(matrix):
    """Matrix rules for controls that count only at an intended stop (C-124): a control with expect_open also names its
    harness error and expect_mark_not; ctl-smpc stops before title and is paired with a test arm that reaches title
    with its sections balanced (expect_pass)."""
    by = {c['name']: c for c in matrix.get('controls', [])}
    for c in by.values():
        if 'stall_row' in c and (c['check'] != 'cadence' or c['kind'] != 'race' or
                                 not isinstance(c['stall_row'], int) or c['stall_row'] < 2):
            raise SystemExit('matrix: stall_row requires a race cadence control and a preceding row')
        if c.get('expect_open') and not (c.get('expect_error') and c.get('expect_mark_not')):
            raise SystemExit('matrix: control %s has expect_open without expect_error and expect_mark_not' % c['name'])
        if c.get('pair') and not by.get(c['pair'], {}).get('expect_pass'):
            raise SystemExit('matrix: control %s pairs with %s, which is not an expect_pass arm' % (c['name'], c['pair']))
    s = by.get('ctl-smpc')
    if s and not (s.get('expect_open') and s.get('expect_mark_not') == 'title' and s.get('expect_error') and s.get('pair')):
        raise SystemExit('matrix: ctl-smpc must keep expect_error, expect_open, expect_mark_not=title and its pair')


def _swap(a, i, j):
    a[i], a[j] = a[j], a[i]
    return a


def _swap_diff(a):
    a = list(a)
    for i in range(1, len(a)):
        for j in range(i + 1, len(a)):
            if a[i] != a[j]:
                a[i], a[j] = a[j], a[i]
                return a
    a[1] = 99   # all equal: one target changed instead
    return a


# Practice fixture controls: each edits a copy of what the image reported (the expected rows are never touched).
PR_OBS_MUT = {
    'roster': lambda o: dict(o, machine=_swap(o['machine'], 1, 2)),                   # two rivals' machines swapped: still 29 distinct machines
    'guest': lambda o: dict(o, family=_swap(list(o.get('family') or [0] * 30), 1, 14) if 33 in (o.get('family') or []) else [0] + [33] * 29),  # a guest on the wrong rival (or, with no guest, one guest family on every rival)
    'noguest': lambda o: dict(o, family=list(o['machine'])),                          # the guests left out: every rival drawn as its own machine
    'entrants': lambda o: dict(o, machine=_swap(o['machine'], 3, 4)),
    'energy': lambda o: dict(o, energy=_swap(o['energy'], 5, 6)),                     # two rivals' energy ceilings swapped
    'chase': lambda o: dict(o, chase=_swap_diff(o['chase'])),                          # two rivals with different chase targets swapped
    'standing': lambda o: dict(o, dist=_swap(o['dist'], 3, 4)),                       # two vehicles' start positions swapped: places differ
    'grid': lambda o: dict(o, grid=_swap(o['grid'], 3, 4)),                           # still places 1..30, wrong order
    'gridsrc': lambda o: dict(o, src=2),                                               # the right grid from the wrong source
    'seed': lambda o: dict(o, ident=o['ident'][:2] + [o['ident'][2] + 1] + o['ident'][3:]),
    'count': lambda o: dict(o, ident=o['ident'][:1] + [o['ident'][1] - 1] + o['ident'][2:]),
}
# Guest-player fixture controls (claude/guest-dupe): each edits a copy of what the image reported. player: the player's machine (0, 33, 34).
def _gpm_dupe(o, player, gids):      # the player's guest is drawn on its old rival as well: the duplicate
    f = list(o['family']); f[gids[player]] = player
    return dict(o, family=f)
def _gpm_other(o, player, gids):     # the other guest left out of the field
    f = list(o['family']); other = 67 - player if player else 33
    f[gids[other]] = o['roster'][gids[other]]
    return dict(o, family=f)
def _gpm_slot(o, player, gids):      # the vacated rival drawn as a neighbour's machine instead of its own stock machine
    f = list(o['family']); i = gids[player]; j = 1 if i != 1 else 2
    f[i] = f[j]
    return dict(o, family=f)
def _gpm_old(o, player, gids):       # claude/stock-dupe: the old rule, a stock player's own machine drawn on its row too and Blue Falcon absent
    f = [player if (i and x == 0) else x for i, x in enumerate(o['family'])]
    return dict(o, family=f)
def _gpm_grow(o, player, gids):      # claude/stock-dupe: the guest left on the player's own row (not moved to the next), Blue Falcon dropped
    f = list(o['family'])
    for g, r in gids.items():
        if o['roster'][r] == player:
            f[r] = g; f[r + 1] = o['roster'][r + 1]
    return dict(o, family=f)
GP_OBS_MUT = dict(dupe=_gpm_dupe, other=_gpm_other, slot=_gpm_slot, old=_gpm_old, grow=_gpm_grow)
def _gpe_dupe(ents, player, gids):   # the cup's entrants name the player's guest twice
    return [list(e) for e in ents[:gids[player]]] + [[gids[player], player]] + [list(e) for e in ents[gids[player] + 1:]]
def _gpe_old(ents, player, gids):    # claude/stock-dupe: the old rule, the player's machine named twice and Blue Falcon absent
    return [list(ents[0])] + [[e[0], player if e[1] == 0 else e[1]] for e in ents[1:]]
GP_ENT_MUT = dict(dupe=_gpe_dupe, old=_gpe_old)
def _gh_frames(o):
    g = [e for e in o['log'] if e[3] == 2]
    g[1][0] = g[0][0]          # two ghost files in one manager frame (the catch-up pump)
def _gh_commits(o): o['store'][11] = 2
def _gh_readback(o): o['reload'][0] = 0
def _gh_big(o): [e for e in o['log'] if e[3] == 2][0][2] = 2048
def _gh_held(o): o['store'][15] = 14090
def _gh_ms(o): o['report2'][7] += 1
def _gh_accepted(o): o['reload'][0] = 1
GH_MUT = dict(frames=_gh_frames, commits=_gh_commits, readback=_gh_readback, big=_gh_big, held=_gh_held, ms=_gh_ms, accepted=_gh_accepted)
PR_ARCH_MUT = {
    'bundle': lambda a: dict(a, bundle_rows_match=False, bundle_diffs=['control: a row of the linked bundle edited']),
}

# Title to SELECT: the placeholder's route, and the original screens' (mode board with Time Attack under the cursor, cup board,
# course card, machine grid, machine settings).
PLACEHOLDER_ROUTE = 'pad 0800 2\nuntil 2 1 600\nwait 4\n'
FRONT_ROUTE = ('pad 0800 2\nuntil 7 1 1200\nwait 20\npad 0400 2\nuntil 10 1 1600\nwait 20\npad 0400 2\nwait 20\npad 0400 2\n'
               'until 11 1 1600\nwait 20\npad 0400 2\nuntil 2 1 1600\nwait 4\n')

# The first visit to a machine's settings starts on the first stock paint scheme; R takes the placeholder's paint scheme (1), so the
# fixtures see the same session as before. A later visit keeps what the session holds.
FRONT_FIRST_SKIN = 'pad 0080 2\nwait 6\n'


SCORER_KINDS = ('front', 'maudio', 'raudio')
GROUP_OF = {'front': 'front', 'menu-audio': 'maudio', 'race-audio': 'raudio'}   # check name -> run kind of the scorer group


def guest_rivals(player, roster, gids):
    """{rival: guest machine} for the guests that race (engine_guest.h fzx_guest_row): guest g sits on rival gids[g], except the guest the player
    picked, and except that a stock player's own row (the row whose machine, roster[row], is the player's) goes to Blue Falcon, so a guest on
    that row moves to the next row that is not the other guest's. roster: the machine each row names (fzx_e2_roster_machine)."""
    out = {}
    for g, r in gids.items():
        if g == player:
            continue
        if 1 <= player <= 29 and roster[r] == player:
            r += 1
            if r in gids.values():
                r += 1
        out[r] = g
    return out


class Gate:
    def __init__(self, args, matrix):
        self.a, self.m = args, matrix
        check_controls(matrix)
        self.lim = matrix['limits']
        self.ev = Path(args.evidence) / args.label
        self.stage = args.stage
        self.checks, self.controls = [], []
        self.discs, self.results = {}, {}
        self.times = {}
        self.hosts_atk, self._atk = {}, {}
        self.ev.mkdir(parents=True, exist_ok=True)
        (self.ev / 'tmp').mkdir(exist_ok=True)

    # -- WSL stage ---------------------------------------------------------------------------------------------------
    def stage_cmd(self, *args, check=True):
        # FZX_YAUL_IMAGE (the chroot image holding the stages, since 2026-11-25 a copy on the scratch disk) is handed to stage.sh.
        image = ['env', 'FZX_YAUL_IMAGE=%s' % os.environ['FZX_YAUL_IMAGE']] if os.environ.get('FZX_YAUL_IMAGE') else []
        cmd = ['wsl', '-d', DISTRO, '-u', 'root', '-e'] + image + ['bash', wslpath(GATE / 'stage.sh')] + [str(a) for a in args]
        r = subprocess.run(cmd, capture_output=True, text=True)
        out = (r.stdout + r.stderr).strip()
        if check and r.returncode:
            raise RuntimeError('stage %s failed:\n%s' % (args[0], out[-3000:]))
        return r.returncode, out

    def ensure_lib(self, pin):
        tar = self.ev / 'tmp' / ('lib-%s.tar' % pin)
        if not tar.exists():
            subprocess.run(['git', '-C', str(self.a.sh2zam), 'archive', '-o', str(tar), pin], check=True)
        self.stage_cmd('lib', self.stage, pin, wslpath(tar))

    def prepare_tree(self, rev):
        """Stage REV's tree, its SH2ZAM pin and the legacy submodule; regenerate stale ROM-free outputs; list receipts."""
        sha = git('rev-parse', rev)
        pin = git('show', '%s:saturn/engine/sh2zam.pin' % sha).strip()
        sub = git('ls-tree', sha, 'third_party/SH2ZAM').split()[2][:7]
        tar = self.ev / 'tmp' / ('tree-%s.tar' % sha[:12])
        git('archive', '-o', str(tar), sha)
        self.ensure_lib(pin)
        self.ensure_lib(sub)
        self.stage_cmd('tree', self.stage, wslpath(tar), sub)
        regen = []
        for g in self.m.get('regenerate', []):
            # The driver supplies the recipe even for older base trees. The
            # generators and SH2ZAM pin it invokes belong to the staged tree.
            args = g['cmd'].replace('{engine_pin}', pin).split()
            if '{view_regen}' in args:
                args[args.index('{view_regen}')] = wslpath(TOOLS / 'regen_view_receipts.sh')
            if '{bundle_regen}' in args:
                args[args.index('{bundle_regen}')] = wslpath(TOOLS / 'regen_course_bundle.sh')
            rc, out = self.stage_cmd('regen', self.stage, g['receipt'], *args, check=False)
            regen.append(out.splitlines()[-1] if out else 'REGEN %s rc %d' % (g['receipt'], rc))
        _, out = self.stage_cmd('receipts', self.stage)
        stale = [l.split()[1] for l in out.splitlines() if l.startswith('STALE ')]
        tar.unlink()
        log('tree %s: pin %s, legacy submodule %s; %s' % (sha[:12], pin, sub, '; '.join(regen)))
        return dict(sha=sha, pin=pin, submodule=sub, regenerated=regen, stale_receipts=stale)

    def build(self, where, name, vars_):
        rc, out = self.stage_cmd('build', self.stage, wslpath(where), name, *vars_, check=False)
        d = Path(where) / name
        if rc or not (d / 'fzs-engine.bin').exists():
            return dict(name=name, vars=vars_, ok=False, error=out[-1500:])
        if not self.a.keep:
            (d / 'fzs-engine.map').unlink(missing_ok=True)
        self.archive_practice(d)
        return dict(name=name, vars=vars_, ok=True, bin=sha256(d / 'fzs-engine.bin'), dir=str(d),
                    outdir=(d / 'outdir.txt').read_text().strip())

    # -- harness -------------------------------------------------------------------------------------------------------
    def harness(self, build_dir, run_dir, mode, arg, cap, audio=False, cue=None):
        run_dir = Path(run_dir)
        if run_dir.exists():
            shutil.rmtree(run_dir)
        run_dir.parent.mkdir(parents=True, exist_ok=True)
        env = dict(os.environ, GATE_AUDIO='wav' if audio == 'wav' else '1' if audio else '0')   # wav: the SCSP output is kept as audio.wav (the audio scorers)
        # Machine rule (owner, 2026-11-20): every Ymir launch waits for a free slot. FZX_GATE_SLOT_CMD is a command
        # that exits 0 when a run may start (the lane skill's ymir_slot.sh); it is retried every 60 s.
        slot = os.environ.get('FZX_GATE_SLOT_CMD')
        while slot and subprocess.run(slot, shell=True, capture_output=True).returncode != 0:
            time.sleep(60)
        t0 = time.time()
        r = subprocess.run([str(self.a.harness), str(self.a.bios), str(cue or Path(build_dir) / 'fzs-engine.cue'),
                            str(Path(build_dir) / 'fzs-engine.sym'), str(run_dir), str(cap), mode, arg],
                           capture_output=True, text=True, env=env)
        (run_dir.parent / (run_dir.name + '.log')).write_text(
            '\n'.join(l for l in (r.stdout + r.stderr).splitlines() if not l.startswith(('debug', 'info'))))
        return dict(rc=r.returncode, seconds=round(time.time() - t0, 1), cue=str(cue or Path(build_dir) / 'fzs-engine.cue'))

    # -- the shipping disc ---------------------------------------------------------------------------------------------
    def mixed_disc(self, build_dir):
        """The shipping mixed-mode disc for a sound-on image: data track 1 from its ISO plus every music track, as
        tools/disc_cdda.py lays it out (--ids all). The music tracks are written once per gate run and hard-linked into
        each image's disc. Validated: the image's compiled CD track table equals the music's, the CUE lists 1 + N
        tracks (MODE1/2352, then AUDIO), and every file has its TOC length. Returns (cue or None, detail)."""
        sys.path.insert(0, str(TOOLS))
        import disc_cdda
        music = Path(self.a.music)
        manifest = json.loads((music / 'manifest.json').read_text())['tracks']
        ids = [t['music_id'] for t in manifest]
        if not hasattr(self, 'cdda_table_ok'):
            tmp = self.ev / 'tmp' / 'cdda'
            disc_cdda.write_header(tmp / 'cdda_tracks.h', [dict(music_id=a, track=k + 2, sectors=t['sectors'], loop_sector=t['loop_sector'])
                                                           for k, t in enumerate(manifest) for a in [t['music_id']] + t.get('aliases', [])])
            _, compiled = self.stage_cmd('cdda', self.stage)
            self.cdda_table_ok = (tmp / 'cdda_tracks.h').read_text().strip() == compiled.strip()
        if not self.cdda_table_ok:
            return None, "the image's CD track table (generated/cdda/cdda_tracks.h) differs from the music manifest"
        shared = self.ev / 'discs' / 'audio'
        if not (shared / 'fzs-engine.cue').exists():
            disc_cdda.build(Path(build_dir) / 'fzs-engine.iso', music, ids, shared, 'fzs-engine')
        out = Path(build_dir) / 'mixed'
        shutil.rmtree(out, ignore_errors=True)
        disc_cdda.build(Path(build_dir) / 'fzs-engine.iso', music, [], out, 'fzs-engine')   # data track 1 only
        for k in range(len(ids)):
            name = 'fzs-engine (Track %02d).bin' % (k + 2)
            os.link(shared / name, out / name)
        shutil.copy(shared / 'fzs-engine.cue', out / 'fzs-engine.cue')
        cue = (out / 'fzs-engine.cue').read_text()
        files = re.findall(r'FILE "([^"]+)" BINARY', cue)
        modes = re.findall(r'TRACK (\d\d) (\S+)', cue)
        bad = []
        if len(files) != 1 + len(ids) or len(modes) != 1 + len(ids):
            bad.append('CUE lists %d tracks, want %d' % (len(modes), 1 + len(ids)))
        if not modes or modes[0][1] != 'MODE1/2352' or any(m != 'AUDIO' for _, m in modes[1:]):
            bad.append('track modes %s' % [m for _, m in modes][:3])
        iso_sectors = (Path(build_dir) / 'fzs-engine.iso').stat().st_size // 2048
        if (out / files[0]).stat().st_size != iso_sectors * 2352:
            bad.append('track 1 length')
        for f, t in zip(files[1:], manifest):
            if (out / f).stat().st_size != (150 + t['sectors']) * 2352:
                bad.append('%s length' % f)
        audio_sectors = sum(150 + t['sectors'] for t in manifest)
        detail = '%d tracks: data %d sectors, audio %d sectors (%.1f min); track 1 %s' % (
            len(modes), iso_sectors, audio_sectors, (iso_sectors + audio_sectors) / 4500, sha256(out / files[0])[:12])
        return (None if bad else out / 'fzs-engine.cue'), ('; '.join(bad) if bad else detail)

    def record_ms(self, hosts, build_dir, offset=0):
        """The Mute City record a loop script waits for (RECORD_MS): the image's own R01 HOST finish (fzx-phys, the
        player alone), plus OFFSET for the control that must time out. An image built with ENG_ATTACKS (its symbols
        hold fzx_atk_chk) takes the finish of fzx-atk (tools/attacks_host), which includes the racer-racer contact."""
        # Loop, ghost and reset scripts race Time Attack, which races alone on a modes image: the player-alone HOST (fzx-phys) is the reference for
        # every image, attacks or not (a Grand Prix race has rivals and takes the fzx-atk reference through pick(), kind course or race).
        if 'mute-city-1' not in hosts:
            hosts['mute-city-1'] = self.host(self.ev / 'host', 'mute-city-1', '0.004,2.5')
        ref = hosts['mute-city-1']
        if not ref or ref['finish_ms'] is None:
            raise SystemExit('no Mute City HOST finish for RECORD_MS (%s)' % build_dir)
        return ref['finish_ms'] + offset

    def is_atk(self, build_dir):
        """True for an image built with ENG_ATTACKS: its HOST reference is fzx-atk, not fzx-phys (the player alone)."""
        k = str(build_dir)
        if k not in self._atk:
            self._atk[k] = ' _fzx_atk_chk' in (Path(build_dir) / 'fzs-engine.sym').read_text()
        return self._atk[k]

    def is_scenes(self, build_dir):
        """True for a scenes image (its race starts with whole two-tick frames); the other race images step one tick in their first
        frame (engine_main.c: `if (!tick) advance = 1`), which only the frame grouping of approximation P1 (ENG_ATK_LAG) sees."""
        return ' _fzx_scn_ctl' in (Path(build_dir) / 'fzs-engine.sym').read_text()

    def host_atk(self, slug, first=0, practice=False):
        """first: ticks of the first frame (fzx-atk --first), 0 for whole frames; the reference of a field image is --first 1.
        practice: the Practice reference (fzx-atk --practice: menu_mode 5, the course's Practice rows, endless laps), file ROW-atkpr.txt."""
        key = slug if not first else '%s-f%d' % (slug, first)
        if practice:
            key += '-pr'
        if key not in self.hosts_atk:
            hdir = self.ev / 'host'
            # The course's own driver, as the fzx-phys references have it (matrix host_driver / host_ahead / host_ticks): '-' is "none".
            c = {x.get('row', x['slug']): x for x in self.m['courses']}.get(slug, {})   # slug may be a row name (a second driver on one course)
            self.stage_cmd('hostatk', self.stage, wslpath(hdir), self.head['sha'][:12], c.get('slug', slug), c.get('host_driver', '0.004,2.5'),
                           str(c.get('host_ahead') or '-'), str(c.get('host_ticks') or '-'), str(first or '-'), slug, 'practice' if practice else '-', c.get('host_args', '-'))
            self.hosts_atk[key] = host_ref(hdir / ('%s-atk%s%s.txt' % (slug, 'pr' if practice else '', '' if not first else '-f%d' % first)))
        return self.hosts_atk[key]

    def pick(self, hosts, slug, build_dir, kind='race'):
        """The HOST reference of a course for an image: fzx-atk for an image with attacks, fzx-phys otherwise."""
        if not slug:
            return None
        if kind == 'practice' and self.is_atk(build_dir):
            return self.host_atk(slug, 0, practice=True)   # Practice carries rivals (engine_modes.c): the attacks image's reference is the fzx-atk Practice race
        if kind in ('course', 'race') and self.is_atk(build_dir):
            return self.host_atk(slug, 0)   # canonical order: the frame grouping (--first) only matters to an ENG_ATK_LAG=1 image
        return hosts.get(slug)

    def script_for(self, name, course_index=None, record_ms=None, play=None):
        text = (GATE / 'scripts' / name).read_text()
        # The shipping front end (codex/original-front-end): START leaves the title for the mode board, then the cup board, the
        # machine grid and the machine's settings; the scripts written for the placeholder SELECT take that route to the same screen.
        parts = text.split(PLACEHOLDER_ROUTE)
        text = parts[0] + ''.join((FRONT_ROUTE + FRONT_FIRST_SKIN if i == 1 else FRONT_ROUTE) + part for i, part in enumerate(parts[1:], 1))
        if course_index is not None:
            text = text.replace('COURSE', '%02x' % course_index)
        if play is not None:   # the scripted player (fzx_atk_play_from / fzx_atk_play_kind): race tick it takes over, 0 off, 1 side, 2 spin
            text = text.replace('PLAYFROM', '0x%x' % play[0]).replace('PLAYKIND', '0x%x' % play[1])
        if 'RECORD_MS' in text:
            if record_ms is None:
                raise SystemExit('%s waits for RECORD_MS: no record given' % name)
            text = text.replace('RECORD_MS', str(record_ms))
        if not self.a.clips:
            text = '\n'.join(l for l in text.splitlines() if not l.startswith('clip ')) + '\n'
        # The record is in the file name: ctl-record's loop.txt (RECORD_MS + 1) must not overwrite the loop's.
        p = self.ev / 'scripts' / ('%s-%s%s%s' % (course_index if course_index is not None else 'x', 'p%d-%d-' % tuple(play) if play is not None else '',
                                                'r%d-' % record_ms if record_ms is not None else '', name))
        p.parent.mkdir(exist_ok=True)
        p.write_text(text)
        return p

    # -- checks ------------------------------------------------------------------------------------------------------
    def add(self, check, subject, ok, value='', detail='', info=False, sink=None):
        row = dict(check=check, subject=subject, status='INFO' if info else ('PASS' if ok else 'FAIL'),
                   value=value, detail=detail)
        (self.checks if sink is None else sink).append(row)
        return row

    def score_race(self, run, run_dir, build_dir, host, sink=None):
        """A race image run to its end (race harness)."""
        lines = read_result(run_dir)
        kv, chk = result_kv(lines)
        name = run['name']
        ok = kv.get('exit') == 'ok' and int(kv.get('status', 99)) < 16
        self.add('run', name, ok, 'status %s, %s fields' % (kv.get('status', '-'), kv.get('fields', '-')),
                 error_text(run_dir), sink=sink)
        if not ok:
            return None
        sym = load_syms(Path(build_dir) / 'fzs-engine.sym')
        mem = Mem(run_dir, 'final', sym)
        fr = frame_rows(mem, self.lim['race_window_tick'], run.get('stall_row'))
        self.cadence_checks(name, fr, sink)
        if host is not None:
            self.host_check(name, kv, chk, host, full_final=True, sink=sink, mem=mem)
        self.memory_checks(name, mem, kv, sink)
        self.fx_check(name, mem, sink)
        self.countdown_checks(name, mem, run, sink)
        return fr

    def countdown_checks(self, name, mem, run, sink=None):
        """The race countdown sign (ENG_COUNTDOWN, saturn/engine/engine_countdown.h): on an image that carries it the sign loaded,
        was built for the whole start delay (first timer drawn near 460, last at the end), drew commands on the frames it is in
        view, was never refused or short of list room, and never needed more commands than its buffer holds."""
        if not self.m['images'][run['image']].get('countdown'):
            return
        if not mem.has('fzx_cdn_report'):
            self.add('countdown', name, False, 'no countdown report in the image', 'the image was built without ENG_COUNTDOWN', sink=sink)
            return
        r = mem.words('fzx_cdn_report', 16)
        lim = self.lim['countdown']
        ok = (r[0] == 1 and r[1] >= lim['drawn_min'] and r[4] == 0 and r[6] == 0 and 0 < r[3] <= lim['commands_max']
              and r[14] >= lim['first_min'] and 0 < r[15] <= lim['last_max'])
        self.add('countdown', name, ok, 'status %d, %d frames drawn (max %d commands), refused %d, dropped %d, timers %d..%d, '
                 'build max %d FRT ticks' % (r[0], r[1], r[3], r[4], r[6], r[14], r[15], r[8]),
                 'sign status 1, drawn >= %d, refused 0, dropped 0, commands <= %d, first timer >= %d, last <= %d' % (
                     lim['drawn_min'], lim['commands_max'], lim['first_min'], lim['last_max']), sink=sink)

    def cadence_checks(self, name, fr, sink=None, margin=True):
        self.add('cadence', name, fr['over_two'] <= self.lim['over_two'],
                 '1F/2F/3F+ %d/%d/%d, over two %d, worst %dF, %.2f fps' % (fr['h1'], fr['h2'], fr['h3'], fr['over_two'], fr['worst'], fr['fps']),
                 '%d intervals, rows %d (window %d)' % (fr['intervals'], fr['rows'], fr['window']), sink=sink)
        self.add('timing', name, True, 'master %s | slave %s | critical %s ms (mean/p99/max); VDP1 p99 %s' % (
            '/'.join(map(str, fr['master'])), '/'.join(map(str, fr['slave'])), '/'.join(map(str, fr['critical'])), fr['vdp1_p99']),
            'MODELLED (Ymir)', info=True, sink=sink)
        if margin:
            # Added 2026-12-11, before it was measured: no single frame's critical path (master busy + its wait for the track) may pass two
            # fields (the cadence limit itself); the wait word is read signed (a 65431 once made a 93.77 ms maximum on Sand Ocean 1).
            self.add('critmax', name, fr['critical_max_raw'] <= self.lim['critical_max_ms'],
                     'critical max %.2f ms (limit %s); %d negative wait words read signed' % (fr['critical_max_raw'], self.lim['critical_max_ms'], fr['negative_waits']),
                     'MODELLED (Ymir)', sink=sink)
            ok, product = margin_ok(fr['critical_p99_raw'], self.lim)
            self.add('margin', name, ok,
                     'critical p99 %.4f ms x %s = %.4f ms (limit %s)' % (
                         fr['critical_p99_raw'], self.lim['critical_margin'], product, self.lim['critical_budget_ms']),
                     'ENGINE_PLAN 5 gate 9 (unrounded p99 x margin <= budget); MODELLED', sink=sink)

    def host_check(self, name, kv, chk, host, full_final, sink=None, prefix='', against='', mem=None):
        """SH-2 against HOST: every checkpoint the image wrote equals HOST's, the finish (or retirement) matches, and
        for a race run to the reference's end, the final state hash too."""
        if host is None:
            self.add('host', name, False, 'no HOST reference (fails closed)', sink=sink)
            return
        e1 = lambda i: kv.get('%s_fzx_e1_report%d' % (prefix, i), kv.get('e1_report%d' % i))
        n = len(chk)
        hostc = dict(host['chk'])
        same = sum(1 for t, h in chk if hostc.get(t) == h)
        fin_ms = int(e1(2) or 0)
        finished = e1(3) == '1'
        notes = []
        ok = n > 0 and same == n
        if full_final:
            final = '%08x%08x' % (int(e1(6) or 0), int(e1(7) or 0))
            ok = ok and final == host['final'] and n == len(host['chk'])
            notes.append('final %s %s' % (final, 'equal' if final == host['final'] else '!= HOST %s' % host['final']))
        if host['finish_ms'] is not None:
            ok = ok and finished and fin_ms == host['finish_ms']
            notes.append('finish %d ms, HOST %d' % (fin_ms, host['finish_ms']))
        else:
            ok = ok and not finished
            notes.append('retires as HOST (tick %s)' % host['retire_tick'] if not finished else 'finished; HOST retires')
        label = 'checkpoints %d/%d equal%s' % (same, n, (' (HOST %s)' % against) if against else '')
        if host.get('achk') and mem is not None and mem.has('fzx_atk_chk'):
            # An image with attacks also keeps fzx_atk_chk (attack and field words every 256 field ticks): the same words
            # as fzx-atk (--gate 1), every one the image wrote.
            words = mem.words('fzx_atk_chk', 64)
            ha = dict(host['achk'])
            wrote = [(256 * (i + 1), '%08x' % w) for i, w in enumerate(words) if w]
            asame = sum(1 for t, h in wrote if ha.get(t) == h)
            ok = ok and len(wrote) > 0 and asame == len(wrote)
            label += '; attack words %d/%d equal' % (asame, len(wrote))
        if mem is not None and mem.has('fzx_atk_play_kind') and host.get('pl') is not None:
            # The scripted player (fzx_atk_play_kind, engine_attacks.c): the kind the image was poked with must be the kind HOST's player attacked
            # with (HOST began attacks of that kind only), and the row must not be vacuous: the player's attacks touched a rival in HOST and in
            # the image (fzx_atk_report[12], the player's attacks that hit). Without a scripted player on either side the row says nothing.
            kind = mem.words('fzx_atk_play_kind', 1)[0]
            hp = host['pl']
            want = 1 if hp['side'] and not hp['spin'] else 2 if hp['spin'] and not hp['side'] else 0
            hits = mem.words('fzx_atk_report', 16)[12] if mem.has('fzx_atk_report') else 0
            if kind or hp['side'] or hp['spin']:
                pok = kind == want and hp['hits'] > 0 and hits > 0
                self.add('playerattack', name, pok, 'image kind %d (HOST %s: %d side, %d spin starts), hits image %d, HOST %d' % (
                    kind, 'side' if want == 1 else 'spin' if want == 2 else 'none or mixed', hp['side'], hp['spin'], hits, hp['hits']),
                    'the player attacks a rival with the kind HOST attacked with, and the attack touches it (fzx_atk_report[12] > 0)', sink=sink)
        self.add('host', name, ok, label, '; '.join(notes), sink=sink)

    def vs_check(self, name, mem, expect, sink=None):
        """VS Battle result (saturn/engine/engine_vs.h): the snapshot the race publishes once both humans have a terminal outcome. It must be
        published (the flag set last) and carry the current run's id (fzx_vs_report[0]); each row must match the expected status; places and
        times follow the contract (a classified place 1..entrants and a time, an unclassified 0 and 0); the two humans' places differ; and a
        scenario that says the second human finishes ahead must have it ahead."""
        if not mem.has('fzx_vs_result'):
            self.add('vs', name, False, 'no fzx_vs_result in the image', sink=sink)
            return
        rep, res = mem.words('fzx_vs_report', 16), mem.words('fzx_vs_result', 6)
        run_id, entrants, published = res[0], (res[1] >> 16) & 255, (res[1] >> 8) & 255
        rows = [dict(machine=res[2 + 2 * i] >> 16, status=(res[2 + 2 * i] >> 8) & 255, place=res[2 + 2 * i] & 255, ms=res[3 + 2 * i]) for i in (0, 1)]
        want_states = expect.get('states', [1, 1])
        notes, ok = [], True
        def need(cond, why):
            nonlocal ok
            if not cond:
                ok = False
                notes.append(why)
        need(published == 1 and rep[1] == 1, 'snapshot not published (published %d, report %d)' % (published, rep[1]))
        need(rep[0] != 0 and run_id == rep[0], 'run_id %d is not the current run %d (a stale snapshot)' % (run_id, rep[0]))
        need(entrants == expect.get('entrants', 4), 'entrant_count %d, want %d' % (entrants, expect.get('entrants', 4)))
        for i, r in enumerate(rows):
            need(r['status'] == want_states[i], 'human %d status %d, want %d' % (i + 1, r['status'], want_states[i]))
            if r['status'] == 1:
                need(1 <= r['place'] <= max(entrants, 2) and r['ms'] > 0, 'human %d finished with place %d, %d ms' % (i + 1, r['place'], r['ms']))
            else:
                need(r['place'] == 0 and r['ms'] == 0, 'human %d unclassified but place %d, %d ms' % (i + 1, r['place'], r['ms']))
        if all(r['status'] == 1 for r in rows):
            need(rows[0]['place'] != rows[1]['place'], 'both humans placed %d' % rows[0]['place'])
        if expect.get('p2_ahead'):
            need(rows[1]['status'] == 1 and rows[0]['status'] == 1 and rows[1]['place'] < rows[0]['place'] and rows[1]['ms'] <= rows[0]['ms'],
                 'the second human is not ahead (places %d / %d, %d / %d ms)' % (rows[0]['place'], rows[1]['place'], rows[0]['ms'], rows[1]['ms']))
        if expect.get('machines'):
            need([r['machine'] for r in rows] == expect['machines'], 'machines %s, want %s' % ([r['machine'] for r in rows], expect['machines']))
        self.add('vs', name, ok, 'run %d, %d entrants, human 1: %s place %d %d ms; human 2: %s place %d %d ms' % (
            run_id, entrants, {1: 'finished', 2: 'retired', 3: 'quit'}.get(rows[0]['status'], '?'), rows[0]['place'], rows[0]['ms'],
            {1: 'finished', 2: 'retired', 3: 'quit'}.get(rows[1]['status'], '?'), rows[1]['place'], rows[1]['ms']), '; '.join(notes), sink=sink)

    def memory_checks(self, name, mem, kv, sink=None, prefix=''):
        g = lambda s: kv.get('%s_fzx_%s' % (prefix, s), kv.get('_fzx_%s' % s))
        ms = mem.master_stack_unused()
        ss, trips = int(g('slave_road_stack_unused') or 0), int(g('slave_road_guard_trips') or 0)
        ok = ms >= self.lim['master_stack_min'] and ss >= self.lim['slave_stack_min'] and trips <= self.lim['slave_guard_trips']
        # The road work arena's peak (fzx_road_stream_high_used) against its size, when the image has the arena: INFO (a course that outgrows it
        # stops the load, which the race check catches); the size is the image's own HIGH_BYTES in the Makefile.
        arena = ''
        if mem.has('fzx_road_stream_high_used'):
            arena = ', road arena peak %d B' % mem.words('fzx_road_stream_high_used', 1)[0]
        self.add('memory', name, ok, 'master stack unused %d B, slave %d B, guard trips %d%s' % (ms, ss, trips, arena),
                 'floors %d / %d / %d' % (self.lim['master_stack_min'], self.lim['slave_stack_min'], self.lim['slave_guard_trips']), sink=sink)

    def roster_check(self, name, mem, sink=None):
        """An image built with the roster's LOAD self-check (ENG_ROSTER_CHECK=1: fzx_roster_check_fnv exists) inflated its first loaded
        set back to the pack layout and hashed it: fzx_scn_roster[1] is the hash, [2] the pack's own, [3] 1 when equal, [4] the family.
        The shipping images (check off) carry neither the check nor its 60 KiB buffer, so they have no row."""
        if mem.has('fzx_e2_lookup'):   # the slot lookup's own diagnostic: every roster lookup also run through sh2z_scache_get on a pool copy
            lk = mem.words('fzx_e2_lookup', 4)
            self.add('rostercheck', name + ' lookup', lk[1] == 0 and lk[0] > 0, '%d lookups compared with the library search, %d differences' % (lk[0], lk[1]),
                     'the roster slot lookup (key table, class-ordered claim) answers and leaves the pool exactly as sh2z_scache_get does', sink=sink)
        if not mem.has('fzx_roster_check_fnv') or not mem.has('fzx_scn_roster'):
            return
        r = mem.words('fzx_scn_roster', 8)
        self.add('rostercheck', name, r[3] == 1 and r[1] == r[2] and r[1] != 0,
                 'family %d: inflated hash %08x, pack hash %08x, loaded in %d fields' % (r[4], r[1], r[2], r[0]),
                 'the first loaded set, decoded again, equals its pack checksum (check-on diagnostic image only)', sink=sink)

    def fx_check(self, name, mem, sink=None):
        """An image built with the race effects (ENG_FX: fzx_fx_report exists) must draw them. fzx_fx_report[2] is the most
        effect commands added to one frame, [0] the load status (1 ok), [5] the frames the player boosted, [7] the most
        booster commands in a frame. Once a physics path (the look-ahead) bypassed the effects' tick hook and the race ran
        with every effect silent (0 commands) and every other check green."""
        if not mem.has('fzx_fx_report'):
            return
        r = mem.words('fzx_fx_report', 16)
        self.add('fx', name, r[0] == 1 and r[2] > 0,
                 'status %d, most effect commands in a frame %d, player boost frames %d, most booster commands %d' % (r[0], r[2], r[5], r[7]),
                 'an ENG_FX image must emit effect commands over the race window (fzx_fx_report)', sink=sink)
        self.add('fx', name + ' boosters', r[0] == 1 and r[7] > 0,
                 'most booster commands in a frame %d' % r[7],
                 'the booster flames must be drawn (fzx_fx_report[7] > 0); the player alone is in view at the start', sink=sink)

    def fxcolor_check(self, name, run_dir, mark, build_dir, sym, pixels=True, sink=None):
        """The effects' colour (lane claude/fx-colour). FX.PAK (the booster and spark colour tables and cells) read straight from the
        image's disc must be what VDP1 VRAM holds at the pack's address at the mark: the countdown sign's art once loaded over it, the
        booster colour tables became its texels (flat grey), and every other check stayed green. With pixels, the player's boosters in
        the bottom centre of the still (lap 1, idle) must show the source colour table's ramp (colour = ENV + (PRIM - ENV) x I with the
        racer.c ENV (0, 255, 255), tools/fx_assets.py clut) rather than the flat grey of overwritten tables."""
        mem = Mem(run_dir, mark, sym)
        if not mem.has('fzx_fx_report'):
            self.add('fxcolor', name, False, 'no effects report in the image', 'the image was built without ENG_FX', sink=sink)
            return
        r = mem.words('fzx_fx_report', 16)
        pak = iso_read(Path(build_dir) / 'fzs-engine.iso', 'FX.PAK')
        vram = (Path(run_dir) / (mark + '.vdp1-vram')).read_bytes()
        art = r[12]
        got = vram[art:art + len(pak or b'')]
        bad = sum(1 for x, y in zip(got, pak or b'') if x != y) if pak and len(got) == len(pak) else -1
        ok = r[0] == 1 and pak is not None and bad == 0
        text = 'FX.PAK at VRAM 0x%x: %d of %d bytes differ from the disc file' % (art, bad, len(pak or b''))
        if pixels:
            import fx_assets
            lim = self.lim['fx_colour']
            x0, y0, x1, y1 = lim['box']
            rgba = (Path(run_dir) / (mark + '.rgba')).read_bytes()
            w = lim.get('width', 320)
            ramp = [tuple(((v >> sh) & 31) << 3 for sh in (0, 5, 10)) for v in struct.unpack('>16H', fx_assets.clut((255, 255, 255), fx_assets.BOOST_ENV[0]))[1:]]
            hit = flat = 0
            for y in range(y0, y1):
                for x in range(x0, x1):
                    px = rgba[(y * w + x) * 4:(y * w + x) * 4 + 3]
                    hit += any(max(abs(px[k] - c[k]) for k in range(3)) <= lim['tolerance'] for c in ramp)
                    flat += all(abs(px[k] - 104) <= 8 for k in range(3))
            ok = ok and hit >= lim['ramp_min']
            text += '; %d pixels in the booster box match the idle colour ramp (at least %d), %d flat grey' % (hit, lim['ramp_min'], flat)
        self.add('fxcolor', name, ok, text, 'FX.PAK in VRAM equals the disc file and the boosters draw the source colour ramp', sink=sink)

    def vram_check(self, name, run_dir, mark, build_dir, sym, row, sink=None):
        """The VDP1 VRAM census (lane claude/vram-census; tools/vram_map.py). At the mark every block the race load placed (skyline,
        road textures, course decals, aligned lookup tables, vehicle texels, countdown art, effects art, and the dynamic ones) is
        listed with its base, size and ceiling; each pack loaded once must equal its file on the image's disc, and no two blocks may
        overlap. Generalises the effects' colour row: the countdown sign's art once loaded over FX.PAK and every other check stayed
        green. Writes vram/<name>-<mark>.json under the evidence directory (tools/vram_map.py --render makes docs/VRAM_MAP.md)."""
        sys.path.insert(0, str(TOOLS))
        import vram_map
        vp = Path(run_dir) / (mark + '.vdp1-vram')
        iso = Path(build_dir) / 'fzs-engine.iso'
        subject = '%s %s' % (name, mark)
        if not vp.exists() or not iso.exists() or not (Path(run_dir) / (mark + '.wram-high')).exists():
            self.add('vram', subject, False, 'no VRAM dump or disc image', 'run %s mark %s' % (name, mark), sink=sink)
            return
        mem = Mem(run_dir, mark, sym)
        names = iso_root_files(iso)[0]
        blocks, problems, summary = vram_map.census(mem, vp.read_bytes(), lambda n: iso_read(iso, n), row, lambda: names)
        have = {b['name'] for b in blocks}
        for need in ('skyline', 'road textures', 'vehicle texels', 'racer sprite slot pool'):
            if need not in have:
                problems.append('no %s block (the race load did not report it)' % need)
        static = [b for b in blocks if b['kind'] == 'static']
        ok = not problems
        self.add('vram', subject, ok,
                 '%d blocks, %d static packs %s the disc; texture partition free %d B, largest free block %d B' % (
                     len(blocks), len(static), 'equal' if ok else 'checked against', summary.get('texture_free', 0), summary.get('largest_free', 0)),
                 '; '.join(problems[:4]) or 'no overlap; ' + ', '.join('%s 0x%05x+%d' % (b['name'], b['base'], b['size']) for b in static)[:300], sink=sink)
        if sink is None:
            d = self.ev / 'vram'
            d.mkdir(exist_ok=True)
            (d / ('%s-%s.json' % (name, mark))).write_text(json.dumps(dict(run=name, mark=mark, row=row, blocks=blocks, problems=problems,
                                                                           summary=summary), indent=1) + '\n')

    def rootdir_check(self, name, mem, build_dir, sink=None):
        """The image's root file list (texture_cd kept[]) holds every file on the disc and fits its slots. The list once lost
        the file whose directory record ended on a sector boundary (Sector Beta's RLOD14.PAK, 24 decal packs), and the
        decal rows cover only a prefix of the courses, so a course without a pack is silent: both are in the detail."""
        iso = Path(build_dir) / 'fzs-engine.iso'
        if not iso.exists() or not mem.has('kept_count'):
            return
        files, packs, edge = iso_root_files(iso)
        kept = mem.words('kept_count', 1)[0]
        self.add('rootdir', name, kept == len(files) and len(files) <= self.lim['root_entries'],
                 'list %d of %d root files (slots %d)' % (kept, len(files), self.lim['root_entries']),
                 'decal packs on the disc %d; records ending on a sector boundary %d' % (len(packs), edge), sink=sink)

    def menus_check(self, name, lines, sink=None):
        worst = over = 0
        where = {}
        for m in marks(lines):
            kv, _ = result_kv(lines, m)
            worst = max(worst, int(kv.get('_fzx_scn_ctl6', 0)))
            n = int(kv.get('_fzx_scn_ctl7', 0))
            over = max(over, n)
            # fzx_scn_gap_at[k & 7] (a harness with the gap dump): scene << 16 | phase << 8 | fields of the k-th gap
            for k in range(max(1, n - 7), n + 1):
                v = int(kv.get('_fzx_scn_gap_at%d' % (k & 7), 0))
                if v and k not in where:
                    where[k] = '#%d by %s: scene %d phase %d, %d fields' % (k, m, v >> 16, (v >> 8) & 0xFF, v & 0xFF)
        detail = 'fzx_scn_ctl[7], [6] at every mark'
        if where:
            detail += '; gaps (fzx_scn_gap_at): ' + '; '.join(where[k] for k in sorted(where))
        self.add('menus', name, over == 0 and worst <= self.lim['menu_worst_fields'],
                 'menu frames over two %d, worst gap %d fields' % (over, worst), detail, sink=sink)

    def score_scenes(self, run, run_dir, build_dir, host, sink=None, host_label=''):
        lines = read_result(run_dir)
        kv, _ = result_kv(lines)
        name, kind = run['name'], run['kind']
        mk = marks(lines)
        ok = kv.get('exit') == 'ok'
        self.add('script', name, ok, '%d marks, %s fields' % (len(mk), kv.get('fields', '-')), error_text(run_dir), sink=sink)
        sym = load_syms(Path(build_dir) / 'fzs-engine.sym')
        if kind == 'loop':
            r = {}
            for m in ('results1', 'results2'):
                if m in mk:
                    mkv, mchk = result_kv(lines, m)
                    r[m] = (mkv, mchk)
            if len(r) == 2:
                (k1, c1), (k2, c2) = r['results1'], r['results2']
                f1, f2 = k1.get('_fzx_e1_report2'), k2.get('_fzx_e1_report2')
                stills = all((Path(run_dir) / ('race%d_t2000.rgba' % i)).exists() for i in (1, 2))
                same_still = stills and sha256(Path(run_dir) / 'race1_t2000.rgba') == sha256(Path(run_dir) / 'race2_t2000.rgba')
                eq = bool(c1) and c1 == c2 and f1 == f2 and f1 not in (None, '0') and same_still
                self.add('loop', name, eq, 'cold %s ms / retry %s ms; checkpoints %d / %d %s; tick-2000 stills %s' % (
                    f1, f2, len(c1), len(c2), 'equal' if c1 == c2 else 'DIFFERENT', 'equal' if same_still else 'DIFFERENT'), sink=sink)
                if host is not None:
                    self.host_check(name + ' cold', k1, c1, host, full_final=False, sink=sink, prefix='', mem=Mem(run_dir, 'results1', sym))
                for m in ('results1', 'results2'):
                    mem = Mem(run_dir, m, sym)
                    self.cadence_checks('%s %s' % (name, m), frame_rows(mem, self.lim['race_window_tick']), sink, margin=False)
                    self.memory_checks('%s %s' % (name, m), mem, r[m][0], sink)
            else:
                self.add('loop', name, False, 'marks results1/results2 missing', error_text(run_dir), sink=sink)
            if ok:
                self.add('reboot', name, 'reboot' in mk, 'records survive a reboot (script waits for the saved name)', sink=sink)
        elif kind == 'reset':
            fm = [m for m in mk if m.startswith('from_')]
            fires = []
            good = ok and len(fm) > 0
            for m in fm:
                mkv, _ = result_kv(lines, m)
                fires.append(int(mkv.get('_fzx_scn_report21', -1)))
                good = good and mkv.get('_fzx_scn_report1') == '1'
            good = good and fires == sorted(set(fires)) and len(fm) == run.get('expect_marks', len(fm))
            self.add('reset', name, good, '%d scenes reset to TITLE (%s); fires %s' % (len(fm), ' '.join(m[5:] for m in fm), fires),
                     error_text(run_dir), sink=sink)
        elif kind == 'fxcolor':
            if 'race1_t2000' in mk:
                self.fxcolor_check(name, run_dir, 'race1_t2000', build_dir, sym, sink=sink)
                self.roster_check(name, Mem(run_dir, 'race1_t2000', sym), sink)
            else:
                self.add('fxcolor', name, False, 'no race1_t2000 mark', error_text(run_dir), sink=sink)
            for vm in ('race1_start', 'race1_t2000'):   # Mute City 1, the course the run races (row 0)
                if vm in mk:
                    self.vram_check(name, run_dir, vm, build_dir, sym, 0, sink=sink)
                else:
                    self.add('vram', '%s %s' % (name, vm), False, 'no %s mark' % vm, error_text(run_dir), sink=sink)
        elif kind == 'cancel':
            cm = [m for m in mk if m.startswith('cancel')]
            good = ok and len(cm) == 3
            notes = []
            for m in cm:
                mkv, _ = result_kv(lines, m)
                good = good and mkv.get('_fzx_scn_report1') == '1' and mkv.get('_fzx_scn_report11') == '3'
                notes.append('%s scene %s load %s' % (m, mkv.get('_fzx_scn_report1'), mkv.get('_fzx_scn_report11')))
            raced = 'race_after' in mk and result_kv(lines, 'race_after')[0].get('_fzx_scn_report1') == '4'
            good = good and raced
            self.add('cancel', name, good, '%d of 3 loads cancelled to TITLE; next cold load races: %s' % (
                sum(1 for n in notes if n.endswith('scene 1 load 3')), 'yes' if raced else 'no'), '; '.join(notes) or error_text(run_dir), sink=sink)
        elif kind == 'practice':
            self.score_practice(run, run_dir, build_dir, lines, mk, sym, host, host_label, sink)
        elif kind == 'guestgp':
            self.guestp_fixture(name, run_dir, mk, sym, run['player'], sink=sink)
            self.guestp_entrants(name, run_dir, mk, sym, run['player'], sink=sink)
        elif kind == 'ghost':
            self.score_ghost(run, run_dir, build_dir, lines, mk, sym, host, sink)
        elif kind == 'death':
            self.score_death(run, run_dir, build_dir, lines, mk, sym, sink)
        elif kind == 'cup':
            self.score_cup(run, run_dir, build_dir, lines, mk, sym, sink)
        elif kind == 'unlock':
            self.score_unlock(run, run_dir, lines, mk, sink)
        elif kind == 'course':
            if 'results' in mk:
                mkv, mchk = result_kv(lines, 'results')
                mem = Mem(run_dir, 'results', sym)
                # A scripted-player row (the course entry's "play": atkplay-* and its controls) is also judged on the attack words and the player's attacks.
                scripted = any(c.get('row', c['slug']) == run.get('course') and c.get('play') for c in self.m['courses'])
                vsx = next((c.get('vs') for c in self.m['courses'] if c.get('row', c['slug']) == run.get('course') and c.get('vs') is not None), None)
                if vsx is not None:
                    # VS Battle: two humans and two COM on a 2-rival field. The HOST references are one player against the 29-rival grid, so the
                    # first human's checkpoints differ by design; the VS result check below judges the race instead.
                    self.add('host', name, True, 'VS row: HOST compared by design not (one player, 29 rivals)', info=True, sink=sink)
                    self.vs_check(name, mem, vsx, sink)
                elif host is not None:
                    self.host_check(name, mkv, mchk, host, full_final=False, sink=sink, against=host_label, mem=mem if scripted else None)
                self.cadence_checks(name, frame_rows(mem, self.lim['race_window_tick']), sink)
                if vsx is None and not scripted:
                    # INFO (claude/practice-wl1, 2026-12-13): the same race scored over the Practice rows' window (ticks race_window_tick..practice
                    # end_tick), so a Grand Prix row and its Practice row are compared like for like; the start crowd is not diluted by later laps.
                    pw = frame_rows(mem, self.lim['race_window_tick'], window_end=self.practice_window()['end_tick'])
                    ok_, prod_ = margin_ok(pw['critical_p99_raw'], self.lim)
                    self.add('timing-pw', name, True, 'critical p99 %.4f ms x %s = %.4f ms over ticks %d..%d (%s the margin limit %s); mean %s, max %s, %d intervals' % (
                        pw['critical_p99_raw'], self.lim['critical_margin'], prod_, self.lim['race_window_tick'], self.practice_window()['end_tick'],
                        'within' if ok_ else 'OVER', self.lim['critical_budget_ms'], pw['critical'][0], pw['critical'][2], pw['intervals']),
                        'INFO; MODELLED (Ymir)', info=True, sink=sink)
                self.memory_checks(name, mem, mkv, sink)
                self.fx_check(name, mem, sink)
                self.roster_check(name, mem, sink)
                if 'race_start' in mk:   # the pack is placed at LOAD: any course's VRAM at the start shows an overlap (the effects' colour)
                    self.fxcolor_check(name + ' race_start', run_dir, 'race_start', build_dir, sym, pixels=False, sink=sink)
                crow = next((c['index'] for c in self.m['courses'] if c.get('row', c['slug']) == run.get('course')), None)
                for vm in ('race_start', 'race_mid'):   # every pack loaded for this course against its disc bytes, at the start and in the race
                    if vm in mk and crow is not None:
                        self.vram_check(name, run_dir, vm, build_dir, sym, crow, sink=sink)
                    else:
                        self.add('vram', '%s %s' % (name, vm), False, 'no %s mark' % vm if vm not in mk else 'course row unknown', error_text(run_dir), sink=sink)
                self.rootdir_check(name, mem, build_dir, sink)
                load = result_kv(lines, 'race_start')[0].get('_fzx_scn_report10')
                self.add('load', name, True, 'cold LOAD %s fields' % load, info=True, sink=sink)
            else:
                self.add('host', name, False, 'no RESULTS mark', error_text(run_dir), sink=sink)
                for dump in ('race_start', 'error'):   # the list is kept at the first load: any dump after it shows it
                    if (Path(run_dir) / (dump + '.wram-high')).exists():
                        self.rootdir_check(name, Mem(run_dir, dump, sym), build_dir, sink)
                        break
        self.menus_check(name, lines, sink)

    # -- Practice course rows (claude/modes; C-166 item 1, C-169 item 1) ---------------------------------------------------
    # The expectation is the HOST reference's own rows (tools/practice_expected.py reads the four fzx-gp-ref reports per course),
    # never the stage's generated bundle: that is the file the image links, and a bundle that agrees with itself says nothing. The
    # image's live state at race_start (the field's identity, the machines its rows and its sprites were built from, the grid and
    # where it came from) is compared with it exactly. The expected file and the stage bundle's identity are archived next to
    # the BIN (practice-identity.json) when the image is built, so a rescore needs neither the stage nor the current tree.
    PR_CLASSES = 4

    @staticmethod
    def parse_practice_rows(text):
        vals = [int(x) for x in re.findall(r'-?\d+', text.split('= {', 1)[1])] if '= {' in text else []
        return vals

    def archive_practice(self, d):
        """After a build whose image carries the live field identity: write practice-identity.json (BIN hash, the expected rows
        and their hash, the stage bundle's text hashes, and whether the bundle's rows equal the expected ones)."""
        d = Path(d)
        if '_fzx_field_ident' not in (d / 'fzs-engine.sym').read_text():
            return
        sys.path.insert(0, str(TOOLS))
        import practice_expected
        doc = dict(schema='fzx-practice-identity-1', bin=sha256(d / 'fzs-engine.bin'))
        try:
            exp = practice_expected.load(self.a.practice_expected)
            doc['expected'] = exp
            doc['expected_sha256'] = exp['sha256']
        except (SystemExit, OSError, ValueError) as e:
            doc['error'] = 'expected rows: %s' % e
            (d / 'practice-identity.json').write_text(json.dumps(doc, indent=1, sort_keys=True) + '\n')
            return
        texts = {}
        for n in ('course_practice.c', 'course_practice.h', 'course_practice.receipt'):
            rc, out = self.stage_cmd('cat', self.stage, 'generated/courses/select/' + n, check=False)
            texts[n] = out if rc == 0 else None
        doc['bundle'] = {n: (hashlib.sha256(t.encode()).hexdigest() if t is not None else None) for n, t in texts.items()}
        diffs = []
        rows = self.parse_practice_rows(texts['course_practice.c'] or '')
        want_courses = [c for c in self.m['courses'] if c['slug'] in exp['courses']]   # the courses the expected rows cover (the Jack Cup)
        per = self.PR_CLASSES * 30 * 8
        if not rows or len(rows) % per or len(rows) // per <= max(c['index'] for c in want_courses):
            diffs.append('the stage bundle has %d values: not whole course rows covering the expected courses' % len(rows))
        else:
            for c in want_courses:
                for k in range(self.PR_CLASSES):
                    e = exp['courses'][c['slug']].get(str(k))
                    if e is None:
                        diffs.append('%s class %d: not in the expected rows' % (c['slug'], k))
                        continue
                    base = (c['index'] * self.PR_CLASSES + k) * 240   # the bundle's row of a course is its position in course_ids (0..5 for the Jack Cup)
                    vr = [rows[base + 8 * i:base + 8 * i + 8] for i in range(30)]
                    got = dict(grid=[v[0] for v in vr], energy=[v[3] for v in vr], machine=[v[5] for v in vr])
                    for key in ('grid', 'energy', 'machine'):
                        if got[key] != e[key]:
                            diffs.append('%s class %d %s' % (c['slug'], k, key))
        # The rows the image reads are the disc files PRnn.BIN: equal to the record the comparison above used, for every bundled course.
        import base64, struct
        for k0 in range(min(len(rows) // per, max(c['index'] for c in want_courses) + 1) if rows else 0):   # the bundle's rows are the catalog order
            cid = k0
            rc, out = self.stage_cmd('catb', self.stage, 'generated/courses/select/PR%02d.BIN' % cid, check=False)
            try:
                blob = base64.b64decode(out.strip()) if rc == 0 else b''
            except ValueError:
                blob = b''
            vals = list(struct.unpack('>%di' % (len(blob) // 4), blob)) if blob and len(blob) % 4 == 0 else None
            if vals != rows[k0 * per:(k0 + 1) * per]:
                diffs.append('PR%02d.BIN is not the bundle record (%s)' % (cid, 'missing' if not blob else 'differs'))
        doc['bundle_diffs'] = diffs[:12]
        doc['bundle_rows_match'] = not diffs
        (d / 'practice-identity.json').write_text(json.dumps(doc, indent=1, sort_keys=True) + '\n')

    @staticmethod
    def practice_archive(build_dir):
        p = Path(build_dir) / 'practice-identity.json'
        if not p.is_file():
            return None, 'no practice-identity.json next to the BIN (the image was not built by this gate with the expected rows)'
        doc = json.loads(p.read_text())
        if doc.get('error'):
            return None, doc['error']
        if doc.get('bin') != sha256(Path(build_dir) / 'fzs-engine.bin'):
            return None, 'the archived identity is of another BIN'
        sys.path.insert(0, str(TOOLS))
        import practice_expected
        if doc['expected'].get('sha256') != practice_expected.digest(doc['expected']) or doc.get('expected_sha256') != doc['expected']['sha256']:
            return None, 'the archived expected rows do not match their hash'
        return doc, ''

    def practice_observed(self, mem, sym):
        """The live state at race_start, as the image holds it: the field's identity words, each vehicle's machine, energy ceiling,
        chase target and start position, the grid array and its source, and (images with the sprite roster) each rival's bound sprites."""
        live = struct.unpack('>120i', mem.raw(sym['_fzx_field_live'], 480))
        obs = dict(
            ident=list(mem.words('fzx_field_ident', 8)),
            machine=[live[4 * i] for i in range(30)], energy=[live[4 * i + 1] for i in range(30)],
            chase=[live[4 * i + 2] for i in range(30)], dist=[live[4 * i + 3] for i in range(30)],
            grid=list(mem.raw(sym['_fzx_field_grid'], 30)),
            src=mem.words('fzx_field_grid_src', 1)[0],
            report=mem.words('fzx_field_report', 16)[0])
        if '_fzx_e2_roster_machine' in sym:
            obs['roster'] = list(mem.raw(sym['_fzx_e2_roster_machine'], 30))
            obs['roster_set'] = list(mem.words('fzx_e2_roster_set', 30))
            if '_fzx_e2_roster_family' in sym:
                obs['family'] = list(mem.raw(sym['_fzx_e2_roster_family'], 30))
        return obs

    @staticmethod
    def first_diff(got, want):
        d = [i for i in range(min(len(got), len(want))) if got[i] != want[i]]
        return '%d of %d differ (first at vehicle %d: %s, want %s)' % (len(d), len(want), d[0], got[d[0]], want[d[0]]) if d else 'length %d, want %d' % (len(got), len(want))

    def practice_fixture(self, name, run_dir, build_dir, lines, mk, sym, want, mutate=None, sink=None, mutate_arch=None):
        """The Practice fixture at RACE entry: the mode, class, course and pack identity, the player's machine and skin, the slider
        bits, and the live field against the frozen expected row: the vehicle count, the seed, the 30 entrants (the machine each
        vehicle's row and each rival's sprites were built from) and the ordered start grid, which must come from the course header
        (fzx_field_grid_src 1) and equal the HOST grid exactly. Fails closed on a missing archive, expected row or mark.
        want: slug, index, row, mode, cls. mutate: a control's edit of a copy of the observed state (the oracle is never touched)."""
        why = []
        if 'race_start' not in mk:
            self.add('fixture', name, False, 'no race_start mark', error_text(run_dir), sink=sink)
            return False
        arch, err = self.practice_archive(build_dir)
        if arch is not None and mutate_arch:
            arch = mutate_arch(copy.deepcopy(arch))
        if arch is None:
            self.add('fixture', name, False, 'FIXTURE FAILED, %s' % err, 'the expected rows are archived with the BIN when the gate builds it', sink=sink)
            return False
        exp = arch['expected']['courses'].get(want['slug'], {}).get(str(want['cls']))
        if exp is None:
            self.add('fixture', name, False, 'FIXTURE FAILED, no expected row for %s class %d' % (want['slug'], want['cls']), sink=sink)
            return False
        if not arch.get('bundle_rows_match'):
            why.append('the linked bundle differs from the HOST rows (%s)' % '; '.join(arch.get('bundle_diffs', [])[:3]))
        mem = Mem(run_dir, 'race_start', sym)
        ses = struct.unpack('>HBBHBBBBBBI', mem.raw(sym['_fzx_session'], 16))
        version, mode, course, machine, skin, players, diff, cup, pr, conf, slider = ses
        if mode != want['mode']:
            why.append('mode %d, want %d' % (mode, want['mode']))
        if diff != want['cls']:
            why.append('class %d, want %d' % (diff, want['cls']))
        if course != want['index']:
            why.append('course %d, want %d (%s)' % (course, want['index'], want['slug']))
        if mem.words('fzx_cid_index', 1)[0] != want['row']:
            why.append('course row %d, want %d' % (mem.words('fzx_cid_index', 1)[0], want['row']))
        if machine != exp['machine'][0] or skin != 1 or slider != 0:
            why.append('player machine %d skin %d slider bits %x, want %d / 1 / 0' % (machine, skin, slider, exp['machine'][0]))
        obs = self.practice_observed(mem, sym)
        if mutate:
            obs = mutate(copy.deepcopy(obs))
        ident = obs['ident']
        if obs['report'] != 1:
            why.append('field not loaded (report %d: solo or failed)' % obs['report'])
        if ident[0] != 0x46494431:
            why.append('no live field identity (magic %08x)' % ident[0])
        if ident[1] != exp['count']:
            why.append('field count %d, want %d' % (ident[1], exp['count']))
        if ident[2] != exp['seed']:
            why.append('field seed %d, want %d' % (ident[2], exp['seed']))
        if (ident[3], ident[4], ident[5]) != (want['row'], want['cls'], want['mode']):
            why.append('the field was built for row %d class %d mode %d, want %d / %d / %d' % (ident[3], ident[4], ident[5], want['row'], want['cls'], want['mode']))
        if obs['machine'] != exp['machine']:
            why.append('the field\'s entrants (machines): %s' % self.first_diff(obs['machine'], exp['machine']))
        if obs['energy'][1:] != exp['energy'][1:]:
            why.append('the rivals\' energy ceilings: %s' % self.first_diff(obs['energy'][1:], exp['energy'][1:]))
        if obs['chase'] != exp['chase']:
            why.append('the rivals\' chase targets: %s' % self.first_diff(obs['chase'], exp['chase']))
        # The ordered grid as the vehicles stand: the rivals sorted by start position, front first, are the rivals sorted by HOST grid place.
        stand = sorted(range(1, 30), key=lambda i: -obs['dist'][i])
        order = sorted(range(1, 30), key=lambda i: exp['grid'][i])
        if len(set(obs['dist'][1:])) != 29 or stand != order:
            why.append('the rivals\' start positions are not in the HOST grid order (%s)' % self.first_diff(stand, order))
        if 'roster' in obs:
            if obs['roster'][1:] != exp['machine'][1:]:
                why.append('the sprites\' roster: %s' % self.first_diff(obs['roster'][1:], exp['machine'][1:]))
            rs, mach = obs['roster_set'][1:], obs['roster'][1:]
            if (len(set(rs)) != len(set(mach)) or any(x == 0 or x & 3 for x in rs)
                    or any((rs[a] == rs[b]) != (mach[a] == mach[b]) for a in range(len(rs)) for b in range(a))):
                why.append('rival sprite sets are not one per machine')
        if 'family' in obs:
            # Guest rivals (ENG_GUEST_RIVAL): the matrix's guest ids (practice.guests: family -> rival) are each drawn as that guest and nobody
            # else is; every other rival is drawn as its own machine.
            gids = {int(k): v for k, v in self.m['practice'].get('guests', {}).items()}
            for i in range(1, 30):
                fam = obs['family'][i]
                if fam in gids:
                    if gids[fam] != i:
                        why.append('rival %d drawn as guest family %d (it belongs to rival %d)' % (i, fam, gids[fam]))
                elif fam != exp['machine'][i] and not (i in gids.values() and fam in (33, 34)):
                    why.append('rival %d drawn from family %d, its machine is %d' % (i, fam, exp['machine'][i]))
            for fam, i in gids.items():
                if obs['family'][i] != fam:
                    why.append('guest family %d is not drawn: rival %d is drawn from family %d' % (fam, i, obs['family'][i]))
        if obs['src'] != 1:
            why.append('grid source %d, want 1 (the course header)' % obs['src'])
        if obs['grid'] != exp['grid']:
            why.append('start grid: %s' % self.first_diff(obs['grid'], exp['grid']))
        ok = not why
        seen = 'mode %d class %d course %d, row %d, machine %d skin %d, field %s of %d, seed %d, 30 entrants (machine, energy, chase) = HOST rows %s%s, grid from the header = HOST grid, vehicles stand in it %s' % (
            mode, diff, course, mem.words('fzx_cid_index', 1)[0], machine, skin, 'loaded' if obs['report'] == 1 else 'NOT loaded', ident[1], ident[2],
            'yes' if obs['machine'] == exp['machine'] and obs['energy'][1:] == exp['energy'][1:] and obs['chase'] == exp['chase'] else 'NO',
            (', sprite roster %s' % ('yes' if obs['roster'][1:] == exp['machine'][1:] else 'NO')) if 'roster' in obs else ' (no sprite roster in this image)',
            'yes' if stand == order else 'NO')
        self.add('fixture', name, ok, ('Practice %s: %s' % (want['slug'], seen)) if ok else ('FIXTURE FAILED, %s; seen: %s' % ('; '.join(why), seen)),
                 ('expected rows %s (HOST reports); opponent machines %s' % (arch['expected_sha256'][:12], ' '.join(map(str, sorted(exp['machine'][1:]))))) if ok
                 else 'asked: Practice (mode %d) class %d, %s' % (want['mode'], want['cls'], want['slug']), sink=sink)
        return ok

    def guestp_fixture(self, name, run_dir, mk, sym, player, mutate=None, sink=None):
        """The guest-player fixture (claude/guest-dupe) at RACE entry: the player is machine `player` (0, the stock machine, or the guest 33
        / 34) and the 29 rivals are drawn without duplicating it. Rival `gids[g]` (the matrix's practice.guests: family -> rival) is drawn as
        guest g, except the guest the player picked: that rival keeps the stock machine its row names (the original never races the player's
        own machine as a rival). Every other rival is drawn as its own stock machine, each machine once. In a GP race the cup's entrants are
        judged the same way (guestp_entrants). mutate: a control's edit of a copy of the observed state."""
        why = []
        if 'race_start' not in mk:
            self.add('guestp', name, False, 'no race_start mark', error_text(run_dir), sink=sink)
            return False
        mem = Mem(run_dir, 'race_start', sym)
        ses = struct.unpack('>HBBHBBBBBBI', mem.raw(sym['_fzx_session'], 16))
        machine = ses[3]
        gids = {int(k): v for k, v in self.m['practice'].get('guests', {}).items()}
        swap = 1 <= player <= 29   # a stock player: Blue Falcon (0) races in the place of the row that names the player's own machine
        obs = self.practice_observed(mem, sym)
        if mutate:
            obs = mutate(copy.deepcopy(obs), player, gids)
        if machine != player:
            why.append('player machine %d, want %d' % (machine, player))
        if obs['report'] != 1 or obs['ident'][0] != 0x46494431:
            why.append('field not loaded (report %d, magic %08x)' % (obs['report'], obs['ident'][0]))
        if 'family' not in obs or 'roster' not in obs:
            why.append('this image does not report the sprite families of the rivals (no guest rivals)')
        else:
            drawn = obs['family'][1:]
            grows = guest_rivals(player, obs['roster'], gids)
            for i in range(1, 30):
                fam, stock = obs['family'][i], obs['roster'][i]
                owner = grows.get(i)
                if stock > 29:
                    why.append('rival %d: its row names machine %d (not a stock machine)' % (i, stock))
                if fam == player and player:
                    why.append('rival %d is drawn as the own machine of the player %d' % (i, player))
                elif owner is not None:
                    if fam != owner:
                        why.append('rival %d should be guest %d, drawn from family %d' % (i, owner, fam))
                elif swap and stock == player:
                    if fam != 0:
                        why.append('rival %d is the row of the player machine %d: Blue Falcon (0) should race there, drawn from family %d' % (i, player, fam))
                elif fam != stock:
                    why.append('rival %d drawn from family %d, its stock machine is %d' % (i, fam, stock))
            if swap and 0 not in drawn:
                why.append('Blue Falcon (0) is absent from the rivals')
            dup = sorted(f for f in set(drawn) if drawn.count(f) > 1)
            if dup:
                why.append('machines drawn more than once among the rivals: %s' % dup)
            rows = obs['machine'][1:]
            if player and ((player > 29 and player in rows) or len(set(rows)) != 29):
                why.append('the rows of the field name machine ids %s' % sorted(set(rows)))
            rs = obs['roster_set'][1:]
            if any(x == 0 or x & 3 for x in rs) or len(set(rs)) != len(set(drawn)):
                why.append('rival sprite sets are not one per machine')
        seen = 'player %d; rivals: %s' % (machine, ' '.join(str(f) for f in obs['family'][1:])) if 'family' in obs else 'no families'
        self.add('guestp', name, not why, ('player machine %d, no duplicate among the 29 rivals: %s' % (machine, ('Blue Falcon (0) races in the place of row %d, ' % obs['roster'].index(player) if swap else '') + ('guest(s) ' + ','.join(str(g) for g in sorted(gids) if g != player) if player or gids else 'stock'))) if not why
                 else 'GUEST-PLAYER FIXTURE FAILED, %s' % '; '.join(why[:6]),
                 seen, sink=sink)
        return not why

    def guestp_entrants(self, name, run_dir, mk, sym, player, ent_mutate=None, sink=None):
        """A Grand Prix cup's entrants at round 1's start (fzx_cup.entrants): entrant 0 is the player's machine, the guest the player picked
        appears once, the other guest on its rival, every other entrant a distinct stock machine."""
        if 'race_start' not in mk and 'round1_start' not in mk:
            self.add('guestp', name + ' entrants', False, 'no round1_start mark', error_text(run_dir), sink=sink)
            return False
        mem = Mem(run_dir, 'round1_start' if 'round1_start' in mk else 'race_start', sym)
        raw = mem.raw(sym['_cup'] + 20, 122)
        count = raw[0]
        ents = [[raw[2 + 4 * i], raw[3 + 4 * i]] for i in range(min(count, 30))]
        gids = {int(k): v for k, v in self.m['practice'].get('guests', {}).items()}
        roster = None
        if 'race_start' in mk and 1 <= player <= 29:   # the rows' machines, to say exactly who races where (a stock player's row goes to Blue Falcon)
            roster = self.practice_observed(Mem(run_dir, 'race_start', sym), sym).get('roster')
        if ent_mutate:
            ents = ent_mutate(ents, player, gids)
        why = []
        if count != 30 or len(ents) < 30:
            why.append('%d entrants, want 30' % count)
        else:
            if ents[0][1] != player:
                why.append('entrant 0 is machine %d, want the player machine %d' % (ents[0][1], player))
            ids = [e[0] for e in ents]
            if ids != list(range(30)):
                why.append('entrant ids are not 0..29')
            machines = [e[1] for e in ents]
            if 1 <= player <= 29 and 0 not in machines[1:]:
                why.append('Blue Falcon (0) is not among the rivals')
            if len(set(machines)) != 30:
                why.append('machines named more than once: %s' % sorted(m for m in set(machines) if machines.count(m) > 1))
            grows = guest_rivals(player, roster, gids) if roster else {r: g for g, r in gids.items() if g != player}
            for e in ents[1:]:
                owner = grows.get(e[0])
                if owner is not None:
                    if e[1] != owner:
                        why.append('entrant %d is machine %d, want the guest %d' % (e[0], e[1], owner))
                elif e[1] > 29:
                    why.append('entrant %d is machine %d, want a stock machine' % (e[0], e[1]))
                elif roster:
                    want = 0 if roster[e[0]] == player else roster[e[0]]
                    if e[1] != want:
                        why.append('entrant %d is machine %d, its row names %d%s' % (e[0], e[1], roster[e[0]], ' (the player own machine: Blue Falcon)' if want == 0 else ''))
        self.add('guestp', name + ' entrants', not why, ('30 entrants, player machine %d named once%s' % (player, ', Blue Falcon among the rivals' if 1 <= player <= 29 else '')) if not why else 'ENTRANTS FAILED, %s' % '; '.join(why[:5]),
                 ' '.join('%d:%d' % (e[0], e[1]) for e in ents), sink=sink)
        return not why

    def practice_window(self):
        w = self.m.get('practice')
        if not w:
            raise SystemExit('matrix: no "practice" section (checkpoint period and window end)')
        text = (GATE / 'scripts' / 'course_pr.txt').read_text()
        if ('poke _fzx_e0_hold_tick %d' + chr(10)) % w['end_tick'] not in text:
            raise SystemExit('matrix: practice end_tick %d is not the window course_pr.txt holds at' % w['end_tick'])
        return w

    def practice_host(self, name, mchk, host, host_label, sink):
        """SH-2 against HOST at the Practice window's checkpoints. Fails closed: the HOST reference must exist and hold every expected
        checkpoint, the image must have written exactly the expected set (period and end tick are the matrix's, not whatever
        happened to be captured), and each pair must agree."""
        w = self.practice_window()
        want = list(range(w['checkpoint_period'], w['end_tick'] + 1, w['checkpoint_period']))
        if host is None or not host.get('chk'):
            self.add('host', name, False, 'no HOST reference (fails closed)', 'expected checkpoints at ticks %s' % want, sink=sink)
            return
        hostc = dict(host['chk'])
        miss_host = [t for t in want if t not in hostc]
        got = [t for t, _ in mchk]
        same = sum(1 for t, h in mchk if hostc.get(t) == h)
        ok = not miss_host and got == want and same == len(want)
        why = []
        if miss_host:
            why.append('HOST lacks %d of the expected checkpoints (%s)' % (len(miss_host), ','.join(map(str, miss_host[:4]))))
        if got != want:
            why.append('the image wrote ticks %s, expected %s' % (','.join(map(str, got[:20])) or 'none', '%d..%d every %d (%d)' % (want[0], want[-1], w['checkpoint_period'], len(want))))
        self.add('host', name, ok, ('checkpoints %d/%d equal (HOST %s; the expected set %d..%d every %d; no finish in Practice)' % (
            same, len(want), host_label, want[0], want[-1], w['checkpoint_period'])) if ok else ('HOST CHECK FAILED: %s; %d/%d equal' % ('; '.join(why) or 'a checkpoint differs', same, len(want))), sink=sink)

    def score_practice(self, run, run_dir, build_dir, lines, mk, sym, host, host_label, sink):
        """Practice course row: the fixture at RACE entry, then the cadence, margin and memory of the tick-420 window up to the explicit
        end-of-window mark (Practice has no finish), the SH-2 checkpoints against HOST (no finish asked), and the normal exit with
        zero race-record writes."""
        name = run['name']
        slug = run.get('course')
        c = next((x for x in self.m['courses'] if x['slug'] == slug), None)
        want = dict(slug=slug, index=c['index'] if c else -1, row=c['index'] if c else -1, mode=5, cls=1)
        player = run.get('player')
        if player is not None:
            # A guest-player row (claude/guest-dupe): the player's machine is not the HOST reference's (Blue Falcon) and only the Jack Cup's
            # rows are frozen, so the fixture is the rival sprites' (guestp_fixture) and the SH-2 checkpoints are not compared with HOST.
            self.guestp_fixture(name, run_dir, mk, sym, player, sink=sink)
        else:
            self.practice_fixture(name, run_dir, build_dir, lines, mk, sym, want, sink=sink)
        if 'results' in mk:
            mkv, mchk = result_kv(lines, 'results')
            if player is not None:
                self.add('host', name, True, 'guest-player row: HOST not compared (its reference is Blue Falcon)', info=True, sink=sink)
            else:
                self.practice_host(name, mchk, host, host_label or slug, sink)
            mem = Mem(run_dir, 'results', sym)
            self.cadence_checks(name, frame_rows(mem, self.lim['race_window_tick']), sink)
            self.memory_checks(name, mem, mkv, sink)
            load = result_kv(lines, 'race_start')[0].get('_fzx_scn_report10')
            self.add('load', name, True, 'cold LOAD %s fields' % load, info=True, sink=sink)
        else:
            self.add('host', name, False, 'no end-of-window mark (results)', error_text(run_dir), sink=sink)
        if 'quit' in mk and 'race_start' in mk:
            a, b = Mem(run_dir, 'race_start', sym), Mem(run_dir, 'quit', sym)
            gens = (a.words('file_gen', 2), b.words('file_gen', 2)) if a.has('file_gen') else (None, None)
            kq = result_kv(lines, 'quit')[0]
            quit_ok = kq.get('_fzx_scn_report1') == '5' and b.words('fzx_scn_pause', 8)[4] == 1
            self.add('exit', name, quit_ok and gens[0] is not None and gens[0] == gens[1],
                     'QUIT from the pause menu reaches RESULTS (scene %s); record file generations %s before and %s after' % (
                         kq.get('_fzx_scn_report1'), gens[0], gens[1]), 'zero race-record writes', sink=sink)
        else:
            self.add('exit', name, False, 'no quit mark', error_text(run_dir), sink=sink)

    # -- Time Attack ghost storage (claude/modes; C-169 item 3) -------------------------------------------------------------
    GH_CHUNK = 1024      # engine_records.c GH_CHUNK
    FIELD_TICKS = 14090  # one field in FRT ticks (e0_report[12])

    def ghost_observed(self, run_dir, build_dir, mk, sym):
        mem = Mem(run_dir, 'saved1', sym)
        m2 = Mem(run_dir, 'race2_t2000', sym)   # the ghost is read at the race's own begin, after the scene's first frame
        log = list(mem.words('fzx_bup_log', 61))
        entries = [log[1 + 5 * n:6 + 5 * n] for n in range(min(log[0], 12))]   # [fields in, fields out, bytes, kind (1 records, 2 ghost), FRT in<<16|out]
        return dict(store=list(mem.words('fzx_ghost_store', 16)), rec=list(mem.words('fzx_rec_report', 16)), log=entries, nlog=log[0],
                    commits=list(mem.words('fzx_scn_commit_log', 8)),
                    reload=list(m2.words('fzx_ghost_store', 16)), report2=list(m2.words('fzx_ghost_report', 16)), rec2=list(m2.words('fzx_rec_report', 16)))

    def ghost_check(self, name, fault, obs, race1_ms, sink):
        """The ghost save: exactly one commit (one records commit, one ghost save begun), one backup file per manager frame (consecutive ghost
        writes at least two fields apart, none larger than a chunk, none holding the caller for a field), the head file last; and what a
        soft reset reads back from the backup RAM: the whole new ghost (fault 0) or no ghost, with the records intact (faults)."""
        st, why = obs['store'], []
        gw = [e for e in obs['log'] if e[3] == 2]
        if obs['rec'][10] != 1 or st[11] != 1:
            why.append('commits: %d records, %d ghost saves begun (want 1 and 1)' % (obs['rec'][10], st[11]))
        n = st[14]
        want_writes = n if fault != 2 else n // 2 + 1 if n > 1 else 0   # fault 2: the head and the chunks past half are never written
        if st[12] != (n if fault != 2 else min(n - 1, n // 2)) or (fault != 2 and st[13] != 1):
            why.append('%d ghost files written of %d (saves completed %d)' % (st[12], n, st[13]))
        if any(e[2] > self.GH_CHUNK for e in gw):
            why.append('a ghost write larger than a chunk (%d bytes)' % max(e[2] for e in gw))
        if obs['nlog'] > 12 or len(gw) < st[12]:
            why.append('write log incomplete (%d entries)' % obs['nlog'])
        if any(b[0] - a[0] < 2 for a, b in zip(gw, gw[1:])):
            why.append('two ghost writes within one manager frame (fields %s)' % ','.join(str(e[0]) for e in gw))
        if st[15] >= self.FIELD_TICKS:
            why.append('a ghost write held the caller %d FRT ticks (a field is %d)' % (st[15], self.FIELD_TICKS))
        rl, rp = obs['reload'], obs['report2']
        if fault == 0:
            if not (rl[0] == 1 and rl[1] == 1 and rp[7] == race1_ms and race1_ms > 0):
                why.append('after the reset: ghost found %d, generation %d, race ms %d (want 1, 1, %d)' % (rl[0], rl[1], rp[7], race1_ms))
            if st[5] != 0:   # FZX_REC_OK
                why.append('save result %d (want OK, 0)' % st[5])
        else:
            if not (rl[0] == 0 and rp[7] == 0 and rl[3] == 0 and rl[4] == 0):
                why.append('after the reset a ghost was accepted from a %s save (found %d, valid %d/%d)' % ('wrong-CRC' if fault == 1 else 'half', rl[0], rl[3], rl[4]))
            if st[5] != 3:
                why.append('the faulted save returned %d, want FAILED (3)' % st[5])
        if obs['rec2'][0] != 0:
            why.append('records not loaded after the reset (result %d)' % obs['rec2'][0])
        self.add('ghost', name, not why, ('%s; fault %d' % ('; '.join(why), fault)) if why else
                 'fault %d: 1 commit, %d ghost files (%d bytes each at most), writes %s fields apart, longest %d of %d FRT ticks a field; after the reset %s' % (
                     fault, st[12], self.GH_CHUNK, ','.join(str(b[0] - a[0]) for a, b in zip(gw, gw[1:])) or '-', st[15], self.FIELD_TICKS,
                     'the new ghost (generation %d, %d ms) read back' % (rl[1], rp[7]) if fault == 0 else 'no ghost accepted, records intact'),
                 'EMULATOR; ghost_store, bup_log, rec_report at saved1 and race2_start', sink=sink)

    def score_ghost(self, run, run_dir, build_dir, lines, mk, sym, host, sink):
        name = run['name']
        ok = result_kv(lines)[0].get('exit') == 'ok' and all(m in mk for m in ('results1', 'saved1', 'race2_t2000', 'results2'))   # 'exit' as the other script rows
        self.add('script', name, ok, '%d marks, %s fields' % (len(mk), result_kv(lines)[0].get('fields', '-')), error_text(run_dir), sink=sink)
        if not ok:
            return
        obs = self.ghost_observed(run_dir, build_dir, mk, sym)
        if not host or host.get('finish_ms') is None:
            self.add('ghost', name, False, '', 'no HOST finish for the race the ghost records', sink=sink)
            return
        race1_ms = int(host['finish_ms'])   # the cold race of the script is the loop's: the image's R01 HOST finish
        self.ghost_check(name, run['fault'], obs, race1_ms, sink)
        self.menus_check(name, lines, sink=sink)   # RESULTS keeps presenting through the name commit: 0 menu intervals over two

    # -- Death Race (claude/modes C-169 item 4) -----------------------------------------------------------------------------
    DR_SORTED_BAND, DR_ID_BAND, DR_ID_MIN = 40, 60, 24   # tools/modes_dr_check.py: the qualification band, fixed before the first native run

    def death_observed(self, run_dir, build_dir, sym):
        mem = Mem(run_dir, 'saved', sym)   # after the name entry: the field state is the race's (the results scene keeps it), the records are written
        n = mem.words('fzx_field_event_count', 1)[0]
        raw = mem.raw(sym['_fzx_field_events'], 8 * 96)
        ev = [struct.unpack('>BBhi', raw[8 * i:8 * i + 8]) for i in range(min(n, 96))]   # agent, kind, by, tick
        return dict(events=ev, event_count=n, field=list(mem.words('fzx_field_report', 16)), rec=list(mem.words('fzx_rec_report', 16)),
                    scn=list(mem.words('fzx_scn_report', 32)), bup=list(mem.words('fzx_bup_log', 11)), bup0=Mem(run_dir, 'race_start', sym).words('fzx_bup_log', 1)[0])

    def death_check(self, name, obs, ref, script_text, sink):
        """The natural Death Race on the integrated image: no poke in the script, the race ends by the 29th retirement (end reason FINISH,
        29 rivals retired, the player alive), one records commit, and the rivals' retirement ticks against the original code's reference (HOST,
        seed 1) inside the qualification band (sorted ticks within 40, at least 24 of 29 by id within 60)."""
        why = []
        rt = {r['id']: r['retire_tick'] for r in ref['racers'] if r['id']}
        # Both are ticks from the race start: the field's retire_tick (f->tick - f->start_tick) and the reference's report (its sim runs
        # race_start_tick ticks of countdown first: ticks 1255 = 420 + the last retirement, 834).
        nt = {e[0]: e[3] for e in obs['events'] if e[1] == 3 and e[0]}
        if 'poke _veh' in script_text or 'poke _fzx_scn_force_end' in script_text:
            why.append('the script forces retirements or the end (it must run the race as it is)')
        if obs['event_count'] > 96:
            why.append('event table overflowed (%d events)' % obs['event_count'])
        if len(nt) != 29:
            why.append('%d rivals retired in the event log (want 29)' % len(nt))
        if obs['field'][12] < 29:
            why.append('field reports %d retired (want 29)' % obs['field'][12])
        if obs['scn'][13] != 1:
            why.append('end reason %d (want FINISH, 1)' % obs['scn'][13])
        if obs['rec'][10] != 1 or obs['rec'][11] != 0:
            why.append('records: %d commits, %d already-recorded (want 1 and 0)' % (obs['rec'][10], obs['rec'][11]))
        if obs['bup'][0] - obs['bup0'] != 1 or obs['bup'][4 + 5 * obs['bup0']] != 1:   # the boot's own first write (the empty table) is before the race
            why.append('%d backup writes since the race start (kind %d), want exactly one records write' % (obs['bup'][0] - obs['bup0'], obs['bup'][4 + 5 * obs['bup0']] if obs['bup0'] < 2 else -1))
        dev = nid = worst_id = 0
        if len(nt) == 29 and len(rt) == 29:
            ns, rs = sorted(nt.values()), sorted(rt.values())
            dev = max(abs(a - b) for a, b in zip(ns, rs))
            nid = sum(1 for i in rt if abs(nt[i] - rt[i]) <= self.DR_ID_BAND)
            worst_id = max(abs(nt[i] - rt[i]) for i in rt)
            if dev > self.DR_SORTED_BAND or nid < self.DR_ID_MIN:
                why.append('retirement ticks: sorted max deviation %d (band %d), %d of 29 within %d by id (min %d)' % (
                    dev, self.DR_SORTED_BAND, nid, self.DR_ID_BAND, self.DR_ID_MIN))
        last = max(nt.values()) if nt else 0
        self.add('death', name, not why, '; '.join(why) if why else
                 '29 of 29 rivals retired by the fall (ticks %d..%d, HOST %d..%d), win at the 29th (tick %d, HOST %d); sorted max deviation %d, %d of 29 by id within %d (worst %d); '
                 '1 records commit, 1 backup write' % (min(nt.values()), last, min(rt.values()), max(rt.values()), last, max(rt.values()), dev, nid, self.DR_ID_BAND, worst_id),
                 'EMULATOR vs HOST (fzx-gp-ref --mode death, seed 1, %s); bands from tools/modes_dr_check.py' % ref.get('role', ''), sink=sink)

    def score_unlock(self, run, run_dir, lines, mk, sink):
        """The unlock flow on a fresh save (gp-unlock.txt, the scenes-fresh image): the Joker Cup and machines 6 and up are locked; clearing
        Jack, Queen and King twice (unlock level 1) opens the Joker Cup and 18 machines, and the cup board then takes the Joker Cup."""
        name = run['name']
        def word(mark, i):
            kv, _ = result_kv(lines, mark)
            return int(kv.get('_fzx_scn_report%d' % i, -1))
        want = [  # (mark, what, test)
            ('joker_refused', 'Joker Cup refused on a fresh save (cup board stays)', lambda: word('joker_refused', 1) == 10),
            ('machine5_open', 'machine 5 open on a fresh save', lambda: word('machine5_open', 15) == 1),
            ('machine6_locked', 'machine 6 locked on a fresh save', lambda: word('machine6_locked', 15) == 0),
            ('course18_locked', 'Joker course 18 refused on a fresh save', lambda: word('course18_locked', 14) == (0x8000 | 18 << 16)),
            ('clear_king', 'three cups cleared twice: unlock level 1', lambda: word('clear_king', 14) >> 8 & 0xF == 1 and word('clear_king', 14) & 0x4000 != 0),
            ('clear_queen', 'two cups cleared: still level 0', lambda: word('clear_queen', 14) >> 8 & 0xF == 0),
            ('course18_still_locked', 'Joker course 18 still refused after Jack and Queen', lambda: word('course18_still_locked', 14) & 1 == 0),
            ('course18_open', 'Joker course 18 accepted at level 1', lambda: word('course18_open', 14) == (0x8001 | 18 << 16)),
            ('machine6_open', 'machine 6 open at 6 clears', lambda: word('machine6_open', 15) == 1),
            ('machine17_open', 'machine 17 open (18 machines)', lambda: word('machine17_open', 15) == 1),
            ('machine18_locked', 'machine 18 still locked (18 machines)', lambda: word('machine18_locked', 15) == 0),
            ('joker_grid', 'cup board takes the Joker Cup to the machine grid', lambda: word('joker_grid', 1) == 11),
        ]
        bad = []
        for m, what, test in want:
            try:
                ok = m in mk and test()
            except (KeyError, ValueError, TypeError):
                ok = False
            if not ok:
                bad.append(what)
        self.add('unlock', name, not bad, '%d of %d unlock steps as the original' % (len(want) - len(bad), len(want)),
                 '; '.join(bad)[:600] or error_text(run_dir), sink=sink)

    def score_cup(self, run, run_dir, build_dir, lines, mk, sym, sink):
        """A Grand Prix cup from the title to the ending (tools/gp_cups.py scripts, the scenes-gp image): tools/gp_order.py reads every round's start,
        results and standings dumps (cup, round and course in cup order, grids, points, standings on screen); then the cup's ending and the title
        after it, the cup manager back to idle, and every round's cadence and memory rows. run['control'] is a gp_order control (must fail)."""
        name, rounds = run['name'], run.get('rounds', 6)
        args = [sys.executable, str(TOOLS / 'gp_order.py'), str(run_dir), str(Path(build_dir) / 'fzs-engine.sym'), str(rounds)]
        if run.get('control'):
            args += ['--control', run['control']]
        if run.get('places'):
            args += ['--places', run['places']]
        if run.get('clear'):
            args += ['--clear', run['clear']]
        guests = run.get('guests', ','.join('%d:%s' % (v, k) for k, v in self.m['practice'].get('guests', {}).items()))
        if guests:
            args += ['--guests', guests]
        r = subprocess.run(args, capture_output=True, text=True)
        out = r.stdout.splitlines()
        fails = [l[5:] for l in out if l.startswith('FAIL ')]
        final = next((l for l in out if l.startswith('player final place')), 'no final standings')
        self.add('cup', name, r.returncode == 0 and not fails, '%d rounds; %s' % (rounds, final), '; '.join(fails)[:700] or error_text(run_dir), sink=sink)
        if run.get('control'):
            return
        end = ('ending' in mk and 'title_after' in mk)
        idle = False
        if end:
            mkv, _ = result_kv(lines, 'title_after')
            mem = Mem(run_dir, 'title_after', sym)
            idle = mem.words('cup', 1)[0] >> 24 == 0          # fzx_cup_t.state byte 0: FZX_CUP_IDLE
        self.add('cup', name + ' end', end and idle, 'ending screen reached, then TITLE with the cup manager idle' if end and idle else
                 'ending/title marks %s, cup idle %s' % (end, idle), error_text(run_dir), sink=sink)
        for rd in range(1, rounds + 1):
            m = 'round%d_results' % rd
            if m not in mk:
                continue
            mkv, _ = result_kv(lines, m)
            mem = Mem(run_dir, m, sym)
            # A poked round (fzx_gate_place) is the start-grid crowd for a few hundred ticks, not the 3600-interval window the margin row is defined on:
            # its cadence stays gated, its p99 margin is reported (INFO); the driven round keeps the full margin check.
            pl = (run.get('places') or '').split(',')
            poked = rd <= len(pl) and pl[rd - 1] not in ('', 'x', '0')
            self.cadence_checks('%s round %d' % (name, rd), frame_rows(mem, self.lim['race_window_tick']), sink, margin=not poked)
            self.memory_checks('%s round %d' % (name, rd), mem, mkv, sink)

    def score_death(self, run, run_dir, build_dir, lines, mk, sym, sink):
        name = run['name']
        ok = result_kv(lines)[0].get('exit') == 'ok' and all(m in mk for m in ('race_start', 'results', 'saved'))
        self.add('script', name, ok, '%d marks, %s fields' % (len(mk), result_kv(lines)[0].get('fields', '-')), error_text(run_dir), sink=sink)
        if not ok:
            return
        try:
            ref = json.loads(Path(self.a.death_ref).read_text())
        except (OSError, ValueError) as e:
            self.add('death', name, False, 'no Death Race HOST reference (fails closed): %s' % e, sink=sink)
            return
        obs = self.death_observed(run_dir, build_dir, sym)
        text = (self.ev / 'scripts' / ('x-%s' % run['script'])).read_text() if (self.ev / 'scripts' / ('x-%s' % run['script'])).is_file() else ''
        self.death_check(name, obs, ref, text, sink)
        self.menus_check(name, lines, sink=sink)
        mem = Mem(run_dir, 'results', sym)
        self.cadence_checks(name, frame_rows(Mem(run_dir, 'results', sym), self.lim['race_window_tick']), sink)
        self.memory_checks(name, mem, result_kv(lines, 'results')[0], sink=sink)

    def determinism(self, name, dir_a, dir_b, dumps, sink=None, build_dir=None):
        """Two runs: per-field ticks and pixel hashes, work RAM, VRAM and stills identical. The matrix's
        determinism_mask (symbol, bytes) is cleared in work RAM first: the SMPC OREG buffer holds the RTC, which
        Ymir reads from the host clock."""
        a, b = Path(dir_a), Path(dir_b)
        diffs = []
        masks = []
        if build_dir is not None:
            sym = load_syms(Path(build_dir) / 'fzs-engine.sym')
            masks = [(sym[n], k) for n, k in self.m.get('determinism_mask', []) if n in sym]

        def masked(data, base):
            data = bytearray(data)
            for addr, k in masks:
                o = (addr & 0x07ffffff) - base
                if 0 <= o < len(data):
                    data[o:o + k] = bytes(min(k, len(data) - o))
            return bytes(data)
        if (a / 'fields.txt').read_bytes() != (b / 'fields.txt').read_bytes():
            diffs.append('fields.txt (tick/pixel per field)')
        for d in dumps:
            for ext in ('.wram-high', '.wram-low', '.vdp1-vram', '.vdp2-vram', '.rgba'):
                fa, fb = a / (d + ext), b / (d + ext)
                if fa.exists() and fb.exists():
                    base = 0x06000000 if ext == '.wram-high' else 0x00200000 if ext == '.wram-low' else None
                    da, db = fa.read_bytes(), fb.read_bytes()
                    if base is not None:
                        da, db = masked(da, base), masked(db, base)
                    if da != db:
                        diffs.append(d + ext)
        self.add('determinism', name, not diffs, 'two runs: %s' % ('identical (per-field ticks and pixels, RAM, VRAM)' if not diffs else 'DIFFERENT'),
                 ', '.join(diffs[:6]) or ('masked: %s' % ', '.join('%s %d B' % (n, k) for n, k in self.m.get('determinism_mask', []))), sink=sink)

    # -- the main flow ----------------------------------------------------------------------------------------------
    # -- the front-end and audio scorers (tools/front_modes_score.py, menu_audio_score.py, race_audio_score.py) -----------------------
    def score_run_ok(self, run, run_dir):
        kv, _ = result_kv(read_result(run_dir))
        ok = kv.get('exit') == 'ok'
        self.add('run', run['name'], ok, 'exit %s, %s fields' % (kv.get('exit', '-'), kv.get('fields', '-')), error_text(run_dir))

    def group_scores(self, kind):
        """(checks, controls) of a scorer group, computed once from the evidence: checks [(name, ok, detail)], controls {key: (failed, detail)}."""
        if kind in self._groups:
            return self._groups[kind]
        sys.path.insert(0, str(TOOLS))
        bd = lambda img: Path(self.ev / 'builds' / img)
        try:
            if kind == 'front':
                import front_modes_score as s
                checks, ctl = s.score(self.ev, 'scenes-drv', 'fe-off', 'front-')
                checks = [('front ' + n, ok, d) for n, ok, d in checks]
            elif kind == 'maudio':
                import menu_audio_score as s
                builds = dict(cad_on='scenes-drv', cad_off='nomenu', fail_pack='menu-test3', fail_toc='menu-test4', ctl_load='menu-test2')
                checks = [('menu ' + n, ok, d) for n, ok, d in s.checks(self.ev, 'menu-test', 'maudio-', builds)]
                ctl = [(n.split()[0], f, '%s: %s' % (n, d)) for n, f, d in s.controls(self.ev, 'menu-test', 'maudio-', builds)]
            else:
                import race_audio_score as s
                checks, ctl = s.score(self.ev, 'raudio-', alias={'ctl1-data': 'base-data'})
                checks = [('race ' + n.split(':')[0], ok, d) for n, ok, d in checks]
        except (OSError, KeyError, struct.error, ValueError, IndexError, TypeError) as e:
            # a run that died or lost a mark: one failing row, and every control of the group stays unscored (it cannot count)
            checks, ctl = [(kind, False, 'scorer could not read its runs: %s: %s' % (type(e).__name__, e))], []
        self._groups[kind] = (checks, {k: (f, d) for k, f, d in ctl})
        return self._groups[kind]

    def score_groups(self, runs):
        for kind, label in (('front', 'front'), ('maudio', 'menu-audio'), ('raudio', 'race-audio')):
            if not any(r['kind'] == kind for r in runs):
                continue
            checks, _ = self.group_scores(kind)
            for name, ok, detail in checks:
                self.add(label, name, ok, detail[:300], 'EMULATOR (Ymir); timing MODELLED')

    def select_state(self):
        """(hash, course count) of the stage's course select bundle (stage.sh selhash)."""
        _, out = self.stage_cmd('selhash', self.stage)
        got = re.search(r'SELECT ([0-9a-f]{64}) (\d+)', out)
        if not got:
            raise SystemExit('gate: cannot read the course select bundle of the stage: %s' % out[-300:])
        return got.group(1), int(got.group(2))

    def check_select(self, why):
        """Fail loudly when the select bundle is not what this run started with (2026-12-10: a base-tree switch wrote a six-course
        bundle over the 25-course one and every later image in the stage was wrong). The regenerate recipe now bundles every course
        (tools/regen_course_bundle.sh); this guard stops the run if anything still moves the bundle."""
        now = self.select_state()
        if now != self.sel0:
            raise SystemExit('gate: the course select bundle changed %s (%d courses, was %d): the stage is unusable for a gate; '
                             'rebake it (host/int-prep5/bun5.sh in the baked stage) and run again' % (why, now[1], self.sel0[1]))

    def run(self):
        a, m = self.a, self.m
        mode = 'full' if a.full else 'quick'
        t_start = time.time()
        head = self.prepare_tree(a.rev)
        self.head = head
        self.sel0 = self.select_state()
        if mode == 'full' and any(r['kind'] == 'course' for r in m['runs']):
            sys.path.insert(0, str(TOOLS))
            import course_catalog
            if self.sel0[1] < len(course_catalog.COURSES):
                raise SystemExit('gate: the stage bundles %d courses, the catalogue has %d (a six-course bundle from a base switch?); '
                                 'rebake it (bun5.sh) and run again' % (self.sel0[1], len(course_catalog.COURSES)))
        receipt = dict(gate='engine_gate.py', version=1, mode=mode, label=a.label, started=datetime.datetime.now().isoformat(timespec='seconds'),
                       rev=a.rev, head=head['sha'], base=None, stage=self.stage, harness=sha256(a.harness)[:16],
                       tiers='HOST (fzx-phys), EMULATOR (Ymir, timing MODELLED); HARDWARE not run')
        # Stale receipts the engine build itself does not read are reported, not failed.
        self.add('receipts', 'generated', True, '%d stale receipts' % len(head['stale_receipts']),
                 ' '.join(head['stale_receipts'][:12]) + ('; ' + '; '.join(head['regenerated']) if head['regenerated'] else ''), info=True)

        runs = [r for r in m['runs'] if mode in r['modes']]
        if a.only:
            want = set(a.only.split(','))
            runs = [r for r in runs if r['name'] in want or r['kind'] in want]
        if a.courses:
            courses = [c for c in m['courses'] if c.get('row', c['slug']) in a.courses.split(',')]
        else:
            courses = m['courses'] if mode == 'full' else [c for c in m['courses'] if c.get('row', c['slug']) == 'mute-city-1']
        ident = list(m['identity'][mode])
        # A course may name its own image (the R03 look-ahead driver, tools/engine_gate_matrix.json) and HOST driver.
        course_images = [c['image'] for c in courses if c.get('image')] if any(r['kind'] in ('course', 'practice') for r in runs) else []
        need = list(dict.fromkeys(ident + [r['image'] for r in runs] + course_images))

        # Builds (one after another in the stage).
        t0 = time.time()
        builds = {}
        bdir = self.ev / 'builds'
        # The runs use each image as gated (the lane's switches at their defaults). With --identity-vars the
        # identity images are built a second time with those variables, under their own name, and only those
        # builds are compared with the base (before 2026-11-20 the runs used the identity builds instead).
        id_builds = {}
        for img in need:
            builds[img] = self.build(bdir, img, m['images'][img]['vars'])
            log('build %-16s %s' % (img, builds[img]['bin'][:16] if builds[img]['ok'] else 'FAILED'))
            self.add('build', img, builds[img]['ok'], builds[img].get('bin', '')[:16], builds[img].get('error', '')[-300:].replace('\n', ' '))
        for img in ident:
            if a.identity_vars:
                id_builds[img] = self.build(bdir, img + '.identity', m['images'][img]['vars'] + a.identity_vars.split())
                log('build %-16s %s (identity: %s)' % (img, id_builds[img]['bin'][:16] if id_builds[img]['ok'] else 'FAILED', a.identity_vars))
            else:
                id_builds[img] = builds[img]
        self.times['builds'] = round(time.time() - t0)
        self.head_builds = builds

        # The shipping mixed-mode disc (data + every CD audio track) for each sound-on image a run uses.
        t0 = time.time()
        for img in dict.fromkeys([r['image'] for r in runs] + course_images):
            if m['images'][img].get('sound') and builds[img]['ok']:
                cue, detail = self.mixed_disc(builds[img]['dir'])
                self.discs[img] = cue
                self.add('disc', img, cue is not None, 'mixed-mode disc' if cue else 'no shipping disc', detail)
                log('disc %-17s %s' % (img, detail))
        self.times['discs'] = round(time.time() - t0)

        # Legacy recipe pair.
        if mode in m['legacy']['modes'] or a.legacy:
            t0 = time.time()
            leg = {}
            for kind in ('recipe', 'off'):
                rc, out = self.stage_cmd('legacy', self.stage, wslpath(self.ev / 'legacy'), kind, kind, check=False)
                got = re.search(r'LEGACY %s ([0-9a-f]{64})' % kind, out)
                leg[kind] = got.group(1) if got else None
                self.add('legacy', kind, bool(got) and got.group(1).startswith(m['legacy'][kind]),
                         (got.group(1)[:16] if got else 'build failed'), 'expected %s' % m['legacy'][kind][:16] if got else out[-300:].replace('\n', ' '))
            receipt['legacy'] = leg
            self.legacy_bins = leg
            self.times['legacy'] = round(time.time() - t0)

        # Identity against the base.
        base_bins = None
        if a.base:
            base_sha = git('rev-parse', a.base)
            receipt['base'] = base_sha
            base_bins = self.base_bins(base_sha, ident, head)
            for img in ident:
                hb, bb = id_builds[img].get('bin'), base_bins.get(img)
                self.add('identity', img, hb is not None and hb == bb, '%s vs base %s' % ((hb or '-')[:16], (bb or '-')[:16]),
                         'base %s%s%s' % (base_sha[:12], (' with ' + a.identity_vars) if a.identity_vars else '',
                                          ('; base with ' + a.base_vars) if a.base_vars else ''))
        if a.expect:
            for spec in a.expect.split(','):
                img, pre = spec.split('=')
                hb = builds.get(img, {}).get('bin', '')
                self.add('reported', img, hb.startswith(pre), '%s vs reported %s' % (hb[:16], pre))

        # HOST references.
        hosts = {}
        hdir = self.ev / 'host'
        slugs = set(r['course'] for r in runs if r.get('course'))
        if any(r['kind'] in ('course', 'practice') for r in runs):
            slugs |= set(c.get('row', c['slug']) for r in runs if r['kind'] in ('course', 'practice') for c in courses
                         if not isinstance(r.get('courses'), list) or c['slug'] in r['courses'])
        if a.controls:
            slugs |= {'mute-city-1'}
        by_slug = {c.get('row', c['slug']): c for c in m['courses']}   # a course entry may have its own row name (a second driver on one course)
        for slug in sorted(slugs):
            hosts[slug] = self.host(hdir, by_slug.get(slug, {}).get('slug', slug), by_slug.get(slug, {}).get('host_driver', '0.004,2.5'), by_slug.get(slug, {}).get('host_ahead'), by_slug.get(slug, {}).get('host_ticks'))

        # Harness runs.
        t0 = time.time()
        jobs = []
        for r in runs:
            if not builds[r['image']]['ok']:
                continue
            if r['kind'] in ('course', 'practice'):
                for c in courses:
                    if isinstance(r.get('courses'), list) and c.get('row', c['slug']) not in r['courses'] and c['slug'] not in r['courses']:
                        continue   # a row that names its courses (the Practice rows: the Jack Cup, whose HOST rows are frozen)
                    if c.get('only_run', r['name']) != r['name']:
                        continue   # a row that belongs to one run (the scripted player's rows: atkplay-*)
                    rr = dict(r, name='%s-%s%s' % (r['kind'], r['tag'] + '-' if r.get('tag') else '', c.get('row', c['slug'])), course=c.get('row', c['slug']), image=c.get('image', r['image']))
                    jobs.append((rr, 'script', self.script_for(c.get('script', r['script']), c['index'], play=c.get('play'))))
                    if c.get('determinism') and mode == 'full':   # a VS row (claude/vs-build): two runs, identical tick trace, pixels, RAM and VRAM
                        jobs.append((dict(rr, name=rr['name'] + '.2', repeat=True), 'script', self.script_for(c.get('script', r['script']), c['index'], play=c.get('play'))))
            elif r['kind'] == 'race':
                jobs.append((r, 'race', '-'))
                if r.get('determinism'):
                    jobs.append((dict(r, name=r['name'] + '.2', repeat=True), 'race', '-'))
            elif r['kind'] == 'death':
                jobs.append((r, 'script', self.script_for(r['script'])))
            elif r['kind'] == 'ghost':
                jobs.append((r, 'script', self.script_for(r['script'], next(c['index'] for c in m['courses'] if c['slug'] == r['course']))))
            else:
                rec = self.record_ms(hosts, builds[r['image']]['dir']) if r['kind'] == 'loop' else None
                jobs.append((r, 'script', self.script_for(r['script'], record_ms=rec)))
                if r.get('determinism_full') and mode == 'full':
                    jobs.append((dict(r, name=r['name'] + '.2', repeat=True), 'script', self.script_for(r['script'], record_ms=rec)))
        ctl_jobs = self.control_jobs(builds, hosts) if a.controls else []
        results = self.execute(jobs + ctl_jobs)
        self.times['runs'] = round(time.time() - t0)
        self.results = results
        for r, kind, arg in jobs:
            if not r.get('repeat'):
                self.disc_check(r)

        # Scoring.
        for r, kind, arg in jobs:
            if r.get('repeat'):
                continue
            rd = self.ev / 'runs' / r['name']
            bd = builds[r['image']]['dir']
            host = self.pick(hosts, r.get('course'), bd, r['kind'])
            if r['kind'] == 'race':
                self.score_race(r, rd, bd, host)
            elif r['kind'] in SCORER_KINDS:
                if not r.get('must_fail'):   # a control run (the ENG_MODES=0 image's route) ends in a harness timeout by design: its scorer control judges it
                    self.score_run_ok(r, rd)   # judged as a group by the front-end and audio scorers below
            else:
                self.score_scenes(r, rd, bd, host)
        self.score_groups(runs)
        for r, kind, arg in jobs:
            if r.get('repeat'):
                base_name = r['name'][:-2]
                dumps = ['final'] if r['kind'] == 'race' else list(marks(read_result(self.ev / 'runs' / base_name)))
                self.determinism(base_name, self.ev / 'runs' / base_name, self.ev / 'runs' / r['name'], dumps,
                                 build_dir=builds[r['image']]['dir'])
        if a.controls:
            self.score_controls(builds, hosts)

        receipt['builds'] = {k: dict(bin=v.get('bin'), vars=v['vars'], outdir=v.get('outdir')) for k, v in builds.items()}
        receipt['runs'] = {k: v for k, v in results.items()}
        receipt['checks'] = self.checks
        receipt['controls'] = self.controls
        self.times['total'] = round(time.time() - t_start)
        receipt['seconds'] = self.times
        failed = [c for c in self.checks if c['status'] == 'FAIL']
        ctl_bad = [c for c in self.controls if c['status'] != 'PASS']
        receipt['verdict'] = 'PASS' if not failed and not ctl_bad else 'FAIL'
        receipt['failed'] = ['%s %s' % (c['check'], c['subject']) for c in failed]
        self.write(receipt)
        if not a.keep:
            self.cleanup()
        return 0 if receipt['verdict'] == 'PASS' else 1

    def host(self, hdir, slug, driver, ahead=None, ticks=None):
        extra = [str(ahead) if ahead else '', str(ticks)] if ticks else [str(ahead)] if ahead else []
        rc, out = self.stage_cmd('host', self.stage, wslpath(hdir), self.head['sha'][:12], slug, driver, *extra, check=False)
        f = Path(hdir) / ('%s-%s%s%s.txt' % (slug, driver, '-a%s' % ahead if ahead else '', '-t%s' % ticks if ticks else ''))
        return host_ref(f) if f.is_file() else None

    def base_bins(self, base_sha, ident, head):
        """BIN hashes of the base's identity images: from the shared receipt cache, else built in this stage."""
        cache = Path(self.a.receipts) / ('%s.bins.json' % base_sha)
        vars_key = lambda img: ' '.join(self.m['images'][img]['vars'])
        if self.a.base_vars:
            # The base with extra vars: always built here, kept out of the shared cache (its entries mean default vars);
            # the cache is not read on this path, so a bad or unrelated cache file cannot stop it.
            if base_sha != head['sha']:
                self.prepare_tree(base_sha)
            got = {}
            for img in ident:
                b = self.build(self.ev / 'base-builds', img, self.m['images'][img]['vars'] + self.a.base_vars.split())
                if b['ok']:
                    got[img] = b['bin']
                log('base %-16s %s (with %s)' % (img, b.get('bin', 'FAILED')[:16], self.a.base_vars))
            if base_sha != head['sha']:
                self.prepare_tree(head['sha'])
                self.check_select('across the switch to the base tree and back')
            return got
        have = json.loads(cache.read_text()) if cache.exists() else {}
        missing = [img for img in ident if have.get(img, {}).get('vars') != vars_key(img)] if not self.a.rebuild_base else list(ident)
        if missing and base_sha == head['sha'] and not self.a.identity_vars:
            for img in missing:  # the head is the base: its own builds are the base's
                if self.head_builds[img]['ok']:
                    have[img] = dict(bin=self.head_builds[img]['bin'], vars=vars_key(img), stage=self.stage)
            missing = []
            cache.parent.mkdir(parents=True, exist_ok=True)
            cache.write_text(json.dumps(have, indent=1) + '\n')
        if missing:
            if base_sha != head['sha']:
                self.prepare_tree(base_sha)
            for img in missing:
                b = self.build(self.ev / 'base-builds', img, self.m['images'][img]['vars'])
                if b['ok']:
                    have[img] = dict(bin=b['bin'], vars=vars_key(img), stage=self.stage)
                log('base %-16s %s' % (img, b.get('bin', 'FAILED')[:16]))
            if base_sha != head['sha']:
                self.prepare_tree(head['sha'])
                self.check_select('across the switch to the base tree and back')
            cache.parent.mkdir(parents=True, exist_ok=True)
            cache.write_text(json.dumps(have, indent=1) + '\n')
        return {k: v['bin'] for k, v in have.items()}

    def execute(self, jobs):
        res = {}

        def one(job):
            r, kind, arg = job
            b = self.ctl_builds.get(r['image_build']) if r.get('image_build') else None
            bd = b['dir'] if b else self.builds_dir(r['image'])
            cap = r.get('cap', 40000 if r['kind'] in ('loop', 'cancel', 'reset') else 30000)
            pokes = r.get('pokes', '-') if kind == 'race' else str(arg)
            sound = self.m['images'][r['image']].get('sound', False)
            cue = None
            if sound and r.get('disc') != 'data':
                cue = self.discs.get(r.get('image_build') or r['image'])
            out = self.harness(bd, self.ev / 'runs' / r['name'], kind, pokes if kind == 'race' else str(arg), cap,
                               audio='wav' if r.get('audio') == 'wav' and sound else sound, cue=cue)
            # The run-to-image mapping, explicit in the receipt (census tools read it; they never guess from names).
            out.update(image=r['image'], kind=r.get('kind', ''), build=str(bd), control_build=r.get('image_build') or '')
            return r['name'], out

        log('running %d harness jobs, %d at a time' % (len(jobs), self.a.jobs))
        with cf.ThreadPoolExecutor(max_workers=self.a.jobs) as ex:
            for name, out in ex.map(one, jobs):
                res[name] = out
                log('run %-28s rc %d  %5.0f s' % (name, out['rc'], out['seconds']))
        return res

    def builds_dir(self, img):
        return str(self.ev / 'builds' / img)

    def disc_check(self, r, sink=None):
        """A sound-on run must have used the shipping mixed-mode disc; its audio is reported (INFO)."""
        if not self.m['images'][r['image']].get('sound'):
            return
        res = self.results.get(r['name'], {})
        mixed = res.get('cue', '').endswith(os.path.join('mixed', 'fzs-engine.cue'))
        if r.get('disc') == 'data':   # the race-audio difference arms run on the data-only disc by design (their audio minus the shipping run's is the CD audio)
            self.add('disc', r['name'], not mixed, 'data-only disc by design (audio difference arm)', res.get('cue', '-')[-60:], info=True, sink=sink)
            return
        self.add('disc', r['name'], mixed, 'shipping mixed-mode disc' if mixed else 'NON-SHIPPING disc: data track only',
                 res.get('cue', '-')[-60:], sink=sink)
        kv, _ = result_kv(read_result(self.ev / 'runs' / r['name']))
        if 'audio_peak' in kv:
            self.add('audio', r['name'], True, 'peak %s, non-zero samples %s, hash %s' % (kv['audio_peak'], kv['audio_nonzero'], kv.get('audio_hash', '-')),
                     'EMULATOR; music from CD-DA needs the mixed disc', info=True, sink=sink)

    # -- controls ------------------------------------------------------------------------------------------------------
    ctl_builds = {}
    _groups = {}

    def control_jobs(self, builds, hosts):
        jobs = []
        for c in self.selected_controls():
            if c.get('vars'):
                key = c['name']
                vars_ = self.m['images'][c['image']]['vars'] + c['vars']
                self.ctl_builds[key] = self.build(self.ev / 'ctl-builds', key, vars_)
                log('control build %-14s %s' % (key, self.ctl_builds[key].get('bin', 'FAILED')[:16]))
                if self.m['images'][c['image']].get('sound') and self.ctl_builds[key]['ok'] and c.get('kind'):
                    self.discs[key] = self.mixed_disc(self.ctl_builds[key]['dir'])[0]
            if c['check'] in ('identity', 'legacy', 'determinism') or c.get('reuse'):
                continue
            r = dict(name=c['name'], image=c['image'], kind=c['kind'], course=c.get('course'), pokes=c.get('pokes', '-'), disc=c.get('disc'),
                     image_build=c['name'] if c.get('vars') else None)
            if c['kind'] == 'race':
                jobs.append((r, 'race', '-'))
            else:
                idx = next((x['index'] for x in self.m['courses'] if x.get('row', x['slug']) == c.get('course')), None) if c['kind'] in ('course', 'practice') else None
                bd = self.ctl_builds[c['name']]['dir'] if c.get('vars') else builds[c['image']]['dir']
                rec = self.record_ms(hosts, bd, c.get('record_offset', 0)) if c['kind'] == 'loop' else None
                jobs.append((r, 'script', self.script_for(c['script'], idx, rec, play=c.get('play'))))
        return jobs

    def score_controls(self, builds, hosts):
        for c in self.selected_controls():
            sink = []
            name, chk = c['name'], c['check']
            if chk == 'identity':
                b = self.ctl_builds[name]
                base = builds[c['image']].get('bin')
                self.add('identity', name, b.get('bin') == base, '%s vs %s' % ((b.get('bin') or '-')[:16], (base or '-')[:16]), sink=sink)
            elif chk == 'legacy':
                off = getattr(self, 'legacy_bins', {}).get('off')
                if off is None:
                    rc, out = self.stage_cmd('legacy', self.stage, wslpath(self.ev / 'legacy'), 'off', 'off', check=False)
                    got = re.search(r'LEGACY off ([0-9a-f]{64})', out)
                    off = got.group(1) if got else ''
                self.add('legacy', name, off.startswith(self.m['legacy']['recipe']), '%s vs recipe %s' % (off[:16], self.m['legacy']['recipe'][:16]), sink=sink)
            elif chk == 'guestp' and c.get('reuse'):
                rd = self.ev / 'runs' / c['reuse']
                lines = read_result(rd)
                sym = load_syms(Path(builds[c['image']]['dir']) / 'fzs-engine.sym')
                if c.get('entrants'):
                    self.guestp_entrants(name, rd, marks(lines), sym, c['player'], ent_mutate=GP_ENT_MUT[c['mutate']], sink=sink)
                else:
                    self.guestp_fixture(name, rd, marks(lines), sym, c['player'], mutate=GP_OBS_MUT[c['mutate']], sink=sink)
            elif chk == 'fixture' and c.get('reuse'):
                rd = self.ev / 'runs' / c['reuse']
                lines = read_result(rd)
                cc = next(x for x in self.m['courses'] if x['slug'] == c['course'])
                bd = builds[c['image']]['dir']
                sym = load_syms(Path(bd) / 'fzs-engine.sym')
                mut = PR_OBS_MUT.get(c['mutate'])
                if c['mutate'] == 'noarchive':   # a BIN folder without its archived identity (a stand-in folder with only the BIN)
                    tmp = self.ev / 'tmp' / 'noarchive'
                    shutil.rmtree(tmp, ignore_errors=True)
                    tmp.mkdir(parents=True)
                    for f in ('fzs-engine.bin', 'fzs-engine.sym'):
                        shutil.copy(Path(bd) / f, tmp / f)
                    bd = str(tmp)
                self.practice_fixture(name, rd, bd, lines, marks(lines), sym, dict(slug=cc['slug'], index=cc['index'], row=cc['index'], mode=5, cls=1), mutate=mut, sink=sink,
                                      mutate_arch=PR_ARCH_MUT.get(c['mutate']))
            elif chk == 'death' and c.get('reuse'):
                rd = self.ev / 'runs' / c['reuse']
                bd = builds[c['image']]['dir']
                obs = copy.deepcopy(self.death_observed(rd, bd, load_syms(Path(bd) / 'fzs-engine.sym')))
                ref = json.loads(Path(self.a.death_ref).read_text()) if c['mutate'] != 'noref' else None
                text = (self.ev / 'scripts' / ('x-%s' % 'death_nat.txt')).read_text()
                if c['mutate'] == 'ticks':
                    obs['events'] = [(e[0], e[1], e[2], e[3] + 60 if e[1] == 3 else e[3]) for e in obs['events']]
                elif c['mutate'] == 'short':
                    k = next(i for i, e in enumerate(obs['events']) if e[1] == 3)
                    del obs['events'][k]
                elif c['mutate'] == 'commits': obs['rec'][10] = 2; obs['bup'][0] += 1
                elif c['mutate'] == 'reason': obs['scn'][13] = 2
                elif c['mutate'] == 'poke': text += chr(10) + 'poke _veh+120 0x01000002' + chr(10)
                if ref is None:
                    self.add('death', name, False, 'no Death Race HOST reference (fails closed)', sink=sink)
                else:
                    self.death_check(name, obs, ref, text, sink)
            elif chk == 'cup' and c.get('reuse'):
                rd = self.ev / 'runs' / c['reuse']
                bd = builds[c['image']]['dir']
                lines = read_result(rd)
                self.score_cup(dict(name=name, control=c['mutate'], places=c.get('places'), clear=c.get('clear'), guests=c.get('guests')), rd, bd, lines, marks(lines), load_syms(Path(bd) / 'fzs-engine.sym'), sink)
            elif chk == 'ghost' and c.get('reuse'):
                rd = self.ev / 'runs' / c['reuse']
                bd = builds[c['image']]['dir']
                lines = read_result(rd)
                obs = copy.deepcopy(self.ghost_observed(rd, bd, marks(lines), load_syms(Path(bd) / 'fzs-engine.sym')))
                race1_ms = int(self.record_ms(hosts, bd))
                GH_MUT[c['mutate']](obs)
                self.ghost_check(name, c['fault'], obs, race1_ms, sink)
            elif chk == 'host' and c.get('practice_host'):
                rd = self.ev / 'runs' / c['reuse']
                lines = read_result(rd)
                _, mchk = result_kv(lines, 'results')
                href = self.pick(hosts, c['course'], builds[c['image']]['dir'], 'practice') or self.host(self.ev / 'host', c['course'], '0.004,2.5')
                m = c['practice_host']
                if m == 'no-host':
                    href = None
                elif m == 'host-lacks':   # HOST's file lost the last expected checkpoint
                    href = dict(href, chk=[x for x in href['chk'] if x[0] != self.practice_window()['end_tick'] // 256 * 256])
                elif m == 'subset':       # the image captured only part of the window
                    mchk = mchk[:-1]
                elif m == 'late':         # the image's checkpoints stop short of the window end
                    mchk = mchk[:len(mchk) // 2]
                self.practice_host(name, mchk, href, c['course'], sink)
            elif chk == 'host' and c.get('reuse'):
                rd = self.ev / 'runs' / c['reuse']
                kv, chkl = result_kv(read_result(rd))
                href = self.host(self.ev / 'host', 'mute-city-1', c['host_driver'])
                self.host_check(name, kv, chkl, href, full_final=True, sink=sink, against=c['host_driver'])
            elif chk == 'disc':
                self.disc_check(dict(name=name, image=c['image']), sink=sink)
                rd, ref = self.ev / 'runs' / name, self.ev / 'runs' / c['against']
                ka, kb = result_kv(read_result(rd))[0], result_kv(read_result(ref))[0]
                self.add('audio', name, True, 'data-only audio hash %s (non-zero %s) vs mixed-disc %s run %s (non-zero %s)' % (
                    ka.get('audio_hash'), ka.get('audio_nonzero'), c['against'], kb.get('audio_hash'), kb.get('audio_nonzero')), info=True, sink=sink)
                self.score_scenes(dict(name=name, kind=c['kind']), rd, self.head_builds[c['image']]['dir'], None, sink=sink)
            elif chk == 'critmax' and c.get('reuse'):
                # The 2026-12-10 wait word (65431) written into one row of a real run's results dump: the reader before the fix (unsigned)
                # reports a 93.77 ms critical maximum and fails the check; the signed reader (the gate's own) passes the same dump.
                rd = self.ev / 'runs' / c['reuse']
                mem = patch_wait(Mem(rd, 'results', load_syms(Path(self.results[c['reuse']]['build']) / 'fzs-engine.sym')), self.lim['race_window_tick'], 65431)
                arm, old_reader = [], []
                self.cadence_checks(name + ' signed reader', frame_rows(mem, self.lim['race_window_tick']), arm)
                self.cadence_checks(name + ' unsigned reader', frame_rows(mem, self.lim['race_window_tick'], signed_wait=False), old_reader)
                arm_ok = all(r['status'] != 'FAIL' for r in arm if r['check'] == 'critmax')
                sink.extend(r for r in old_reader if r['check'] == 'critmax')
                sink.extend(r for r in arm if r['check'] == 'critmax')
                if not arm_ok:   # the signed reader must pass: otherwise the control proves nothing
                    sink[:] = [dict(r, status='PASS') for r in sink]
            elif chk in GROUP_OF and c.get('reuse'):
                # A control of a scorer group: the group's check on a run that must fail it (or the same run judged as another). A control
                # whose run is missing, or whose scorer could not read it, did not fail as required, so it fails.
                _, ctls = self.group_scores(GROUP_OF[chk])
                got = ctls.get(c['ctl'])
                self.add(chk, name, not (got and got[0]),
                         got[1][:300] if got else 'control run missing or unreadable (did not fail as required)', sink=sink)
            elif chk == 'determinism':
                self.determinism(name, self.ev / 'runs' / c['reuse'], self.ev / 'runs' / c['against'], ['final'], sink=sink,
                                 build_dir=builds['field']['dir'])
            else:
                rd = self.ev / 'runs' / name
                bd = self.ctl_builds[name]['dir'] if c.get('vars') else builds[c['image']]['dir']
                if c['kind'] == 'race':
                    host = self.pick(hosts, c.get('course'), bd, 'race')
                    race = self.score_race(c, rd, bd, host, sink=sink)
                else:
                    hslug = c.get('host_course', c.get('course'))
                    host = self.pick(hosts, hslug, bd, c['kind'])
                    if hslug and host is None:
                        host = hosts[hslug] = self.host(self.ev / 'host', hslug, '0.004,2.5')
                    self.score_scenes(dict(name=name, kind=c['kind'], course=c.get('course')), rd, bd, host, sink=sink, host_label=hslug or '')
            target = [r for r in sink if r['check'] == chk]
            # A control whose run or script dies before its check is scored has still failed; the table says which.
            failed = [r for r in sink if r['check'] in (chk, 'run', 'script') and r['status'] == 'FAIL']
            shown = ('; '.join('%s: %s' % (r['subject'], r['value']) for r in (failed or target))
                     + ''.join('; %s' % r['value'] for r in sink if r['check'] == 'audio' and chk == 'disc'))
            if 'stall_row' in c:
                gap = race['stall_gap'] if race else None
                failed = [r for r in target if r['status'] == 'FAIL' and gap is not None and gap > 2]
                shown += '; submission %d interval: %s fields' % (c['stall_row'], gap if gap is not None else 'missing')
            if c.get('expect_error'):
                # The control counts only when its run failed at the intended place (an earlier boot, disc or scene
                # failure must not satisfy it): the harness error is expect_error (RECORD_MS filled as for the run)
                # and the run passed expect_mark.
                bd = self.ctl_builds[name]['dir'] if c.get('vars') else builds[c['image']]['dir']
                want = c['expect_error'].replace('RECORD_MS', str(self.record_ms(hosts, bd, c.get('record_offset', 0))))
                got, seen = error_text(self.ev / 'runs' / name), marks(read_result(self.ev / 'runs' / name))
                at = (got == want and (not c.get('expect_mark') or c['expect_mark'] in seen)
                      and not (c.get('expect_mark_not') and c['expect_mark_not'] in seen))
                shown = 'error "%s" (want "%s"); marks reached %s' % (got, want, ','.join(seen) or '-')
                if c.get('expect_open'):
                    # Two words [begun, ended] in the error dump: the run must have stopped inside one section.
                    try:
                        mem = Mem(self.ev / 'runs' / name, 'error', load_syms(Path(bd) / 'fzs-engine.sym'))
                        w = mem.words(c['expect_open'], 2)
                    except (OSError, KeyError, struct.error):
                        w = None
                    at = at and w is not None and w[0] == w[1] + 1
                    shown += '; %s %s' % (c['expect_open'], '%d begun, %d ended' % w if w else 'not read')
                failed = failed if at else []
            if c.get('expect_pass'):
                # A test arm, not a control: it counts when its run passed, reached expect_mark, and the expect_pass
                # counter pair [begun, ended] is balanced (and non-zero) in that mark's own dump.
                rd = self.ev / 'runs' / name
                bd = self.ctl_builds[name]['dir'] if c.get('vars') else builds[c['image']]['dir']
                seen = marks(read_result(rd))
                try:
                    w = Mem(rd, c['expect_mark'], load_syms(Path(bd) / 'fzs-engine.sym')).words(c['expect_pass'], 2)
                except (OSError, KeyError, struct.error):
                    w = None
                ok = (not failed and bool(target) and c['expect_mark'] in seen and w is not None and w[0] == w[1] and w[0] > 0)
                shown = '%s; mark %s %s; %s %s' % (shown, c['expect_mark'], 'reached' if c['expect_mark'] in seen else 'NOT reached',
                                                   c['expect_pass'], '%d begun, %d ended' % w if w else 'not read')
                self.controls.append(dict(control=name, check=chk, how=c['how'], status='PASS' if ok else 'FAIL', shown=shown[:400]))
                continue
            self.controls.append(dict(control=name, check=chk, how=c['how'], status='PASS' if failed else 'FAIL', shown=shown[:400]))
        # A paired control counts only when its arm counted (C-124: the forced overlap with the aligned quiet arm).
        st = {r['control']: r for r in self.controls}
        for c in self.selected_controls():
            if c.get('pair') and c['name'] in st:
                arm = st.get(c['pair'])
                if not arm or arm['status'] != 'PASS':
                    st[c['name']]['status'] = 'FAIL'
                    st[c['name']]['shown'] = (st[c['name']]['shown'] + '; pair %s %s' % (c['pair'], 'not run' if not arm else 'failed'))[:400]

    def selected_controls(self):
        want = set(self.a.control_names.split(',')) if self.a.control_names else None
        return [c for c in self.m['controls'] if want is None or c['name'] in want]

    # -- output ---------------------------------------------------------------------------------------------------------
    def write(self, receipt):
        rp = self.ev / 'receipt.json'
        rp.write_text(json.dumps(receipt, indent=1) + '\n')
        cache = Path(self.a.receipts)
        cache.mkdir(parents=True, exist_ok=True)
        shutil.copy(rp, cache / ('%s-%s-%s.json' % (receipt['head'][:12], receipt['mode'], self.a.label)))
        lines = ['# Engine gate %s: %s' % (receipt['verdict'], self.a.label), '',
                 'Head `%s` (%s), base `%s`, mode %s, stage `%s`, harness %s. %s.' % (
                     receipt['head'][:12], receipt['rev'], (receipt['base'] or '-')[:12], receipt['mode'], self.stage,
                     receipt['harness'], receipt['tiers']), '',
                 '| Check | Subject | Result | Value | Detail |', '| --- | --- | --- | --- | --- |']
        for c in self.checks:
            lines.append('| %s | %s | %s | %s | %s |' % (c['check'], c['subject'], c['status'], c['value'], c['detail'].replace('|', '/')))
        if self.controls:
            lines += ['', '| Control | Check | Fails as it should | Shown | How |', '| --- | --- | --- | --- | --- |']
            for c in self.controls:
                lines.append('| %s | %s | %s | %s | %s |' % (c['control'], c['check'], c['status'], c['shown'].replace('|', '/'), c['how']))
        lines += ['', 'Time: %s s (builds %s, runs %s).' % (self.times.get('total'), self.times.get('builds'), self.times.get('runs'))]
        (self.ev / 'summary.md').write_text('\n'.join(lines) + '\n')
        print('\n'.join(lines))

    def cleanup(self):
        """Rebuildable outputs go; results, fields, receipts and logs stay (the disk hygiene rule)."""
        gone = []
        for p in list((self.ev).rglob('*')):
            if p.is_file() and (p.suffix in ('.iso', '.rgba') or p.name.endswith(('.wram-high', '.wram-low', '.vdp1-vram', '.vdp2-vram'))):
                gone.append(str(p.relative_to(self.ev)))
                p.unlink()
        for d in [self.ev / 'discs'] + list(self.ev.rglob('mixed')):
            if d.is_dir():
                gone.append(str(d.relative_to(self.ev)) + '/ (mixed-mode disc)')
                shutil.rmtree(d, ignore_errors=True)
        shutil.rmtree(self.ev / 'tmp', ignore_errors=True)
        (self.ev / 'cleanup-manifest.txt').write_text('deleted (rebuildable: disc images, dumps, stills)\n' + '\n'.join(gone) + '\n')


class Rescore(Gate):
    """--rescore: score an earlier run's evidence again (same label) without building or running anything."""

    def stage_cmd(self, *args, check=True):
        if args[0] == 'legacy':
            f = self.ev / 'legacy' / args[3] / 'fzero-x-saturn.bin'
            return (0, 'LEGACY %s %s' % (args[3], sha256(f))) if f.exists() else (1, 'no legacy build kept')
        if args[0] == 'cdda':
            return Gate.stage_cmd(self, *args, check=check)
        raise RuntimeError('rescore does not touch the stage (%s)' % args[0])

    def prepare_tree(self, rev):
        return dict(sha=git('rev-parse', rev), pin='-', submodule='-', regenerated=['rescored'], stale_receipts=[])

    def build(self, where, name, vars_):
        d = Path(where) / name
        if not (d / 'fzs-engine.bin').exists():
            return dict(name=name, vars=vars_, ok=False, error='not in the evidence')
        return dict(name=name, vars=vars_, ok=True, bin=sha256(d / 'fzs-engine.bin'), dir=str(d),
                    outdir=(d / 'outdir.txt').read_text().strip() if (d / 'outdir.txt').exists() else '')

    def mixed_disc(self, build_dir):
        cue = Path(build_dir) / 'mixed' / 'fzs-engine.cue'
        return (cue, 'kept from the run') if cue.exists() else (None, 'not kept')

    def host(self, hdir, slug, driver, ahead=None, ticks=None):
        f = Path(hdir) / ('%s-%s%s%s.txt' % (slug, driver, '-a%s' % ahead if ahead else '', '-t%s' % ticks if ticks else ''))
        return host_ref(f) if f.is_file() else None

    def is_scenes(self, build_dir):
        return ' _fzx_scn_ctl' in (Path(build_dir) / 'fzs-engine.sym').read_text()

    def host_atk(self, slug, first=0, practice=False):
        key = slug if not first else '%s-f%d' % (slug, first)
        if practice:
            key += '-pr'
        if key not in self.hosts_atk:
            self.hosts_atk[key] = host_ref(self.ev / 'host' / ('%s-atk%s%s.txt' % (slug, 'pr' if practice else '', '' if not first else '-f%d' % first)))
        return self.hosts_atk[key]

    def execute(self, jobs):
        res = {}
        for r, kind, arg in jobs:
            b = self.ctl_builds.get(r['image_build']) if r.get('image_build') else None
            bd = b['dir'] if b else self.builds_dir(r['image'])
            sound = self.m['images'][r['image']].get('sound', False)
            mixed = Path(bd) / 'mixed' / 'fzs-engine.cue'
            cue = mixed if sound and r.get('disc') != 'data' and mixed.exists() else Path(bd) / 'fzs-engine.cue'
            ok = result_kv(read_result(self.ev / 'runs' / r['name']))[0].get('exit') == 'ok'
            res[r['name']] = dict(rc=0 if ok else 1, seconds=None, cue=str(cue), rescored=True)
        return res


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    g = ap.add_mutually_exclusive_group()
    g.add_argument('--quick', action='store_true', help='lanes: Mute City, sound on (the default)')
    g.add_argument('--full', action='store_true', help='integrator: every image, sound on and off, six courses, legacy pair')
    ap.add_argument('--controls', action='store_true', help='also run every check\'s failing control')
    ap.add_argument('--rev', default='HEAD', help='commit to gate (default HEAD)')
    ap.add_argument('--base', default='origin/engine', help='identity base (default origin/engine); "" skips identity')
    ap.add_argument('--rebuild-base', action='store_true', help="build the base's images here even if the receipt cache has them")
    ap.add_argument('--identity-vars', default='', help='make vars for the identity builds (a lane\'s switches off)')
    ap.add_argument('--base-vars', default='', help='make vars added to the base\'s identity builds too (built in this '
                    'stage, never read from or written to the shared receipt cache): for a switch that already exists '
                    'on the base, compare both with it off')
    ap.add_argument('--expect', default='', help='image=binprefix,... : BINs already reported for this code')
    ap.add_argument('--only', default='', help='run names or kinds to run (comma list)')
    ap.add_argument('--courses', default='', help='course slugs for course runs (comma list)')
    ap.add_argument('--legacy', action='store_true', help='build the legacy pair in quick mode too')
    ap.add_argument('--label', default='', help='evidence subfolder (default <head>-<mode>)')
    ap.add_argument('--stage', default=os.environ.get('FZX_GATE_STAGE', 'claude-gate-20261120'), help='WSL stage name (claude-gate-*)')
    ap.add_argument('--seed-stage', default='', help='create the stage from this one (generated/, upstream/, ref/build)')
    ap.add_argument('--matrix', default=str(TOOLS / 'engine_gate_matrix.json'))
    ap.add_argument('--evidence', default=str(DEF_EVIDENCE))
    ap.add_argument('--receipts', default=str(DEF_RECEIPTS))
    ap.add_argument('--harness', default=str(DEF_HARNESS))
    ap.add_argument('--bios', default=str(DEF_BIOS))
    ap.add_argument('--sh2zam', default=str(DEF_SH2ZAM))
    ap.add_argument('--death-ref', default=str(DEF_DEATH), help='the Death Race HOST reference report (fzx-gp-ref --mode death, seed 1; tools/modes_death_regen.sh)')
    ap.add_argument('--practice-expected', default=str(DEF_PRACTICE), help='the Practice fixture\'s expected rows (tools/practice_expected.py over the HOST reports)')
    ap.add_argument('--music', default=str(DEF_MUSIC),
                    help='bgm_cdda.py output (local, ROM-derived) for the shipping mixed-mode discs')
    ap.add_argument('--jobs', type=int, default=max(2, min(12, (os.cpu_count() or 4) - 2)))
    ap.add_argument('--clips', action='store_true', help='keep the scripts\' clip windows')
    ap.add_argument('--control-names', default='', help='with --controls: only these controls (comma list)')
    ap.add_argument('--rescore', action='store_true', help="score an earlier run's evidence (same --label) again")
    ap.add_argument('--keep', action='store_true', help='keep discs, dumps and stills')
    a = ap.parse_args()
    for p in (a.harness, a.bios):
        if not Path(p).exists():
            sys.exit('missing %s (tools/ENGINE_GATE.md, "Setup")' % p)
    if not a.label:
        a.label = '%s-%s%s' % (git('rev-parse', '--short=12', a.rev), 'full' if a.full else 'quick', '-ctl' if a.controls else '')
    matrix = json.loads(Path(a.matrix).read_text())
    gate = (Rescore if a.rescore else Gate)(a, matrix)
    if a.seed_stage:
        log(gate.stage_cmd('init', a.stage, a.seed_stage)[1])
    sys.exit(gate.run())


if __name__ == '__main__':
    main()
