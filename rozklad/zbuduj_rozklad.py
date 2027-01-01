#!/usr/bin/env python3
"""Zamienia rozkłady GTFS z ZTP Kraków na małe pliki dla tablicy odjazdów, po jednym na przystanek.

  python rozklad/zbuduj_rozklad.py --szukaj rzaka   lista przystanków i kierunków
  python rozklad/zbuduj_rozklad.py -k public        pliki dla tablicy

W katalogu wynikowym powstaje:
  przystanki.txt   spis przystanków z config.json: #PRZ1|liczba, potem wiersze plik|nazwa
  spis.txt         wszystkie przystanki sieci (gdy w config.json jest "wszystkie"): #PRZ2|liczba, potem
                   plik|nazwa|linie, a pod nim słupki jako plik|>numer|linia kierunek, ...
  <nazwa>.txt      odjazdy z jednego przystanku, np. rzaka.txt
  odjazdy.txt      kopia pierwszego przystanku

Ustawienia są w rozklad/config.json. Skrypt używa tylko biblioteki standardowej
(na Windows trzeba jeszcze: pip install tzdata).

Format pliku przystanku (UTF-8, pola oddzielone znakiem |):
  #TMPK1|czas_utworzenia|nazwa|grupy|ważny_do
  odjazd_epoch|dzień_kursowania|grupa|trip_id|stop_sequence|stop_id|linia|kierunek|P albo puste|skrót kierunku
  #KONIEC|liczba_wierszy
P = pierwszy przystanek kursu (pętla). Wiersze są posortowane po czasie odjazdu.
"""
import argparse
import csv
import io
import json
import os
import re
import sys
import time
import unicodedata
import urllib.request
import zipfile
from datetime import date, datetime, timedelta
from pathlib import Path
from zoneinfo import ZoneInfo

STREFA = ZoneInfo("Europe/Warsaw")
ADRES = "https://gtfs.ztp.krakow.pl/GTFS_KRK_{}.zip"
GRUPY = "AMT"  # A = autobusy MPK, M = Mobilis, T = tramwaje
DNI_TYG = ["monday", "tuesday", "wednesday", "thursday", "friday", "saturday", "sunday"]


def uprosc(tekst):
    """Małe litery bez polskich znaków i zbędnych spacji: 'Rżąka ' -> 'rzaka'."""
    t = (tekst or "").replace("ł", "l").replace("Ł", "L")
    t = unicodedata.normalize("NFKD", t)
    t = "".join(c for c in t if not unicodedata.combining(c))
    return " ".join(t.casefold().split())


def tabela(z, nazwa):
    """Czyta plik CSV z archiwum wiersz po wierszu (stop_times jest duży)."""
    if nazwa not in z.namelist():
        return
    with z.open(nazwa) as f:
        for w in csv.DictReader(io.TextIOWrapper(f, "utf-8-sig", newline="")):
            yield {k: (v or "").strip() for k, v in w.items() if k}


def sekundy(hms):
    """'25:10:00' -> 90600. Pusty albo zły tekst -> None."""
    try:
        h, m, s = (hms.split(":") + ["0"])[:3]
        return int(h) * 3600 + int(m) * 60 + int(s)
    except ValueError:
        return None


def epoch(dzien, sek):
    """Czas GTFS liczy się od „południa minus 12 h”, dzięki czemu zmiana czasu nic nie psuje."""
    poludnie = datetime(dzien.year, dzien.month, dzien.day, 12, tzinfo=STREFA)
    return int(poludnie.timestamp()) - 12 * 3600 + sek


def aktywne(z, dni):
    """Dla każdego dnia zbiór service_id z calendar.txt i calendar_dates.txt."""
    wynik = {d: set() for d in dni}
    for w in tabela(z, "calendar.txt"):
        for d in dni:
            if w["start_date"] <= d.strftime("%Y%m%d") <= w["end_date"] and w[DNI_TYG[d.weekday()]] == "1":
                wynik[d].add(w["service_id"])
    for w in tabela(z, "calendar_dates.txt"):
        for d in dni:
            if w["date"] == d.strftime("%Y%m%d"):
                (wynik[d].add if w["exception_type"] == "1" else wynik[d].discard)(w["service_id"])
    return wynik


