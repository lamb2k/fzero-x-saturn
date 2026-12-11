"""Bake the thirty qualified C8 machine-grid views into a shared board and CLUT sprites."""
import argparse
import hashlib
import itertools
import json
import struct
from pathlib import Path

import numpy as np
from road_pack import fnv


def digest(data):
    return hashlib.sha256(data).hexdigest()


def bake(capture, output, guests=None, layout='row', reference_dir=None):
    qualification = (capture / "state-command-qualification.json").read_bytes()
    check = json.loads(qualification)
    if check["status"] != "PASS" or digest((capture / "receipt.json").read_bytes()) != check["capture_receipt_sha256"]:
        raise ValueError("Unqualified machine grid")
    rows = {r["view"]: r for r in check["rows"]}
    inputs = {"state-command-qualification.json": qualification}
    views, ids = [], []
    for i in range(30):
        key = f"slot{i}-select"
        row = rows[key]
        source = capture / "snapshots" / key
        if row["screen"] != 0 or digest(source.with_suffix(".source-frame").read_bytes()) != row["source_snapshot_sha256"]:
            raise ValueError(f"Incorrect C8 source frame for {key}")
        rgba = source.with_suffix(".rgba").read_bytes()
        inputs[key + ".rgba"] = rgba
        rgb = np.frombuffer(rgba, np.uint8).reshape(224, 320, 4).astype(np.uint16) >> 3
        views.append(0x8000 | rgb[:,:,0] | (rgb[:,:,1] << 5) | (rgb[:,:,2] << 10))
        ids.append(row["character"])
    if sorted(ids) != list(range(30)):
        raise ValueError("Incomplete C8 roster")
    # For each pixel choose its most frequent value. This removes the selection
    # marker and leaves the stationary original miniatures on a shared board.
    stack = np.sort(views, axis=0)
    base = stack[0].copy()
    longest = np.ones_like(base)
    run = longest.copy()
    for a, b in zip(stack, stack[1:]):
        run = np.where(a == b, run + 1, 1)
        base = np.where(run > longest, b, base)
        longest = np.maximum(longest, run)
    palettes, textures = {}, {}
    texture_data = bytearray()
    sprites, starts = [], []
    backgrounds = [base] * len(views)
    if guests:
        from engine_guest_pages import grid_views
        shifted, extra = grid_views(views, ids, base, guests, layout, inputs)
        if reference_dir:
            from engine_guest_pages import rgb
            reference_dir.mkdir(parents=True, exist_ok=True)
            for index, picture in enumerate(extra):
                rgb(picture).save(reference_dir / f"guest-{index}.png")
        views.extend(extra)
        ids.extend((33, 34))
        backgrounds.extend([shifted] * len(extra))
    for slot, (view, background) in enumerate(zip(views, backgrounds)):
        starts.append(len(sprites))
        delta = np.where(view == background, 0, view)
        replay = background.copy()
        def patch(x, y, w, h):
            block = delta[y:y+h, x:x+w]
            if not block.any():
                return
            colors = np.unique(block[block != 0])
            if slot >= 30 and len(colors) > 15 and w <= 40:
                pixels = block.astype(">u2").tobytes()
                if pixels not in textures:
                    textures[pixels] = len(texture_data)
                    texture_data.extend(pixels)
                sprites.append((None, textures[pixels], x, y, w, h))
                dest = replay[y:y+h, x:x+w]
                dest[block != 0] = block[block != 0]
                return
            if len(colors) > 15:
                if w > 8:
                    cut = max(8, (w // 16) * 8)
                    patch(x, y, cut, h)
                    patch(x+cut, y, w-cut, h)
                else:
                    cut = h // 2
                    patch(x, y, w, cut)
                    patch(x, y+cut, w, h-cut)
                return
            palette = np.zeros(16, dtype=">u2")
            palette[1:1+len(colors)] = colors
            idx = np.where(block, 1 + np.searchsorted(colors, block), 0)
            packed = ((idx[:,::2] << 4) | idx[:,1::2]).astype(np.uint8)
            # VDP1 ignores CMDCOLR bits 0-1 in LUT mode (32-byte tables).
            lut = palette.tobytes()
            palette_id = palettes.setdefault(lut, len(palettes))
            pixels = packed.tobytes()
            if pixels not in textures:
                textures[pixels] = len(texture_data)
                texture_data.extend(pixels)
                texture_data.extend(bytes(-len(texture_data) % 8))
            sprites.append((palette_id, textures[pixels], x, y, w, h))
            dst = replay[y:y+h, x:x+w]
            dst[block != 0] = palette[idx[block != 0]]
        for y in range(0, 224, 8):
            active = delta[y:y+8].reshape(8,40,8).any(axis=(0,2))
            x = 0
            while x < 40:
                if not active[x]:
                    x += 1
                    continue
                end = x + 1
                while end < 40 and active[end]:
                    end += 1
                patch(8*x, y, 8*(end-x), 8)
                x = end
        if not np.array_equal(replay, view):
            raise ValueError("Grid replay mismatch")
    starts.append(len(sprites))
    # Descriptors are cold menu data too. Keep them in the checked cartridge
    # bank, leaving the SH-2 executable with just the 31 offsets and slot IDs.
    bank = bytearray(b"".join(palettes))
    texture_at = len(bank)
    bank.extend(texture_data)
    art_bytes = len(bank)
    for lut, at, x, y, w, h in sprites:
        palette = 0xffff if lut is None else lut * 4
        if guests:
            bank.extend(struct.pack(">HHBBBB", palette, (texture_at + at)//8, x//8, y, w//8, h))
        else:
            bank.extend(struct.pack(">HHHHBB", palette, (texture_at + at)//8, x, y, w//8, h))
    background_at = len(bank)
    for color, group in itertools.groupby(base.flat):
        count = sum(1 for _ in group)
        bank.extend(struct.pack(">HH", count, color))
    maximum = max(b-a for a,b in zip(starts, starts[1:]))
    header = (f"#pragma once\n#define GRID_BYTES {len(bank)}u\n#define GRID_HASH {fnv(bank)}u\n"
              f"#define GRID_COMPACT_PATCHES {int(bool(guests))}u\n"
              f"#define GRID_GUEST_ROW {int(layout == 'row')}u\n"
              f"#define GRID_SLOT_COUNT {len(ids)}u\n"
              f"#define GRID_BACKGROUND_AT {background_at}u\n"
              f"#define GRID_ART_BYTES {art_bytes}u\n#define GRID_MAX_SPRITES {maximum}u\n"
              "static const uint16_t grid_first[] = {" + ",".join(map(str,starts)) + "};\n"
              "static const uint8_t grid_identity[] = {" + ",".join(map(str,ids)) + "};\n").encode()
    if guests:
        header += b'#ifndef FZX_GRID_GUEST_BINDING\n#error "Guest grid bank requires the guest scenes binding"\n#endif\n'
    output.mkdir(parents=True, exist_ok=True)
    outputs = {"MACHGRID.PAK": bank, "machine_grid.h": header}
    lines = ["# fzx generation receipt v1", f"generator {digest(Path(__file__).read_bytes())} engine_machine_grid.py"]
    if guests:
        helper = Path(__file__).with_name("engine_guest_pages.py")
        lines.append(f"generator {digest(helper.read_bytes())} {helper.name}")
    lines.extend(f"input {digest(data)} {name}" for name,data in inputs.items())
    for name, data in outputs.items():
        (output / name).write_bytes(data)
        lines.append(f"output {digest(data)} {name}")
    (output / "machine_grid.receipt").write_bytes(("\n".join(lines)+"\n").encode())
    commands = max(end-start+1+int(i >= 30) for i, (start, end) in enumerate(zip(starts, starts[1:])))
    print(f"{len(ids)} boards, {len(bank)} cartridge bytes, {art_bytes + 143360} VRAM bytes, {commands} commands")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--guests", type=Path, help="private hybrid-guests art directory")
    parser.add_argument("--layout", choices=("row", "column"), default="row")
    parser.add_argument("--reference-dir", type=Path, help="write native guest picture references")
    args = parser.parse_args()
    bake(args.capture, args.output, args.guests, args.layout, args.reference_dir)
