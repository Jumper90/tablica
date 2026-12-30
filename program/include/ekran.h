// Rysowanie tablicy 320x240. Działa na każdym obiekcie LovyanGFX, więc można je podejrzeć na PC.
#pragma once
#include <time.h>
#include "czcionki.h"
#include "odjazdy.h"

namespace tab {

constexpr int WIERSZY = 5;

struct Status {
  bool wifi = false, czas = false;
  int64_t zywe = 0;        // czas ostatnich dobrych danych na żywo (z serwera ZTP), 0 = nigdy
  int czujnik = -1;        // podgląd czujnika światła po dotknięciu, -1 = nie pokazuj
};

class Ekran {
 public:
  explicit Ekran(lgfx::LovyanGFX& g) : g_(g) {}

  void start() {
    if (!wczytane_) {
      d_.set(CZ_DUZA, sizeof CZ_DUZA); s_.set(CZ_SREDNIA, sizeof CZ_SREDNIA); m_.set(CZ_MALA, sizeof CZ_MALA);
      duza_.loadFont(&d_); srednia_.loadFont(&s_); mala_.loadFont(&m_);
      wczytane_ = true;
    }
    odswiez();
  }
  void odswiez() { for (auto& x : skrot_) x = 0; g_.fillScreen(TLO); }

  void rysuj(const Lista& l, const Status& st, int64_t teraz) {
    char b[160], cz[8] = "--:--";
    if (st.czas) godzina(teraz, cz);
    snprintf(b, sizeof b, "%s|%s", l.nazwa, cz);
    if (zmiana(0, b)) {
      g_.fillRect(0, 0, 320, 34, NIEBIESKI);
      tekst(l.nazwa[0] ? l.nazwa : "Tablica odjazdów", 8, 17, 232, srednia_, BIALY, NIEBIESKI, textdatum_t::middle_left);
      tekst(cz, 312, 17, 80, srednia_, BIALY, NIEBIESKI, textdatum_t::middle_right);
    }
    int w[WIERSZY];
    int m = st.czas ? l.najblizsze(teraz, w, WIERSZY) : 0;
    for (int i = 0; i < WIERSZY; i++) wiersz(i, i < m ? &l.o[w[i]] : nullptr, i == 0 && m == 0 ? pusto(l, st) : nullptr, teraz);

    uint32_t kol = SZARY;
    if (st.czujnik >= 0) snprintf(b, sizeof b, "Czujnik światła: %d", st.czujnik);
    else if (!st.czas) b[0] = 0;
    else if (!st.wifi) { snprintf(b, sizeof b, "Brak Wi-Fi, pokazuję rozkład"); kol = CZERWONY; }
    else if (st.czas && l.wazny && teraz > l.utworzony + 36 * 3600) { snprintf(b, sizeof b, "Rozkład nie był odświeżany od ponad doby"); kol = CZERWONY; }
    else if (!st.zywe) snprintf(b, sizeof b, "Czekam na dane na żywo");
    else if (teraz - st.zywe > ZYWE_WAZNE) { snprintf(b, sizeof b, "Dane na żywo nieaktualne (%d min)", (int)((teraz - st.zywe) / 60)); kol = CZERWONY; }
    else snprintf(b, sizeof b, "Dane: ZTP w Krakowie");
    if (zmiana(WIERSZY + 1, b)) {
      g_.fillRect(0, 216, 320, 24, TLO);
      g_.drawFastHLine(0, 216, 320, KRESKA);
      tekst(b, 8, 228, 304, mala_, kol, TLO, textdatum_t::middle_left);
    }
  }

  void komunikat(const char* tyt, const char* a, const char* b = "", const char* c = "", const char* qr = nullptr) {
    odswiez();
    g_.fillRect(0, 0, 320, 34, NIEBIESKI);
    tekst(tyt, 8, 17, 304, srednia_, BIALY, NIEBIESKI, textdatum_t::middle_left);
    const char* t[] = {a, b, c};
    for (int i = 0; i < 3; i++) tekst(t[i], 8, 58 + i * 24, 304, mala_, BIALY, TLO, textdatum_t::middle_left);
    if (qr) { g_.fillRect(100, 118, 120, 120, BIALY); g_.qrcode(qr, 106, 124, 108, 3); }
  }

  // Wspólne z wyglądem „klapki”, żeby czcionki były w pamięci raz.
  void tekst(const char* s, int x, int y, int max, lgfx::VLWfont& f, uint32_t k, uint32_t tlo, textdatum_t d) {
    char b[96];
    g_.setFont(&f); g_.setTextDatum(d); g_.setTextColor(g_.color888(k >> 16, k >> 8 & 255, k & 255), g_.color888(tlo >> 16, tlo >> 8 & 255, tlo & 255));
    snprintf(b, sizeof b, "%s", s);
    size_t n = strlen(b);
    while (n && g_.textWidth(b) > max) {          // za długi: skracamy o całe litery UTF-8 i dodajemy …
      if (n > sizeof b - 5) n = sizeof b - 5;
      do n--; while (n && ((uint8_t)s[n] & 0xC0) == 0x80);
      while (n && s[n - 1] == ' ') n--;
      strcpy(b + n, "…");
    }
    g_.drawString(b, x, y);
  }
  lgfx::VLWfont& srednia() { return srednia_; }
  lgfx::VLWfont& mala() { return mala_; }