def przystanki(z, nazwa="", ids=(), fragment=False):
    """stop_id -> (nazwa, kod słupka). Podane stop_ids mają pierwszeństwo przed nazwą."""
    wszystkie = list(tabela(z, "stops.txt"))
    nazwy = {w["stop_id"]: w.get("stop_name", "") for w in wszystkie}
    szukane = uprosc(nazwa)
    wynik = {}
    for w in wszystkie:
        if w.get("location_type", "") not in ("", "0"):
            continue
        n = w.get("stop_name") or nazwy.get(w.get("parent_station", ""), "")
        u = uprosc(n)
        if ids:
            pasuje = w["stop_id"] in ids
        else:
            pasuje = bool(szukane) and (szukane in u if fragment else szukane == u)
        if pasuje:
            wynik[w["stop_id"]] = (n, w.get("stop_code", ""))
    return wynik


def kursy_przez(z, stopy, kursy=None):
    """Zwraca wiersze stop_times dla naszych słupków oraz pierwszy i ostatni numer przystanku kursu.
    Z podanym zbiorem kursów pomija pozostałe."""
    nasze, zakres = [], {}
    for w in tabela(z, "stop_times.txt"):
        if kursy is not None and w["trip_id"] not in kursy:
            continue
        try:
            nr = int(w["stop_sequence"])
        except ValueError:
            continue
        lo, hi = zakres.get(w["trip_id"], (nr, nr))
        zakres[w["trip_id"]] = (min(lo, nr), max(hi, nr))
        if w["stop_id"] in stopy:
            nasze.append((w["trip_id"], nr, w["stop_id"], w.get("departure_time") or w.get("arrival_time", ""),
                          w.get("pickup_type", "")))
    return nasze, zakres


def czysty(tekst):
    return tekst.replace("|", "/").replace("\n", " ").replace("\r", " ")


def wybrane_ids(grupa, cfg):
    return {i.split(":", 1)[1] if ":" in i else i for i in cfg.get("stop_ids", [])
            if ":" not in i or i.split(":", 1)[0] == grupa}


def slupki(z, grupa, cfg):
    """Słupki jednego przystanku z ustawień w tej grupie: stop_id -> (nazwa, kod)."""
    ids = wybrane_ids(grupa, cfg)
    if cfg.get("stop_ids") and not ids:
        return {}
    return przystanki(z, cfg.get("przystanek", ""), ids)


class Dane:
    """Tabele jednego archiwum. Duży stop_times czytamy raz dla wszystkich przystanków."""

    def __init__(self, z, grupa, stopy, ile, teraz):
        self.grupa = grupa
        dzis = datetime.fromtimestamp(teraz, STREFA).date()
        # Dzień wcześniejszy też, bo jego kursy po 24:00 jadą już dzisiaj.
        self.dni = [dzis + timedelta(days=i) for i in range(-1, ile + 1)]
        self.akt = aktywne(z, self.dni)
        self.linie = {w["route_id"]: w.get("route_short_name") or w.get("route_long_name") or w["route_id"]
                      for w in tabela(z, "routes.txt")}
        self.kursy = {w["trip_id"]: w for w in tabela(z, "trips.txt")}
        if any(True for _ in tabela(z, "frequencies.txt")):
            print(f"UWAGA: {grupa}: frequencies.txt nie jest obsługiwany", file=sys.stderr)
        uslugi = set().union(*self.akt.values())
        self.nasze, self.zakres = kursy_przez(z, stopy, {t for t, k in self.kursy.items() if k["service_id"] in uslugi})
        self.wg_slupka = {}
        for w in self.nasze:
            self.wg_slupka.setdefault(w[2], []).append(w)
        self.polnoc = {d: epoch(d, 0) for d in self.dni}
        self.opis = {}                         # stop_id -> {(linia, kierunek)} ze wszystkich dni, tylko dla całej sieci

    def zbierz_opisy(self, z):
        """Ostatni przystanek kursu pomijamy, bo tam się tylko wysiada."""
        ostatni = {}
        pary = {}
        for w in tabela(z, "stop_times.txt"):
            k = self.kursy.get(w["trip_id"])
            if k is None or not w["stop_sequence"].isdigit():
                continue
            nr, klucz = int(w["stop_sequence"]), (k["route_id"], k.get("trip_headsign", ""))
            o = ostatni.get(w["trip_id"])
            if o is None or nr > o[0]:
                if o and not o[2]:
                    pary.setdefault(o[1], set()).add(klucz)
                ostatni[w["trip_id"]] = (nr, w["stop_id"], w.get("pickup_type", "") == "1")
            elif w.get("pickup_type", "") != "1":
                pary.setdefault(w["stop_id"], set()).add(klucz)
        self.opis = {sid: {(czysty(self.linie.get(r, r)), h) for r, h in p} for sid, p in pary.items()}


