"""Bake Saturn nameplates and track silhouettes from the original course menu."""
import argparse
import hashlib
import json
import math
import re
from pathlib import Path
import struct


COURSES = ("MUTE CITY", "SILENCE", "SAND OCEAN", "DEVIL'S FOREST", "BIG BLUE", "PORT TOWN")

def preview_masks(folder, course_ids=range(6)):
    pack = (folder / "CPREVIEW.PAK").read_bytes()
    receipt = (folder / "course_preview.receipt").read_text().splitlines()
    if "output " + hashlib.sha256(pack).hexdigest() + " CPREVIEW.PAK" not in receipt:
        raise ValueError("Course preview pack and receipt disagree")
    magic, version, size, count, _, _, poses, desc, xyz, faces, cameras, *_ = struct.unpack_from(">8s14I", pack)
    if (magic, version, size, count, poses) != (b"FZXCPV01", 1, len(pack), 24, 360):
        raise ValueError("Unexpected course preview pack")
    # One still of the source's pitch-20 orbit. Fit each projected course into
    # a 128x64 panel, preserving aspect and the inclines in the original mesh.
    view = [v / 65536 for v in struct.unpack_from(">18i", pack, cameras + 35 * 72)]
    masks = []
    for course in course_ids:
        first, count, face, num_faces = struct.unpack_from(">4I", pack, desc + course * 16)
        points = []
        for vertex in range(first, first + count):
            pos = struct.unpack_from(">3h", pack, xyz + 6 * vertex)
            p = [view[12+k] + sum(pos[j] * .25 * view[4*j+k] for j in range(3)) for k in range(3)]
            points.append((p[0]*view[16]*160/-p[2], -p[1]*view[17]*120/-p[2]))
        left, top = map(min, zip(*points))
        right, bottom = map(max, zip(*points))
        scale = min(122 / (right-left), 58 / (bottom-top))
        points = [(64 + (x-(left+right)*.5)*scale, 32 + (y-(top+bottom)*.5)*scale) for x,y in points]
        pixels = [bytearray(128) for _ in range(64)]
        for index in range(face, face + num_faces):
            ids = struct.unpack_from(">4H", pack, faces + 8 * index)
            for tri in ((0,1,2),(0,2,3)):
                corners = [points[ids[i]] for i in tri]
                for y in range(math.ceil(min(p[1] for p in corners)-.5), math.ceil(max(p[1] for p in corners)-.5)):
                    crossings = []
                    for a,b in zip(corners, corners[1:]+corners[:1]):
                        if min(a[1],b[1]) <= y+.5 < max(a[1],b[1]):
                            crossings.append(a[0]+(y+.5-a[1])*(b[0]-a[0])/(b[1]-a[1]))
                    if len(crossings) == 2:
                        lo,hi = sorted(math.ceil(x-.5) for x in crossings)
                        pixels[y][lo:hi] = b"\1" * (hi-lo)
        mask = bytearray()
        for ty in range(0,64,8):
            for tx in range(0,128,8):
                for row in pixels[ty:ty+8]:
                    mask.append(sum(row[tx+b] << (7-b) for b in range(8)))
        masks.append(mask)
    return masks


def symbol_name(ch):
    return {"'": "Prime", ".": "Period", "-": "Dash", ":": "Colon", ",": "Comma"}.get(ch) or ("Num" + ch if ch.isdigit() else ch)


# The loading card's text (mode, machine, LOADING) is composed at run time from these glyphs.
GLYPHS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789'.-"
GLYPH_STRINGS = ("ABCDEFGHIJKLMNOPQR", "STUVWXYZ01234567", "89'.-")


