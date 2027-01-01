"""Testy skryptu na sztucznym GTFS. Uruchom: python -m unittest testy/test_rozklad.py"""
import contextlib, io, json, sys, tempfile, unittest, zipfile
from datetime import datetime
from pathlib import Path
from zoneinfo import ZoneInfo
sys.path.insert(0, str(Path(__file__).parents[1] / "rozklad"))
import zbuduj_rozklad as zr
W = ZoneInfo("Europe/Warsaw")
def ep(*a, fold=0): return int(datetime(*a, tzinfo=W, fold=fold).timestamp())

def gtfs(path, **t):
    baza = {
     "stops": "stop_id,stop_name,stop_code,location_type\n1,Rżąka,883-01,\n2,RŻĄKA,883-02,0\n3,Rżąka Szkoła,1-01,\n9,Koniec,9,\nS,Rżąka,,1\n",
     "routes": "route_id,route_short_name\nr1,144\nr2,195\n",
     "trips": "route_id,service_id,trip_id,trip_headsign\nr1,co,t1,Prądnik Biały\nr1,co,tn,\"Prądnik | Biały\"\nr1,co,tk,Rżąka\nr2,sw,t2,Mały Płaszów P+R\n",
     "stop_times": "trip_id,arrival_time,departure_time,stop_id,stop_sequence,pickup_type\nt1,08:00:00,08:00:00,1,0,\nt1,08:30:00,08:30:00,9,1,\n"
       "tn,25:10:00,25:10:00,2,3,\ntn,24:00:00,24:00:00,9,1,\ntn,26:00:00,26:00:00,9,8,\ntk,09:00:00,09:00:00,1,7,\ntk,08:00:00,08:00:00,9,1,\n"
       "t2,10:00:00,10:00:00,2,1,\nt2,10:20:00,10:20:00,9,2,\n",
     "calendar": "service_id,monday,tuesday,wednesday,thursday,friday,saturday,sunday,start_date,end_date\nco,1,1,1,1,1,1,1,20260101,20271231\n",
     "calendar_dates": "service_id,date,exception_type\nsw,20261225,1\nco,20261226,2\n"}
    baza.update(t)
    with zipfile.ZipFile(path, "w") as z:
        for n, s in baza.items(): z.writestr(n + ".txt", "\ufeff" + s)

