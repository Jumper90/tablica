// Wygląd „klapki”: 3 odjazdy na czarnych klapkach, które przerzucają się przy zmianie.
// Bez bufora całego ekranu. Każda klapka powstaje w małym buforze (1,6 KB) i od razu idzie na ekran.
#pragma once
#include "ekran.h"
#include "litery.h"
#include "nazwy.h"

namespace tab {

class Klapki {
 public:
  static constexpr int ODJ = 3, LINIA = 3, CZAS = 7, KIER = 16, ZEGAR = 5;
  static constexpr int W_RZEDZIE = LINIA + CZAS + KIER, ILE = ODJ * W_RZEDZIE + ZEGAR;
  static constexpr int RZEDY = 42, RZAD = 67;   // pasek z nazwą 28, nagłówki 13, potem 3 odjazdy po 64 piksele z odstępem 3
  static constexpr uint32_t LITERA_MS = 100;    // jedno przerzucenie klapki

  static constexpr int STRON = 3;
  static constexpr uint32_t WROC_MS = 15000;

  Klapki(lgfx::LovyanGFX& g, Ekran& e) : g_(g), e_(e) {}

  void start() {
    int n = 0;
    for (const char* s = ZNAKI; *s;) kody_[n++] = kod(s);
    for (int st = 0; st < 2; st++)
      for (int a = 0; a < 16; a++) {
        const int* t = TLA[st];
        kol_[st][GORA][a] = miesz(t, a, 100); kol_[st][DOL][a] = miesz(t, a, 84);
        kol_[st][CIEN][a] = miesz(t, a, 58); kol_[st][ZAWIAS][a] = miesz(t, a, 34);
      }
    rama_ = lgfx::swap565(0x3A, 0x40, 0x47);
    g_.fillScreen(RAMA);
    e_.tekst("Odjazd", 312, 34, 100, e_.mala(), SZARY, RAMA, textdatum_t::middle_right);
    for (int i = 0; i < ILE; i++) { cel_[i] = Cel(); klatka(i, 0, 0, 0, 0, 0); }
    for (auto& x : skrot_) x = 0;
    strona_ = 0;
    for (auto& x : kto_) x = 0;
  }

  // Dotknięcie: następne 3 odjazdy, potem kolejne 3, potem znów pierwsze. Samo wraca po 15 s.
  void dalej(uint32_t ms) { strona_ = (strona_ + 1) % STRON; powrot_ = ms + WROC_MS; }

  // Ustala, co ma być na klapkach. Szybkie, nic nie rysuje poza opisami, które się zmieniły.
  // Wołane pod blokadą listy, więc opisy rysujemy dopiero w animuj().
  void ustaw(const Lista& l, const Status& st, int64_t teraz, uint32_t ms) {
    char b[96];
    if (st.czas) godzina(teraz, b); else strcpy(b, "     ");
    pisz(ODJ * W_RZEDZIE, ZEGAR, b, 0, false, ms);

    int w[ODJ * STRON], m = st.czas ? l.najblizsze(teraz, w, ODJ * STRON) : 0;
    if (strona_ && ((int32_t)(ms - powrot_) >= 0 || m <= strona_ * ODJ)) strona_ = 0;
    const int od = strona_ * ODJ;
    if (strona_) snprintf(pas_, sizeof pas_, "Odjazdy %d-%d", od + 1, od + ODJ); else strcpy(pas_, "Linia i kierunek");

    alarm_ = false;
    if (st.czujnik >= 0) snprintf(nagl_, sizeof nagl_, "Światło %d, dane: ZTP", st.czujnik);
    else if (st.czas && !st.wifi) { strcpy(nagl_, "! Brak Wi-Fi"); alarm_ = true; }
    else if (st.czas && l.wazny && teraz > l.utworzony + 36 * 3600) { strcpy(nagl_, "! Stary rozkład"); alarm_ = true; }
    else if (st.czas && st.zywe && teraz - st.zywe > ZYWE_WAZNE) { strcpy(nagl_, "! Brak danych live"); alarm_ = true; }
    else if (strona_) strcpy(nagl_, "Następne odjazdy");
    else snprintf(nagl_, sizeof nagl_, "%s", l.nazwa[0] ? l.nazwa : "Tablica odjazdów");

    for (int i = 0; i < ODJ; i++) {
      if (od + i < m) odjazd(i, l.o[w[od + i]], teraz, ms);
      else napis(i, m ? "" : info(i, l, st), ms);
    }
  }

