#!/usr/bin/env bash
# Mednafen 1.32.1 with the field-script hook, on the private mixed disc.
set -euo pipefail
if [ "$#" != 4 ]; then
    echo "usage: $0 CUE SYM C8_SNAPSHOTS NEW_EVIDENCE_DIR" >&2
    exit 2
fi
: "${FZX_MEDNAFEN:?set to the Mednafen executable with the HW3 pad and snap hook}"
: "${FZX_MEDNAFEN_BIOS:?set to the official US 1.01a BIOS}"
cue=$(realpath "$1")
symbols=$(realpath "$2")
snapshots=$(realpath "$3")
out=$(realpath -m "$4")
tool=$(dirname "$0")/../machine_grid_mednafen.py
mountpoint -q /mnt/wsl/scratch
mkdir -p /scratch/fzx
export MEDNAFEN_HOME
MEDNAFEN_HOME=$(mktemp -d /scratch/fzx/grid-mednafen-XXXXXX)
mkdir "$out"
export HW3_OUT="$out" HW3_SCRIPT="$out/pad.txt" SDL_AUDIODRIVER=dummy
python3 "$tool" script "$symbols" "$HW3_SCRIPT"
timeout 240 xvfb-run -a "$FZX_MEDNAFEN" -sound 0 -nothrottle 1 -video.driver softfb \
    -video.frameskip 0 -video.fs 0 -ss.cart extram4 -ss.input.port2 none \
    -ss.bios_na_eu "$FZX_MEDNAFEN_BIOS" -ss.region_autodetect 0 -ss.region_default na \
    -ss.correct_aspect 0 -ss.h_overscan 1 -cd.image_memcache 0 -autosave 0 \
    "$cue" >"$out/mednafen.log" 2>&1
python3 "$tool" check "$out" "$snapshots" | tee "$out/score.txt"
