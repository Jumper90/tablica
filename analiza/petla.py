# Dla całej sieci: kursy, których autobus dojeżdża na pętlę później niż planowy odjazd. Co wtedy podaje ZTP i kiedy naprawdę rusza?
import csv, io, zipfile, urllib.request, time, collections, datetime as D, math, sys
from zoneinfo import ZoneInfo
from google.transit import gtfs_realtime_pb2 as g
Z = ZoneInfo("Europe/Warsaw"); B = "https://gtfs.ztp.krakow.pl/"
get = lambda u: urllib.request.urlopen(urllib.request.Request(B + u, headers={"User-Agent": "tablica-test"}), timeout=60).read()
sek = lambda h: sum(int(a) * b for a, b in zip(h.split(":"), (3600, 60, 1)))
hm = lambda s: "-" if not s else f"{int(s)//3600:02d}:{int(s)%3600//60:02d}:{int(s)%60:02d}"
now0 = D.datetime.now(Z); dzis = now0.strftime("%Y%m%d"); dow = now0.strftime("%A").lower()
pol = now0.replace(hour=0, minute=0, second=0, microsecond=0).timestamp()
par = {}
for G in "AMT":
    z = zipfile.ZipFile(io.BytesIO(get(f"GTFS_KRK_{G}.zip"))); rd = lambda n: csv.DictReader(io.TextIOWrapper(z.open(n), "utf-8-sig"))
    trips = {t["trip_id"]: t for t in rd("trips.txt")}; routes = {r["route_id"]: r["route_short_name"] for r in rd("routes.txt")}
    stops = {s["stop_id"]: (s["stop_name"], float(s["stop_lat"]), float(s["stop_lon"])) for s in rd("stops.txt")}
    svc = {c["service_id"] for c in rd("calendar.txt") if c[dow] == "1" and c["start_date"] <= dzis <= c["end_date"]} if "calendar.txt" in z.namelist() else set()
    for c in (rd("calendar_dates.txt") if "calendar_dates.txt" in z.namelist() else []):
        if c["date"] == dzis: (svc.add if c["exception_type"] == "1" else svc.discard)(c["service_id"])
    f, l = {}, {}
    for s in rd("stop_times.txt"):
        t = s["trip_id"]
        if trips[t]["service_id"] not in svc: continue
        n = int(s["stop_sequence"])
        if t not in f or n < f[t][0]: f[t] = (n, s["stop_id"], sek(s["departure_time"]))
        if t not in l or n > l[t][0]: l[t] = (n, s["stop_id"], sek(s["arrival_time"]))
    bl = collections.defaultdict(list)
    for t in f:
        if trips[t].get("block_id"): bl[trips[t]["block_id"]].append((f[t][2], t))
    ile = rozne = 0
    for v in bl.values():
        v.sort()
        for (_, a), (_, b) in zip(v, v[1:]):
            if l[a][1] == f[b][1]: ile += 1
            elif stops[l[a][1]][0] == stops[f[b][1]][0]: rozne += 1
            else: continue
            par[(G, b)] = dict(we=a, linia=routes[trips[b]["route_id"]], st=f[b][1], sw=l[a][1], plan=f[b][2], przyj=l[a][2], nazwa=stops[f[b][1]], h=[], rusz=None, vis=False)
    print(G, "kursów", len(f), "bloków", len(bl), "par na tym samym słupku", ile, "na innym słupku", rozne, flush=True)
def km(a, b, c, d): return math.hypot((a - c) * 111320, (b - d) * 71500)
KON = time.time() + float(sys.argv[1]) * 60
while time.time() < KON:
    for G in "AMT":
        try:
            m = g.FeedMessage(); m.ParseFromString(get(f"TripUpdates_{G}.pb")); vp = g.FeedMessage(); vp.ParseFromString(get(f"VehiclePositions_{G}.pb"))
        except Exception as e: print("ERR", G, repr(e)); continue
        now = m.header.timestamp - pol
        tu = {e.trip_update.trip.trip_id: e.trip_update for e in m.entity if e.HasField("trip_update")}
        po = {e.vehicle.trip.trip_id: e.vehicle for e in vp.entity}
        for (g_, b), p in par.items():
            if g_ != G or not p["plan"] - 1500 < now < p["plan"] + 2400: continue
            arr = None
            if p["we"] in tu:
                for s in tu[p["we"]].stop_time_update:
                    if s.stop_id == p["sw"]: arr = (s.arrival.time or s.departure.time) - pol if (s.arrival.time or s.departure.time) else None
            u = tu.get(b); dep = None
            if u:
                for s in u.stop_time_update[:2]:
                    if s.stop_id == p["st"]: dep = (s.departure.time or s.arrival.time) - pol; break
            v = po.get(b); od = km(v.position.latitude, v.position.longitude, p["nazwa"][1], p["nazwa"][2]) if v else None
            p["h"].append((now, arr, "brak" if not u else "jest" if dep else "minięty", dep, round(od) if od is not None else None))
            if od is not None and od > 200 and p["vis"] and not p["rusz"]: p["rusz"] = now
            if od is None or od <= 200: p["vis"] = True
    time.sleep(40)
zle = [(k, p) for k, p in par.items() if any(a and a + 60 > p["plan"] for _, a, *_ in p["h"])]
print("\nkursy z dojazdem po planowym odjeździe:", len(zle), "z", sum(1 for p in par.values() if p["h"]))
mx = lambda x: -max(a - x[1]["plan"] for _, a, *_ in x[1]["h"] if a)
bl1, bl2 = [], []
for k, p in zle:
    if not p["rusz"]: continue
    pr = [(n, a) for n, a, *_ in p["h"] if a]; n, a = pr[len(pr) // 2]
    if p["rusz"] - n > 90: bl1.append(int(max(a + 60, p["plan"]) - p["rusz"])); bl2.append(int(p["plan"] - p["rusz"]))
print("prognoza z połowy obserwacji minus rzeczywisty odjazd [s], n =", len(bl1)); print("  z dojazdu:", sorted(bl1)); print("  sam plan :", sorted(bl2))
for (G, b), p in sorted(zle, key=mx)[:22]:
    print(f"\n{G} {p['linia']} {p['nazwa'][0]} plan {hm(p['plan'])} przyjazd plan {hm(p['przyj'])} RUSZYŁ {hm(p['rusz'])}")
    print("  " + "  ".join(f"[{hm(n)} doj {hm(a)} {s} {hm(d)} {o}m]" for n, a, s, d, o in p["h"][::2]))
