#!/usr/bin/env python3
"""VDP1 VRAM census (gate row `vram`, lane claude/vram-census, 2026-12-10).

Reads one harness mark of an engine image (NAME.vdp1-vram, the work RAM dumps, the image's .sym and its .iso) and lists every
block the race load placed in the 512 KB of VDP1 VRAM: owner, base, size, end, the room above it (its ceiling) and, for every
block that holds a pack loaded once, whether its bytes equal the file on the disc. It also fails when two blocks overlap.

Why: the countdown sign's COUNTDTX.PAK was loaded over FX.PAK (2026-12-10) and every other check stayed green, because each
loader is only told its own ceiling and nothing compared the whole map. The effects' colour row caught the one pair; this
covers every pack on every course.

Static blocks (byte-compared with the disc):    skyline (SKYL<n>), road textures (RLTX<n>), course decals (RGAD<n> GTEX), the
  aligned lookup tables (each a table of RLTX<n>), vehicle texels (MACH3Dnn), countdown art (COUNTDTX), effects art (FX).
Dynamic blocks (placement only, never compared): command tables, the sky bank, the road's per-picture gouraud shade tables, the
  vehicle shade tables, the racer sprite slot pool, the CLUT and gouraud partitions.

    python tools/vram_map.py RUN_DIR MARK BUILD_DIR [ROW]        one mark, as text
    python tools/vram_map.py --render EVIDENCE_DIR > VRAM_MAP.md  every vram/*.json the gate wrote
"""
import json
import struct
import sys
from pathlib import Path

VRAM = 0x80000


def _words(mem, sym, n):
    try:
        return mem.words(sym, n) if mem.has(sym) else None
    except (KeyError, struct.error):
        return None


