#!/usr/bin/env python3
"""Tworzy program/include/czcionki.h z DejaVu Sans Condensed Bold (pip install pillow).

Wbudowane czcionki ekranu nie mają polskich liter, dlatego dołączamy własne z ą, ę, ż itd.
"""
import struct, sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
TTF = sys.argv[1] if len(sys.argv) > 1 else "/usr/share/fonts/truetype/dejavu/DejaVuSansCondensed-Bold.ttf"
ZNAKI = sorted(set(map(chr, range(33, 127))) | set("ąćęłńóśźżĄĆĘŁŃÓŚŹŻäöüőÄÖÜéáš–—„”…°·•→−"))
def vlw(px):
    f = ImageFont.truetype(TTF, px); asc, desc = f.getmetrics(); gl = []; bmp = b""
    for c in ZNAKI:
        x0, y0, x1, y1 = f.getbbox(c, anchor="ls"); w, h = x1 - x0, y1 - y0
        im = Image.new("L", (w, h)); ImageDraw.Draw(im).text((-x0, -y0), c, 255, f, anchor="ls")
        gl.append(struct.pack(">IIIIiiI", ord(c), h, w, round(f.getlength(c)), -y0, x0, 0)); bmp += im.tobytes()
    return struct.pack(">IIIIII", len(ZNAKI), 11, px, 0, asc, desc) + b"".join(gl) + bmp
out = ["// Plik wygenerowany przez narzedzia/zrob_czcionki.py. Czcionka DejaVu, licencja wolna (dejavu-fonts.github.io).",
       "#pragma once", "#include <stdint.h>"]
for nazwa, px in (("CZ_DUZA", 25), ("CZ_SREDNIA", 18), ("CZ_MALA", 12)):
    d = vlw(px); print(nazwa, len(d), "B")
    out.append(f"static const uint8_t {nazwa}[] = {{")
    out += [",".join(map(str, d[i:i+40])) + "," for i in range(0, len(d), 40)] + ["};"]
Path(__file__).parents[1].joinpath("program/include/czcionki.h").write_text("\n".join(out) + "\n", "utf-8")
