import csv, io, zipfile, urllib.request, time, collections, datetime as D
from zoneinfo import ZoneInfo
from google.transit import gtfs_realtime_pb2 as g
Z = ZoneInfo("Europe/Warsaw"); B = "https://gtfs.ztp.krakow.pl/"
def get(u):
    return urllib.request.urlopen(urllib.request.Request(B + u, headers={"User-Agent": "tablica-test"}), timeout=60).read()
z = zipfile.ZipFile(io.BytesIO(get("GTFS_KRK_A.zip")))
print({n: z.read(n).split(b"\n", 1)[0].decode("utf-8-sig").strip() for n in z.namelist()})
rd = lambda n: csv.DictReader(io.TextIOWrapper(z.open(n), "utf-8-sig"))
trips = {t["trip_id"]: t for t in rd("trips.txt")}
routes = {r["route_id"]: r["route_short_name"] for r in rd("routes.txt")}
dzis = D.datetime.now(Z).strftime("%Y%m%d"); dow = D.datetime.now(Z).strftime("%A").lower()
svc = set()
if "calendar.txt" in z.namelist():
    svc = {c["service_id"] for c in rd("calendar.txt") if c[dow] == "1" and c["start_date"] <= dzis <= c["end_date"]}
if "calendar_dates.txt" in z.namelist():
    for c in rd("calendar_dates.txt"):
        if c["date"] == dzis: (svc.add if c["exception_type"] == "1" else svc.discard)(c["service_id"])
st = collections.defaultdict(list)
for s in rd("stop_times.txt"):
    if trips[s["trip_id"]]["service_id"] in svc: st[s["trip_id"]].append(s)
for v in st.values(): v.sort(key=lambda s: int(s["stop_sequence"]))
sek = lambda h: sum(int(a) * b for a, b in zip(h.split(":"), (3600, 60, 1)))
hm = lambda s: f"{int(s)//3600:02d}:{int(s)%3600//60:02d}:{int(s)%60:02d}"
P = "13704"
bl = collections.defaultdict(list)
for t, v in st.items():
    b = trips[t].get("block_id")
    if b: bl[b].append((sek(v[0]["departure_time"]), t))
for v in bl.values(): v.sort()
print("kursy dziś", len(st), "z block_id", sum(bool(trips[t].get("block_id")) for t in st))
odj = sorted((sek(v[0]["departure_time"]), t) for t, v in st.items() if v[0]["stop_id"] == P)
prz = sorted((sek(v[-1]["arrival_time"]), t) for t, v in st.items() if v[-1]["stop_id"] == P)
print("odjazdy", len(odj), "przyjazdy kończące", len(prz))
pop = {}
for o, t in odj:
    b = trips[t].get("block_id"); L = bl.get(b, []); i = [k for k, x in enumerate(L) if x[1] == t]
    p = L[i[0] - 1][1] if i and i[0] else None
    pop[t] = p
    if 25200 < o < 50400:
        print(hm(o), routes[trips[t]["route_id"]], t, "block", b, "| poprzedni:", p and (routes[trips[p]["route_id"]], p, "koniec", st[p][-1]["arrival_time"], "stop", st[p][-1]["stop_id"]))
print("z poprzednikiem kończącym na Rżące:", sum(1 for t, p in pop.items() if p and st[p][-1]["stop_id"] == P), "z", len(pop))
pol = D.datetime.now(Z).replace(hour=0, minute=0, second=0, microsecond=0).timestamp()
hist = collections.defaultdict(dict)
KON = time.time() + 40 * 60
while True:
    try:
        m = g.FeedMessage(); m.ParseFromString(get("TripUpdates_A.pb")); vp = g.FeedMessage()
        try: vp.ParseFromString(get("VehiclePositions_A.pb"))
        except Exception as e: print("VP", e)
        poj = {e.vehicle.trip.trip_id: (e.vehicle.vehicle.id or e.vehicle.vehicle.label, e.vehicle.stop_id, e.vehicle.current_status, e.vehicle.timestamp) for e in vp.entity}
        tu = {e.trip_update.trip.trip_id: e.trip_update for e in m.entity if e.HasField("trip_update")}
        now = m.header.timestamp - pol
        print(f"\n--- {hm(now)} kursów {len(tu)} pojazdów {len(poj)}", flush=True)
        for o, t in odj:
            if not now - 900 < o < now + 2700: continue
            u = tu.get(t); dep = None
            if u:
                for s in u.stop_time_update:
                    if s.stop_id == P: dep = s.departure.time or s.arrival.time; break
            p = pop[t]; q = tu.get(p) if p else None; pr = None
            if q:
                for s in q.stop_time_update:
                    if s.stop_id == P: pr = s.arrival.time or s.departure.time
            pl = sek(st[p][-1]["arrival_time"]) if p else None
            a = hm(dep - pol) if dep else "-"; b = hm(pr - pol) if pr else "-"
            pier = u.stop_time_update[0].stop_id if u and u.stop_time_update else None
            print(routes[trips[t]["route_id"]], "plan", hm(o), "ZTP", a, "1.stop", pier, "poj", poj.get(t), "| dojazd plan", pl and hm(pl), "ZTP", b, "poj", poj.get(p), flush=True)
    except Exception as e: print("ERR", repr(e))
    if time.time() > KON: break
    time.sleep(75)
