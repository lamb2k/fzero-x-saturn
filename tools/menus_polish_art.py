"""Bake original menu chrome and compose local FINMENU labels. See --help."""
import argparse
from PIL import Image
from polish_pixel_art import (Path, ImageDraw, RGB, canvas, lettering, paste, pack, unpack,
                              palette, receipt, hashlib, json)

OUT = Path("generated/menus")
ACTIVE = list(RGB)
ACTIVE[4:9] = ["735032","bb7140","eda553","ffda82","fff5c4"]
MUTED = ["000000"]+["%02x%02x%02x"%(n,n+3,n+7) for n in range(24,174,10)]


def existing(folder):
    meta=json.loads((folder/"finish_menu_ui.json").read_text())
    data=(folder/"FINMENU.PAK").read_bytes()
    digest=hashlib.sha256(data).hexdigest()
    if not any(line.split()==["output",digest,"FINMENU.PAK"] for line in
               (folder/"finish_menu_ui.receipt").read_text().splitlines()):
        raise ValueError("FINMENU.PAK does not match the supplied local receipt")
    rows={i["symbol"]:i for i in meta["images"]}
    labels={}
    colors=[bytes.fromhex(code) for code in RGB]
    for name in ("Continue","Retry","Quit","Yes","No"):
        r=rows["aMenu"+name+"Tex"]
        assert r["bpp"]==8
        mapping=[]
        for p in r["palette"]:
            rgb=[((p>>s)&31)*255//31 for s in (0,5,10)]
            mapping.append(min(range(1,16),key=lambda i:sum((a-b)**2 for a,b in zip(rgb,colors[i]))) if p else 0)
        im=canvas(r["width"],r["height"])
        im.frombytes(bytes(mapping[p] for p in data[r["offset"]:r["offset"]+r["bytes"]]))
        labels[name.upper()]=im
    return labels,digest


def panel(w,h,solid=False):
    im=canvas(w,h)
    d=ImageDraw.Draw(im)
    corners=[(0,8),(8,0),(w-1,0),(w-1,h-9),(w-9,h-1),(0,h-1)]
    d.polygon(corners,fill=2 if solid else None,outline=5)
    d.line([(2,9),(9,2),(w-3,2)],fill=7)
    d.line([(2,h-3),(w-10,h-3),(w-3,h-10)],fill=4)
    d.line((10,2,26,2),fill=15,width=2)
    return im


def state(w,text,on):
    im=canvas(w,16)
    if on:
        d=ImageDraw.Draw(im)
        d.polygon([(0,3),(3,0),(w-1,0),(w-1,12),(w-5,15),(0,15)],fill=3)
        d.line((0,3,0,14),fill=10,width=2)
    paste(im,text,(w-text.width)//2,(16-text.height)//2)
    return im


def pointer(w,h,left):
    im=canvas(w,h)
    p=[(1,2),(w-2,h//2),(1,h-3),(2,h//2)]
    if left:p=[(w-1-x,y) for x,y in p]
    ImageDraw.Draw(im).polygon(p,fill=10)
    return im


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--finish-dir",type=Path,default=Path("generated/finish_menu_ui"))
    labels,digest=existing(ap.parse_args().finish_dir)
    OUT.mkdir(parents=True,exist_ok=True)
    banks,sprites={},{}
    def emit(name,items):
        raw=bytearray()
        rows={}
        for key,im in items:
            assert im.width%8==0 and len(raw)%8==0
            rows[key]=dict(offset=len(raw),width=im.width,height=im.height)
            raw.extend(pack(im))
        path=OUT/(name+".bin")
        path.write_bytes(raw)
        buf=path.read_bytes()
        for key,im in items:
            off=rows[key]["offset"]
            decoded=unpack(buf[off:off+im.width*im.height//2],*im.size)
            assert decoded.tobytes()==im.tobytes()
            sprites[key]=decoded
        banks[name]=rows

    emit("pause_panel",[("panel",panel(128,112))])
    title=canvas(64,16)
    for x,y,c in [(3,3,2),(2,1,9)]:paste(title,lettering("PAUSE",59,12,c,True),x,y)
    emit("pause_title",[("PAUSE",title)])
    retry=canvas(94,16)
    paste(retry,labels["RETRY"],0,0)
    paste(retry,lettering("(NO SPARES)",54,7,7),40,5)
    labels["RETRY (NO SPARES)"]=retry
    def states(name, words, width):
        items=[]
        for on in (False,True):
            for word in words:
                glyph=labels[word] if word in labels else lettering(word,width-8,9)
                items.append((word+(" selected" if on else ""),state(width,glyph,on)))
        emit(name,items)
    states("pause_items",["CONTINUE","RETRY","RETRY (NO SPARES)","QUIT"],96)
    emit("pause_cursor",[("cursor",pointer(16,16,False))])
    states("rec_tabs",["TIME ATTACK","DEATH RACE"],96)
    emit("rec_arrows",[("left",pointer(8,16,True)),("right",pointer(8,16,False))])
    ghost=canvas(16,16)
    d=ImageDraw.Draw(ghost)
    # Two offset trace lines distinguish a saved run at native size.
    for y,c in [(8,5),(5,15)]:
        d.line([(1,y+3),(5,y+3),(8,y-2),(11,y-2),(14,y)],fill=c,width=2)
    emit("rec_ghost",[("ghost",ghost)])
    row=canvas(288,16,3)
    d=ImageDraw.Draw(row);d.line((0,0,287,0),fill=5);d.rectangle((0,1,2,15),fill=14)
    plates=[]
    for key,color in [("best lap plate",15),("max speed plate",10),("top five plate",7)]:
        im=canvas(96,16,2)
        d=ImageDraw.Draw(im);d.line((0,1,0,14),fill=color,width=2);d.line((2,15,90,15),fill=4)
        plates.append((key,im))
    emit("rec_rowbar",[("record row",row)]+plates)
    states("opt_values",["STEREO","MONO"],64)
    opt=canvas(192,20,3);d=ImageDraw.Draw(opt);d.line((0,0,191,0),fill=6);d.rectangle((0,1,2,18),fill=14)
    emit("opt_select",[("option row",opt),("option arrow",pointer(8,16,False))])
    confirm=panel(160,56,True)
    paste(confirm,lettering("ERASE ALL DATA?",140,11,9),10,9)
    erased=panel(160,24,True)
    paste(erased,lettering("DATA ERASED",131,11,15),13,6)
    buttons=[(word+(" selected" if on else ""),state(40,labels[word],on))
             for on in (False,True) for word in ("YES","NO")]
    emit("opt_confirm",[("confirm",confirm)]+buttons+[("erased",erased)])
    for file,colors in [("menu_palette",RGB),("menu_selected",ACTIVE),("opt_greyed",MUTED)]:
        (OUT/(file+".pal")).write_bytes(palette(colors))
    sheet=canvas(664,352,1).convert("RGB")
    def show(key,x,y,colors=RGB):
        im=sprites[key].copy()
        im.putpalette(bytes.fromhex("".join(colors)))
        mask=Image.frombytes("L",im.size,bytes(255 if i else 0 for i in im.tobytes()))
        sheet.paste(im.convert("RGB"),(x,y),mask)
    def sample(t,x,y):
        im=lettering(t,280,8)
        sheet.paste(im.convert("RGB"),(x,y),Image.frombytes("L",im.size,bytes(255 if i else 0 for i in im.tobytes())))
    show("panel",22,28);show("PAUSE",53,33)
    for i,w in enumerate(["CONTINUE selected","RETRY","RETRY (NO SPARES)","QUIT"]):
        show(w,42,57+17*i,ACTIVE if i==0 else RGB)
    show("cursor",26,57)
    show("TIME ATTACK selected",192,28,ACTIVE);show("DEATH RACE",290,28)
    show("left",183,50);show("right",465,50);sample("COURSE 01",270,54)
    show("record row",185,78);sample("01",194,81);sample("01-35-42",335,81);show("ghost",451,78)
    for i,(key,t) in enumerate(zip([p[0] for p in plates],["BEST LAP","MAX SPEED","TOP 5"])):
        show(key,185+i*97,103);sample(t,191+i*97,107)
    show("option row",22,190);sample("SOUND MODE",34,196);show("STEREO selected",141,192,ACTIVE)
    show("option row",22,214,MUTED);show("option arrow",196,216,MUTED)
    show("confirm",267,180);show("YES",280,210);show("NO selected",370,210,ACTIVE)
    show("erased",452,180)
    for t,x,y in [("PAUSE",22,8),("RECORDS",184,8),("OPTIONS",22,164),("CONFIRMATION",267,164),
                  ("VALUE STATES",22,270),("READ ONLY",252,270)]:
        sample(t,x,y)
    for i,key in enumerate(("STEREO","MONO","MONO selected")):show(key,22+i*70,289,ACTIVE if i==2 else RGB)
    show("STEREO",249,289,MUTED)
    sheet.save(OUT/"HOST-preview.png")
    receipt(OUT,dict(format="VDP1 linear CLUT4, high nibble first; offsets relative to each bank",
                     finmenu_sha256=digest,banks=banks,states="normal set then selected set; slot zero transparent"))


if __name__=="__main__":
    main()
