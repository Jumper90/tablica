// Test klapek na PC, tym samym kodem rysującym co na urządzeniu. Argument: plik „kierunek|skrót”.
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <fstream>
#include <string>
#include <vector>
#include "ekran.h"
#define private public                        // zaglądamy do stanu klapek
#include "klapki.h"
#undef private
using namespace tab;
#define SPR(x) do { if (!(x)) { printf("BŁĄD, wiersz %d: %s\n", __LINE__, #x); return 1; } } while (0)

static Lista l;
static int kurs = 0;
static void dodaj(int64_t kiedy, int64_t t, const char* linia, const char* kier, const char* skrot = "") {
  char b[300]; snprintf(b, sizeof b, "%lld|20261225|A|t%d|3|1|%s|%s||%s", (long long)kiedy, kurs++, linia, kier, skrot);
  l.wiersz(b, t);
}
static int ruszone(const Klapki& k) { int n = 0; for (auto& c : k.cel_) n += c.n > 0; return n; }
static std::string tekst(const Klapki& k, int od, int ile) {
  std::vector<std::string> z; for (const char* s = ZNAKI; *s;) { const char* a = s; Klapki::kod(s); z.emplace_back(a, s); }
  std::string w; for (int i = 0; i < ile; i++) w += z[k.cel_[od + i].jest]; return w;
}
static int dokonca(Klapki& k, uint32_t& ms) { uint32_t a = ms; while (k.animuj(ms)) { ms += 7; if (ms - a > 5000) return -1; } return (int)(ms - a); }
static std::string obraz(LGFX_Sprite& s) { return std::string((const char*)s.getBuffer(), s.bufferLength()); }