  // Rysuje kolejną klatkę. Zwraca prawdę, dopóki coś się rusza.
  bool animuj(uint32_t ms) {
    opisy();
    bool ruch = false;
    g_.startWrite();
    for (int i = 0; i < ILE; i++) {
      Cel& c = cel_[i];
      if (!c.n) continue;
      ruch = true;
      int32_t t = (int32_t)(ms - c.start);
      if (t < 0) continue;
      int k = t / (int)LITERA_MS;
      if (k >= c.n) {
        c.jest = c.droga[c.n - 1]; c.styl = c.stylCel; c.n = 0; c.faza = 255;
        klatka(i, c.jest, c.jest, c.styl, c.styl, 0);
        continue;
      }
      int f = (t % (int)LITERA_MS) * 8 / (int)LITERA_MS;
      if (c.faza == (uint8_t)(k * 8 + f)) continue;    // ta sama klatka już jest na ekranie
      c.faza = k * 8 + f;
      klatka(i, k ? c.droga[k - 1] : c.jest, c.droga[k], k ? c.stylCel : c.styl, c.stylCel, f);
    }
    g_.endWrite();
    return ruch;
  }

 private:
  enum Pol { GORA, DOL, CIEN, ZAWIAS };
  struct Cel {
    uint8_t jest = 0, styl = 0, stylCel = 0, n = 0, faza = 255, droga[4] = {0, 0, 0, 0};
    uint32_t start = 0;
  };
  static constexpr uint32_t RAMA = 0x3A4047u, BIALY = 0xFFFFFFu, CZARNY = 0x000000u, SZARY = 0xD5DBE1u,
                            ZIELONY = 0x7CF0A2u, CZERWONY = 0xFFB0A6u;
  static constexpr int TLA[2][3] = {{26, 26, 29}, {158, 22, 22}};   // zwykła klapka, odwołany kurs

  lgfx::LovyanGFX& g_;
  Ekran& e_;
  Cel cel_[ILE];
  uint16_t kody_[ILE_ZNAKOW];
  uint16_t kol_[2][4][16], rama_ = 0, buf_[DUZE_W * DUZE_H];
  uint32_t skrot_[ODJ + 2], powrot_ = 0;
  int strona_ = 0;
  uint64_t kto_[ODJ];
  char nagl_[64] = "", pas_[40] = "", op1_[ODJ][24] = {{0}}, op2_[ODJ][24] = {{0}};
  uint8_t opStyl_[ODJ] = {0};
  bool alarm_ = false;

  static uint16_t miesz(const int* t, int a, int jas) {
    int c[3];
    for (int i = 0; i < 3; i++) c[i] = (t[i] * (15 - a) + 255 * a) / 15 * jas / 100;
    if (jas == 84) for (int i = 0; i < 3; i++) c[i] = (t[i] * 70 / 100 * (15 - a) + 250 * a) / 15;   // dół: ciemniejsze tło, litera nadal biała
    return lgfx::swap565(c[0], c[1], c[2]);
  }
  static uint16_t kod(const char*& s) {
    uint8_t a = *s++;
    if (a < 0x80) return a;
    uint32_t k = a >= 0xE0 ? a & 15 : a & 31;
    while (((uint8_t)*s & 0xC0) == 0x80) k = k << 6 | ((uint8_t)*s++ & 63);
    return (uint16_t)k;
  }
  uint8_t znak(const char*& s) const {
    uint16_t k = kod(s);
    if (k >= 'a' && k <= 'z') k -= 32;
    else if (k == 0xF3) k = 0xD3;
    else if ((k >= 0x100 && k < 0x138) || (k >= 0x14A && k < 0x178)) k &= ~1;       // ą ć ę ś → wielkie
    else if ((k >= 0x139 && k < 0x149) || (k >= 0x179 && k < 0x17F)) k -= !(k & 1); // ł ń ź ż → wielkie
    else if (k == 0x2212 || k == 0x2013) k = '-';
    for (int i = 0; i < ILE_ZNAKOW; i++) if (kody_[i] == k) return i;
    return 0;
  }
  static void godzina(int64_t t, char* b) {
    time_t x = (time_t)t; struct tm c; localtime_r(&x, &c);
    snprintf(b, 8, "%02d:%02d", c.tm_hour % 24, c.tm_min % 60);
  }

  // Miejsce klapki na ekranie.
  static void miejsce(int i, int& x, int& y, bool& duza) {
    if (i >= ODJ * W_RZEDZIE) { x = 217 + (i - ODJ * W_RZEDZIE) * SREDNIE_W; y = 0; duza = false; return; }
    int r = i / W_RZEDZIE, k = i % W_RZEDZIE, y0 = RZEDY + r * RZAD;
    duza = k < LINIA + CZAS;
    y = duza ? y0 : y0 + DUZE_H;
    x = k < LINIA ? 8 + k * DUZE_W : duza ? 158 + (k - LINIA) * DUZE_W : 8 + (k - LINIA - CZAS) * SREDNIE_W;
  }

