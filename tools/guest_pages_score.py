"""Pad route and RGB555 comparator for the guest grid and native tuning pages.

Generate expected PNGs from the private menu bakers. Mednafen writes PPMs;
the Ymir runner can pass its native frame dumps converted to PNG.
"""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image


def route(symbols, emulator, locked):
    report = next(int(line.split()[0], 16) for line in symbols.read_text().splitlines()
                  if line.endswith(" _fzx_scn_report"))
    def scene(number):
        if emulator == "ymir":
            return f"until {number} 1 4000"
        return f"until2 {report+4:#x} {number} {report+8:#x} 1 4000"

    def snap(name):
        return ("mark " if emulator == "ymir" else "snap ") + name

    commands = [scene(1), "wait 220", "pad 0800 3", scene(7), "wait 40",
                "pad 0400 3", scene(10), "wait 40", "pad 0400 3", "wait 40",
                "pad 0400 3", scene(11), "wait 40"]
    def tap(mask):
        commands.extend([f"pad {mask:04x} 3", "wait 16"])

    # Visit every stock cell through the pad, ending at the left of the fifth row.
    for row in range(5):
        for col in range(6):
            commands.append(snap(f"stock-{row*6+col}"))
            tap(0x8000)
        tap(0x2000)
    for guest in range(2):
        commands.append(snap(f"guest-{guest}"))
        tap(0x0400)
        if locked:
            commands += [scene(11), snap(f"locked-{guest}")]
        else:
            commands += [scene(2), "wait 40", snap(f"settings-{guest}")]
            for key, suffix in [(0x0080, "paint"), (0x0040, "min"), (0x0010, "max")]:
                tap(key)
                commands.append(snap(f"settings-{guest}-{suffix}"))
            tap(0x0100)
            commands += [scene(11), "wait 40"]
        if guest == 0:
            tap(0x8000)
    tap(0x1000)
    commands += [snap("stock-return")]
    if emulator == "mednafen":
        commands.append("quit")
    return "\n".join(commands) + "\n"


def compare(image, expected, grid):
    image = np.asarray(image.convert("RGB")) >> 3
    expected = np.asarray(expected.convert("RGB")) >> 3
    # Native 320 by 224 view with optional emulator overscan. Use the SELECT
    # heading / settings scale, clear of both guest art and the moving arrow.
    roi = np.s_[5:25, 87:225] if grid else np.s_[55:75, 170:280]
    matches = []
    for y in range(image.shape[0]-223):
        for x in range(image.shape[1]-319):
            view = image[y:y+224,x:x+320]
            if np.array_equal(view[roi], expected[roi]):
                matches.append(view)
    if len(matches) != 1:
        raise ValueError(f"Expected one native frame, found {len(matches)}")
    lines = 216 if grid else 224
    return int(np.any(matches[0][:lines] != expected[:lines], axis=2).sum())


def check(directory, stock, references, locked):
    frames = [(f"stock-{i}", f"slot{i}-select.rgba", True) for i in range(30)]
    frames.append(("stock-return", "slot24-select.rgba", True))
    for i in range(2):
        frames.append((f"guest-{i}", f"guest-{i}.png", True))
        if locked:
            frames.append((f"locked-{i}", f"guest-{i}.png", True))
        else:
            for suffix in ("", "-paint", "-min", "-max"):
                name = f"settings-{i}"
                frames.append((name+suffix, name+("" if suffix=="-paint" else suffix)+".png", False))
    ok = True
    for name, expected_name, grid in frames:
        if expected_name.endswith(".rgba"):
            expected = Image.frombytes("RGBA", (320,224), (stock/expected_name).read_bytes())
        else:
            expected = Image.open(references/expected_name)
        path = directory/(name+".ppm")
        if not path.exists():
            path = directory/(name+".png")
        count = compare(Image.open(path), expected, grid)
        ok &= count == 0
        print(f"{name}: {count} differing RGB555 pixels")
    return ok


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    sub = cli.add_subparsers(dest="action", required=True)
    script = sub.add_parser("script")
    script.add_argument("symbols", type=Path)
    script.add_argument("output", type=Path)
    script.add_argument("--emulator", choices=("ymir", "mednafen"), required=True)
    score = sub.add_parser("check")
    score.add_argument("run", type=Path)
    score.add_argument("stock", type=Path)
    score.add_argument("references", type=Path)
    for command in (score, script):
        command.add_argument("--locked", action="store_true")
    args = cli.parse_args()
    if args.action == "script":
        args.output.write_bytes(route(args.symbols,args.emulator,args.locked).encode("ascii"))
    else:
        raise SystemExit(0 if check(args.run,args.stock,args.references,args.locked) else 1)
