// Tablica odjazdów na ESP32-2432S028R („Cheap Yellow Display”).
// Rdzeń 0: sieć i dane. Rdzeń 1: ekran, dotyk, jasność.
#include <Arduino.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WiFiManager.h>
#include <functional>
#include <memory>
#include <vector>
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include "panel_reczny.h"
static EkranCYD lcd;
static int wersjaEkranu = 0;
#include "ekran.h"
#include "klapki.h"

extern const uint8_t URZEDY[] asm("_binary_certs_x509_crt_bundle_bin_start");

static const char* ZTP = "https://gtfs.ztp.krakow.pl/TripUpdates_";
static const char* SIEC_USTAWIEN = "Tablica-MPK";
static const char* PLIK = "/odjazdy.txt";
static const char* PLIK_TMP = "/nowy.txt";
static const char* PLIK_ZAP = "/nowy2.txt";
static const char* SPIS = "/spis.txt";
static const uint32_t CO_ILE_ZYWE = 30000, CO_ILE_PLIK = 3600000, CO_ILE_OKNO = 300000, CO_ILE_SPIS = 86400000;
static const int64_t STARY_ROZKLAD = 18 * 3600;   // gdy główne źródło jest starsze, sprawdzamy zapasowe

struct Ustawienia {
  String adres, zapas, stop, linie, kierunki, haslo;   // adres i zapas = katalogi z plikami, stop = nazwa pliku
  int jasnosc, noc, nocOd, nocDo, prog, wyglad;  // wyglad: 1 = klapki, 0 = zwykły
  bool negatyw, obrot;
};
static Ustawienia u;
static tab::Lista lista;
static tab::Ekran ekran(lcd);
static tab::Klapki klapki(lcd, ekran);
static SemaphoreHandle_t blokada;            // chroni listę i poniższe pola
static int64_t czasZywych = 0;
static volatile bool stopSieci = false, siecStoi = true, plikJest = false;

// Przyjmuje katalog albo adres dowolnego pliku .txt w tym katalogu. Zwraca katalog z ukośnikiem na końcu.
static String katalog(String a) {
  a.trim();
  if (a.startsWith("http://")) a = a.substring(7);
  if (a.length() && !a.startsWith("https://")) a = "https://" + a;
  if (a.endsWith(".txt")) a = a.substring(0, a.lastIndexOf('/') + 1);
  if (a.length() && !a.endsWith("/")) a += "/";
  return a;
}
static String nazwaPliku(const String& s) {  // tylko znaki, które daje skrypt, żeby nic nie wyszło poza katalog
  String w;
  for (char c : s) if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-') w += c;
  return w;
}

static void czytajUstawienia() {
  Preferences p;
  p.begin("tablica", false);
  u.adres = katalog(p.getString("adres", ""));   // starsza wersja pamiętała cały adres pliku
  u.zapas = katalog(p.getString("zapas", ""));
  u.stop = p.getString("stop", "");
  u.linie = p.getString("linie", "");
  u.kierunki = p.getString("kierunki", "");
  u.jasnosc = p.getInt("jasnosc", 80);
  u.noc = p.getInt("noc", 10);
  u.nocOd = p.getInt("nocOd", 22);
  u.nocDo = p.getInt("nocDo", 5);
  u.prog = p.getInt("prog", 0);
  u.wyglad = p.getInt("wyglad", 1);
  u.negatyw = p.getBool("negatyw", false);
  u.obrot = p.getBool("obrot", false);
  u.haslo = p.getString("haslo", "");
  if (u.haslo.length() != 8) {               // losowe hasło sieci ustawień, inne na każdym egzemplarzu
    u.haslo = "";
    for (int i = 0; i < 8; i++) u.haslo += (char)('0' + esp_random() % 10);
    p.putString("haslo", u.haslo);
  }
  p.end();
  strlcpy(lista.filtrLinii, u.linie.c_str(), sizeof lista.filtrLinii);
  strlcpy(lista.filtrKier, u.kierunki.c_str(), sizeof lista.filtrKier);
}

static bool zegarOk() { return time(nullptr) > 1750000000; }

// ---------------------------------------------------------------- pobieranie
// Biblioteka po rozłączeniu zeruje numer gniazda, a przy następnym stop() zamyka deskryptor 0.
// Ten numer ma często nasz otwarty plik z rozkładem i traci wtedy końcówkę. Dlatego po każdym stop() wpisujemy -1.
struct Polaczenie : public WiFiClientSecure {
  void stop() override { WiFiClientSecure::stop(); sslclient->socket = -1; }
  ~Polaczenie() { stop(); }
};