int main(int, char** v) {
  setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1); tzset();
  static LGFX_Sprite s, s2; for (auto* x : {&s, &s2}) { x->setColorDepth(16); x->createSprite(320, 240); }
  static Ekran e(s), e2(s2); static Klapki k(s, e), k2(s2, e2);
  e.start(); e2.start(); k.start();
  int64_t t = 1798200000 - 1798200000 % 60; uint32_t ms = 0xFFFFFF00u;       // licznik milisekund przekręci się w trakcie
  Status st; st.wifi = st.czas = true; st.zywe = t;
  l.zacznij(); l.utworzony = t; l.wazny = t + 99999; strcpy(l.nazwa, "Rżąka");
  dodaj(t + 445, t, "144", "Prądnik Biały"); dodaj(t + 1025, t, "195", "Mały Płaszów P+R"); dodaj(t + 1625, t, "144", "Prądnik Biały");
  dodaj(t + 2225, t, "9", "Mistrzejowice");
  k.ustaw(l, st, t, ms); int czas = dokonca(k, ms);
  SPR(czas > 0 && czas < 1500);
  SPR(tekst(k, 0, 3) == "144"); SPR(tekst(k, 3, 7) == " ~7 MIN");
  SPR(tekst(k, 10, 16) == "PRĄDNIK BIAŁY   ");
  SPR(tekst(k, 36, 16) == "MAŁY PŁASZÓW P+R");

  // Spokój: bez zmian nic się nie rusza ani nie rysuje.
  std::string przed = obraz(s); k.ustaw(l, st, t + 5, ms); SPR(ruszone(k) == 0); SPR(!k.animuj(ms)); SPR(obraz(s) == przed);

  // Minuta później: tylko cyfry (3 odjazdy po 1 cyfrze i 1 cyfra zegara), każda jednym przeskokiem.
  t += 60; k.ustaw(l, st, t, ms); SPR(ruszone(k) == 4); for (auto& c : k.cel_) SPR(c.n <= 1);
  SPR(dokonca(k, ms) <= 120);

  // Odjazd znika: nowe rzędy, klapki po drodze zmieniają cel, koniec i tak jest dobry.
  t += 540; k.ustaw(l, st, t, ms); SPR(ruszone(k) > 20);
  for (int i = 0; i < 20; i++) { ms += 9; k.animuj(ms); }
  t += 600; k.ustaw(l, st, t, ms); SPR(dokonca(k, ms) >= 0);
  // Obraz po animacjach musi być co do piksela taki jak narysowany od nowa.
  k2.start(); k2.ustaw(l, st, t, 0); uint32_t m2 = 0; dokonca(k2, m2); SPR(obraz(s) == obraz(s2));

  // Dotknięcie: następne odjazdy, powrót sam po 15 s; gdy dalszych nie ma, od razu wraca na początek.
  l.zacznij(); l.n = 0; l.utworzony = t; l.wazny = t + 99999;
  for (int i = 0; i < 5; i++) dodaj(t + 300 * (i + 1), t, std::to_string(101 + i).c_str(), "Salwator");
  k.ustaw(l, st, t, ms); dokonca(k, ms); SPR(tekst(k, 0, 3) == "101");
  k.dalej(ms); k.ustaw(l, st, t, ms); dokonca(k, ms); SPR(tekst(k, 0, 3) == "104" && tekst(k, 26, 3) == "105" && tekst(k, 52, 3) == "   ");
  k.ustaw(l, st, t, ms + 10000); SPR(ruszone(k) == 0);
  ms += 15000; k.ustaw(l, st, t, ms); dokonca(k, ms); SPR(tekst(k, 0, 3) == "101" && tekst(k, 52, 3) == "103");
  k.dalej(ms); k.dalej(ms); k.ustaw(l, st, t, ms); dokonca(k, ms); SPR(tekst(k, 0, 3) == "101" && k.strona_ == 0);

  // Losowe przerywanie ruchu: 3000 zmian, na końcu zawsze poprawny obraz.
  std::vector<std::pair<std::string, std::string>> kier; std::ifstream f(v[1]); std::string w;
  while (std::getline(f, w)) { auto p = w.find('|'); kier.push_back({w.substr(0, p), w.substr(p + 1)}); }
  SPR(kier.size() > 100);
  srand(1);
  for (int r = 0; r < 3000; r++) {
    l.zacznij(); l.n = 0; l.utworzony = t; l.wazny = t + 99999; int n = rand() % 5;
    for (int i = 0; i < n; i++) { auto& q = kier[rand() % kier.size()]; dodaj(t + 60 + rand() % 9000, t, std::to_string(rand() % 999).c_str(), q.first.c_str(), q.second.c_str()); l.o[l.n - 1].stan = (Stan)(rand() % 4); l.o[l.n - 1].zywy = l.o[l.n - 1].plan; l.o[l.n - 1].kiedy = t; }
    st.wifi = rand() % 4; st.czujnik = rand() % 5 ? -1 : rand() % 4096; t += rand() % 200; st.zywe = t - rand() % 900;
    if (rand() % 4 == 0) k.dalej(ms);
    k.ustaw(l, st, t, ms);
    for (int i = rand() % 60; i > 0; i--) { ms += rand() % 40; k.animuj(ms); }
    if (r % 50 == 49) { k.strona_ = 0; k.ustaw(l, st, t, ms); SPR(dokonca(k, ms) >= 0); k2.start(); k2.ustaw(l, st, t, 0); m2 = 0; dokonca(k2, m2); SPR(obraz(s) == obraz(s2)); }
  }

  // Każdy kierunek mieści się na 16 klapkach i ma na bębnie każdą swoją literę.
  char b[80];
  for (auto& q : kier) {
    zmiesc(q.first.c_str(), q.second.c_str(), Klapki::KIER, b, sizeof b); SPR(*b && liter(b) <= Klapki::KIER);
    for (const char* c = b; *c;) { bool spacja = *c == ' '; SPR(spacja || k.znak(c)); if (spacja) c++; }
  }
  printf("klapki: ok, kierunków %zu, przerzucenie całej tablicy %d ms\n", kier.size(), czas);
}
