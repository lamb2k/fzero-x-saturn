"""Generate the Mednafen field script and score its two machine-grid stills."""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image


def script(symbols):
    report = next(int(line.split()[0], 16) for line in symbols.read_text().splitlines()
                  if line.endswith(" _fzx_scn_report"))
    def scene(n):
        return f"until2 {report+4:#x} {n} {report+8:#x} 1 4000"
    commands = [scene(1), "wait 220", "pad 0800 3", scene(7), "wait 40", "pad 0400 3",
                scene(10), "wait 40", "pad 0400 3", "wait 40", "pad 0400 3", scene(11),
                "wait 40", "snap blue-falcon"]
    for _ in range(4):
        commands.extend(["pad 8000 3", "wait 16"])
    return "\n".join([*commands, "snap white-cat", "quit", ""])


def score(run, snapshots):
    passed = True
    for slot, name in [(0, "blue-falcon"), (4, "white-cat")]:
        rgb = Image.open(run / (name + ".ppm")).convert("RGB")
        expected = np.fromfile(snapshots / f"slot{slot}-select.rgba", dtype=np.uint8).reshape(224, 320, 4)
        canvas = np.asarray(rgb)
        # The smoke harness includes a black overscan border. Locate the board
        # using the fixed SELECT MACHINE heading, independent of either test ROI.
        offsets = []
        for y in range(rgb.height - 224 + 1):
            for x in range(rgb.width - 320 + 1):
                title = canvas[y+4:y+27, x+85:x+230, :]
                if np.array_equal(title >> 3, expected[4:27, 85:230, :3] >> 3):
                    offsets.append((x, y))
        if len(offsets) != 1:
            raise ValueError(f"{name}: expected one native-resolution board, found {offsets}")
        x, y = offsets[0]
        board = canvas[y:y+224, x:x+320]
        mismatch = np.any((board >> 3) != (expected[:, :, :3] >> 3), axis=2)
        for label, roi in [("portrait", mismatch[2:42, 20:60]),
                           ("selected machine", mismatch[29:66, 32+40*slot:78+40*slot]),
                           ("board above guest prompt", mismatch[:216])]:
            count = int(roi.sum())
            print(f"{name} {label}: {count} differing RGB555 pixels")
            passed &= count == 0
        rgb.save(run / (name + ".png"))
    return passed


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    prep = sub.add_parser("script")
    prep.add_argument("symbols", type=Path)
    prep.add_argument("output", type=Path)
    check = sub.add_parser("check")
    check.add_argument("run", type=Path)
    check.add_argument("snapshots", type=Path)
    args = parser.parse_args()
    if args.command == "script":
        args.output.write_bytes(script(args.symbols).encode("ascii"))
    else:
        raise SystemExit(0 if score(args.run, args.snapshots) else 1)