// Czyta odpowiedź kawałkami. Prawda tylko, gdy przyszła cała.
static bool pobierz(const String& url, size_t limit, const std::function<bool(const uint8_t*, size_t)>& dalej) {
  if (!url.startsWith("https://")) { log_e("adres musi zaczynać się od https://"); return false; }
  std::unique_ptr<Polaczenie> k(new Polaczenie);
  k->setCACertBundle(URZEDY);                // prawdziwe sprawdzanie certyfikatu, bez setInsecure()
  k->setHandshakeTimeout(12);
  HTTPClient h;
  h.useHTTP10(true);                         // bez „chunked”, więc strumień to czysta treść
  h.setConnectTimeout(8000);
  h.setTimeout(8000);
  h.setUserAgent("tablica-odjazdow/1.0");
  if (!h.begin(*k, url)) return false;
  int kod = h.GET();
  if (kod != 200) {
    char e[100] = "";
    k->lastError(e, sizeof e);
    Serial.printf("%s: kod %d %s\n", url.c_str(), kod, e);
    h.end();
    return false;
  }
  int dl = h.getSize();
  WiFiClient* s = h.getStreamPtr();
  static uint8_t buf[2048];                  // używa go tylko zadanie sieciowe
  size_t ile = 0;
  uint32_t start = millis(), ruch = start;
  bool ok = true;
  while (ok && (dl < 0 || ile < (size_t)dl)) {
    int d = s->available();
    if (d > 0) {
      int c = s->read(buf, min((size_t)d, sizeof buf));
      if (c <= 0) break;
      ile += c; ruch = millis();
      ok = ile <= limit && dalej(buf, c);
    } else if (!s->connected()) break;
    else delay(2);
    if (millis() - ruch > 8000 || millis() - start > 40000 || stopSieci) ok = false;
  }
  h.end();
  ok = ok && ile > 0 && (dl < 0 || ile == (size_t)dl);
  if (!ok) Serial.printf("%s: urwane, %u z %d B po %u ms\n", url.c_str(), (unsigned)ile, dl, (unsigned)(millis() - start));
  return ok;
}

// Plik jest dobry, gdy ma nagłówek i na końcu zgadza się liczba wierszy. Zwraca czas jego utworzenia albo 0.
static int64_t plikDobry(const char* nazwa) {
  File f = LittleFS.open(nazwa, "r");
  if (!f) return 0;
  char b[300];
  int64_t czas = 0; int n = 0, koniec = -1;
  size_t roz = f.size();
  while (f.available()) {
    size_t d = f.readBytesUntil('\n', b, sizeof b - 1); b[d] = 0;
    if (!strncmp(b, "#TMPK1|", 7)) czas = atoll(b + 7);
    else if (!strncmp(b, "#KONIEC|", 8)) koniec = atoi(b + 8);
    else if (d) n++;
  }
  f.close();
  if (czas > 0 && koniec == n) return czas;
  Serial.printf("Zły plik: %u B, czas %lld, wierszy %d, koniec %d\n", (unsigned)roz, (long long)czas, n, koniec);
  return 0;
}

// Spis wszystkich przystanków dla wyszukiwarki w ustawieniach. Jest dobry, gdy zgadza się liczba wierszy.
static bool spisDobry(const char* nazwa) {
  File f = LittleFS.open(nazwa, "r");
  if (!f) return false;
  char b[512];
  size_t d = f.readBytesUntil('\n', b, sizeof b - 1); b[d] = 0;
  int oczek = strncmp(b, "#PRZ2|", 6) ? -1 : atoi(b + 6), n = 0;
  while ((d = f.read((uint8_t*)b, sizeof b)) > 0) for (size_t i = 0; i < d; i++) n += b[i] == '\n';
  f.close();
  return oczek > 0 && n == oczek;
}
static bool sciagnij(const String& url, const char* cel, size_t limit) {
  File f = LittleFS.open(cel, "w");
  if (!f) return false;
  bool ok = pobierz(url, limit, [&](const uint8_t* d, size_t n) { return f.write(d, n) == n; });
  f.close();
  return ok;
}
static bool pobierzSpis() {
  bool ok = false;
  for (const String* a : {&u.adres, &u.zapas}) {
    if (!a->length() || stopSieci) continue;
    ok = sciagnij(*a + "spis.txt", PLIK_TMP, 600000) && spisDobry(PLIK_TMP);
    if (ok) break;
  }
  if (ok) { LittleFS.remove(SPIS); ok = LittleFS.rename(PLIK_TMP, SPIS); } else LittleFS.remove(PLIK_TMP);
  Serial.println(ok ? "Spis przystanków pobrany" : "Spisu przystanków nie udało się pobrać");
  return ok;
}

