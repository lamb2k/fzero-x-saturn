"""Bake original NBG3 HUD additions. Run from the branch root with Pillow installed."""
from polish_pixel_art import Path, ImageDraw, canvas, lettering, paste, pack, unpack, palette, receipt

OUT = Path("generated/hud")


def fill(step, low):
    im = canvas(8,8,2)
    d = ImageDraw.Draw(im)
    colors = (13,12,11,12,12,13) if low else (4,14,15,14,14,4)
    for y,color in enumerate(colors,1):
        if step:
            d.line((0,y,step-1,y),fill=color)
    return im


def banner(word, finish):
    im = canvas(96,16)
    d = ImageDraw.Draw(im)
    accent = 10 if finish else 15
    d.polygon([(0,15),(5,0),(95,0),(90,15)],fill=1)
    d.line((6,0,95,0),fill=accent)
    d.line((0,15,90,15),fill=4)
    for x in (5,10,77,82):
        d.line((x,12,x+4,3),fill=4,width=2)
    text = lettering(word,60,10,9 if finish else 8,True)
    paste(im,text,(96-text.width)//2,3)
    return im


def main():
    OUT.mkdir(parents=True,exist_ok=True)
    atlas, sprites = {}, {}
    def emit(file,items):
        data = bytearray()
        rows = {}
        for name,im in items:
            w,h = im.size
            assert w%8==h%8==0
            rows[name] = dict(first_cell=len(data)//32,width=w,height=h)
            for y in range(0,h,8):
                for x in range(0,w,8):
                    data.extend(pack(im.crop((x,y,x+8,y+8))))
        path = OUT/(file+".bin")
        path.write_bytes(data)
        # Decode the delivered tile order to produce and validate the review images.
        raw = path.read_bytes()
        for name,im in items:
            copy = canvas(*im.size)
            offset = rows[name]["first_cell"]*32
            for y in range(0,im.height,8):
                for x in range(0,im.width,8):
                    copy.paste(unpack(raw[offset:offset+32],8,8),(x,y))
                    offset += 32
            assert copy.tobytes()==im.tobytes()
            sprites[name] = copy
        atlas[file] = rows

    outline = canvas(96,24)
    d = ImageDraw.Draw(outline)
    d.rectangle((0,6,95,7),fill=5)
    d.rectangle((0,16,95,17),fill=4)
    for x in range(0,96,8):
        d.point((x,18),fill=6)
    emit("hud_energy_bar",[(f"{kind}{n}",fill(n,kind=="low"))
         for kind in ("normal","low") for n in range(9)]+[("outline",outline)])
    ranks = []
    for n in range(1,31):
        im = canvas(24,16)
        txt = lettering(str(n),22,13,9,True)
        paste(im,txt,23-txt.width,1)
        ranks.append((str(n),im))
    for word in ("ST","ND","RD","TH","/30"):
        im = canvas(24 if word=="/30" else 16,8)
        paste(im,lettering(word,im.width,7,7),0,0)
        ranks.append((word,im))
    emit("hud_rank",ranks)
    lap = canvas(24,8,2)
    paste(lap,lettering("LAP",20,7,15),2,0)
    emit("hud_lapsplit",[("LAP",lap)])
    emit("hud_banner",[(word,banner(word,word=="GOAL")) for word in ("FINAL LAP","GOAL")])
    (OUT/"hud_palette.bin").write_bytes(palette())
    count = sum((OUT/(key+".bin")).stat().st_size//32 for key in atlas)
    assert count<300
    sheet=canvas(352,208,1)
    for name,x in [("RANK",8),("ENERGY",92),("SPLIT",208),("BANNERS",247)]:
        paste(sheet,lettering(name,82,7,6),x,4)
    def meter(x,y,amount,low):
        paste(sheet,sprites["outline"],x,y)
        for col in range(12):
            paste(sheet,sprites[("low" if low else "normal")+str(max(0,min(8,amount-8*col)))],x+8*col,y+8)
    for i,(rank,suffix,energy) in enumerate(((1,"ST",96),(2,"ND",63),(3,"RD",19),(30,"TH",0))):
        y=22+32*i
        for key,x,dy in [(str(rank),8,2),(suffix,34,2),("/30",53,10),("LAP",213,7)]:
            paste(sheet,sprites[key],x,y+dy)
        meter(92,y-2,energy,energy<24)
        if i<2: paste(sheet,sprites[("FINAL LAP","GOAL")[i]],247,y+1)
    paste(sheet,lettering("FILL STEPS",78,7,6),8,173)
    for i in range(9):
        for low in (0,1):
            paste(sheet,sprites[("low" if low else "normal")+str(i)],92+12*i,171+low*12)
    sheet.save(OUT/"HOST-preview.png",bits=4)
    receipt(OUT,dict(cells=count,texture_bytes=count*32,palette_bytes=32,
                     format="row-major 8x8 tiles; 4bpp upper nibble first; offsets relative to each bank",banks=atlas))


if __name__=="__main__":
    main()