 private:
  static constexpr uint32_t TLO = 0x10151Cu, NIEBIESKI = 0x0B4EA2u, BIALY = 0xFFFFFFu, SZARY = 0x9AA7B5u,
                            ZIELONY = 0x5CE08Au, CZERWONY = 0xFF7A6Bu, KRESKA = 0x2A3440u;
  lgfx::LovyanGFX& g_;
  lgfx::PointerWrapper d_, s_, m_;              // muszą być przed czcionkami, które z nich czytają
  lgfx::VLWfont duza_, srednia_, mala_;
  uint32_t skrot_[WIERSZY + 2] = {0};
  bool wczytane_ = false;

  // Rysujemy tylko to, co się zmieniło. Dzięki temu nic nie mruga i nie trzeba bufora w pamięci.
  bool zmiana(int i, const char* klucz) {
    uint32_t h = rt::fnv32(klucz) | 1;
    if (skrot_[i] == h) return false;
    skrot_[i] = h;
    return true;
  }
  static void godzina(int64_t t, char* b) {
    time_t x = (time_t)t; struct tm c; localtime_r(&x, &c);
    snprintf(b, 8, "%02d:%02d", c.tm_hour % 24, c.tm_min % 60);
  }
  static const char* pusto(const Lista& l, const Status& st) {
    if (!st.wifi && !st.czas) return "Łączę z Wi-Fi…";
    if (!st.czas) return "Ustawiam zegar…";
    if (!l.utworzony) return "Pobieram rozkład…";
    return "Brak odjazdów w ciągu 8 godzin";
  }
  void wiersz(int i, const Odjazd* x, const char* info, int64_t teraz) {
    char b[192], ile[12] = "", opis[64] = "", plan[8] = "";
    const char* jedn = "";
    uint32_t kol = BIALY, kop = SZARY;
    if (x) {
      godzina(x->plan, plan);
      int64_t s = x->czas() - teraz;
      if (x->stan == ODWOLANY || x->stan == POMINIETY) {
        strcpy(ile, "—"); kol = kop = CZERWONY;
        snprintf(opis, sizeof opis, x->stan == ODWOLANY ? "odwołany, planowo %s" : "omija przystanek, planowo %s", plan);
      } else {
        if (s < 30) strcpy(ile, "teraz");
        else if (s < 3600) { snprintf(ile, sizeof ile, "%d", (int)(s / 60) ? (int)(s / 60) : 1); jedn = "min"; }
        else godzina(x->czas(), ile);
        if (x->stan == NA_ZYWO) {
          kol = kop = ZIELONY;
          int m = (int)((x->zywy - x->plan) / 60);
          if (m > 0) snprintf(opis, sizeof opis, "na żywo · +%d min", m);
          else if (m < 0) snprintf(opis, sizeof opis, "na żywo · −%d min", -m);
          else snprintf(opis, sizeof opis, "na żywo · punktualnie");
        } else snprintf(opis, sizeof opis, "z rozkładu, %s", plan);
      }
      snprintf(b, sizeof b, "%s|%s|%s|%s", x->linia, x->kierunek, ile, opis);
    } else snprintf(b, sizeof b, "-%s", info ? info : "");
    if (!zmiana(i + 1, b)) return;
    int y = 34 + i * 36;
    g_.startWrite();
    g_.fillRect(0, y, 320, 36, TLO);
    if (i) g_.drawFastHLine(8, y, 304, KRESKA);
    if (x) {
      g_.fillRoundRect(8, y + 5, 46, 27, 5, NIEBIESKI);
      tekst(x->linia, 31, y + 19, 44, srednia_, BIALY, NIEBIESKI, textdatum_t::middle_center);
      g_.setFont(&duza_); int sz = g_.textWidth(ile);
      int pr = 312;
      if (*jedn) { tekst(jedn, 312, y + 23, 40, mala_, kol, TLO, textdatum_t::middle_right); pr -= g_.textWidth(jedn) + 4; }
      tekst(ile, pr, y + 19, 110, duza_, kol, TLO, textdatum_t::middle_right);
      int max = pr - sz - 8 - 62;
      tekst(x->kierunek, 62, y + 12, max, srednia_, BIALY, TLO, textdatum_t::middle_left);
      tekst(opis, 62, y + 28, max, mala_, kop, TLO, textdatum_t::middle_left);
    } else if (info) tekst(info, 8, y + 18, 304, srednia_, SZARY, TLO, textdatum_t::middle_left);
    g_.endWrite();
  }
};
}  // namespace tab