// Najpierw główny adres. Gdy nie odpowiada albo ma stary rozkład, bierzemy zapasowy, o ile jest nowszy.
static bool pobierzPlik() {
  String nazwa = (u.stop.length() ? u.stop : String("odjazdy")) + ".txt";
  int64_t t1 = sciagnij(u.adres + nazwa, PLIK_TMP, 1200000) ? plikDobry(PLIK_TMP) : 0, t2 = 0;
  if (u.zapas.length() && !stopSieci && time(nullptr) - t1 > STARY_ROZKLAD) {
    t2 = sciagnij(u.zapas + nazwa, PLIK_ZAP, 1200000) ? plikDobry(PLIK_ZAP) : 0;
    Serial.printf("Zapasowe źródło: %s\n", !t2 ? "nie działa" : t2 > t1 ? "używam" : "nie jest nowsze");
  }
  bool ok = false;
  if (t1 || t2) {
    LittleFS.remove(PLIK);
    ok = LittleFS.rename(t2 > t1 ? PLIK_ZAP : PLIK_TMP, PLIK);
  }
  if (LittleFS.exists(PLIK_TMP)) LittleFS.remove(PLIK_TMP);   // gdy się nie udało, stary plik zostaje
  if (LittleFS.exists(PLIK_ZAP)) LittleFS.remove(PLIK_ZAP);
  Serial.println(ok ? "Rozkład pobrany" : "Rozkładu nie udało się pobrać");
  return ok;
}

static bool wczytajPlik() {
  File f = LittleFS.open(PLIK, "r");
  if (!f) return false;
  int64_t t = time(nullptr);
  char b[300];
  xSemaphoreTake(blokada, portMAX_DELAY);
  lista.zacznij();
  while (f.available() && !lista.zaOknem) {
    size_t d = f.readBytesUntil('\n', b, sizeof b - 1); b[d] = 0;
    lista.wiersz(b, t);
  }
  bool ok = lista.zaOknem ? lista.maNaglowek() : lista.kompletny();   // całość sprawdził już plikDobry()
  xSemaphoreGive(blokada);
  f.close();
  Serial.printf("Rozkład: %d odjazdów w oknie\n", lista.n);
  return ok;
}

static bool pobierzZywe(char grupa) {
  int64_t t = time(nullptr);
  xSemaphoreTake(blokada, portMAX_DELAY);
  lista.nowyPlik(grupa, t);
  xSemaphoreGive(blokada);
  rt::Parser p(lista);
  bool swieze = false;
  bool ok = pobierz(String(ZTP) + grupa + ".pb", 6000000, [&](const uint8_t* d, size_t n) {
    xSemaphoreTake(blokada, portMAX_DELAY);
    bool r = p.feed(d, n);
    xSemaphoreGive(blokada);
    // Nagłówek jest na początku pliku. Starych danych nie stosujemy.
    if (r && !swieze && p.czasPliku()) {
      if (t - p.czasPliku() > tab::ZYWE_WAZNE) { Serial.printf("%c: dane sprzed %d s\n", grupa, (int)(t - p.czasPliku())); return false; }
      swieze = true;
    }
    return r;
  });
  ok = ok && p.koniec();
  if (ok) {
    xSemaphoreTake(blokada, portMAX_DELAY);
    lista.koniecPliku();
    czasZywych = p.czasPliku() ? p.czasPliku() : t;
    xSemaphoreGive(blokada);
  }
  Serial.printf("%c: %s, kursów %u, trafień %u, wolna pamięć %u\n", grupa, ok ? "ok" : "BŁĄD",
                (unsigned)p.kursow(), (unsigned)lista.trafienia, (unsigned)ESP.getFreeHeap());
  return ok;
}