class T(unittest.TestCase):
    def setUp(s):
        s.d = Path(tempfile.mkdtemp()); s.z = s.d / "a.zip"; gtfs(s.z)
    def uruchom(s, teraz, **cfg):
        c = {"przystanek": "rzaka", "dni": 3, **cfg}
        (s.d / "c.json").write_text(json.dumps(c), "utf-8")
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            kod = zr.main(["--config", str(s.d/"c.json"), "-k", str(s.d/"p"), "--zip", f"A={s.z}", "--teraz", str(teraz)])
        s.linie = (s.d/"p"/"odjazdy.txt").read_text("utf-8").splitlines() if kod == 0 else []
        return kod, [l.split("|") for l in s.linie[1:-1]]
    def test_kalendarz_noc_i_petla(s):
        _, w = s.uruchom(ep(2026,12,25,0,30))
        got = [(int(x[0]), x[1], x[3]) for x in w]
        s.assertEqual(got, [
            (ep(2026,12,25,1,10), "20261224", "tn"),   # kurs po północy z poprzedniego dnia
            (ep(2026,12,25,8,0), "20261225", "t1"), (ep(2026,12,25,10,0), "20261225", "t2"),
            (ep(2026,12,26,1,10), "20261225", "tn"),   # 26.12 usunięty przez calendar_dates
            (ep(2026,12,27,8,0), "20261227", "t1")])
        s.assertNotIn("tk", [x[3] for x in w])         # przyjazd na pętlę to nie odjazd
        s.assertEqual([x[8] for x in w], ["", "P", "P", "", "P"])
        s.assertEqual(w[0][7], "Prądnik / Biały")
        s.assertTrue(s.linie[0].startswith("#TMPK1|") and "|Rżąka|A|" in s.linie[0])
        s.assertEqual(s.linie[-1], "#KONIEC|5")
    def test_filtry(s):
        t = ep(2026,12,25,0,30)
        s.assertEqual({x[6] for x in s.uruchom(t, linie=["195"])[1]}, {"195"})
        s.assertEqual({x[3] for x in s.uruchom(t, kierunki=["maly plaszow"])[1]}, {"t2"})
        s.assertEqual({x[5] for x in s.uruchom(t, stop_ids=["A:1"])[1]}, {"1"})
        s.assertEqual({x[5] for x in s.uruchom(t, stop_ids=["2"])[1]}, {"2"})
        s.assertEqual(s.uruchom(t, stop_ids=["T:1"])[0], 1)
        s.assertEqual(s.uruchom(t, przystanek="nie ma")[0], 1)
    def test_zmiana_czasu(s):
        for r, m, d in ((2027,3,28), (2027,10,31)):
            _, w = s.uruchom(ep(r,m,d,0,5))
            s.assertIn(ep(r,m,d,8,0), [int(x[0]) for x in w])
        # 25:10 z 27.03: „południe minus 12 h” jest po stronie czasu zimowego, więc 01:10
        _, w = s.uruchom(ep(2027,3,28,0,5)); s.assertEqual(int(w[0][0]), ep(2027,3,28,1,10))
    def test_kilka_przystankow_i_skroty(s):
        t = ep(2026,12,25,0,30)
        kod, w = s.uruchom(t, przystanek="", skroty={"prądnik biały": "Prądnik B."}, przystanki=[
            {"przystanek": "rzaka", "kierunki": ["pradnik"]}, {"przystanek": "nie ma"},
            {"przystanek": "Rżąka", "linie": ["195"]}, {"przystanek": "Rżąka", "nazwa": "Rżąka: do centrum", "dni": 1},
            {"przystanek": "Koniec"}])
        s.assertEqual(kod, 0); p = s.d / "p"
        s.assertEqual((p/"przystanki.txt").read_text("utf-8"),
                      "#PRZ1|4\nrzaka|Rżąka\nrzaka-2|Rżąka\nrzaka-do-centrum|Rżąka: do centrum\nkoniec|Koniec\n")
        s.assertEqual((p/"odjazdy.txt").read_bytes(), (p/"rzaka.txt").read_bytes())
        s.assertEqual({x[9] for x in w if x[7] == "Prądnik Biały"}, {"Prądnik B."})
        d = [l.split("|") for l in (p/"rzaka-2.txt").read_text("utf-8").splitlines()[1:-1]]
        s.assertEqual([(x[3], x[9]) for x in d], [("t2", "")])
        d = (p/"rzaka-do-centrum.txt").read_text("utf-8").splitlines()[1:-1]
        s.assertTrue(d and all(int(x.split("|")[0]) < ep(2026,12,26,0,0) for x in d))
        s.assertTrue((p/"koniec.txt").exists())        # przystanek istnieje, choć stąd nic nie odjeżdża
    def test_cala_siec(s):
        t = ep(2026,12,25,0,30)
        kod, w = s.uruchom(t, wszystkie={"dni": 2}); p = s.d / "p"
        s.assertEqual(kod, 0)
        s.assertEqual((p/"przystanki.txt").read_text("utf-8"), "#PRZ1|1\nrzaka|Rżąka\n")
        spis = (p/"spis.txt").read_text("utf-8").splitlines()
        s.assertEqual(spis, ["#PRZ2|4", "koniec|Koniec|144", "rzaka|Rżąka|144, 195",
                             "rzaka-01|>01|144 → Prądnik Biały", "rzaka-02|>02|144 → Prądnik / Biały, 195 → Mały Płaszów P+R"])
        s.assertEqual(len(w), 5)                       # rzaka.txt dalej ma 3 dni z listy
        d = [l.split("|")[3] for l in (p/"rzaka-02.txt").read_text("utf-8").splitlines()[1:-1]]
        s.assertEqual(d, ["tn", "t2", "tn"])
        for l in spis[1:]:
            x = (p/(l.split("|")[0] + ".txt")).read_text("utf-8").splitlines()
            s.assertTrue(x[0].startswith("#TMPK1|")); s.assertEqual(x[-1], f"#KONIEC|{len(x) - 2}")
    def test_szukaj(s):
        b = io.StringIO()
        with contextlib.redirect_stdout(b): kod = zr.main(["--szukaj", "RZAKA", "--zip", f"T={s.z}"])
        s.assertEqual(kod, 0); o = b.getvalue()
        s.assertIn("T:1\tRżąka\t883-01\t144 -> Prądnik Biały", o); s.assertIn("T:3\tRżąka Szkoła", o); s.assertNotIn("T:S", o)
    def test_uprosc(s):
        s.assertEqual(zr.uprosc("  RŻĄKA  Łąki ŚĆŃÓĘŹ "), "rzaka laki scnoez")
if __name__ == "__main__": unittest.main()
