// Lista odjazdów z rozkładu i dołączanie do niej danych na żywo. Bez Arduino, testowane na PC.
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include "gtfsrt.h"

namespace tab {

constexpr int MAX_ODJ = 200;
constexpr int64_t WSTECZ = 45 * 60;       // tak bardzo spóźnione pojazdy jeszcze śledzimy
constexpr int64_t WSTECZ_TLOK = 10 * 60;  // na zatłoczonym węźle brakuje miejsca, więc wystarczy tyle
constexpr int64_t W_PRZOD = 8 * 3600;
constexpr int64_t MAX_DOPAS = 10 * 3600;  // ten sam trip_id wraca co 24 h, dalej to inny dzień
constexpr int64_t MAX_ODCHYL = 3 * 3600;  // większe odchylenie uznajemy za błąd w danych
constexpr int64_t ZYWE_WAZNE = 180;       // po tylu sekundach dane na żywo są nieaktualne

enum Stan : uint8_t { ROZKLAD, NA_ZYWO, ODWOLANY, POMINIETY, POJECHAL };

struct Odjazd {
  uint64_t kurs;
  int64_t plan, zywy, kiedy;   // kiedy = czas danych, z których pochodzi stan
  uint32_t stop, dzien, runda;
  uint16_t nr;
  char grupa;
  bool petla;                  // pierwszy przystanek kursu
  Stan stan;
  char linia[8];
  char kierunek[64];
  char skrot[40];              // krótsza nazwa z config.json, używana, gdy pełna się nie mieści
  int64_t czas() const { return stan == NA_ZYWO ? zywy : plan; }
};

// Porównanie bez polskich liter i wielkości: „Prądnik Biały” zawiera „pradnik”.
inline void uprosc(const char* s, char* c, size_t n) {
  static const char* PL[] = {"ą","a","ć","c","ę","e","ł","l","ń","n","ó","o","ś","s","ź","z","ż","z",
                             "Ą","a","Ć","c","Ę","e","Ł","l","Ń","n","Ó","o","Ś","s","Ź","z","Ż","z"};
  size_t j = 0;
  while (*s && j + 1 < n) {
    bool t = false;
    for (size_t i = 0; i < sizeof PL / sizeof *PL; i += 2)
      if (!strncmp(s, PL[i], 2)) { c[j++] = PL[i + 1][0]; s += 2; t = true; break; }
    if (!t) { char z = *s++; c[j++] = (z >= 'A' && z <= 'Z') ? z + 32 : z; }
  }
  c[j] = 0;
}
// Czy tekst pasuje do któregoś z fragmentów rozdzielonych przecinkiem. Pusty filtr przepuszcza wszystko.
inline bool pasuje(const char* tekst, const char* filtr, bool caly) {
  char t[96], f[96];
  uprosc(tekst, t, sizeof t); uprosc(filtr, f, sizeof f);
  bool byl = false;
  for (char* p = f; *p;) {
    char* e = strchr(p, ',');
    if (e) *e = 0;
    while (*p == ' ') p++;
    char* k = p + strlen(p);
    while (k > p && k[-1] == ' ') *--k = 0;
    if (*p) { byl = true; if (caly ? !strcmp(t, p) : strstr(t, p) != nullptr) return true; }
    if (!e) break;
    p = e + 1;
  }
  return !byl;
}

class Lista : public rt::Odbiorca {
 public:
  Odjazd o[MAX_ODJ];
  int n = 0;
  char nazwa[48] = "", grupy[8] = "";
  int64_t utworzony = 0, wazny = 0;
  char filtrLinii[64] = "", filtrKier[96] = "";

  // ---- plik z rozkładem, czytany linia po linii ----
  // Przy ponownym wczytaniu pamiętamy stan na żywo, żeby ekran nie mrugał.
  void zacznij() {
    ileStarych_ = 0;
    for (int i = 0; i < n; i++)
      if (o[i].stan != ROZKLAD) stare_[ileStarych_++] = Stary{o[i].kurs, o[i].zywy, o[i].kiedy, o[i].dzien, o[i].runda, o[i].nr, o[i].stan};
    n = 0; wierszy_ = 0; oczek_ = -1; naglowek_ = false; zaOknem = false; }

  // Wiersze są posortowane po czasie. Gdy to pole jest prawdą, dalsza część pliku nic już nie wniesie.
  bool zaOknem = false;
  bool maNaglowek() const { return naglowek_; }