static void zadanieSieci(void*) {
  uint32_t plikOst = 0, oknoOst = 0, zyweOst = 0, wifiOst = 0, spisOst = 0;
  bool pierwszy = true;
  for (;;) {
    if (stopSieci) { siecStoi = true; vTaskDelay(pdMS_TO_TICKS(100)); continue; }
    siecStoi = false;
    uint32_t m = millis();
    if (zegarOk() && (pierwszy || m - oknoOst > CO_ILE_OKNO)) {   // rozkład działa też bez sieci
      plikJest = wczytajPlik(); oknoOst = m; pierwszy = false;
    }
    if (WiFi.status() != WL_CONNECTED) {
      if (m - wifiOst > 20000) { wifiOst = m; WiFi.disconnect(); WiFi.begin(); }
      vTaskDelay(pdMS_TO_TICKS(300));
      continue;
    }
    if (!zegarOk()) { vTaskDelay(pdMS_TO_TICKS(200)); continue; }  // certyfikaty wymagają poprawnej daty
    if (!plikOst || m - plikOst > (plikJest ? CO_ILE_PLIK : 60000)) {
      bool ok = pobierzPlik();
      plikOst = ok ? m | 1 : (m - CO_ILE_PLIK + 300000) | 1;       // po błędzie ponów za 5 min (bez pliku: za minutę)
      if (!plikJest && !ok) plikOst = m | 1;
      if (ok) { plikJest = wczytajPlik(); oknoOst = m; zyweOst = 0; }
    }
    if (plikJest && (!zyweOst || m - zyweOst > CO_ILE_ZYWE)) {
      zyweOst = m | 1;
      bool wszystkie = true;
      char g[8]; strlcpy(g, lista.grupy, sizeof g);
      for (char* c = g; *c && !stopSieci; c++) wszystkie &= pobierzZywe(*c);
      // Serwer nadpisuje pliki w miejscu i czasem oddaje ucięte. Wtedy próbujemy szybciej.
      if (!wszystkie) zyweOst = (m - CO_ILE_ZYWE + 8000) | 1;
    } else if (plikJest && (!spisOst || m - spisOst > CO_ILE_SPIS)) {   // na końcu, żeby nie opóźniać odjazdów
      spisOst = pobierzSpis() ? m | 1 : (m - CO_ILE_SPIS + 600000) | 1;   // po błędzie ponów za 10 min
    }
    vTaskDelay(pdMS_TO_TICKS(200));
  }
}

// ---------------------------------------------------------------- ustawienia przez telefon
// Wyszukiwarka przystanków. Listę przeglądarka pobiera z pamięci tablicy (/spis), więc internet nie jest potrzebny.
static const char SZUKAJ[] PROGMEM = R"HTML(
<style>#wyn button{all:unset;display:block;box-sizing:border-box;width:100%;padding:10px;margin:4px 0;border:1px solid #888;border-radius:6px;text-align:left;cursor:pointer;line-height:1.35}#wyn small{opacity:.75}#wyb{font-weight:bold;margin:6px 0}</style>
<label for='szuk'>Przystanek</label><div id='wyb'></div>
<input id='szuk' autocomplete='off' placeholder='Zmień: wpisz kilka liter, np. bagatela'><div id='wyn'></div>
<script>(function(){
var E=function(i){return document.getElementById(i)},S=[],M={},stan=0;
function up(t){return t.toLowerCase().normalize('NFD').replace(/[\u0300-\u036f]/g,'').replace(/\u0142/g,'l').replace(/[^a-z0-9]+/g,' ').trim()}
function opis(k){var x=M[k];return x?x.p?x.p.n+', słupek '+x.nr:x.n:k}
function pokaz(){var k=E('stop').value;E('wyb').textContent='Teraz: '+(k?opis(k):'Rżąka (domyślny)')}
function guz(a,b,f){var g=document.createElement('button');g.type='button';g.appendChild(document.createTextNode(a));if(b){g.appendChild(document.createElement('br'));var m=document.createElement('small');m.textContent=b;g.appendChild(m)}g.onclick=f;E('wyn').appendChild(g)}
function czysc(){E('wyn').textContent=''}
function wybierz(k){if(E('stop').value!=k){E('linie').value='';E('kierunki').value=''}E('stop').value=k;czysc();E('szuk').value='';pokaz();E('wyb').textContent+='. Kliknij Save na dole.'}
function slupki(x){czysc();guz(x.n+': wszystkie kierunki',x.o,function(){wybierz(x.k)});x.s.forEach(function(y){guz('Słupek '+y.nr,y.o,function(){wybierz(y.k)})})}
function szukaj(){czysc();var q=up(E('szuk').value);if(!q)return;if(stan<2){E('wyn').textContent=stan?'Brak listy. Najpierw połącz tablicę z internetem i poczekaj 2 minuty.':'Wczytuję listę…';return}
var c=q.split(' '),w=S.filter(function(x){return c.every(function(z){return x.u.indexOf(z)>=0})});
w.sort(function(a,b){return (b.u.indexOf(q)==0)-(a.u.indexOf(q)==0)||a.n.localeCompare(b.n,'pl')});
if(!w.length)E('wyn').textContent='Nie ma takiego przystanku.';
w.slice(0,15).forEach(function(x){guz(x.n,x.o,function(){x.s.length?slupki(x):wybierz(x.k)})});
if(w.length>15)E('wyn').appendChild(document.createTextNode('Jest ich więcej, dopisz kilka liter.'))}
E('szuk').oninput=szukaj;
E('szuk').onkeydown=function(e){if(e.key=='Enter')e.preventDefault()};
window.addEventListener('load',function(){pokaz();fetch('/spis').then(function(r){if(!r.ok)throw 0;return r.text()}).then(function(t){var o;t.split('\n').forEach(function(l){var p=l.split('|');if(p.length<3)return;
if(p[1][0]=='>'){if(o)o.s.push(M[p[0]]={k:p[0],nr:p[1].slice(1),o:p[2],p:o})}else S.push(M[p[0]]=o={k:p[0],n:p[1],o:p[2],u:up(p[1]),s:[]})});stan=S.length?2:1;pokaz();if(E('szuk').value)szukaj()}).catch(function(){stan=1;if(E('szuk').value)szukaj()})})
})()</script>)HTML";

