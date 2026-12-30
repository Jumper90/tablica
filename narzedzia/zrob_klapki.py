#!/usr/bin/env python3
"""Tworzy program/include/litery.h: litery na klapki, po jednej bitmapie na klapkę (pip install pillow).

python narzedzia/zrob_klapki.py [plik czcionki Roboto ze zmienną szerokością]
"""
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
TTF = sys.argv[1] if len(sys.argv) > 1 else "/usr/share/fonts/truetype/google-fonts/ofl/roboto/Roboto[wdth,wght].ttf"
# Kolejność jak na bębnie: tak przerzucają się kolejne klapki. Pierwsza jest pusta.
ZNAKI = " AĄBCĆDEĘFGHIJKLŁMNŃOÓPQRSŚTUVWXYZŹŻ0123456789.,:-+~/()&'"
SKALA = 8


def czcionka(kap):
    for px in range(8, 999):
        f = ImageFont.truetype(TTF, px)
        # Kolejność osi zależy od pliku, więc ustawiamy po nazwie: wąska i gruba.
        f.set_variation_by_axes([700 if a["name"] == b"Weight" else 75 for a in f.get_variation_axes()])
        if -f.getbbox("H", anchor="ls")[1] >= kap:
            return f


def litera(z, f, w, h, baza):
    """Rysujemy 8 razy większe i zmniejszamy, bo wtedy kreski są równe."""
    im = Image.new("L", (w * SKALA, h * SKALA))
    x0, y0, x1, y1 = f.getbbox(z, anchor="ls")
    if x1 > x0:
        m = Image.new("L", (x1 - x0, y1 - y0))
        ImageDraw.Draw(m).text((-x0, -y0), z, 255, f, anchor="ls")
        gora, dol = baza * SKALA + y0, baza * SKALA + y1
        gora, dol = max(gora, SKALA), min(dol, (h - 1) * SKALA)          # Ó, Ś, Ą muszą się zmieścić na klapce
        szer = min(x1 - x0, (w - 4) * SKALA)                             # szerokie W i M lekko zwężamy
        im.paste(m.resize((szer, dol - gora), Image.LANCZOS), ((w * SKALA - szer) // 2, gora))
    return im.resize((w, h), Image.BOX)


out = ["// Plik wygenerowany przez narzedzia/zrob_klapki.py. Czcionka Roboto, licencja SIL OFL 1.1.",
       "#pragma once", "#include <stdint.h>", "namespace tab {",
       f'static const char ZNAKI[] = "{ZNAKI}";', f"constexpr int ILE_ZNAKOW = {len(ZNAKI)};"]
for nazwa, w, h, kap, baza in (("DUZE", 22, 36, 26, 31), ("SREDNIE", 19, 28, 20, 24)):
    f = czcionka(kap * SKALA)
    d = []
    for z in ZNAKI:
        p = litera(z, f, w, h, baza).load()
        for y in range(h):
            r = [min(15, round(p[x, y] / 17)) for x in range(w)] + [0]
            d += [r[i] << 4 | r[i + 1] for i in range(0, w, 2)]
    out += [f"constexpr int {nazwa}_W = {w}, {nazwa}_H = {h};", f"static const uint8_t {nazwa}[] = {{"]
    out += [",".join(map(str, d[i:i + 60])) + "," for i in range(0, len(d), 60)] + ["};"]
    print(nazwa, len(d), "B")
Path(__file__).parents[1].joinpath("program/include/litery.h").write_text("\n".join(out + ["}  // namespace tab"]) + "\n", "utf-8")
