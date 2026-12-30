// Strumieniowy czytnik GTFS-Realtime TripUpdates. Czyste C++11, bez Arduino i bez malloc.
// Dane podaje się kawałkami dowolnej wielkości, bo cały plik nie zmieści się w pamięci ESP32.
#pragma once
#include <stdint.h>
#include <string.h>

namespace rt {

constexpr uint32_t FNV0 = 2166136261u;
inline uint32_t fnv32(const char* s, uint32_t h = FNV0) {
  while (*s) h = (h ^ (uint8_t)*s++) * 16777619u;
  return h;
}
inline uint64_t fnv64(const char* s, uint64_t h = 14695981039346656037ull) {
  while (*s) h = (h ^ (uint8_t)*s++) * 1099511628211ull;
  return h;
}
// Klucz kursu zawiera grupę (A/M/T), bo identyfikatory mogą się między grupami powtarzać.
inline uint64_t kluczKursu(char grupa, const char* trip) {
  char g[2] = {grupa, 0};
  return fnv64(trip, fnv64(g));
}

struct Kurs {
  char trip[64];
  uint32_t dzien;       // start_date jako RRRRMMDD, 0 = brak (w ZTP częste)
  uint32_t relacja;     // 0 planowy, 3 odwołany, 7 usunięty
};
struct Czas {
  bool jestDelay;
  int32_t delay;
  int64_t czas;         // epoch, 0 = brak
};
struct Przystanek {
  bool jestNr;
  uint32_t nr;
  char stop[32];
  uint32_t relacja;     // 0 planowy, 1 pominięty, 2 brak danych
  Czas przyjazd, odjazd;
};

class Odbiorca {
 public:
  virtual ~Odbiorca() {}
  virtual void kurs(const Kurs&) = 0;
  virtual void przystanek(const Przystanek&) = 0;
  // Wołane dopiero po odebraniu CAŁEGO kursu, więc ucięty plik niczego nie zepsuje.
  virtual void koniecKursu(bool usuniety, bool jestDelay, int32_t delay) = 0;
};

class Parser {
 public:
  explicit Parser(Odbiorca& o) : o_(o) { reset(); }

  void reset() {
    poz_ = 0; ile_ = 0; faza_ = TAG; v_ = 0; bity_ = 0; blad_ = false;
    naglowek_ = false; ts_ = 0; encje_ = 0; cel_ = nullptr;
    stos_[0].typ = PLIK; stos_[0].koniec = UINT64_MAX;
  }

  bool feed(const uint8_t* d, size_t n) {
    size_t i = 0;
    while (i < n && !blad_) {
      if (faza_ == BAJTY || faza_ == POMIN) {
        size_t k = n - i;
        if (k > reszta_) k = (size_t)reszta_;
        if (faza_ == BAJTY && cel_) {
          for (size_t j = 0; j < k; j++) if (dl_ + 1 < pojemnosc_) cel_[dl_++] = (char)d[i + j];
          cel_[dl_] = 0;
        }
        i += k; poz_ += k; reszta_ -= k;
        if (!reszta_) { if (faza_ == BAJTY) tekst(); faza_ = TAG; domknij(); }
        continue;
      }
      uint8_t b = d[i++]; poz_++;
      if (poz_ > stos_[ile_].koniec) { blad_ = true; break; }
      if (bity_ == 63 && (b & 0xFE)) { blad_ = true; break; }
      v_ |= (uint64_t)(b & 0x7F) << bity_;
      bity_ += 7;
      if (b & 0x80) { if (bity_ > 63) blad_ = true; continue; }
      uint64_t v = v_; v_ = 0; bity_ = 0;
      if (faza_ == TAG) znacznik(v);
      else if (faza_ == LICZBA) { liczba(v); faza_ = TAG; domknij(); }
      else dlugosc(v);
    }
    return !blad_;
  }

  // Prawda tylko wtedy, gdy plik skończył się równo na granicy wiadomości i miał nagłówek.
  bool koniec() const { return !blad_ && naglowek_ && ile_ == 0 && faza_ == TAG && bity_ == 0; }
  bool blad() const { return blad_; }
  bool naglowek() const { return naglowek_; }
  int64_t czasPliku() const { return ts_; }
  uint32_t kursow() const { return encje_; }

 private:
  enum Typ : uint8_t { PLIK, NAGLOWEK, ENCJA, AKTUALIZACJA, OPIS, STOP, PRZYJAZD, ODJAZD };
  enum Faza : uint8_t { TAG, LICZBA, DLUGOSC, BAJTY, POMIN };
  struct Poziom { uint64_t koniec; Typ typ; };
  Odbiorca& o_;
  Poziom stos_[6];
  uint64_t poz_, v_, reszta_;
  int64_t ts_;
  uint32_t pole_, encje_;
  int ile_, bity_;
  Faza faza_;
  bool blad_, naglowek_;
  char* cel_;
  size_t dl_, pojemnosc_;
  char data_[12];
  Kurs k_;
  Przystanek p_;
  bool usuniety_, jestTU_, jestDelay_;
  int32_t delay_;