static void portal() {
  stopSieci = true;
  for (uint32_t t = millis(); !siecStoi && millis() - t < 45000;) delay(50);
  lcd.setBrightness(200);
  String haslo = "    hasło: " + u.haslo, qr = String("WIFI:T:WPA;S:") + SIEC_USTAWIEN + ";P:" + u.haslo + ";;";
  char tyt[40];
  snprintf(tyt, sizeof tyt, "Ustawienia (ekran %d/%d)", wersjaEkranu + 1, EkranCYD::WERSJE);
  ekran.komunikat(tyt, "1. Połącz telefon z siecią Tablica-MPK", haslo.c_str(), "2. Otworzy się strona. Jeśli nie: 192.168.4.1", qr.c_str());

  WiFiManager wm;
  struct Pole { const char *id, *opis; String wart; int dl; };
  const Pole pola[] = {
      {"adres", "Adres rozkładu", u.adres.length() ? u.adres : String("https://jumper90.github.io/tablica/"), 160},
      {"zapas", "Zapasowy adres rozkładu (może być pusty)", u.zapas, 160},
      {"linie", "Tylko linie, np. 144,195 (puste = wszystkie)", u.linie, 60},
      {"kierunki", "Tylko kierunki, np. Prądnik (puste = wszystkie)", u.kierunki, 90},
      {"wyglad", "Wygląd: 1 = klapki, 0 = zwykły", String(u.wyglad), 1},
      {"jasnosc", "Jasność w dzień, 5-100", String(u.jasnosc), 3},
      {"noc", "Jasność w nocy, 0-100", String(u.noc), 3},
      {"nocOd", "Noc od godziny", String(u.nocOd), 2},
      {"nocDo", "Noc do godziny", String(u.nocDo), 2},
      {"prog", "Próg czujnika światła (0 = noc według godzin)", String(u.prog), 4},
      {"negatyw", "Kolory odwrócone jak na negatywie? 1 = popraw", u.negatyw ? "1" : "0", 1},
      {"obrot", "Obraz do góry nogami? 1 = obróć", u.obrot ? "1" : "0", 1}};
  // Wybór przystanku trafia do ukrytego pola "stop", bo biblioteka zna tylko zwykłe pola.
  std::vector<std::unique_ptr<WiFiManagerParameter>> w;
  for (auto& x : pola) {
    w.emplace_back(new WiFiManagerParameter(x.id, x.opis, x.wart.c_str(), x.dl));
    if (!strcmp(x.id, "zapas")) {
      w.emplace_back(new WiFiManagerParameter(SZUKAJ));
      w.emplace_back(new WiFiManagerParameter("stop", "", u.stop.c_str(), 40, "type='hidden'", WFM_NO_LABEL));
    }
  }
  for (auto& x : w) wm.addParameter(x.get());
  bool zapisz = false;
  wm.setSaveParamsCallback([&] { zapisz = true; });
  wm.setCustomHeadElement("<meta charset='utf-8'>");
  wm.setTitle("Tablica odjazdów");
  std::vector<const char*> menu = {"wifi", "exit"};
  wm.setMenu(menu);
  wm.setWebServerCallback([&wm] {
    wm.server->on("/spis", [&wm] {
      File f = LittleFS.open(SPIS, "r");
      if (!f) { wm.server->send(404, "text/plain", ""); return; }
      wm.server->streamFile(f, "text/plain; charset=utf-8");
      f.close();
    });
  });
  wm.setShowInfoUpdate(false);
  wm.setBreakAfterConfig(true);
  wm.setConnectTimeout(20);
  wm.setConfigPortalTimeout(600);
  Serial.println("Otwieram siec ustawien Tablica-MPK");
  wm.startConfigPortal(SIEC_USTAWIEN, u.haslo.c_str());
  if (zapisz) {
    auto pole = [&](const char* id) -> String {
      for (auto& x : w) if (x->getID() && !strcmp(x->getID(), id)) return x->getValue();
      return "";
    };
    String adres = katalog(pole("adres")), zapas = katalog(pole("zapas")), stop = nazwaPliku(pole("stop"));
    if (adres != u.adres || stop != u.stop) LittleFS.remove(PLIK);   // nie pokazujemy odjazdów z poprzedniego miejsca
    if (adres != u.adres) LittleFS.remove(SPIS);
    Preferences q;
    q.begin("tablica", false);
    q.putString("adres", adres);
    q.putString("zapas", zapas);
    q.putString("stop", stop);
    q.putString("linie", pole("linie"));
    q.putString("kierunki", pole("kierunki"));
    q.putInt("wyglad", pole("wyglad") == "0" ? 0 : 1);
    q.putInt("jasnosc", constrain(pole("jasnosc").toInt(), 5, 100));
    q.putInt("noc", constrain(pole("noc").toInt(), 0, 100));
    q.putInt("nocOd", constrain(pole("nocOd").toInt(), 0, 23));
    q.putInt("nocDo", constrain(pole("nocDo").toInt(), 0, 23));
    q.putInt("prog", constrain(pole("prog").toInt(), 0, 4095));
    q.putBool("negatyw", pole("negatyw").toInt() == 1);
    q.putBool("obrot", pole("obrot").toInt() == 1);
    q.end();
  }
  ekran.komunikat("Ustawienia", zapisz ? "Zapisane. Uruchamiam ponownie…" : "Bez zmian. Uruchamiam ponownie…");
  delay(1200);
  ESP.restart();
}