def census(mem, vram, iso_read, row, files=None):
    """(blocks, problems). A block is dict(name, base, size, kind, file, ok, note). row: the course row of a scenes image (file
    suffix); None for an image whose packs have no suffix (ROADLTX.PAK, SKYLINE.PAK, ROADGAD.PAK)."""
    blocks, problems = [], []
    suffix = '%d' % row if row is not None else None

    def pak(stem_n, stem_plain):
        return ('%s%s.PAK' % (stem_n, suffix)) if suffix is not None else stem_plain

    def add(name, base, size, kind, file=None, data=None, note=''):
        """kind: 'dynamic' or 'static'. A static block with data is compared with it."""
        b = dict(name=name, base=base, size=size, kind=kind, file=file, ok=True, note=note)
        if kind == 'static' and data is not None:
            got = vram[base:base + size]
            bad = sum(1 for x, y in zip(got, data) if x != y) if len(got) == len(data) and size == len(data) else -1
            b['ok'] = bad == 0
            b['note'] = ('%d of %d bytes equal %s' % (size, size, file)) if bad == 0 else (
                '%d of %d bytes differ from %s' % (bad if bad >= 0 else size, size, file))
            if bad != 0:
                problems.append('%s at 0x%05x: %s' % (name, base, b['note']))
        blocks.append(b)
        return b

    parts = _words(mem, 'partitions', 8)
    if not parts:
        return blocks, ['no partitions symbol'], {}
    cmd_b, cmd_n, tex_b, tex_n, gou_b, gou_n, clu_b, clu_n = [x & 0x7ffff if i % 2 == 0 else x for i, x in enumerate(parts)]
    add('command tables', cmd_b, cmd_n, 'dynamic', note='VDP1 command lists, both banks')
    tex_end = tex_b + tex_n

    sky = _words(mem, 'skyline_vram', 1)
    rs = _words(mem, 'fzx_road_stream_report', 24)
    if sky and sky[0]:
        sb = sky[0] & 0x7ffff
        if sb > tex_b:
            add('sky bank', tex_b, sb - tex_b, 'dynamic', note='VDP1 sky sprites and their lookup tables')
        sf = pak('SKYL', 'SKYLINE.PAK')
        d = iso_read(sf)
        add('skyline', sb, len(d) if d else 0, 'static', sf, d) if d else problems.append('%s is not on the disc' % sf)
    ltx_end = None
    if rs and rs[7]:
        pb, pn = rs[7] & 0x7ffff, rs[8]
        lf = pak('RLTX', 'ROADLTX.PAK')
        d = iso_read(lf)
        if d:
            add('road textures', pb, pn, 'static', lf, d)
        else:
            problems.append('%s is not on the disc' % lf)
        ltx_end = pb + pn
        shade_end = None
        gr = _words(mem, 'fzx_road_gadget_report', 4)
        gb = (gr[1] & 0x7ffff) if gr and gr[0] == 1 and gr[2] else None
        # The shade tables follow the textures up to the decal bank (or, with none, to the lookup tables).
        shade_bytes = 4096
        shade_end = ltx_end + shade_bytes
        add('road shade tables', ltx_end, shade_bytes, 'dynamic', note='gouraud words, rewritten every picture')
        area = (shade_end + 31) & ~31
        if gb is not None:
            gf = pak('RGAD', 'ROADGAD.PAK')
            d = iso_read(gf)
            seg = vram[gb:gb + gr[2]]
            at = d.find(seg) if d else -1
            if d and at >= 0:
                add('course decals', gb, gr[2], 'static', gf, d[at:at + gr[2]], note='GTEX at file offset %d' % at)
            else:
                add('course decals', gb, gr[2], 'static', gf, b'\0' * gr[2] if gr[2] else b'',
                    note='bytes are not in %s' % gf)
                if not (d and gr[2] == 0):
                    problems.append('course decals at 0x%05x: bytes are not in %s' % (gb, gf))
            area = (gb + gr[2] + 31) & ~31
        cr = _words(mem, 'fzx_road_stream_clut_report', 3)
        if cr and cr[0] and cr[2] == 1 and ltx_end:
            n = cr[0] * 32
            ltx = iso_read(lf) or b''
            bad = sum(1 for t in range(cr[0]) if ltx.find(vram[area + t * 32:area + t * 32 + 32]) < 0)
            b = add('aligned lookup tables', area, n, 'static', lf, None, note='%d tables of 32 B copied from %s' % (cr[0], lf))
            b['ok'] = bad == 0
            if bad:
                b['note'] = '%d of %d tables are not in %s' % (bad, cr[0], lf)
                problems.append('aligned lookup tables at 0x%05x: %s' % (area, b['note']))
    ab = _words(mem, 'fzx_ab_report', 16)
    if ab and ab[0] == 1 and ab[9]:
        px, sh, se = ab[9] & 0x7ffff, ab[10] & 0x7ffff, ab[12] & 0x7ffff
        found, whole = None, vram[px:sh]
        for fn in sorted(files() if files else []):
            if not fn.startswith('MACH3D') or not fn.endswith('.PAK'):
                continue
            d = iso_read(fn)
            if not d:
                continue
            at = d.find(whole[:64])
            # the texels are the tail of the pack: metadata first
            for o in ([at] if at >= 0 else []):
                tail = d[o:]
                if len(tail) <= len(whole) and vram[px:px + len(tail)] == tail:
                    found = (fn, tail)
        if found:
            add('vehicle texels', px, sh - px, 'static', found[0], None, note='first %d B equal the tail of %s' % (len(found[1]), found[0]))
        else:
            b = add('vehicle texels', px, sh - px, 'static', None, None, note='no MACH3D pack ends with these bytes')
            b['ok'] = False
            problems.append('vehicle texels at 0x%05x: no MACH3D pack ends with these bytes' % px)
        add('vehicle shade tables', sh, se - sh, 'dynamic', note='two banks of palette and gouraud words per car')
    fx = _words(mem, 'fzx_fx_report', 16)
    if fx and fx[0] == 1 and fx[12]:
        d = iso_read('FX.PAK')
        add('effects art (FX.PAK)', fx[12] & 0x7ffff, len(d) if d else 0, 'static', 'FX.PAK', d) if d else problems.append('FX.PAK is not on the disc')
    cd = _words(mem, 'fzx_cdn_report', 20)
    if cd and cd[0] == 1 and cd[9]:
        d = iso_read('COUNTDTX.PAK')
        add('countdown art (COUNTDTX.PAK)', cd[9] & 0x7ffff, cd[10], 'static', 'COUNTDTX.PAK', d) if d else problems.append('COUNTDTX.PAK is not on the disc')
    ev = _words(mem, 'fzx_e1_vram', 15)
    if ev and ev[0]:
        add('racer sprite slot pool', ev[0], ev[1] - ev[0], 'dynamic', note='%d slots, filled during the race' % ev[2])
        cl, cle, shd, shde, cb, ce, used = ev[3], ev[4], ev[5], ev[6], ev[11], ev[12] or VRAM, ev[13]   # clut_end 0x80000 is stored masked
        add('picture bank lookup tables', cb, used - cb, 'dynamic', note='VDP1 bank stage (fzx_dbank_stage_bytes)')
        add('racer lookup tables', cl, cle - cl, 'dynamic', note='set CLUTs, loaded once from RSPRITE.PAK')
        add('racer shadow table', shd, shde - shd, 'dynamic', note='built at load')
        if shde > ce:
            problems.append('shadow table ends at 0x%05x, past the CLUT partition (0x%05x)' % (shde, ce))
    # Gouraud partition: dynamic, the other VDP1 words.
    add('gouraud partition', gou_b, gou_n, 'dynamic', note='picture bank gouraud words')
    # Overlap and ceiling: every block against the next one above it.
    ordered = sorted((b for b in blocks if b['size']), key=lambda b: (b['base'], b['size']))
    for i, b in enumerate(ordered):
        nxt = ordered[i + 1]['base'] if i + 1 < len(ordered) else VRAM
        b['end'] = b['base'] + b['size']
        b['ceiling'] = nxt
        b['room'] = nxt - b['end']
        if b['end'] > nxt:
            problems.append('%s [0x%05x, 0x%05x) overlaps %s at 0x%05x' % (b['name'], b['base'], b['end'], ordered[i + 1]['name'], nxt))
        if b['end'] > VRAM:
            problems.append('%s ends at 0x%05x, past VRAM' % (b['name'], b['end']))
    texture = [b for b in ordered if tex_b <= b['base'] < tex_end]
    free, gap_lo = [], tex_b
    for b in texture:
        if b['base'] > gap_lo:
            free.append((gap_lo, b['base'] - gap_lo))
        gap_lo = max(gap_lo, b['end'])
    if gap_lo < tex_end:
        free.append((gap_lo, tex_end - gap_lo))
    summary = dict(texture_base=tex_b, texture_size=tex_n, texture_free=sum(n for _, n in free),
                   largest_free=max((n for _, n in free), default=0),
                   largest_free_at=max(free, key=lambda f: f[1])[0] if free else 0)
    for b in blocks:
        b.setdefault('end', b['base'] + b['size'])
        b.setdefault('ceiling', b['end'])
        b.setdefault('room', 0)
    return ordered, problems, summary