def odjazdy(dane, stopy, cfg, teraz, skroty):
    """Lista krotek gotowych do zapisu dla jednego przystanku i jednej grupy."""
    ile = int(cfg.get("dni", 3))
    koniec = epoch(datetime.fromtimestamp(teraz, STREFA).date() + timedelta(days=ile), 0)
    tylko_linie = {uprosc(str(x)) for x in cfg.get("linie", [])}
    tylko_kier = [uprosc(x) for x in cfg.get("kierunki", []) if uprosc(x)]
    wynik = []
    for trip, nr, stop, czas, pickup in (w for x in stopy for w in dane.wg_slupka.get(x, ())):
        k = dane.kursy.get(trip)
        s = sekundy(czas)
        # Ostatni przystanek to przyjazd, a nie odjazd. pickup_type 1 = tylko dla wysiadających.
        if k is None or s is None or nr == dane.zakres[trip][1] or pickup == "1":
            continue
        linia = dane.linie.get(k["route_id"], k["route_id"])
        kier = k.get("trip_headsign", "")
        if tylko_linie and uprosc(linia) not in tylko_linie:
            continue
        if tylko_kier and not any(x in uprosc(kier) for x in tylko_kier):
            continue
        skrot = skroty.get(uprosc(kier.split(" przez:")[0]), "")
        for d in dane.dni:
            if k["service_id"] in dane.akt[d]:
                t = dane.polnoc[d] + s
                if teraz - 3600 <= t < koniec:
                    wynik.append((t, d.strftime("%Y%m%d"), dane.grupa, trip, nr, stop, czysty(linia), czysty(kier),
                                  "P" if nr == dane.zakres[trip][0] else "", czysty(skrot)))
    return wynik


def naturalnie(tekst):
    """Klucz sortowania, w którym linia 8 jest przed 52."""
    return [(0, int(x), "") if x.isdigit() else (1, 0, x) for x in re.findall(r"\d+|\D+", tekst)]


def nazwa_pliku(nazwa, zajete):
    baza = re.sub(r"[^a-z0-9]+", "-", uprosc(nazwa)).strip("-")[:32].strip("-") or "przystanek"
    plik, nr = baza, 2
    while plik in zajete:
        plik, nr = f"{baza}-{nr}", nr + 1
    zajete.add(plik)
    return plik


def tresc_pliku(nazwa, wiersze, dni, teraz):
    grupy = "".join(sorted({w[2] for w in wiersze}))
    wazny = epoch(datetime.fromtimestamp(teraz, STREFA).date() + timedelta(days=dni), 0)
    return ([f"#TMPK1|{teraz}|{czysty(nazwa)}|{grupy}|{wazny}"] + ["|".join(map(str, w)) for w in wiersze]
            + [f"#KONIEC|{len(wiersze)}"])


