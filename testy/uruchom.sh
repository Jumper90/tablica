#!/bin/sh
# Wymaga: python3, g++, pip install gtfs-realtime-bindings
set -e
cd "$(dirname "$0")/.."
T=$(mktemp -d)
python3 -m unittest testy/test_rozklad.py
python3 testy/gen.py "$T"
python3 - "$T" <<'P'
import sys; sys.path[:0] = ["testy"]
import test_rozklad as t, json, pathlib
d = pathlib.Path(sys.argv[1]); t.gtfs(d/"g.zip"); (d/"c.json").write_text(json.dumps({"przystanek": "rzaka", "dni": 3}))
t.zr.main(["--config", str(d/"c.json"), "-k", str(d/"pub"), "--zip", f"A={d/'g.zip'}", "--teraz", str(t.ep(2026,12,25,0,30))])
P
g++ -std=c++11 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover -I program/include testy/test_parser.cpp -o "$T/test"
"$T/test" "$T" "$T/pub/odjazdy.txt"
# Klapki sprawdzamy prawdziwą biblioteką ekranu: LOVYANGFX=katalog_z_LovyanGFX testy/uruchom.sh
if [ -n "$LOVYANGFX" ]; then
  F="-std=gnu++17 -O1 -g -fsanitize=address,undefined -DLGFX_LINUX_FB -I$LOVYANGFX/src -Iprogram/include"
  mkdir "$T/o"
  for f in $(find "$LOVYANGFX/src/lgfx" -name '*.cpp' -o -name '*.c' | grep -vE '/platforms/(esp|arduino|sdl|opencv|rp2|samd|spresense|stm32)'); do
    o="$T/o/$(echo "$f" | md5sum | cut -c1-12).o"
    case "$f" in *.c) gcc -O2 -DLGFX_LINUX_FB "-I$LOVYANGFX/src" -c "$f" -o "$o";; *) g++ -std=gnu++17 -O2 -DLGFX_LINUX_FB "-I$LOVYANGFX/src" -c "$f" -o "$o";; esac
  done
  g++ $F testy/test_klapki.cpp "$T"/o/*.o -o "$T/klapki" -lpthread
  "$T/klapki" testy/kierunki.txt
else
  echo "Klapki pominięte: podaj LOVYANGFX=katalog biblioteki"
fi