def text(blocks, summary=None):
    out = ['%-30s %7s %7s %7s %6s  %s' % ('block', 'base', 'size', 'end', 'room', 'bytes')]
    for b in blocks:
        out.append('%-30s %07x %7d %07x %6d  %s%s' % (b['name'], b['base'], b['size'], b['end'], b['room'],
                   '' if b['ok'] else 'FAIL ', b['note'] or b['kind']))
    if summary:
        out.append('texture partition %d B, free %d B, largest free block %d B at 0x%05x' % (
            summary['texture_size'], summary['texture_free'], summary['largest_free'], summary['largest_free_at']))
    return '\n'.join(out)


def render(evidence):
    """Markdown from every vram/*.json under an evidence directory (written by the gate)."""
    files = sorted(Path(evidence).glob('vram/*.json'))
    rows = [json.loads(f.read_text()) for f in files]
    out = ['# VDP1 VRAM map', '',
           'Generated by `tools/vram_map.py --render` from the gate rows `vram` (EMULATOR: Ymir dumps of VDP1 VRAM at race_start and',
           'mid-race). Addresses are offsets into the 512 KB VDP1 VRAM (0x00000 to 0x7ffff). Static blocks are byte-compared with the',
           'file on the disc; dynamic blocks are placement only. `room` is the free space from the block\'s end to the next block',
           'above it (the ceiling a loader must stay under). One table per course, race_start; the mid-race mark is checked too and',
           'is the same placement.', '']
    by = {}
    for r in rows:
        by.setdefault(r['run'], {})[r['mark']] = r
    out += ['## Summary', '', '| Run | Road textures | Decals | Free in the texture partition | Largest free block | Marks |', '| --- | ---: | ---: | ---: | ---: | --- |']
    for run in sorted(by, key=lambda k: min(m.get('row') if m.get('row') is not None else 99 for m in by[k].values())):
        first = by[run].get('race_start') or next(iter(by[run].values()))
        nb = {b['name']: b for b in first['blocks']}
        out.append('| %s | %d | %d | %d | %d | %s |' % (
            run, nb.get('road textures', {}).get('size', 0), nb.get('course decals', {}).get('size', 0), first['summary']['texture_free'],
            first['summary']['largest_free'], ', '.join('%s %s' % (m, 'PASS' if not v['problems'] else 'FAIL') for m, v in sorted(by[run].items()))))
    out.append('')
    for run in sorted(by, key=lambda k: min(m.get('row') if m.get('row') is not None else 99 for m in by[k].values())):
        first = by[run].get('race_start') or next(iter(by[run].values()))
        marks = ', '.join('%s %s' % (m, 'PASS' if not v['problems'] else 'FAIL') for m, v in sorted(by[run].items()))
        s = first['summary']
        out += ['## %s' % run, '', 'Marks: %s. Texture partition %d B at 0x%05x; free %d B, largest free block %d B (at 0x%05x).' % (
            marks, s['texture_size'], s['texture_base'], s['texture_free'], s['largest_free'], s['largest_free_at']), '',
            '| Block | Base | Size | End | Room above | Source / state |', '| --- | ---: | ---: | ---: | ---: | --- |']
        for b in first['blocks']:
            out.append('| %s | 0x%05x | %d | 0x%05x | %d | %s%s |' % (b['name'], b['base'], b['size'], b['end'], b['room'],
                                                                      '' if b['ok'] else '**FAIL** ', b['note'] or b['kind']))
        probs = [p for v in by[run].values() for p in v['problems']]
        if probs:
            out += ['', 'Problems: ' + '; '.join(sorted(set(probs)))]
        out.append('')
    return '\n'.join(out)


if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == '--render':
        print(render(sys.argv[2]))
        sys.exit(0)
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import engine_gate as g
    run, mark, build = Path(sys.argv[1]), sys.argv[2], Path(sys.argv[3])
    row = int(sys.argv[4]) if len(sys.argv) > 4 else None
    mem = g.Mem(run, mark, g.load_syms(build / 'fzs-engine.sym'))
    iso = build / 'fzs-engine.iso'
    names = g.iso_root_files(iso)[0]
    vram = (run / (mark + '.vdp1-vram')).read_bytes()
    blocks, problems, summary = census(mem, vram, lambda n: g.iso_read(iso, n), row, lambda: names)
    print(text(blocks, summary))
    print('PROBLEMS: ' + ('; '.join(problems) if problems else 'none'))
    sys.exit(1 if problems else 0)