  bool wiersz(char* s, int64_t teraz) {
    size_t d = strlen(s);
    while (d && (s[d - 1] == '\n' || s[d - 1] == '\r')) s[--d] = 0;
    if (!d) return true;
    char* p[10]; int ile = 0;
    for (char* c = s; ile < 10;) {
      p[ile++] = c;
      c = strchr(c, '|');
      if (!c) break;
      *c++ = 0;
    }
    if (!strcmp(p[0], "#TMPK1") && ile >= 5) {
      naglowek_ = true;
      utworzony = atoll(p[1]); kopiuj(nazwa, p[2], sizeof nazwa); kopiuj(grupy, p[3], sizeof grupy); wazny = atoll(p[4]);
      return true;
    }
    if (!strcmp(p[0], "#KONIEC") && ile >= 2) { oczek_ = atoi(p[1]); return true; }
    if (ile != 9 && ile != 10) return false;   // dziesiąte pole (skrót) jest nieobowiązkowe
    wierszy_++;
    int64_t t = atoll(p[0]);
    if (t > teraz + W_PRZOD) zaOknem = true;
    if (t < teraz - WSTECZ || zaOknem) return true;
    if (!pasuje(p[6], filtrLinii, true) || !pasuje(p[7], filtrKier, false)) return true;
    if (n >= MAX_ODJ) {                        // robimy miejsce kosztem tych, które dawno odjechały
      int k = 0;
      while (k < n && o[k].plan < teraz - WSTECZ_TLOK) k++;
      if (!k) { zaOknem = true; return true; }
      memmove(o, o + k, sizeof(Odjazd) * (n - k)); n -= k;
    }
    Odjazd& x = o[n++];
    memset(&x, 0, sizeof x);
    x.plan = t; x.dzien = (uint32_t)atol(p[1]); x.grupa = p[2][0];
    x.kurs = rt::kluczKursu(x.grupa, p[3]); x.nr = (uint16_t)atoi(p[4]); x.stop = rt::fnv32(p[5]);
    kopiuj(x.linia, p[6], sizeof x.linia); kopiuj(x.kierunek, p[7], sizeof x.kierunek);
    if (ile == 10) kopiuj(x.skrot, p[9], sizeof x.skrot);
    x.petla = p[8][0] == 'P';
    for (int i = 0; i < ileStarych_; i++) {
      const Stary& s0 = stare_[i];
      if (s0.kurs == x.kurs && s0.dzien == x.dzien && s0.nr == x.nr) {
        x.stan = s0.stan; x.zywy = s0.zywy; x.kiedy = s0.kiedy; x.runda = s0.runda; break;
      }
    }
    return true;
  }
  bool kompletny() const { return naglowek_ && oczek_ >= 0 && oczek_ == wierszy_; }

  // ---- dane na żywo ----
  void nowyPlik(char grupa, int64_t teraz) { grupa_ = grupa; teraz_ = teraz; runda_++; trafienia = 0; ileKand_ = 0; }
  uint32_t trafienia = 0;

  // Po poprawnym, całym pliku: kursy, których już w nim nie ma, wracają do rozkładu.
  void koniecPliku() {
    for (int i = 0; i < n; i++)
      if (o[i].grupa == grupa_ && o[i].stan != ROZKLAD && o[i].runda != runda_)
        // Pojazd, który miał właśnie ruszać i zniknął z danych, odjechał.
        o[i].stan = (o[i].stan == NA_ZYWO && o[i].zywy <= teraz_ + 60) || o[i].stan == POJECHAL ? POJECHAL : ROZKLAD;
  }
  // Gdy danych na żywo nie ma od kilku minut, nie udajemy, że są.
  void postarz(int64_t teraz) {
    for (int i = 0; i < n; i++)
      if (o[i].stan == NA_ZYWO && teraz - o[i].kiedy > ZYWE_WAZNE) o[i].stan = ROZKLAD;
  }

  void kurs(const rt::Kurs& k) override {
    k_ = k; ileKand_ = 0; pierwszy_ = true; pierwszyNr_ = -1; jestStop_ = false;
    if (!k.trip[0]) return;
    uint64_t h = rt::kluczKursu(grupa_, k.trip);
    for (int i = 0; i < n && ileKand_ < MAX_KAND; i++)
      if (o[i].kurs == h) { Kand& c = kand_[ileKand_++]; c = Kand(); c.i = i; }
  }

  void przystanek(const rt::Przystanek& p) override {
    if (!ileKand_) return;
    jestStop_ = true;
    if (pierwszy_) { pierwszy_ = false; pierwszyNr_ = p.jestNr ? (int32_t)p.nr : -1; }
    uint32_t h = p.stop[0] ? rt::fnv32(p.stop) : 0;
    for (int j = 0; j < ileKand_; j++) {
      Kand& c = kand_[j];
      const Odjazd& x = o[c.i];
      if (c.dokladny) continue;
      // Tramwaje w ZTP nie mają stop_sequence, więc podstawą jest stop_id. Tolerancja 1 na numerację od 0 lub 1.
      int rozn = p.jestNr ? abs((int)p.nr - (int)x.nr) : 0;
      bool to = h ? (h == x.stop && rozn <= 1) : (p.jestNr && rozn == 0);
      if (to) {
        c.dokladny = true;
        c.relacja = p.relacja;
        c.czas = czas(p, x);
      } else if (p.jestNr && p.nr < x.nr) {
        // Opóźnienie z wcześniejszego przystanku przenosi się dalej. Pominięty przystanek go nie zmienia.
        if (p.relacja == 2) c.jestDelay = false;
        else if (p.relacja == 0) {
          const rt::Czas& z = p.odjazd.jestDelay ? p.odjazd : p.przyjazd;
          if (z.jestDelay) { c.jestDelay = true; c.delay = z.delay; }
        }
      }
    }
  }

