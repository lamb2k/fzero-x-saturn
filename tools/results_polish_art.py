"""Bake original results overlays. Run with Python and Pillow from the worktree root."""
import hashlib
import json
import struct
from pathlib import Path

from PIL import Image, ImageDraw

OUT = Path("generated/results")
# Pixel coordinates exported for the scene and used for the HOST composition.
GP = dict(row_y=list(range(40, 200, 16)), row_height=16, text_dy=8,
          bar_x=16, medal_x=16, rank_x=40, name_x=80, points_x=264,
          pts_header_xy=[264, 32], pts_header_height=16, footer_y=200)
RESULT = dict(row_y=[112, 128, 144], label_x=40, value_x=208)
# Slot zero is transparent. Other slots are opaque on Saturn.
RGB = ("000000", "080f19", "101c2a", "17293a", "233c51", "37566a", "638492", "9ab9bc",
       "d8e9df", "fff3c4", "ffcc63", "eb8f46", "b94738", "69333c", "329493", "73d3bb")
PALETTE = bytes.fromhex("".join(RGB))
WORDS = [0] + [0x8000 | (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10)
               for r, g, b in zip(PALETTE[3::3], PALETTE[4::3], PALETTE[5::3])]
# Hand-lettered five-column alphabet. Seven bits per column, top first.
GLYPHS = dict(zip("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-/: ",
    ("7e0909097e 7f49494936 3e41414122 7f4141221c 7f49494941 7f09090901 "
     "3e4149497a 7f0808087f 41417f4141 204040403f 7f08142241 7f40404040 "
     "7f020c027f 7f0204087f 3e4141413e 7f09090906 3e4151215e 7f09192946 "
     "2649494932 01017f0101 3f4040403f 1f2040201f 7f2018207f 6314081463 "
     "0304780403 6151494543 3e4551493e 00427f4000 6251494946 2241494936 "
     "1814127f10 2745454539 3e49494932 0101710d03 3649494936 264949493e "
     "0000606000 0808080808 60180c0601 0000363600 0000000000").split()))


def canvas(w, h, ink=0):
    im = Image.new("P", (w, h), ink)
    im.putpalette(PALETTE)
    return im


def letter(im, xy, word, color=8, scale=1):
    x, y = xy
    d = ImageDraw.Draw(im)
    for ch in word:
        for col, bits in enumerate(bytes.fromhex(GLYPHS[ch])):
            for row in range(7):
                if bits & (1 << row):
                    xx, yy = x + col * scale, y + row * scale
                    d.rectangle((xx, yy, xx + scale - 1, yy + scale - 1), fill=color)
        x += (4 if ch == " " else 6) * scale


