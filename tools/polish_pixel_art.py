"""Indexed pixel lettering and Saturn CLUT4 utilities shared by the beta art bakers."""
import hashlib
import json
import struct
from pathlib import Path
from PIL import Image, ImageDraw

RGB = ["000000","0b1420","152333","20374b","325467","517383","809fa6","bbd5cf",
       "f3f6db","ffe4a0","ffbb50","f27d3c","ce4243","802e47","239992","75e3c1"]
PAL = bytes.fromhex("".join(RGB))
# Original five-column forms, top bit-row first (bit 0).
FORMS = dict(zip("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/()-?",
    ("7e0909097e 7f49494936 3e41414122 7f4141221c 7f49494941 7f09090901 "
     "3e4149497a 7f0808087f 41417f4141 204040403f 7f08142241 7f40404040 "
     "7f020c027f 7f0204087f 3e4141413e 7f09090906 3e4151215e 7f09192946 "
     "2649494932 01017f0101 3f4040403f 1f2040201f 7f2018207f 6314081463 "
     "0304780403 6151494543 3e4551493e 00427f4000 6251494946 2241494936 "
     "1814127f10 2745454539 3e49494932 0101710d03 3649494936 264949493e "
     "60180c0601 001c224100 0041221c00 0808080808 0201510906").split()))


def canvas(w, h, color=0):
    im = Image.new("P", (w, h), color)
    im.putpalette(PAL)
    return im


def paste(dst, src, x, y):
    mask = Image.frombytes("L", src.size, bytes(255 if p else 0 for p in src.tobytes()))
    dst.paste(src, (x, y), mask)


def lettering(word, width, height, ink=8, italic=False):
    raw = canvas(sum(4 if c==" " else 6 for c in word)-1, 7)
    d = ImageDraw.Draw(raw)
    x = 0
    for ch in word:
        if ch != " ":
            for col, bits in enumerate(bytes.fromhex(FORMS[ch])):
                for y in range(7):
                    if bits & (1 << y):
                        d.point((x+col,y), fill=ink)
        x += 4 if ch==" " else 6
    margin = 2 if italic else 0
    scaled = raw.resize((min(width-margin, round(raw.width*height/7)),height), Image.Resampling.NEAREST)
    im = canvas(scaled.width+margin, height)
    for y in range(height):
        im.paste(scaled.crop((0,y,scaled.width,y+1)), (margin*(height-1-y)//max(height-1,1),y))
    return im


def palette(colors=RGB):
    words = [0]
    for code in colors[1:]:
        r,g,b = bytes.fromhex(code)
        words.append(0x8000 | (r>>3) | ((g>>3)<<5) | ((b>>3)<<10))
    return struct.pack(">16H", *words)


def pack(im):
    pix = im.tobytes()
    return bytes(a*16+b for a,b in zip(pix[::2],pix[1::2]))


def unpack(raw,w,h):
    im = canvas(w,h)
    im.frombytes(bytes(n for b in raw for n in (b>>4,b&15)))
    return im


def receipt(out, metadata):
    metadata["sha256"] = {p.name:hashlib.sha256(p.read_bytes()).hexdigest()
                          for p in sorted(out.iterdir()) if p.suffix in (".bin",".png",".pal")}
    (out/"art.receipt").write_text(json.dumps(metadata,indent=2)+"\n",encoding="utf8")