  void pisz(int od, int ile, const char* s, int styl, bool przelot, uint32_t ms) {
    for (int k = 0; k < ile; k++) {
      uint8_t z = *s ? znak(s) : 0;
      Cel& c = cel_[od + k];
      uint8_t cel = c.n ? c.droga[c.n - 1] : c.jest, stylCel = c.n ? c.stylCel : c.styl;
      if (cel == z && stylCel == styl) continue;
      if (c.n) {                                   // zmiana w trakcie ruchu: ruszamy od tego, co widać
        int32_t t = (int32_t)(ms - c.start);
        int nr = t < 0 ? 0 : t / (int)LITERA_MS;
        if (nr) { c.jest = c.droga[(nr < c.n ? nr : c.n) - 1]; c.styl = c.stylCel; }
      }
      c.n = 0;
      if (przelot && z) {                          // po drodze dwie lub trzy poprzednie litery z bębna
        for (int p = 2 + (od + k + z) % 2; p > 0; p--) c.droga[c.n++] = (uint8_t)((z + ILE_ZNAKOW - p) % ILE_ZNAKOW);
      }
      c.droga[c.n++] = z;
      c.stylCel = styl; c.faza = 255;
      c.start = ms + (przelot ? (od / W_RZEDZIE) * 90 + k * 22 : 0);
    }
  }

  void napis(int i, const char* s, uint32_t ms) {
    int od = i * W_RZEDZIE;
    kto_[i] = 0; op1_[i][0] = op2_[i][0] = 0; opStyl_[i] = 0;
    pisz(od, LINIA + CZAS, "", 0, false, ms);
    pisz(od + LINIA + CZAS, KIER, s, 0, true, ms);
  }
  static const char* info(int i, const Lista& l, const Status& st) {
    if (st.czas && l.utworzony) return i == 0 ? "Brak odjazdów" : i == 1 ? "w ciągu 8 godzin" : "";
    if (i != 1) return i ? "dane: ZTP Kraków" : "Tablica odjazdów";
    return !st.wifi ? "Łączę z Wi-Fi" : !st.czas ? "Ustawiam zegar" : "Pobieram rozkład";
  }

  void odjazd(int i, const Odjazd& x, int64_t teraz, uint32_t ms) {
    char b[80], czas[24], plan[8];
    uint64_t kto = (x.kurs ^ ((uint64_t)x.dzien << 20) ^ x.nr) | 1;
    bool nowy = kto != kto_[i];                    // ten sam kurs: klapki przeskakują od razu, bez przelatywania liter
    kto_[i] = kto;
    int od = i * W_RZEDZIE, styl = 0;
    godzina(x.plan, plan);
    if (x.stan == ODWOLANY || x.stan == POMINIETY) {
      strcpy(b, x.stan == ODWOLANY ? "Odwoł." : "Omija"); styl = 1;
      strcpy(op1_[i], "planowo"); snprintf(op2_[i], sizeof op2_[i], "%s", plan);
    } else {
      int64_t s = x.czas() - teraz;
      const char* t = x.stan == NA_ZYWO ? "" : "~";
      if (s < 30) snprintf(b, sizeof b, "%steraz", t);
      else if (s < 3600) snprintf(b, sizeof b, "%s%d min", t, (int)(s / 60) ? (int)(s / 60) : 1);
      else { char h[8]; godzina(x.czas(), h); snprintf(b, sizeof b, "%s%s", t, h); }
      if (x.stan == NA_ZYWO) {
        strcpy(op1_[i], "na żywo");
        int m = (int)((x.zywy - x.plan) / 60);
        if (m) snprintf(op2_[i], sizeof op2_[i], m > 0 ? "+%d min" : "−%d min", m > 0 ? m : -m); else strcpy(op2_[i], "o czasie");
      } else { strcpy(op1_[i], "z rozkładu"); snprintf(op2_[i], sizeof op2_[i], "%s", plan); }
    }
    opStyl_[i] = styl ? 2 : x.stan == NA_ZYWO ? 1 : 0;
    int puste = CZAS - liter(b);
    snprintf(czas, sizeof czas, "%*s%.16s", puste > 0 ? puste : 0, "", b);
    pisz(od, LINIA, x.linia, 0, nowy, ms);
    pisz(od + LINIA, CZAS, czas, styl, nowy, ms);
    zmiesc(x.kierunek, x.skrot, KIER, b, sizeof b);
    pisz(od + LINIA + CZAS, KIER, b, 0, nowy, ms);
  }