def glyph_pack(source, palette):
    """FZXFONT: u16 count, u16 space advance, then per glyph u8 char, u8 width, u8 advance, u8 0 and 16 rows of ceil(w/2)
    bytes of 4-bit palette indices (the card palette; 0 is transparent)."""
    atlas = (source / "COURSEUI.PAK").read_bytes()
    manifest = json.loads((source / "course_menu.json").read_text())
    table = manifest["fonts"]["3"]
    blob = bytearray(struct.pack(">HH", len(GLYPHS), table["space"]))
    for ch in GLYPHS:
        idx = table["symbols"].index("aFont3" + symbol_name(ch) + "Tex")
        glyph = manifest["images"][table["images"][idx]]
        w, h = glyph["width"], glyph["height"]
        if not glyph["clut"] or h != 16:
            raise ValueError("Font glyph layout changed")
        blob += struct.pack(">4B", ord(ch), w, table["advance"][idx], 0)
        for row in range(h):
            pix = []
            for col in range(w):
                at = row*w + col
                b = atlas[glyph["offset"] + at//2]
                color = glyph["palette"][(b & 15) if at%2 else b >> 4]
                pix.append(palette.index(color) if color else 0)
            if w % 2:
                pix.append(0)
            blob += bytes(pix[i]*16 + pix[i+1] for i in range(0, len(pix), 2))
    return blob


def labels(source, names):
    atlas = (source / "COURSEUI.PAK").read_bytes()
    manifest = json.loads((source / "course_menu.json").read_text())
    table = manifest["fonts"]["3"]
    patterns = bytearray()
    layouts = []
    palette = [0]
    for name in names:
        # Course-menu Font 3 is a 16-line proportional font. Draw each source
        # glyph into the line, then store the line as Saturn 8x8 4bpp cells.
        pixels = [bytearray(320) for _ in range(16)]
        x = extent = 0
        for ch in name:
            if ch == " ":
                x += table["space"]
                continue
            symbol = symbol_name(ch)
            idx = table["symbols"].index("aFont3" + symbol + "Tex")
            glyph = manifest["images"][table["images"][idx]]
            w, h = glyph["width"], glyph["height"]
            if not glyph["clut"] or h != 16 or x+w > 320:
                raise ValueError("Course glyph layout changed")
            for row in range(h):
                for col in range(w):
                    at = row*w + col
                    b = atlas[glyph["offset"] + at//2]
                    color = glyph["palette"][(b & 15) if at%2 else b >> 4]
                    if color:
                        if color not in palette:
                            palette.append(color)
                        pixels[row][x+col] = palette.index(color)
            extent = max(extent, x+w)
            x += table["advance"][idx]
        cols = (extent+7)//8
        layouts.append((len(patterns)//2, cols))
        for tile_y in range(2):
            for tile_x in range(cols):
                for row in pixels[8*tile_y:8*tile_y+8]:
                    for col in range(tile_x*8, tile_x*8+8, 2):
                        patterns.append(row[col]*16 + row[col+1])
    if len(palette) > 16 or max(c for _,c in layouts) > 40:
        raise ValueError("Course label exceeds its NBG3 lease")
    return palette, layouts, patterns


def bake(source, dest):
    palette, layouts, patterns = labels(source, COURSES)
    masks = preview_masks(source.parent / "course_menu_preview")
    dest.parent.mkdir(parents=True, exist_ok=True)
    words = [int.from_bytes(patterns[i:i+2],"big") for i in range(0,len(patterns),2)]
    with dest.open("w", newline="\n") as out:
        out.write("/* Generated from the original course menu atlas. */\n")
        out.write("static const uint16_t card_colors[16] = {"+",".join(map(str,palette))+"};\n")
        out.write("static const struct { uint16_t at, cols; } cards[] = {")
        out.write(",".join("{%d,%d}" % layout for layout in layouts)+"};\n")
        out.write("static const uint16_t card_cells[] = {\n")
        for i in range(0,len(words),16):
            out.write(",".join(map(str,words[i:i+16]))+",\n")
        out.write("};\n")
        out.write("static const uint8_t card_tracks[6][1024] = {\n")
        for mask in masks:
            out.write("{\n")
            for i in range(0,len(mask),32):
                out.write(",".join(map(str,mask[i:i+32]))+",\n")
            out.write("},\n")
        out.write("};\n")


def bake_catalog(source, dest, upstream):
    """One independently loadable card per stock course; the racing catalog owns availability."""
    from import_source_art import output_location, verify_source
    from road_pack import fnv

    output_location(dest)
    verify_source(upstream / "decomp")
    def digest(path):
        return hashlib.sha256(path.read_bytes()).hexdigest()

    menu_receipt = (source / "course_menu.receipt").read_text().splitlines()
    inputs = [source / "COURSEUI.PAK", source / "course_menu.json"]
    for path in inputs:
        if f"output {digest(path)} {path.name}" not in menu_receipt:
            raise ValueError(f"Course menu receipt disagrees with {path.name}")
    inputs += [source.parent / "course_menu_preview/CPREVIEW.PAK",
               upstream / "port/gdx_discord.cpp",
               upstream / "decomp/src/overlays/course_select/course_model.c"]
    table = (upstream / "port/gdx_discord.cpp").read_text().split("kCourseNames[kCourseMax] = {", 1)[1].split("};", 1)[0]
    names = [name.upper() for name in re.findall(r'"([^"]+)"', table)[:24]]
    if len(names) != 24 or tuple(names[:6]) != COURSES:
        raise ValueError("Stock course order changed")
    model = (upstream / "decomp/src/overlays/course_select/course_model.c").read_text()
    colors = re.findall(r"case [0-3]:\s*gDPSetPrimColor\(gfx\+\+, 0, 0, (\d+), (\d+), (\d+), 255\)", model)
    if len(colors) != 4:
        raise ValueError("Expected four stock cup preview colors")
    masks = preview_masks(source.parent / "course_menu_preview", range(24))
    palette, layouts, patterns = labels(source, names + list(GLYPH_STRINGS))
    layouts = layouts[:len(names)]
    dest.mkdir(parents=True, exist_ok=True)
    blob = bytearray()
    rows = []
    for course, ((word, cols), mask) in enumerate(zip(layouts, masks)):
        rgb = [int(v) >> 3 for v in colors[course // 6]]
        tint = 0x8000 | rgb[0] | rgb[1] << 5 | rgb[2] << 10
        cells = patterns[word*2:word*2+64*cols]
        card = struct.pack(">HH16H", cols, tint, *(palette + [0]*(16-len(palette)))) + mask + cells
        rows.append(dict(course=course, name=names[course], offset=len(blob), size=len(card), fnv=fnv(card)))
        blob.extend(card)
    font_at = len(blob)
    blob.extend(glyph_pack(source, palette))
    (dest / "CARDS.PAK").write_bytes(blob)
    (dest / "cards.json").write_text(json.dumps(rows, indent=2) + "\n")
    hdr = ["/* Generated offsets in CARDS.PAK, indexed by stock course ID. */",
           f"#define FZX_CARDS_BYTES {len(blob)}u", f"#define FZX_CARDS_FONT_AT {font_at}u", f"#define FZX_CARDS_HASH {fnv(blob)}u",
           "static const struct { unsigned int at, size, hash; } fzx_cards[] = {"]
    hdr += ["    {%du,%du,%du}," % (r["offset"],r["size"],r["fnv"]) for r in rows]
    hdr += ["};", "static const char *const card_names[] = {"]
    hdr += ["    " + json.dumps(name) + "," for name in names]
    (dest / "cards.h").write_text("\n".join(hdr + ["};", ""]), newline="\n")
    receipt = ["# fzx generation receipt v1; regenerate, never edit",
               f"generator {digest(Path(__file__))} engine_load_cards.py"]
    receipt += [f"input {digest(path)} {path.name}" for path in inputs]
    receipt += [f"output {digest(dest / name)} {name}" for name in ("CARDS.PAK","cards.h","cards.json")]
    (dest / "cards.receipt").write_text("\n".join(receipt)+"\n", newline="\n")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("source", type=Path)
    p.add_argument("header", type=Path)
    p.add_argument("--catalog-upstream", type=Path, help="bake all stock cards to the output directory using this pinned G-Diffuser tree")
    args = p.parse_args()
    if args.catalog_upstream:
        bake_catalog(args.source, args.header, args.catalog_upstream)
    else:
        bake(args.source, args.header)