  void koniecKursu(bool usuniety, bool jestDelay, int32_t delay) override {
    if (!ileKand_ || usuniety) { ileKand_ = 0; return; }
    bool odwolany = k_.relacja == 3 || k_.relacja == 7;
    // Jeden trip_id może być w pliku na kilka dni. Wybieramy dzień, potem stosujemy zmianę do jego wierszy.
    int best = -1; int64_t bd = 0; bool bz = false;
    for (int j = 0; j < ileKand_; j++) {
      const Odjazd& x = o[kand_[j].i];
      int64_t r = kand_[j].czas ? kand_[j].czas : teraz_;
      int64_t d = r > x.plan ? r - x.plan : x.plan - r;
      bool z = k_.dzien && k_.dzien == x.dzien;
      if (d > MAX_DOPAS && !z) continue;
      if (best < 0 || (z && !bz) || (z == bz && d < bd)) { best = j; bd = d; bz = z; }
    }
    if (best >= 0) {
      uint32_t dzien = o[kand_[best].i].dzien;
      for (int j = 0; j < ileKand_; j++) {
        Odjazd& x = o[kand_[j].i];
        if (x.dzien == dzien) ustaw(x, kand_[j], odwolany, jestDelay, delay);
      }
    }
    ileKand_ = 0;
  }

  // Indeksy najbliższych odjazdów w kolejności rzeczywistego czasu.
  int najblizsze(int64_t teraz, int* w, int max) const {
    int m = 0;
    for (int i = 0; i < n; i++) {
      const Odjazd& x = o[i];
      if (x.stan == POJECHAL) continue;
      if (x.czas() < teraz - (x.stan == NA_ZYWO ? 20 : 60)) continue;
      int j = m < max ? m++ : max;
      while (j > 0 && x.czas() < o[w[j - 1]].czas()) { if (j < max) w[j] = w[j - 1]; j--; }
      if (j < max) w[j] = i;
    }
    return m;
  }

 private:
  static constexpr int MAX_KAND = 8;
  struct Kand {
    int i = 0; bool dokladny = false, jestDelay = false;
    int32_t delay = 0; uint32_t relacja = 0; int64_t czas = 0;
  };
  struct Stary { uint64_t kurs; int64_t zywy, kiedy; uint32_t dzien, runda; uint16_t nr; Stan stan; };
  Stary stare_[MAX_ODJ];
  int ileStarych_ = 0;
  Kand kand_[MAX_KAND];
  int ileKand_ = 0, wierszy_ = 0, oczek_ = -1;
  bool naglowek_ = false, pierwszy_ = true, jestStop_ = false;
  int32_t pierwszyNr_ = -1;
  char grupa_ = 'A';
  int64_t teraz_ = 0;
  uint32_t runda_ = 0;
  rt::Kurs k_{};

  static void kopiuj(char* c, const char* s, size_t n) {
    size_t d = strlen(s);
    if (d >= n) { d = n - 1; while (d && ((uint8_t)s[d] & 0xC0) == 0x80) d--; }  // nie tniemy litery w połowie
    memcpy(c, s, d); c[d] = 0;
  }
  static int64_t czas(const rt::Przystanek& p, const Odjazd& x) {
    if (p.odjazd.czas > 0) return p.odjazd.czas;
    if (p.odjazd.jestDelay) return x.plan + p.odjazd.delay;
    if (p.przyjazd.czas > 0) return p.przyjazd.czas;
    if (p.przyjazd.jestDelay) return x.plan + p.przyjazd.delay;
    return 0;
  }
  void ustaw(Odjazd& x, const Kand& c, bool odwolany, bool jestDelay, int32_t delay) {
    x.runda = runda_; x.kiedy = teraz_; trafienia++;
    if (odwolany) { x.stan = ODWOLANY; return; }
    if (c.dokladny && c.relacja == 1) { x.stan = POMINIETY; return; }
    int64_t t = 0;
    if (c.dokladny) t = c.relacja == 2 ? 0 : c.czas;
    else if (c.jestDelay) t = x.plan + c.delay;
    else if (pierwszyNr_ > (int32_t)x.nr + 1 && x.plan <= teraz_ + 60) { x.stan = POJECHAL; return; }
    if (!t && !(c.dokladny && c.relacja == 2) && jestDelay) t = x.plan + delay;
    int64_t d = t - x.plan;
    if (!t || d > MAX_ODCHYL || d < -MAX_ODCHYL) { x.stan = ROZKLAD; return; }
    // Z pętli autobus nie rusza przed czasem, nawet gdy prognoza podaje wcześniejszy przyjazd.
    x.zywy = x.petla && t < x.plan ? x.plan : t;
    x.stan = NA_ZYWO;
  }
};
}  // namespace tab
