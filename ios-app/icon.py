#!/usr/bin/env python3
"""Draws the app icon (own drawing, no game art) into icons/ with ImageMagick's convert; run only to
change it:  docker run --rm -u $(id -u) -v "$PWD:/w" -w /w jc2-linux python3 icon.py"""
import subprocess
from pathlib import Path

N = 1024
SIZES = {"AppIcon60x60@2x.png": 120, "AppIcon60x60@3x.png": 180,
         "AppIcon76x76@2x~ipad.png": 152, "AppIcon83.5x83.5@2x~ipad.png": 167}

# An open parachute with a small figure below it, over the sea at sunset.
draw = []
for i, colour in enumerate(["#c8261d", "#f4efe2", "#c8261d", "#f4efe2", "#c8261d"]):  # panels
    left, right = 152 + i * 144, 152 + (i + 1) * 144
    draw.append(f"fill {colour} stroke none path 'M 512,130 Q {left},150 {left},480 "
                f"Q {(left + right) // 2},425 {right},480 Q {right},150 512,130 Z'")
for x in range(152, 873, 144):
    draw.append(f"fill none stroke #20242c stroke-width 6 line {x},480 512,730")
draw.append("fill #20242c stroke none circle 512,735 512,707")
draw.append("fill none stroke #20242c stroke-width 34 stroke-linecap round "
            "path 'M 512,775 L 512,850 L 480,925 M 512,850 L 548,920 M 512,785 L 462,740 M 512,785 L 562,740'")

folder = Path(__file__).parent / "icons"
folder.mkdir(exist_ok=True)
master = folder / "master.png"
subprocess.run(
    ["convert", "-size", f"{N}x{N}", "gradient:#f7b733-#d9482b",
     "-fill", "#1c5d7a", "-draw", f"rectangle 0,900 {N},{N}", "-draw", " ".join(draw),
     str(master)], check=True)
for name, size in SIZES.items():
    subprocess.run(["convert", str(master), "-resize", f"{size}x{size}", "-strip", str(folder / name)],
                   check=True)
master.unlink()
