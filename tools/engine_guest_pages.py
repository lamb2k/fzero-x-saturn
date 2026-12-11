"""Compose guest menu views from private art and qualified stock RGB555 views."""
import hashlib
import io
import json

import numpy as np
from PIL import Image, ImageDraw, ImageFont


GUESTS = (("robotnik", "DR. ROBOTNIK", 15), ("metal_sonic", "METAL SONIC", 28))


def rgb(words):
    channels = np.stack([(words >> shift) & 31 for shift in (0, 5, 10)], axis=-1)
    return Image.fromarray(((channels << 3) | (channels >> 2)).astype(np.uint8))


def words(image):
    channels = np.asarray(image.convert("RGB"), dtype=np.uint16) >> 3
    return 0x8000 | channels[:, :, 0] | (channels[:, :, 1] << 5) | (channels[:, :, 2] << 10)


def art(root, name, inputs):
    data = (root / name).read_bytes()
    inputs[name] = data
    image = Image.open(io.BytesIO(data)).convert("RGBA")
    return image.crop(image.getbbox())


def stamp(board, image, box):
    x, y, w, h = box
    image = image.copy()
    image.thumbnail((w, h), Image.Resampling.LANCZOS)
    board.paste(image, (x+(w-image.width)//2, y+(h-image.height)//2), image)


def label(board, name, box, color):
    mask = Image.new("L", (200, 30))
    ImageDraw.Draw(mask).text((0, 0), name, font=ImageFont.load_default(size=20), fill=255)
    mask = mask.crop(mask.getbbox())
    mask.thumbnail(box[2:], Image.Resampling.LANCZOS)
    board.paste(color, (box[0]+(box[2]-mask.width)//2, box[1], box[0]+(box[2]+mask.width)//2,
                        box[1]+mask.height), mask)


def grid_views(views, ids, base, root, layout, inputs):
    # A single extra sprite scrolls the existing RGB board in VRAM. The CLUT
    # deltas restore the fixed chrome and supply both miniatures and focus.
    shifted = base.copy()
    if layout == "row":
        shifted[29:165] = base[63:199]
        spots = [(117, 166), (157, 166)]
    else:
        shifted[29:199, :280] = base[29:199, 40:]
        spots = [(237, 64), (237, 98)]
    out = []
    for selected, (key, name, family) in enumerate(GUESTS):
        stock = views[ids.index(family)]
        pixels = stock.copy()
        if layout == "row":
            pixels[29:165, 37:277] = shifted[29:165, 37:277]
            pixels[165:199, 37:277] = stock[165:199, 286:287]
        else:
            pixels[29:199, 37:237] = shifted[29:199, 37:237]
            pixels[29:199, 237:277] = stock[29:199, 286:287]
        pixels[200:216, 70:225] = stock[200:216, 286:287]
        board = rgb(pixels)
        draw = ImageDraw.Draw(board)
        draw.rectangle((20, 2, 59, 41), fill="black", outline="#a0a0a0")
        stamp(board, art(root, f"ui/{key}/select_small.png", inputs), (21, 3, 38, 38))
        # Transfer only the 1P badge and the yellow burst from White Cat's cursor.
        x, y = spots[selected]
        focus = views[4][29:63, 197:237]
        neutral = base[29:63, 197:237]
        r, g, b = focus & 31, (focus >> 5) & 31, (focus >> 10) & 31
        visible = (focus != neutral) & (((r > 22) & (g > 15) & (b < 12)) |
                                         ((r < 13) & (g > 19) & (b > 19)))
        board.paste(rgb(focus), (x, y), Image.fromarray(visible))
        for (key2, _, _), (left, top) in zip(GUESTS, spots):
            stamp(board, art(root, f"blender-chest-o172/renders/{key2.replace('_','-')}-front.png", inputs),
                  (left, top+2, 39, 30))
        label(board, name, (95, 202, 128, 9), "white")
        out.append(words(board))
    return shifted, out


def settings_view(stock, root, native, guest, inputs):
    key, name, _ = GUESTS[guest]
    # Keep the source balance control, grades and weight, and restore the
    # portrait's original backdrop from the C8 pack underneath the new pilot.
    meta = (native / "machine_menu.json").read_bytes()
    inputs["machine_menu.json"] = meta
    doc = json.loads(meta)
    tex = next(entry for entry in doc["images"] if entry["symbol"] == "aFullPortraitBackgroundTex")
    pack = (native / doc["banks"][tex["bank"]]["filename"]).read_bytes()
    if hashlib.sha256(pack).hexdigest() != doc["banks"][tex["bank"]]["sha256"]:
        raise ValueError("Portrait background pack differs from its manifest")
    inputs["MACHUI.PAK"] = pack
    bg = np.frombuffer(pack, ">u2", count=tex["bytes"]//2, offset=tex["offset"])
    bg = rgb(bg.reshape(tex["height"], tex["width"])[:, :tex["source_width"]])
    board = rgb(stock)
    fill = board.getpixel((10, 10))
    draw = ImageDraw.Draw(board)
    draw.rectangle((0, 0, 158, 223), fill=fill)
    draw.rectangle((150, 0, 309, 27), fill=fill)
    draw.rectangle((142, 154, 307, 223), fill=fill)
    # The lower machine may reach into the space between the grade and its letter.
    draw.rectangle((209, 145, 262, 155), fill=fill)
    board.paste(bg.resize((165, 224), Image.Resampling.NEAREST).crop((0, 0, 155, 224)), (0, 0))
    stamp(board, art(root, f"ui/{key}/settings_full.png", inputs), (2, 0, 151, 202))
    stamp(board, art(root, f"ui/{key}/settings_namecard.png", inputs), (16, 179, 109, 43))
    stamp(board, art(root, f"blender-chest-o172/renders/{key.replace('_','-')}-front.png", inputs),
          (161, 155, 130, 69))
    label(board, name, (157, 9, 132, 17), "#f4c9ff")
    return words(board)
