// Sprawdza na prawdziwych danych, czy prognozy ZTP łączą się z rozkładem. Używa tego samego kodu co tablica.
// na_zywo odjazdy.txt GRUPA plik.pb [plik.pb ...]
#include <time.h>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "odjazdy.h"
using namespace tab;

static std::string godz(int64_t t) { time_t x = (time_t)t; char b[16]; strftime(b, sizeof b, "%H:%M:%S", localtime(&x)); return b; }

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  static const char* STAN[] = {"z rozkładu", "NA ŻYWO", "ODWOŁANY", "POMINIĘTY", "odjechał"};
  static Lista l;
  int najwiecej = 0;
  bool dobre = true;
  for (int k = 3; k < argc; k++) {
    std::ifstream f(argv[k], std::ios::binary);
    std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), {});
    rt::Parser p(l);
    // Czas z nagłówka pliku, żeby wynik nie zależał od zegara komputera.
    struct Nic : rt::Odbiorca { void kurs(const rt::Kurs&) override {} void przystanek(const rt::Przystanek&) override {} void koniecKursu(bool, bool, int32_t) override {} } nic;
    rt::Parser q(nic); q.feed(d.data(), d.size());
    int64_t teraz = q.czasPliku() ? q.czasPliku() : (int64_t)time(nullptr);
    std::ifstream r(argv[1]); std::string w; l.zacznij();
    while (std::getline(r, w)) if (!l.wiersz(&w[0], teraz)) { printf("Zły wiersz rozkładu: %s\n", w.c_str()); return 1; }
    if (!l.kompletny()) { puts("Rozkład niekompletny"); return 1; }
    l.nowyPlik(argv[2][0], teraz);
    for (size_t i = 0; i < d.size(); i += 1460) if (!p.feed(&d[i], d.size() - i < 1460 ? d.size() - i : 1460)) break;
    bool ok = p.koniec(); if (ok) l.koniecPliku(); else dobre = false;
    printf("\n== %s: %zu B, plik z %s (%lld s temu), odczyt %s, kursów %u, trafień %u\n", argv[k], d.size(), godz(p.czasPliku()).c_str(),
           (long long)(time(nullptr) - p.czasPliku()), ok ? "poprawny" : "BŁĘDNY", p.kursow(), l.trafienia);
    int zywe = 0;
    for (int i = 0; i < l.n; i++) {
      const Odjazd& x = l.o[i];
      if (x.stan != ROZKLAD) zywe++;
      if (x.plan > teraz + 5400 && x.stan == ROZKLAD) continue;
      printf("%s  %-4s %-22s %-11s", godz(x.plan).c_str(), x.linia, x.kierunek, STAN[x.stan]);
      if (x.stan == NA_ZYWO) printf(" %s (%+lld s)", godz(x.zywy).c_str(), (long long)(x.zywy - x.plan));
      puts("");
    }
    if (zywe > najwiecej) najwiecej = zywe;
  }
  printf("\nWYNIK: %s, najwięcej odjazdów z danymi na żywo naraz: %d\n", !dobre ? "BŁĄD ODCZYTU" : najwiecej ? "DZIAŁA" : "BRAK DOPASOWAŃ", najwiecej);
  return dobre && najwiecej ? 0 : 1;
}