  void znacznik(uint64_t v) {
    if ((v >> 3) == 0 || (v >> 3) > 536870911u) { blad_ = true; return; }
    pole_ = (uint32_t)(v >> 3);
    switch (v & 7) {
      case 0: faza_ = LICZBA; break;
      case 1: pomin(8); break;
      case 2: faza_ = DLUGOSC; break;
      case 5: pomin(4); break;
      default: blad_ = true;
    }
  }
  void pomin(uint64_t n) {
    if (n > stos_[ile_].koniec - poz_) { blad_ = true; return; }
    reszta_ = n; faza_ = n ? POMIN : TAG;
    if (!n) domknij();
  }
  void wejdz(Typ t, uint64_t n) {
    if (ile_ >= 5) { blad_ = true; return; }
    stos_[++ile_] = Poziom{poz_ + n, t};
    faza_ = TAG;
    domknij();
  }
  void czytajTekst(char* c, size_t poj, uint64_t n) {
    cel_ = c; pojemnosc_ = poj; dl_ = 0; c[0] = 0; reszta_ = n;
    // Tekst dłuższy niż bufor byłby ucięty i mógłby pasować do złego kursu, więc go odrzucamy.
    if (n >= poj) { pomin(n); return; }
    faza_ = n ? BAJTY : TAG;
    if (!n) domknij();
  }
  void dlugosc(uint64_t n) {
    if (n > stos_[ile_].koniec - poz_) { blad_ = true; return; }
    switch (stos_[ile_].typ) {
      case PLIK:
        if (pole_ == 1) { naglowek_ = true; return wejdz(NAGLOWEK, n); }
        if (pole_ == 2) { usuniety_ = jestTU_ = jestDelay_ = false; delay_ = 0; return wejdz(ENCJA, n); }
        break;
      case ENCJA:
        if (pole_ == 3) { jestTU_ = true; return wejdz(AKTUALIZACJA, n); }
        break;
      case AKTUALIZACJA:
        if (pole_ == 1) { memset(&k_, 0, sizeof k_); return wejdz(OPIS, n); }
        if (pole_ == 2) { memset(&p_, 0, sizeof p_); return wejdz(STOP, n); }
        break;
      case OPIS:
        if (pole_ == 1) return czytajTekst(k_.trip, sizeof k_.trip, n);
        if (pole_ == 3) return czytajTekst(data_, sizeof data_, n);
        break;
      case STOP:
        if (pole_ == 2) return wejdz(PRZYJAZD, n);
        if (pole_ == 3) return wejdz(ODJAZD, n);
        if (pole_ == 4) return czytajTekst(p_.stop, sizeof p_.stop, n);
        break;
      default: break;
    }
    pomin(n);
  }
  void tekst() {
    if (cel_ == data_) {
      uint32_t d = 0;
      for (const char* c = data_; *c >= '0' && *c <= '9'; c++) d = d * 10 + (*c - '0');
      k_.dzien = d;
    }
    cel_ = nullptr;
  }
  void liczba(uint64_t v) {
    switch (stos_[ile_].typ) {
      case NAGLOWEK: if (pole_ == 3) ts_ = (int64_t)v; break;
      case ENCJA: if (pole_ == 2) usuniety_ = v != 0; break;
      case AKTUALIZACJA: if (pole_ == 5) { jestDelay_ = true; delay_ = (int32_t)v; } break;
      case OPIS: if (pole_ == 4) k_.relacja = (uint32_t)v; break;
      case STOP:
        if (pole_ == 1) { p_.jestNr = true; p_.nr = (uint32_t)v; }
        if (pole_ == 5) p_.relacja = (uint32_t)v;
        break;
      case PRZYJAZD: case ODJAZD: {
        Czas& c = stos_[ile_].typ == PRZYJAZD ? p_.przyjazd : p_.odjazd;
        if (pole_ == 1) { c.jestDelay = true; c.delay = (int32_t)v; }
        if (pole_ == 2) c.czas = (int64_t)v;
        break;
      }
      default: break;
    }
  }
  void domknij() {
    while (!blad_ && ile_ > 0 && poz_ == stos_[ile_].koniec) {
      Typ t = stos_[ile_--].typ;
      if (t == OPIS) o_.kurs(k_);
      else if (t == STOP) o_.przystanek(p_);
      else if (t == ENCJA && jestTU_) { encje_++; o_.koniecKursu(usuniety_, jestDelay_, delay_); }
    }
  }
};
}  // namespace rt