def cala_siec(katalog, dane, slup, dni, teraz, skroty, zajete, gotowe):
    """Plik dla każdego przystanku i każdego słupka w sieci oraz spis do wyszukiwarki w tablicy.
    slup: grupa -> stop_id -> (nazwa, kod). gotowe: uproszczona nazwa -> plik zrobiony już z config.json."""
    miejsca = {}                               # uproszczona nazwa -> (nazwa, {nr słupka: {(grupa, stop_id)}})
    for g in sorted(slup):
        for sid, (n, kod) in slup[g].items():
            if not uprosc(n):
                continue
            nr = (kod.rsplit("-", 1)[-1] if "-" in kod else kod).strip() or "?"
            miejsca.setdefault(uprosc(n), (n, {}))[1].setdefault(nr, set()).add((g, sid))
    spis, ile, bajty, najw = [], 0, 0, (0, "")
    for klucz, (nazwa, slupki_m) in sorted(miejsca.items()):
        opisy, wszystko = {}, []
        for nr, zbior in slupki_m.items():
            w = [x for g, sid in zbior if g in dane for x in odjazdy(dane[g], {sid}, {"dni": dni}, teraz, skroty)]
            # Opis z całego rozkładu, a nie z najbliższych dni: w weekend słupek bez kursów nie znika ze spisu.
            kier = {k for g, sid in zbior if g in dane for k in dane[g].opis.get(sid, ())}
            if kier:
                opisy[nr] = (kier, sorted(w))
                wszystko += w
        if not opisy:
            continue
        plik = gotowe.get(klucz)
        if not plik:
            plik = nazwa_pliku(nazwa, zajete)
            bajty += zapisz(katalog / f"{plik}.txt", tresc_pliku(nazwa, sorted(wszystko), dni, teraz))
            ile += 1
        najw = max(najw, (len(wszystko), nazwa))
        linie = sorted({k[0] for kier, _ in opisy.values() for k in kier}, key=naturalnie)
        spis.append(f"{plik}|{czysty(nazwa)}|{opis_krotki(linie)}")
        if len(opisy) < 2:
            continue
        for nr, (kier, w) in sorted(opisy.items(), key=lambda x: naturalnie(x[0])):
            p = nazwa_pliku(f"{plik} {nr}", zajete)
            bajty += zapisz(katalog / f"{p}.txt", tresc_pliku(nazwa, w, dni, teraz))
            ile += 1
            wg_kier = {}
            for linia, k in kier:
                wg_kier.setdefault(k, []).append(linia)
            kolej = sorted(wg_kier.items(), key=lambda x: (-len(x[1]), naturalnie(min(x[1], key=naturalnie)), x[0]))
            spis.append(f"{p}|>{czysty(nr)}|" + opis_krotki([f"{' '.join(sorted(l, key=naturalnie))} → {czysty(k)}" for k, l in kolej], ", ", 150))
    zapisz(katalog / "spis.txt", [f"#PRZ2|{len(spis)}"] + spis)
    print(f"Cała sieć: {len(miejsca)} nazw, {ile} plików, {bajty / 1e6:.1f} MB, spis {len(spis)} wierszy, "
          f"największy przystanek: {najw[1]} ({najw[0]} odjazdów)")
    return len(spis)


def opis_krotki(czesci, lacznik=", ", limit=90):
    """Łączy części, póki mieszczą się w limicie znaków."""
    wynik = ""
    for c in czesci:
        if wynik and len(wynik) + len(lacznik) + len(c) > limit:
            return wynik + "…"
        wynik += (lacznik if wynik else "") + c
    return wynik.replace("|", "/")


def pobierz(grupa, lokalne):
    if grupa in lokalne:
        return zipfile.ZipFile(lokalne[grupa])
    for proba in range(4):
        try:
            z = urllib.request.Request(ADRES.format(grupa), headers={"User-Agent": "tablica-odjazdow/1.0"})
            with urllib.request.urlopen(z, timeout=120) as r:
                arch = zipfile.ZipFile(io.BytesIO(r.read()))
            if arch.testzip() is None:
                return arch
            raise OSError("uszkodzone archiwum")
        except (OSError, zipfile.BadZipFile) as e:
            print(f"{grupa}: próba {proba + 1}: {e}", file=sys.stderr)
            if proba == 3:
                raise
            time.sleep(10 * (proba + 1))


