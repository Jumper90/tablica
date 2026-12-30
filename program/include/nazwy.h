// Dopasowanie nazwy kierunku do liczby klapek. Bez Arduino, testowane na PC.
#pragma once
#include <stdio.h>
#include <string.h>

namespace tab {

inline int liter(const char* s) { int n = 0; for (; *s; s++) if (((uint8_t)*s & 0xC0) != 0x80) n++; return n; }

// Kolejność: pełna nazwa, skrót z config.json, skracanie typowych słów, na końcu ucięcie z kropką.
inline void zmiesc(const char* pelna, const char* skrot, int max, char* w, size_t poj) {
  static const char* SLOWA[][2] = {
      {" Pętla", ""}, {"Zajezdnia ", "Zaj. "}, {"Cmentarz ", "Cm. "}, {"Dworzec ", "Dw. "}, {"Osiedle ", "Os. "}, {"Plac ", "Pl. "},
      {"Rondo ", "R. "}, {" Południe", " Płd."}, {" Północ", " Płn."}, {" Zachód", " Zach."}, {" Wschód", " Wsch."}, {" Główny", " Gł."},
      {" Kapliczka", " Kapl."}, {" Osiedle", " Os."}, {" Centrum", " Centr."}, {" P+R", ""}, {"Szpital ", "Szp. "}, {"Prądnik ", "Prąd. "}};
  snprintf(w, poj, "%s", pelna);
  if (char* p = strstr(w, " przez:")) *p = 0;
  if (liter(w) <= max) return;
  if (skrot && *skrot && liter(skrot) <= max) { snprintf(w, poj, "%s", skrot); return; }
  for (auto& z : SLOWA) {
    char* p = strstr(w, z[0]);
    if (!p || (z[0][0] != ' ' && p != w)) continue;
    size_t a = strlen(z[0]), b = strlen(z[1]);
    memmove(p + b, p + a, strlen(p + a) + 1);   // skrót nigdy nie jest dłuższy od słowa
    memcpy(p, z[1], b);
    if (liter(w) <= max) return;
  }
  char* p = w;
  for (int n = 0; *p && n < max - 1; n++) { p++; while (((uint8_t)*p & 0xC0) == 0x80) p++; }
  while (p > w && (p[-1] == ' ' || p[-1] == '.' || p[-1] == '-' || p[-1] == ',')) p--;
  strcpy(p, ".");
}
}  // namespace tab
