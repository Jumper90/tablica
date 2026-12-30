"""Podgląd z prawdziwymi kierunkami: python testy/podglad.py PROGRAM KATALOG_Z_DANYMI WYNIK_KATALOG"""
import json, subprocess, sys, tempfile
from pathlib import Path
from PIL import Image
prog, dane, wynik = sys.argv[1], sys.argv[2], Path(sys.argv[3]); wynik.mkdir(exist_ok=True)
d = json.load(open(dane + "/dep-20261225.json")); sj = json.load(open(dane + "/stops.json"))
sk = json.loads(Path(__file__).parents[1].joinpath("rozklad/config.json").read_text("utf-8"))["skroty"]
TERAZ = 13 * 60
def ekran(s, ile=3, stany=(1, 1, 0), uwaga=""):
    w = []
    for sid in [x[0] for x in sj["stops"] if x[1] == s]:
        for k, t in d["stops"].get(sid, {}).items():
            a, b = k.split("|"); w += [(m, sj["routes"][d["routes"][int(a)]][0], d["heads"][int(b)]) for m in t if m >= TERAZ and d["heads"][int(b)] != s]
    o = f"= {s}{uwaga}\n"
    for i, (m, l, h) in enumerate(sorted(w)[:ile]):
        z = stany[i % len(stany)]
        o += f"{(m - TERAZ) * 60 + 65}|{l}|{h}|{sk.get(h.split(' przez:')[0], '')}|{z}|{120 if z == 1 and i else 0}\n"
    return o
def rysuj(we):
    t = tempfile.mkdtemp(); r = subprocess.run([prog, t], input=we, text=True, capture_output=True, check=True); print(r.stderr.strip())
    return [Image.open(f).convert("RGB") for f in sorted(Path(t).glob("*.ppm"))]
def siatka(im, kol, plik, sk=1):
    w = Image.new("RGB", (kol * 328 + 8, (len(im) + kol - 1) // kol * 248 + 8), (200, 200, 200))
    for i, x in enumerate(im): w.paste(x, (8 + i % kol * 328, 8 + i // kol * 248))
    w.resize((w.width * sk, w.height * sk), Image.NEAREST).save(wynik / plik)
we = "".join(ekran(s) + "@ 0 0\n" for s in ("Rżąka", "Rondo Mogilskie", "Dworzec Główny Zachód", "Czerwone Maki P+R", "Bieżanowska"))
we += "= Tablica !start\n@ 0 0\n" + ekran("Rżąka", stany=(0,), uwaga=" !wifi") + "@ 0 0\n" + ekran("Rżąka", stany=(0,), uwaga=" !live") + "@ 0 0\n"
we += "= Rżąka\n10|144|Prądnik Biały||0|0\n600|195|Mały Płaszów P+R||2|0\n5000|902|Świątniki Górne Urząd Miasta i Gminy||3|0\n@ 0 0\n"
we += "= Rżąka\n@ 0 0\n= znaki\n4000|888|ĄĆĘŁŃÓŚŹŻ mwQVX||0|0\n7000|LR0|ąćęłńóśźż 03568||1|0\n@ 0 0\n" + ekran("Rżąka", 9) + "@ 0 0\ndotyk\n@ 0 0\n" + ekran("Rżąka", 5) + "zwykly\n"
siatka(rysuj(we), 3, "ekrany.png")
R = "= Rżąka\n20|144|Prądnik Biały||1|0\n620|195|Mały Płaszów P+R||1|120\n1520|144|Prądnik Biały||0|0\n2700|195|Mały Płaszów P+R||0|0\n"
siatka(rysuj(R + "@ 0 0\n+ 45\n@ 1300 110\n"), 4, "ruch.png")
# Animacja: spokojna tablica, tyknięcie minuty, odjazd autobusu, znowu spokój.
kl = rysuj(R + "@ 0 0\n+ 10\n@ 300 40\n+ 60\n@ 1600 40\n")
czas = [1500] + [40] * 8 + [40] * 40; czas = czas[:len(kl)]; czas[8] = 1200; czas[-1] = 2500
g = [x.resize((640, 480), Image.NEAREST).quantize(64, dither=Image.Dither.NONE) for x in kl]
g[0].save(wynik / "klapki.gif", save_all=True, append_images=g[1:], duration=czas, loop=0, optimize=False)
siatka([kl[0]], 1, "jeden.png", 2)