  bool zmiana(int i, const char* a, const char* b, int c) {
    uint32_t h = (rt::fnv32(b, rt::fnv32(a) * 31 + c)) | 1;
    if (skrot_[i] == h) return false;
    skrot_[i] = h;
    return true;
  }
  void opisy() {
    if (zmiana(ODJ + 1, pas_, "", 0)) {
      g_.fillRect(0, SREDNIE_H, 200, RZEDY - SREDNIE_H, RAMA);
      e_.tekst(pas_, 8, 34, 190, e_.mala(), SZARY, RAMA, textdatum_t::middle_left);
      skrot_[ODJ] = 0;                             // tło napisu zachodzi na pasek u góry, więc pasek rysujemy po nim
    }
    if (zmiana(ODJ, nagl_, "", alarm_)) {
      uint32_t t = alarm_ ? BIALY : RAMA;          // kłopot: biały pasek, czarne litery i wykrzyknik
      g_.fillRect(0, 0, 213, SREDNIE_H, t);
      e_.tekst(nagl_, 8, 14, 200, e_.srednia(), alarm_ ? CZARNY : BIALY, t, textdatum_t::middle_left);
    }
    for (int i = 0; i < ODJ; i++) {
      if (!zmiana(i, op1_[i], op2_[i], opStyl_[i])) continue;
      int y = RZEDY + i * RZAD;
      uint32_t k = opStyl_[i] == 1 ? ZIELONY : opStyl_[i] == 2 ? CZERWONY : SZARY;
      g_.fillRect(76, y, 80, DUZE_H, RAMA);
      int x = 80;
      if (opStyl_[i] == 1) { g_.fillCircle(83, y + 9, 4, g_.color888(k >> 16, k >> 8 & 255, k & 255)); x = 92; }
      e_.tekst(op1_[i], x, y + 9, 154 - x, e_.mala(), k, RAMA, textdatum_t::middle_left);
      e_.tekst(op2_[i], 80, y + 27, 74, e_.mala(), k, RAMA, textdatum_t::middle_left);
    }
  }

  // Jedna klapka. a → b, f = 0..7. Najpierw górna połówka a opada i odsłania b, potem dolna połówka b zakrywa a.
  void klatka(int i, int a, int b, int sa, int sb, int f) {
    int x, y; bool duza;
    miejsce(i, x, y, duza);
    const int w = duza ? DUZE_W : SREDNIE_W, h = duza ? DUZE_H : SREDNIE_H, pol = h / 2, rz = (w + 1) / 2;
    const uint8_t* zr = duza ? DUZE : SREDNIE;
    uint16_t* p = buf_;
    for (int r = 0; r < h; r++) {
      int d = r < pol ? pol - 1 - r : r - pol;     // odległość od zawiasu
      int z, wiersz, c;
      if (f < 4) {
        int q = 4 - f;                             // wysokość opadającej połówki w ćwiartkach
        if (r < pol && f && d * 4 < pol * q) { z = a; c = sa; wiersz = pol - 1 - d * 4 / q; }
        else { z = r < pol && f ? b : a; c = r < pol && f ? sb : sa; wiersz = r; }
      } else {
        int q = f - 3;
        if (r < pol) { z = b; c = sb; wiersz = r; }
        else if (d * 4 < pol * q) { z = b; c = sb; wiersz = pol + d * 4 / q; }
        else { z = a; c = sa; wiersz = r; }
      }
      bool spada = f && (r < pol ? f < 4 && z == a && wiersz != r : f >= 4 && z == b);
      const uint16_t* k = kol_[c][d == 0 && r >= pol ? ZAWIAS : spada ? CIEN : r < pol ? GORA : DOL];
      const uint8_t* s = zr + ((size_t)z * h + wiersz) * rz;
      for (int n = 0; n < w; n++) { uint8_t v = s[n >> 1]; *p++ = k[n & 1 ? v & 15 : v >> 4]; }
      // Szpara między klapkami, zaokrąglone rogi i trzpień zawiasu.
      uint16_t* l = p - w;
      l[0] = l[w - 1] = rama_;
      if (r == 0 || r == h - 1) l[1] = l[w - 2] = rama_;
      if (d == 0) l[1] = l[w - 2] = rama_;
    }
    g_.pushImage(x, y, w, h, (const lgfx::swap565_t*)buf_);
  }
};
constexpr int Klapki::TLA[2][3];
}  // namespace tab
