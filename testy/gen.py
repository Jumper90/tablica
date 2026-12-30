"""Tworzy pliki TripUpdates oficjalną biblioteką gtfs-realtime-bindings."""
import random, sys
from google.transit import gtfs_realtime_pb2 as g
T0 = 1798200000
def feed(ts=T0):
    f = g.FeedMessage(); f.header.gtfs_realtime_version = "2.0"; f.header.incrementality = 0; f.header.timestamp = ts; return f
def tu(f, trip, stus, sd="", rel=None, delay=None, deleted=False, veh=True):
    e = f.entity.add(); e.id = f"e{len(f.entity)}"
    if deleted: e.is_deleted = True
    u = e.trip_update; u.trip.trip_id = trip; u.trip.route_id = "r"
    if sd: u.trip.start_date = sd
    if rel is not None: u.trip.schedule_relationship = rel
    if veh: u.vehicle.id = "HL001"; u.vehicle.label = "Żółty"
    u.timestamp = T0
    if delay is not None: u.delay = delay
    for s in stus:
        x = u.stop_time_update.add()
        if "seq" in s: x.stop_sequence = s["seq"]
        if "stop" in s: x.stop_id = s["stop"]
        for k, m in (("a", x.arrival), ("d", x.departure)):
            if k + "t" in s: m.time = s[k + "t"]
            if k + "d" in s: m.delay = s[k + "d"]; m.uncertainty = 30
        if "rel" in s: x.schedule_relationship = s["rel"]
f = feed()
for i in range(200): tu(f, f"obcy{i}", [dict(seq=j, stop=str(j), at=T0 + 60 * j) for j in range(random.Random(i).randrange(0, 25))])
tu(f, "czas", [dict(seq=2, stop="x", dt=T0), dict(seq=5, stop="100", at=T0 + 700, dt=T0 + 720)])
tu(f, "delay", [dict(seq=5, stop="100", ad=-60, dd=-90)])
tu(f, "prop", [dict(seq=1, stop="x", dd=120), dict(seq=2, stop="y", rel=1), dict(seq=3, stop="z", dd=240)])
tu(f, "prop_nodata", [dict(seq=1, stop="x", dd=120), dict(seq=3, stop="z", rel=2)])
tu(f, "trip_delay", [], delay=300)
tu(f, "pominiety", [dict(seq=5, stop="100", rel=1)])
tu(f, "odwolany", [], rel=3)
tu(f, "usuniety_kurs", [], rel=7)
tu(f, "encja_del", [dict(seq=5, stop="100", dt=T0 + 999)], deleted=True)
tu(f, "tram", [dict(stop="s_1", at=T0 + 10), dict(stop="100", at=T0 + 650)])
tu(f, "petla", [dict(seq=0, stop="100", at=T0 + 60)])
tu(f, "petla_pozno", [dict(seq=0, stop="100", at=T0 + 60, dt=T0 + 900)])
tu(f, "minal", [dict(seq=9, stop="q", at=T0 + 100)])
tu(f, "glupota", [dict(seq=5, stop="100", dt=T0 + 90000)])
tu(f, "dwa_dni", [dict(seq=5, stop="100", dt=T0 + 660)])
tu(f, "dwa_dni_data", [dict(seq=5, stop="100", dd=60)], sd="20261226")
tu(f, "x" * 100, [dict(seq=5, stop="100", dt=T0)])
tu(f, "dwa_razy", [dict(seq=2, stop="100", dt=T0 + 100), dict(seq=9, stop="100", dt=T0 + 2000)])
d = f.SerializeToString()
# Nieznane pola (rozszerzenia) różnych typów na końcu pliku trzeba umieć pominąć.
d += b"\xc2\x3e\x03abc" + b"\xc8\x3e\x96\x01" + b"\xcd\x3e1234" + b"\xd1\x3e12345678"
open(sys.argv[1] + "/a.pb", "wb").write(d)
f = feed(T0 + 30); tu(f, "delay", [dict(seq=5, stop="100", dd=30)]); open(sys.argv[1] + "/b.pb", "wb").write(f.SerializeToString())
f = feed(); 
for i in range(1500): tu(f, f"20261223_1_{131219029+i}_{i%40}", [dict(seq=j, stop=str(8000+j), at=T0+60*j, dt=T0+60*j) for j in range(25)])
open(sys.argv[1] + "/duzy.pb", "wb").write(f.SerializeToString())