// Krótkie naciśnięcie BOOT przełącza sterownik ekranu. Osobne zadanie, bo ma działać też przy czarnym ekranie i w ustawieniach.
static void przyciskBoot(void*) {
  pinMode(0, INPUT_PULLUP);
  for (int ile = 0;;) {
    vTaskDelay(pdMS_TO_TICKS(30));
    if (digitalRead(0) == LOW) { ile++; continue; }
    if (ile >= 2 && ile < 100) {             // restart dopiero po puszczeniu, inaczej płytka weszłaby w tryb wgrywania
      Preferences p;
      p.begin("tablica", false);
      p.putInt("ekran", (wersjaEkranu + 1) % EkranCYD::WERSJE);
      p.end();
      delay(50);
      ESP.restart();
    }
    ile = 0;
  }
}

static bool czyNoc(int godz, int swiatlo) {
  static bool noc = false;
  if (u.prog > 0) {                          // czujnik: im ciemniej, tym większy odczyt; histereza 20%
    if (swiatlo > u.prog) noc = true;
    else if (swiatlo < u.prog * 8 / 10) noc = false;
    return noc;
  }
  if (u.nocOd == u.nocDo) return false;
  return u.nocOd < u.nocDo ? godz >= u.nocOd && godz < u.nocDo : godz >= u.nocOd || godz < u.nocDo;
}

