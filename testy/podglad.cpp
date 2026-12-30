// Rysuje ekran na PC tym samym kodem co na urządzeniu.
// podglad KATALOG < scenariusz    wiersze: "= nazwa [!wifi|!live|!start]" nowy ekran, "+ sekundy" przewija czas,
// "czas_s|linia|kierunek|skrót|stan|opóźnienie_s" odjazd, "@ ms krok" zapisuje klatki, "zwykly" rysuje dawny wygląd.
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <chrono>
#include <iostream>
#include <string>
#include <vector>
#include "klapki.h"
using namespace tab;
static LGFX_Sprite s;
static int nr = 0;
static std::string kat;
static void zapisz() {
  char n[200]; snprintf(n, sizeof n, "%s/%04d.ppm", kat.c_str(), nr++);
  FILE* f = fopen(n, "wb"); fprintf(f, "P6\n320 240\n255\n");
  for (int y = 0; y < 240; y++) for (int x = 0; x < 320; x++) { auto c = s.readPixelRGB(x, y); fputc(c.r, f); fputc(c.g, f); fputc(c.b, f); }
  fclose(f);
}
int main(int, char** v) {
  setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1); tzset(); kat = v[1];
  static Lista l; s.setColorDepth(16); s.createSprite(320, 240);
  static Ekran e(s); static Klapki k(s, e);
  int64_t t = 1798200000; uint32_t ms = 0xFFFFF000u; Status st; e.start(); k.start();   // zegar ms zaraz się przekręci
  std::string w; int kurs = 0;
  while (std::getline(std::cin, w)) {
    if (w[0] == '=') {
      auto ma = [&](const char* x) { return w.find(x) != std::string::npos; };
      l.zacznij(); l.n = 0; st = Status(); st.wifi = !ma("!wifi") && !ma("!start"); st.czas = !ma("!start"); st.zywe = ma("!live") ? t - 600 : t;
      l.utworzony = st.czas ? t - 60 : 0; l.wazny = t + 99999;
      snprintf(l.nazwa, sizeof l.nazwa, "%s", w.substr(2, w.find('!') == std::string::npos ? 99 : w.find('!') - 3).c_str());
      continue;
    }
    if (w[0] == '+') { t += atoi(w.c_str() + 1); st.zywe = t; continue; }
    if (w == "dotyk") { k.dalej(ms); continue; }
    if (w == "zwykly") { e.odswiez(); e.rysuj(l, st, t); zapisz(); k.start(); continue; }
    if (w[0] == '@') {
      int ile, krok; sscanf(w.c_str() + 1, "%d %d", &ile, &krok);
      k.ustaw(l, st, t, ms);
      if (!krok) { while (k.animuj(ms)) ms += 17; zapisz(); }
      else for (int i = 0; i < ile; i += krok) { k.animuj(ms); zapisz(); ms += krok; }
      continue;
    }
    std::vector<std::string> p(1); for (char z : w) if (z == '|') p.emplace_back(); else p.back() += z;
    char b[300]; snprintf(b, sizeof b, "%lld|20261225|A|t%d|3|1|%s|%s||%s", (long long)t + atoi(p[0].c_str()), kurs++, p[1].c_str(), p[2].c_str(), p[3].c_str());
    l.wiersz(b, t); Odjazd& o = l.o[l.n - 1]; o.stan = (Stan)atoi(p[4].c_str()); o.zywy = o.plan + atoi(p[5].c_str()); o.kiedy = t;
  }
  // Ile kosztuje samo liczenie, gdy rusza się wszystko naraz.
  uint32_t kl = 0; auto a = std::chrono::steady_clock::now();
  for (int r = 0; r < 50; r++) { l.n = 0; for (int i = 0; i < 3; i++) { char b[200]; snprintf(b, 200, "%lld|20261225|A|z%d|3|1|%d|%s||", (long long)t + 600 * i + 60, kurs++, 100 + (r * 37 + i) % 800, r & 1 ? "Mydlniki Wapien." : "Bieżanów Potrzas"); l.wiersz(b, t); }
    k.ustaw(l, st, t, ms); while (k.animuj(ms)) { ms += 13; kl++; } }
  double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - a).count();
  fprintf(stderr, "klatek %u, średnio %.0f us na PC; Klapki %zu B, Lista %zu B\n", kl, us / kl, sizeof(Klapki), sizeof(Lista));
}
