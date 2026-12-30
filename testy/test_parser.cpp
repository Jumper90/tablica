// Test na PC: g++ -std=c++11 -fsanitize=address,undefined -I program/include testy/test_parser.cpp
#include <assert.h>
#include <chrono>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "odjazdy.h"
using namespace tab;
static const int64_t T0 = 1798200000;
static int bledy = 0, sprawdzen = 0;
#define OK(w) do { sprawdzen++; if (!(w)) { bledy++; printf("BLAD %s:%d  %s\n", __FILE__, __LINE__, #w); } } while (0)
typedef std::vector<uint8_t> B;
static B plik(std::string s) { std::ifstream f(s, std::ios::binary); return B(std::istreambuf_iterator<char>(f), {}); }

static void dodaj(Lista& l, const char* trip, int64_t dt, int nr = 5, const char* f = "", const char* dz = "20261225", const char* st = "100") {
  char b[256]; snprintf(b, sizeof b, "%lld|%s|A|%s|%d|%s|144|Prądnik Biały|%s\n", (long long)(T0 + dt), dz, trip, nr, st, f);
  OK(l.wiersz(b, T0));
}
static void wypelnij(Lista& l, bool czysto = true) {
  if (czysto) l.n = 0;
  l.zacznij();
  const char* a[] = {"czas","delay","prop","prop_nodata","trip_delay","pominiety","odwolany","usuniety_kurs","encja_del","tram","glupota","brak"};
  for (auto t : a) dodaj(l, t, 600);
  dodaj(l, "petla", 600, 0, "P"); dodaj(l, "petla_pozno", 600, 0, "P"); dodaj(l, "minal", 30, 5);
  dodaj(l, "dwa_dni", 600); dodaj(l, "dwa_dni", 600 + 86400 > W_PRZOD ? 27000 : 0, 5, "", "20261226");
  dodaj(l, "dwa_dni_data", 600); dodaj(l, "dwa_dni_data", 27000, 5, "", "20261226");
  dodaj(l, "dwa_razy", 60, 2); dodaj(l, "dwa_razy", 1900, 9);
  dodaj(l, "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", 600);
}
static const Odjazd& zn(const Lista& l, const char* t, int k = 0) {
  uint64_t h = rt::kluczKursu('A', t);
  for (int i = 0; i < l.n; i++) if (l.o[i].kurs == h && k-- == 0) return l.o[i];
  printf("nie ma %s\n", t); exit(1);
}
static bool wczytaj(Lista& l, const B& d, size_t kawalek, int64_t teraz = T0, size_t ile = SIZE_MAX) {
  rt::Parser p(l); l.nowyPlik('A', teraz);
  size_t n = d.size() < ile ? d.size() : ile;
  for (size_t i = 0; i < n; i += kawalek) if (!p.feed(&d[i], n - i < kawalek ? n - i : kawalek)) break;
  bool ok = p.koniec(); if (ok) l.koniecPliku();
  return ok;
}
static void sprawdzStany(const Lista& l) {
  OK(zn(l,"czas").stan == NA_ZYWO && zn(l,"czas").zywy == T0 + 720);
  OK(zn(l,"delay").zywy == T0 + 510);
  OK(zn(l,"prop").stan == NA_ZYWO && zn(l,"prop").zywy == T0 + 840);
  OK(zn(l,"prop_nodata").stan == ROZKLAD);
  OK(zn(l,"trip_delay").zywy == T0 + 900);
  OK(zn(l,"pominiety").stan == POMINIETY);
  OK(zn(l,"odwolany").stan == ODWOLANY); OK(zn(l,"usuniety_kurs").stan == ODWOLANY);
  OK(zn(l,"encja_del").stan == ROZKLAD); OK(zn(l,"brak").stan == ROZKLAD); OK(zn(l,"glupota").stan == ROZKLAD);
  OK(zn(l,"tram").stan == NA_ZYWO && zn(l,"tram").zywy == T0 + 650);
  OK(zn(l,"petla").stan == NA_ZYWO && zn(l,"petla").zywy == T0 + 600);
  OK(zn(l,"petla_pozno").zywy == T0 + 900);
  OK(zn(l,"minal").stan == POJECHAL);
  OK(zn(l,"dwa_dni").zywy == T0 + 660 && zn(l,"dwa_dni",1).stan == ROZKLAD);
  OK(zn(l,"dwa_dni_data").stan == ROZKLAD && zn(l,"dwa_dni_data",1).zywy == T0 + 27060);
  OK(zn(l,"dwa_razy").zywy == T0 + 100 && zn(l,"dwa_razy",1).zywy == T0 + 2000);
}
int main(int c, char** v) {
  (void)c; std::string k = v[1];
  B a = plik(k + "/a.pb"), b = plik(k + "/b.pb"), duzy = plik(k + "/duzy.pb");
  static Lista l;
  for (size_t s : {(size_t)1, (size_t)2, (size_t)3, (size_t)7, (size_t)64, (size_t)1460, a.size()}) {
    wypelnij(l); OK(wczytaj(l, a, s)); sprawdzStany(l);
  }
  wypelnij(l, false); sprawdzStany(l);  // ponowne wczytanie rozkładu nie gubi danych na żywo
  // Drugi plik: kursy, których już nie ma, wracają do rozkładu, a obecny się aktualizuje.
  OK(wczytaj(l, b, 5, T0 + 30));
  OK(zn(l,"delay").zywy == T0 + 630); OK(zn(l,"czas").stan == ROZKLAD); OK(zn(l,"minal").stan == POJECHAL);
  l.postarz(T0 + 30 + 181); OK(zn(l,"delay").stan == ROZKLAD);
  // Ucięcie w każdym miejscu: nigdy nie wygląda na kompletny kurs z błędnym czasem.
  int cale = 0;
  for (size_t n = 0; n < a.size(); n++) {
    wypelnij(l); rt::Parser p(l); l.nowyPlik('A', T0); p.feed(a.data(), n); if (p.koniec()) cale++;
    const Odjazd& x = zn(l, "czas"); if (x.stan != ROZKLAD && !(x.stan == NA_ZYWO && x.zywy == T0 + 720)) OK(false);
    if (n < 200) for (int i = 0; i < l.n; i++) if (l.o[i].stan != ROZKLAD) OK(false);
  }
  printf("ucięcia: %zu, z czego na granicy wiadomości: %d\n", a.size(), cale);
  { wypelnij(l); B pusty; OK(!wczytaj(l, pusty, 1)); }
  // Losowe uszkodzenia: ma nie wyjść poza pamięć i się nie zawiesić (pilnuje ASan/UBSan).
  uint32_t r = 12345; int odrz = 0;
  for (int i = 0; i < 20000; i++) {
    B d(a.end() - 1500, a.end()); d.insert(d.begin(), a.begin(), a.begin() + 14);
    for (int j = 0; j < 3; j++) { r = r * 1664525u + 1013904223u; d[(r >> 8) % d.size()] = (uint8_t)(r >> 24); }
    if (i % 100 == 0) wypelnij(l);
    if (!wczytaj(l, d, 1 + (r >> 5) % 90)) odrz++;
  }
  printf("losowo uszkodzone: 20000, odrzucone: %d\n", odrz);
  { auto t = std::chrono::steady_clock::now(); wypelnij(l); OK(wczytaj(l, duzy, 1460));
    printf("duży plik: %zu B, %lld us\n", duzy.size(), (long long)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t).count()); }
  // Kolejność i filtry
  wypelnij(l); wczytaj(l, a, 99); int w[6]; int m = l.najblizsze(T0, w, 6); OK(m == 6);
  for (int i = 1; i < m; i++) OK(l.o[w[i-1]].czas() <= l.o[w[i]].czas());
  OK(l.o[w[0]].kurs == rt::kluczKursu('A', "dwa_razy"));
  OK(pasuje("Prądnik Biały", "pradnik", false)); OK(pasuje("Mały Płaszów P+R", "x, PŁASZÓW ", false));
  OK(!pasuje("Rżąka", "bialy", false)); OK(pasuje("144", " 195,144", true)); OK(!pasuje("144", "14", true)); OK(pasuje("x", " , ", true));
  // Plik z rozkładem
  l.zacznij(); char h[] = "#TMPK1|1|Rżąka|A|99\r\n", e[] = "#KONIEC|1\n", z[] = "1|2|3\n";
  OK(l.wiersz(h, T0)); OK(!l.kompletny()); dodaj(l, "q", 60); OK(!l.kompletny()); OK(l.wiersz(e, T0)); OK(l.kompletny());
  OK(!strcmp(l.nazwa, "Rżąka") && l.wazny == 99); OK(!l.wiersz(z, T0));
  if (v[2]) { // plik zrobiony przez skrypt w Pythonie
    std::ifstream f(v[2]); std::string s; l.zacznij(); while (std::getline(f, s)) { std::vector<char> q(s.begin(), s.end()); q.push_back(0); OK(l.wiersz(q.data(), 1798155000)); }
    OK(l.kompletny()); OK(l.n > 0); printf("plik ze skryptu: %s, %d odjazdów w oknie\n", l.nazwa, l.n);
  }
  printf("sizeof(Lista)=%zu, sizeof(Parser)=%zu\n", sizeof(Lista), sizeof(rt::Parser));
  printf("%d sprawdzeń, %d błędów\n", sprawdzen, bledy); return bledy != 0;
}