// ---------------------------------------------------------------- start i pętla ekranu
void setup() {
  Serial.begin(115200);
  blokada = xSemaphoreCreateMutex();
  czytajUstawienia();
  {
    Preferences p;
    p.begin("tablica", true);
    wersjaEkranu = p.getInt("ekran", 4) %  /* 4 = ST7789, sprawdzony na prawdziwej płytce */ EkranCYD::WERSJE;
    p.end();
  }
  lcd.wybierz(wersjaEkranu);
  bool ekranOk = lcd.init();
  xTaskCreate(przyciskBoot, "boot", 3072, nullptr, 1, nullptr);
  lcd.setRotation(u.obrot ? 3 : 1);
  if (u.negatyw) lcd.invertDisplay(!lcd.getInvert());
  Serial.printf("Tablica MPK. Ekran: %s, start %s, %dx%d, powod restartu %d, wolna pamiec %u\n", EkranCYD::nazwa(wersjaEkranu),
                ekranOk ? "ok" : "blad", (int)lcd.width(), (int)lcd.height(), (int)esp_reset_reason(), (unsigned)ESP.getFreeHeap());
  lcd.setBrightness(u.jasnosc * 255 / 100);
  ekran.start();
  if (!LittleFS.begin(true)) Serial.println("Błąd pamięci plików");
  if (LittleFS.exists("/przystanki.txt")) LittleFS.remove("/przystanki.txt");   // spis ze starszej wersji
  configTzTime("CET-1CEST,M3.5.0,M10.5.0/3", "pl.pool.ntp.org", "tempus1.gum.gov.pl", "time.google.com");
  analogSetPinAttenuation(34, ADC_0db);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  bool maWifi;
  { WiFiManager wm; maWifi = wm.getWiFiIsSaved(); }
  if (!maWifi || !u.adres.length()) portal();   // pierwszy raz; po awarii routera sam ponawia łączenie
  if (u.wyglad) klapki.start();
  WiFi.begin();
  xTaskCreatePinnedToCore(zadanieSieci, "siec", 14336, nullptr, 1, nullptr, 0);
}

void loop() {
  static uint32_t rysOst = 0, dotyk = 0, dotykOst = 0, jasnoDo = 0;
  static bool przygaszony = false, bylPrzygaszony = false;
  static float swiatlo = 0;
  static int jasOst = -1;
  uint32_t m = millis();
  uint16_t x, y;
  if (lcd.getTouch(&x, &y)) {
    if (!dotyk) { dotyk = m | 1; bylPrzygaszony = przygaszony; }
    dotykOst = m;
    jasnoDo = m + 30000;                     // dotknięcie rozjaśnia ekran na 30 s
    if (m - dotyk > 4000) portal();          // przytrzymanie 4 s otwiera ustawienia
  } else if (dotyk && m - dotykOst > 80) {   // puszczony; krótkie przerwy w odczycie pomijamy
    // Krótkie dotknięcie pokazuje następne odjazdy. Na przygaszonym ekranie pierwsze tylko rozjaśnia.
    if (u.wyglad && !bylPrzygaszony && dotykOst - dotyk < 1000) { klapki.dalej(m); rysOst = m - 1000; }
    dotyk = 0;
  }

  swiatlo += (analogRead(34) - swiatlo) * 0.05f;
  if (m - rysOst > 250) {
    int64_t t = time(nullptr);
    struct tm c; time_t tt = t; localtime_r(&tt, &c);
    bool jasno = (int32_t)(jasnoDo - m) > 0 && jasnoDo;
    bool noc = zegarOk() && czyNoc(c.tm_hour, (int)swiatlo);
    przygaszony = noc && !jasno && u.noc < u.jasnosc;
    int jas = (noc && !jasno ? u.noc : u.jasnosc) * 255 / 100;
    if (jas != jasOst) { lcd.setBrightness(jas); jasOst = jas; }
    tab::Status st;
    st.wifi = WiFi.status() == WL_CONNECTED;
    st.czas = zegarOk();
    st.czujnik = dotyk && (!u.wyglad || m - dotyk > 1000) ? (int)swiatlo : -1;
    // Gdy sieć właśnie zapisuje listę, nie czekamy: klapki i dotyk działają dalej, a listę weźmiemy za chwilę.
    if (xSemaphoreTake(blokada, pdMS_TO_TICKS(5)) == pdTRUE) {
      rysOst = m;
      st.zywe = czasZywych;
      lista.postarz(t);
      if (u.wyglad) klapki.ustaw(lista, st, t, m); else ekran.rysuj(lista, st, t);
      xSemaphoreGive(blokada);
    }
  }
  bool ruch = u.wyglad && klapki.animuj(millis());
  delay(ruch ? 4 : 20);
}
