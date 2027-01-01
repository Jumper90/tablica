// Udaje wyświetlacz (pamięć obrazu, MADCTL, kierunek skanowania) i sprawdza, czy obraz wychodzi prosto i w dobrych kolorach.
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <lgfx/v1/Bus.hpp>
#include <lgfx/v1/misc/pixelcopy.hpp>
#include <cstdio>
#include <string>
#include <vector>
#include "panele.h"
#include "ekran.h"
#include "klapki.h"
using namespace lgfx;
struct Szklo { const char* n; int kol, wie; bool mvDziala, lustro, bgr; };
struct Udawany : public Bus_NULL {
  Szklo g; std::vector<uint16_t> ram; uint8_t mad = 0, b6 = 0; int cmd = 0; std::vector<uint8_t> par;
  int xs = 0, xe = 0, ys = 0, ye = 0, x = 0, y = 0, hi = -1;
  std::vector<uint8_t> dma;
  explicit Udawany(Szklo s) : g(s), ram(s.kol * s.wie, 0x1234) {}
  bus_type_t busType() const override { return bus_spi; }
  bool init() override { return true; }
  uint8_t* getDMABuffer(uint32_t n) override { dma.resize(n + 8); return dma.data(); }
  bool writeCommand(uint32_t d, uint_fast8_t) override { cmd = d & 255; par.clear(); hi = -1; if (cmd == 0x2C) { x = xs; y = ys; } return true; }
  void bajt(uint8_t b) {
    if (cmd == 0x2C) {
      if (hi < 0) { hi = b; return; }
      uint16_t k = hi << 8 | b; hi = -1;
      int c = x, r = y; if (g.mvDziala && (mad & 0x20)) std::swap(c, r);
      if (c >= g.kol) c %= g.kol;
      if (mad & 0x40) c = g.kol - 1 - c;
      if (r < g.wie) { if (mad & 0x80) r = g.wie - 1 - r; ram[r * g.kol + c] = k; }
      if (++x > xe) { x = xs; if (++y > ye) y = ys; }
      return;
    }
    par.push_back(b); size_t n = par.size();
    if (cmd == 0x36 && n == 1) mad = b;
    if (cmd == 0xB6 && n == 2) b6 = b;
    if (cmd == 0x2A && n == 4) { xs = par[0] << 8 | par[1]; xe = par[2] << 8 | par[3]; }
    if (cmd == 0x2B && n == 4) { ys = par[0] << 8 | par[1]; ye = par[2] << 8 | par[3]; }
  }
  void writeData(uint32_t d, uint_fast8_t b) override { for (int i = 0; i < b; i += 8) bajt(d >> i); }
  void writeDataRepeat(uint32_t d, uint_fast8_t b, uint32_t n) override { while (n--) writeData(d, b); }
  void writePixels(pixelcopy_t* p, uint32_t n) override { std::vector<uint8_t> t(n * 3 + 8); p->fp_copy(t.data(), 0, n, p); writeBytes(t.data(), n * (p->dst_bits >> 3), true, false); }
  void writeBytes(const uint8_t* d, uint32_t n, bool, bool) override { while (n--) bajt(*d++); }
  void addDMAQueue(const uint8_t* d, uint32_t n) override { writeBytes(d, n, true, true); }
  // Obraz widziany na szkle, dłuższy bok poziomo.
  std::vector<uint16_t> widok(bool obroc) {
    std::vector<uint16_t> w(320 * 240);
    for (int r = 0; r < g.wie; r++) for (int c = 0; c < g.kol; c++) {
      uint16_t k = ram[r * g.kol + c];
      if (!!(mad & 8) != g.bgr) k = (k & 0x07E0) | (k >> 11) | (k << 11);
      int a = g.lustro ? g.kol - 1 - c : c, b = b6 & 0x40 ? g.wie - 1 - r : r, X, Y;
      if (g.kol == 320) { X = a; Y = b; } else { X = b; Y = 239 - a; }
      if (obroc) { X = 319 - X; Y = 239 - Y; }
      w[Y * 320 + X] = k;
    }
    return w;
  }
};
static void ppm(const std::string& n, const std::vector<uint16_t>& w) {
  FILE* f = fopen(n.c_str(), "wb"); fprintf(f, "P6\n320 240\n255\n");
  for (auto k : w) { fputc((k >> 11) * 255 / 31, f); fputc((k >> 5 & 63) * 255 / 63, f); fputc((k & 31) * 255 / 31, f); }
  fclose(f);
}
struct Urz : public LGFX_Device { void p(Panel_Device* x) { setPanel(x); } };
template <class G> static void rysuj(G& g, int co) {
  static tab::Lista l; l.zacznij(); l.n = 0; l.utworzony = 1798200000 - 60; l.wazny = 1799200000; snprintf(l.nazwa, sizeof l.nazwa, "Rżąka");
  tab::Ekran* e = new tab::Ekran(g); e->start();
  if (co == 0) { e->komunikat("Ustawienia (ekran 1/6)", "1. Połącz telefon z siecią Tablica-MPK", "    hasło: 12345678", "2. Otworzy się strona. Jeśli nie: 192.168.4.1", "WIFI:T:WPA;S:Tablica-MPK;P:12345678;;"); return; }
  char b[200]; int64_t t = 1798200000;
  for (int i = 0; i < 3; i++) { snprintf(b, sizeof b, "%lld|20261225|A|t%d|3|1|%s|%s||", (long long)t + 65 + 600 * i, i, i == 1 ? "195" : "144", i == 1 ? "Mały Płaszów P+R" : "Prądnik Biały"); l.wiersz(b, t); }
  tab::Status st; st.wifi = st.czas = true; st.zywe = t;
  if (co == 2) { e->odswiez(); e->rysuj(l, st, t); return; }
  tab::Klapki* k = new tab::Klapki(g, *e); uint32_t ms = 1000; k->start(); k->ustaw(l, st, t, ms); while (k->animuj(ms)) ms += 17;
}
int main(int, char** v) {
  setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1); tzset();
  Szklo szkla[] = {{"zwykly", 240, 320, true, true, true}, {"poziomy", 320, 240, true, false, false}, {"poziomy-lustro", 320, 240, true, true, false}, {"bez-MV", 240, 320, false, true, false}, {"ST7789", 240, 320, true, false, true}};
  for (int co = 0; co < 3; co++) {
    LGFX_Sprite s; s.setColorDepth(16); s.createSprite(320, 240); rysuj(s, co);
    std::vector<uint16_t> wz(320 * 240); for (int i = 0; i < 320 * 240; i++) { uint16_t k = ((uint16_t*)s.getBuffer())[i]; wz[i] = k >> 8 | k << 8; }
    ppm(std::string(v[1]) + "/wzor" + char('0' + co) + ".ppm", wz);
    for (auto& g : szkla) { printf("%d %-15s", co, g.n);
      for (int w = 0; w < tab::WERSJE_EKRANU; w++) {
        Udawany bus(g); tab::Panele p; auto pan = p.wybierz(w); auto c = pan->config(); c.pin_cs = -1; pan->config(c); pan->setBus(&bus);
        Urz* u = new Urz; u->p(pan); u->init(); u->setRotation(1); rysuj(*u, co); u->endWrite();
        bool a = bus.widok(false) == wz, b = bus.widok(true) == wz;
        printf(" %d:%s", w + 1, a ? "PROSTO" : b ? "do-gory-nogami" : "-");
        if (co == 0) ppm(std::string(v[1]) + "/" + g.n + "_" + char('1' + w) + ".ppm", bus.widok(false));
      } puts(""); }
  }
}