def label(word, w, h, treatment="plain"):
    im = canvas(w, h)
    d = ImageDraw.Draw(im)
    if treatment == "banner":
        d.polygon([(0,7),(7,0),(w-1,0),(w-1,h-8),(w-9,h-1),(0,h-1)], fill=13)
        d.line((7,1,w-3,1), fill=11)
        for x in (5,10,15):
            d.line((x,25,x+5,18), fill=12, width=2)
    if treatment == "action":
        d.line((0,2,0,h-3), fill=14)
        d.line((1,h-3,5,h-3), fill=14)
    width = sum(4 if ch == " " else 6 for ch in word)-1
    scale = 2 if h >= 20 and 2*width+8 <= w else 1
    x = (w-scale*width)//2 if treatment=="banner" else (9 if treatment=="action" else 2)
    letter(im,(x,(h-7*scale)//2),word,9 if treatment=="banner" else 8,scale)
    if word == "PTS":
        im = canvas(w, h)
        letter(im, (2, 0), word)
    if treatment == "plain" and h >= 16 and w >= 128:
        # Condensed, taller display lettering for the narrow title cells.
        glyphs = canvas(width, 7)
        letter(glyphs, (0, 0), word)
        display = glyphs.resize((min(w-4, width*2), 14), Image.Resampling.NEAREST)
        im = canvas(w, h)
        im.paste(display, (2, (h-14)//2))
    return im


def strip(ending):
    im = canvas(8,224,1)
    d = ImageDraw.Draw(im)
    d.rectangle((0,0,7,31),fill=4)
    d.line((0,1,7,1),fill=6)
    d.line((0,30,7,30),fill=14)
    if not ending:
        for row,y in enumerate(GP["row_y"]):
            d.rectangle((0,y,7,y+GP["row_height"]-2),fill=2+row%2)
    else:
        for y in (84,116,148,180):
            d.line((0,y,7,y),fill=2)
    d.rectangle((0,GP["footer_y"],7,223),fill=2)
    d.line((0,GP["footer_y"],7,GP["footer_y"]),fill=5)
    return im


def bar(high):
    im=canvas(288,GP["row_height"],4 if high else 3)
    d=ImageDraw.Draw(im)
    if high:
        d.rectangle((0,0,2,im.height-1),fill=10)
        d.line((3,0,287,0),fill=6)
        for x in (274,280):
            d.line((x,im.height-2,x+6,2),fill=5)
    return im


def badge(i):
    im=canvas(16,16)
    d=ImageDraw.Draw(im)
    if i==0:
        d.polygon([(2,2),(6,2),(13,8),(5,14),(2,14),(8,8)],fill=10)
    elif i==4:
        for a,b in [((3,3),(12,12)),((12,3),(3,12))]:
            d.line((a,b),fill=11,width=3)
    else:
        d.polygon([(3,8),(8,8),(6,15),(4,12),(1,14)],fill=4)
        d.polygon([(7,8),(12,8),(14,14),(11,12),(10,15)],fill=5)
        d.polygon([(4,1),(10,1),(13,4),(13,8),(10,11),(5,11),(2,8),(2,4)],fill=[10,7,11][i-1])
        for x in range(i):
            d.line((8-i+2*x,4,8-i+2*x,8),fill=2)
    return im


def arrow(up):
    im=canvas(16,12)
    ImageDraw.Draw(im).polygon([(2,8),(8,2),(14,8),(10,8),(8,6),(6,8)],fill=15)
    return im if up else im.transpose(Image.Transpose.FLIP_TOP_BOTTOM)


def plate(n):
    im=canvas(96,40)
    d=ImageDraw.Draw(im)
    d.polygon([(0,8),(8,0),(95,0),(95,39),(0,39)],fill=3)
    color=(10,7,11)[n-1]
    d.line((8,1,95,1),fill=color,width=2)
    for x in range(n):
        d.line((9+4*x,10,9+4*x,32),fill=color,width=2)
    return im


def packed(im):
    pixels=im.tobytes()
    return bytes((a<<4)|b for a,b in zip(pixels[::2],pixels[1::2]))


def overlay(dst, im, xy):
    dst.paste(im,xy,Image.frombytes("L",im.size,bytes(255 if x else 0 for x in im.tobytes())))


def main():
    OUT.mkdir(parents=True,exist_ok=True)
    assets={}
    files={}
    def bank(name, cells, full=False):
        data=bytearray()
        entries=[]
        for key,im in cells:
            assets[key]=im
            raw=(b"".join(struct.pack(">H",WORDS[i]) for i in im.tobytes()) if full else packed(im))
            entries.append(dict(name=key,offset=len(data),width=im.width,height=im.height,bytes=len(raw)))
            data.extend(raw)
        filename=name+".bin"
        (OUT/filename).write_bytes(data)
        files[filename]=dict(format="RGB1555-BE" if full else "CLUT4-high-nibble-first",cells=entries,
                             sha256=hashlib.sha256(data).hexdigest())
    for group,end in [("gp",False),("end",True)]:
        s=strip(end)
        bank(group+"_frame",[(group,s.resize((320,224),Image.Resampling.NEAREST))],True)
        bank(group+"_strip",[(group+"_strip",s)])
    bank("gp_rows_hi",[("player",bar(True)),("alternate",bar(False))])
    bank("gp_heads",[(t,label(t,w,h)) for t,w,h in [
        ("RACE RESULTS",128,16),("CUP STANDINGS",128,16),("FINAL STANDINGS",128,16),
        ("PTS",32,GP["pts_header_height"]),("RET",24,12),("EST",24,12)]])
    bank("gp_badges",list(zip(("marker","gold","silver","bronze","retired"),map(badge,range(5)))))
    bank("out_banner",[(t,label(t,160,32,"banner")) for t in ("RETIRED","QUIT","CUP OVER")])
    bank("out_prompt",[(t,label(t,144,14,"action")) for t in ("STANDINGS","NEXT COURSE","ENDING","RETRY","TITLE","PAGE")]+
         [("up",arrow(True)),("down",arrow(False))])
    bank("mode_heads",[(t,label(t,128,24)) for t in ("PRACTICE RESULTS","DEATH RACE RESULTS","TIME ATTACK RESULTS")]+
         [("RECORD",label("RECORD",96,16))])
    bank("death_stats",[(t,label(t,96,16)) for t in ("KOS","SURVIVED")])
    bank("end_podium",[(f"plate{i}",plate(i)) for i in range(1,4)]+
         [("FINAL CLASSIFICATION",label("FINAL CLASSIFICATION",192,24))])
    (OUT/"results.clut").write_bytes(struct.pack(">16H",*WORDS))
    # Separate strip CLUTs allow cup accents without recolouring text or medals.
    accents = [(5, 7, 15), (13, 11, 10), (4, 6, 7), (3, 14, 15)]
    cup_tables = bytearray()
    for slots in accents:
        table = WORDS.copy()
        for dest, source in zip((4, 6, 14), slots):
            table[dest] = WORDS[source]
        cup_tables.extend(struct.pack(">16H", *table))
    (OUT/"cup_strips.clut").write_bytes(cup_tables)
    upload_bytes = 32 + len(cup_tables) + sum(
        sum(cell["bytes"] for cell in file["cells"]) for file in files.values()
        if file["format"].startswith("CLUT4"))
    assert upload_bytes <= 40*1024
    # Upload only assets visible on the current page; the two RGB files are authoring masters.
    peak_groups=["gp_strip","gp_rows_hi","gp_heads","gp_badges","out_prompt"]
    gp_bytes=sum((OUT/(f+".bin")).stat().st_size for f in peak_groups)+32
    manifest=dict(palette="results.clut (BE RGB1555, index 0 transparent)",files=files,geometry=dict(gp=GP,result=RESULT),
                  resident_art_bytes=upload_bytes, gp_all_prompts_bytes=gp_bytes,header_band_palette_indices=[4,6,14])
    (OUT/"results.json").write_text(json.dumps(manifest,indent=2)+"\n")
    examples=[("RACE RESULTS","gp"),("CUP STANDINGS","gp"),("FINAL CLASSIFICATION","end"),
              ("TIME ATTACK RESULTS","end"),("PRACTICE RESULTS","end"),("DEATH RACE RESULTS","end")]
    sheet=canvas(984,524,5)
    for i,(title,base) in enumerate(examples):
        page=assets[base].copy()
        if i<3:
            pixels = bytearray(page.tobytes())
            trans = dict(zip((4,6,14),accents[i]))
            pixels[:320*32] = bytes(trans.get(v,v) for v in pixels[:320*32])
            page.frombytes(bytes(pixels))
        overlay(page,assets[title],(16,5))
        if i<2:
            overlay(page,assets["PTS"],GP["pts_header_xy"])
            for row,y in enumerate(GP["row_y"]):
                if row==2: overlay(page,assets["player"],(GP["bar_x"],y))
                if row<3: overlay(page,assets[("gold","silver","bronze")[row]],(GP["medal_x"],y))
                letter(page,(GP["rank_x"],y+GP["text_dy"]),f"{row+1:02}")
                letter(page,(GP["name_x"],y+GP["text_dy"]),f"MACHINE {row+1:02}")
                letter(page,(GP["points_x"],y+GP["text_dy"]),str(90-7*row))
        elif i==2:
            for rank,x,y in [(2,12,105),(1,112,82),(3,212,120)]:
                overlay(page,assets[f"plate{rank}"],(x,y))
                overlay(page,assets[("gold","silver","bronze")[rank-1]],(x+17,y+GP["row_height"]-2))
                letter(page,(((x+38)//8)*8,((y+17)//8)*8),f"{rank:02}")
        else:
            if i < 5:
                overlay(page,assets[("RETIRED","QUIT")[i-3]],(80,52))
            for j,(key,value) in enumerate(([("RECORD","03"),("TIME","01:35.42")],
                 [("TIME","02:47.10"),("MAX SPEED","1080")],[("KOS","08"),("SURVIVED","00:58.32")])[i-3]):
                y=RESULT["row_y"][j]
                if key in assets:overlay(page,assets[key],(RESULT["label_x"],y))
                else:letter(page,(RESULT["label_x"],y),key)
                letter(page,(RESULT["value_x"],y),value)
        overlay(page,assets[("STANDINGS","NEXT COURSE","ENDING","RETRY","TITLE","RETRY")[i]],(16,205))
        if i<2:overlay(page,assets["down"],(285,207))
        sheet.paste(page,(6+(i%3)*326,6+(i//3)*232))
    sheet.paste(1, (6, 469, 978, 518))
    overlay(sheet, assets["CUP OVER"], (14,477))
    overlay(sheet, assets["FINAL STANDINGS"], (196,484))
    for n, key in enumerate(("marker","gold","silver","bronze","retired","up","down")):
        overlay(sheet, assets[key], (350+n*28,484))
    for n,key in enumerate(("PTS","RET","EST")):
        overlay(sheet,assets[key],(580+n*48,486))
    sheet.save(OUT/"HOST-preview.png",bits=4,optimize=True)


if __name__=="__main__":
    main()