def szukaj(archiwa, fraza):
    znalezione = 0
    for g, z in archiwa.items():
        stopy = przystanki(z, fraza, fragment=True)
        if not stopy:
            continue
        linie = {w["route_id"]: w.get("route_short_name") or w["route_id"] for w in tabela(z, "routes.txt")}
        kursy = {w["trip_id"]: w for w in tabela(z, "trips.txt")}
        nasze, zakres = kursy_przez(z, stopy)
        opis = {}
        for trip, nr, stop, _, _ in nasze:
            if trip in kursy and nr != zakres[trip][1]:
                k = kursy[trip]
                opis.setdefault(stop, set()).add(f"{linie.get(k['route_id'])} -> {k.get('trip_headsign', '')}")
        for sid, (n, kod) in sorted(stopy.items(), key=lambda x: (x[1], x[0])):
            znalezione += 1
            print(f"{g}:{sid}\t{n}\t{kod}\t{'; '.join(sorted(opis.get(sid, []))) or '(tylko przyjazdy albo brak kursów)'}")
    if not znalezione:
        print("Nic nie znaleziono.")
    return znalezione


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--config", default=str(Path(__file__).with_name("config.json")))
    p.add_argument("-k", "--katalog", default="public")
    p.add_argument("--szukaj", metavar="NAZWA")
    p.add_argument("--zip", action="append", default=[], metavar="A=plik.zip", help="lokalny plik zamiast pobierania")
    p.add_argument("--teraz", type=int, help="czas epoch, do testów")
    a = p.parse_args(argv)
    lokalne = dict(x.split("=", 1) for x in a.zip)
    grupy = [g for g in GRUPY if not lokalne or g in lokalne]
    # Brak choćby jednej grupy przerywa pracę. Zostaje wtedy poprzedni, kompletny plik.
    archiwa = {g: pobierz(g, lokalne) for g in grupy}
    if a.szukaj:
        return 0 if szukaj(archiwa, a.szukaj) else 1

    cfg = json.loads(Path(a.config).read_text("utf-8"))
    teraz = a.teraz or int(time.time())
    # Stary układ z jednym przystankiem też działa.
    lista = cfg.get("przystanki") or [cfg]
    lista = [{"dni": cfg.get("dni", 3), **p} for p in lista]
    skroty = {uprosc(k): v for k, v in cfg.get("skroty", {}).items()}
    siec = cfg.get("wszystkie")                # np. {"dni": 2}; brak = tylko przystanki z listy
    stopy = {g: [slupki(z, g, p) for p in lista] for g, z in archiwa.items()}
    slup = {g: przystanki(z, "", {w["stop_id"] for w in tabela(z, "stops.txt")}) for g, z in archiwa.items()} if siec else {}
    dane = {g: Dane(z, g, set().union(*stopy[g], slup.get(g, ())), max(int(p["dni"]) for p in lista + ([siec] if siec else [])), teraz)
            for g, z in archiwa.items() if siec or any(stopy[g])}
    katalog = Path(a.katalog)
    katalog.mkdir(parents=True, exist_ok=True)
    spis, razem, zajete, gotowe = [], 0, {"odjazdy", "przystanki", "spis", "index"}, {}
    for i, p in enumerate(lista):
        nasze = {g: stopy[g][i] for g in dane if stopy[g][i]}
        if not nasze:
            ostrzez(f"Nie ma przystanku „{p.get('przystanek') or p.get('stop_ids')}”. Pisownię sprawdzisz przez --szukaj.")
            continue
        # Pokazujemy pisownię ZTP, np. „Rżąka”, nawet gdy w ustawieniach jest „rzaka”.
        nazwa = p.get("nazwa") or next(iter(next(iter(nasze.values())).values()))[0]
        wiersze = sorted(w for g, s in nasze.items() for w in odjazdy(dane[g], s, p, teraz, skroty))
        if not wiersze:
            ostrzez(f"{nazwa}: brak odjazdów. Sprawdź linie i kierunki w config.json.")
        plik = nazwa_pliku(nazwa, zajete)
        tresc = tresc_pliku(nazwa, wiersze, int(p["dni"]), teraz)
        grupy = tresc[0].split("|")[3]
        if not any(p.get(x) for x in ("linie", "kierunki", "stop_ids", "nazwa")):
            gotowe.setdefault(uprosc(nazwa), plik)   # pełny przystanek, cała sieć go nie powtarza
        zapisz(katalog / f"{plik}.txt", tresc)
        if not spis:
            zapisz(katalog / "odjazdy.txt", tresc)
        spis.append((plik, czysty(nazwa)))
        razem += len(wiersze)
        print(f"{plik}.txt: {nazwa}, {len(wiersze)} odjazdów, grupy {grupy or '-'}")
        for x in sorted({(w[6], w[7]) for w in wiersze}):
            print("  ", x[0], "->", x[1])
    if not razem:
        print("Brak odjazdów na wszystkich przystankach.", file=sys.stderr)
        return 1
    zapisz(katalog / "przystanki.txt", [f"#PRZ1|{len(spis)}"] + [f"{p}|{n}" for p, n in spis])
    if siec:
        for g in dane:
            dane[g].zbierz_opisy(archiwa[g])
        cala_siec(katalog, dane, slup, int(siec.get("dni", 2)), teraz, skroty, zajete, gotowe)
    return 0


def ostrzez(tekst):
    # Na GitHubie wiersz ::warning:: widać na stronie uruchomienia.
    print(("::warning::" if os.environ.get("GITHUB_ACTIONS") else "UWAGA: ") + tekst)


def zapisz(cel, wiersze):
    tmp = cel.with_suffix(".tmp")
    b = ("\n".join(wiersze) + "\n").encode("utf-8")
    tmp.write_bytes(b)
    os.replace(tmp, cel)
    return len(b)


if __name__ == "__main__":
    sys.exit(main())
