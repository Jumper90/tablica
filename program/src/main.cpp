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
#if defined(PANEL_ILI9341) || defined(PANEL_ST7789)
#include "panel_reczny.h"
static PanelReczny lcd;
#else
#include <LGFX_AUTODETECT.hpp>
static LGFX lcd;
#endif
#include "ekran.h"
#include "klapki.h"

extern const uint8_t URZEDY[] asm("_binary_certs_x509_crt_bundle_bin_start");

static const char* ZTP = "https://gtfs.ztp.krakow.pl/TripUpdates_";
static const char* SIEC_USTAWIEN = "Tablica-MPK";
static const char* PLIK = "/odjazdy.txt";
static const char* PLIK_TMP = "/nowy.txt";
static const char* SPIS = "/przystanki.txt";
static const uint32_t CO_ILE_ZYWE = 30000, CO_ILE_PLIK = 3600000, CO_ILE_OKNO = 600000;

struct Ustawienia {
  String adres, stop, linie, kierunki, haslo;   // adres = katalog na GitHub Pages, stop = nazwa pliku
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
// Czyta odpowiedź kawałkami. Prawda tylko, gdy przyszła cała.
static bool pobierz(const String& url, size_t limit, const std::function<bool(const uint8_t*, size_t)>& dalej) {
  if (!url.startsWith("https://")) { log_e("adres musi zaczynać się od https://"); return false; }
  std::unique_ptr<WiFiClientSecure> k(new WiFiClientSecure);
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
  return ok && ile > 0 && (dl < 0 || ile == (size_t)dl);
}

// Plik jest dobry, gdy ma nagłówek i na końcu zgadza się liczba wierszy.
static bool plikDobry(const char* nazwa) {
  File f = LittleFS.open(nazwa, "r");
  if (!f) return false;
  char b[300];
  bool nag = false; int n = 0, koniec = -1;
  while (f.available()) {
    size_t d = f.readBytesUntil('\n', b, sizeof b - 1); b[d] = 0;
    if (!strncmp(b, "#TMPK1|", 7)) nag = true;
    else if (!strncmp(b, "#KONIEC|", 8)) koniec = atoi(b + 8);
    else if (d) n++;
  }
  f.close();
  return nag && koniec == n;
}

// Spis przystanków: „plik|nazwa” w każdym wierszu. Zwraca prawdę, gdy plik jest cały.
static bool czytajSpis(const char* nazwa, std::vector<std::pair<String, String>>& w) {
  w.clear();
  File f = LittleFS.open(nazwa, "r");
  if (!f) return false;
  int ile = -1;
  while (f.available() && w.size() < 60) {
    String l = f.readStringUntil('\n'); l.trim();
    if (l.startsWith("#PRZ1|")) { ile = l.substring(6).toInt(); continue; }
    int k = l.indexOf('|');
    if (k > 0) w.push_back({l.substring(0, k), l.substring(k + 1)});
  }
  f.close();
  return ile > 0 && (int)w.size() == min(ile, 60);
}

static void pobierzSpis() {
  File f = LittleFS.open(PLIK_TMP, "w");
  if (!f) return;
  bool ok = pobierz(u.adres + "przystanki.txt", 8000, [&](const uint8_t* d, size_t n) { return f.write(d, n) == n; });
  f.close();
  std::vector<std::pair<String, String>> w;
  if (ok && czytajSpis(PLIK_TMP, w)) {
    LittleFS.remove(SPIS); LittleFS.rename(PLIK_TMP, SPIS);
    bool jest = !u.stop.length();
    for (auto& x : w) jest |= x.first == u.stop;
    if (!jest) Serial.printf("Przystanku %s nie ma już w spisie\n", u.stop.c_str());
  } else LittleFS.remove(PLIK_TMP);
}

static bool pobierzPlik() {
  pobierzSpis();
  File f = LittleFS.open(PLIK_TMP, "w");
  if (!f) return false;
  bool ok = pobierz(u.adres + (u.stop.length() ? u.stop : String("odjazdy")) + ".txt", 1200000, [&](const uint8_t* d, size_t n) { return f.write(d, n) == n; });
  f.close();
  if (ok && plikDobry(PLIK_TMP)) {
    LittleFS.remove(PLIK);
    if (LittleFS.rename(PLIK_TMP, PLIK)) { Serial.println("Rozkład pobrany"); return true; }
  }
  LittleFS.remove(PLIK_TMP);                 // stary, dobry plik zostaje
  Serial.println("Rozkładu nie udało się pobrać");
  return false;
}

static bool wczytajPlik() {
  File f = LittleFS.open(PLIK, "r");
  if (!f) return false;
  int64_t t = time(nullptr);
  char b[300];
  xSemaphoreTake(blokada, portMAX_DELAY);
  lista.zacznij();
  while (f.available()) {
    size_t d = f.readBytesUntil('\n', b, sizeof b - 1); b[d] = 0;
    lista.wiersz(b, t);
  }
  bool ok = lista.kompletny();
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
  uint32_t plikOst = 0, oknoOst = 0, zyweOst = 0, wifiOst = 0;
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
    }
    vTaskDelay(pdMS_TO_TICKS(200));
  }
}

// ---------------------------------------------------------------- ustawienia przez telefon
static String html(const String& s) {
  String w;
  for (char c : s) switch (c) {
    case '&': w += "&amp;"; break; case '<': w += "&lt;"; break; case '>': w += "&gt;"; break;
    case '"': w += "&quot;"; break; case '\'': w += "&#39;"; break; default: w += c;
  }
  return w;
}
static String wybor() {                      // lista przystanków z ostatnio pobranego spisu
  std::vector<std::pair<String, String>> w;
  czytajSpis(SPIS, w);
  String s = "<option value=''>Pierwszy z listy</option>";
  bool jest = !u.stop.length();
  for (auto& x : w) {
    bool ten = x.first == u.stop; jest |= ten;
    s += "<option value='" + html(x.first) + (ten ? "' selected>" : "'>") + html(x.second) + " (" + html(x.first) + ")</option>";
  }
  if (!jest) s += "<option value='" + html(u.stop) + "' selected>" + html(u.stop) + " (nie ma go na liście)</option>";
  return s;
}
static void portal() {
  stopSieci = true;
  for (uint32_t t = millis(); !siecStoi && millis() - t < 45000;) delay(50);
  lcd.setBrightness(200);
  String haslo = "    hasło: " + u.haslo, qr = String("WIFI:T:WPA;S:") + SIEC_USTAWIEN + ";P:" + u.haslo + ";;";
  ekran.komunikat("Ustawienia", "1. Połącz telefon z siecią Tablica-MPK", haslo.c_str(), "2. Otworzy się strona. Jeśli nie: 192.168.4.1", qr.c_str());

  WiFiManager wm;
  struct Pole { const char *id, *opis; String wart; int dl; };
  const Pole pola[] = {
      {"adres", "Adres rozkładu na GitHubie", u.adres, 160},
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
  String sel = "<label>Przystanek</label><select onchange=\"document.getElementById('stop').value=this.value\">" + wybor() + "</select>";
  std::vector<std::unique_ptr<WiFiManagerParameter>> w;
  for (auto& x : pola) {
    w.emplace_back(new WiFiManagerParameter(x.id, x.opis, x.wart.c_str(), x.dl));
    if (!strcmp(x.id, "adres")) {
      w.emplace_back(new WiFiManagerParameter(sel.c_str()));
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
  wm.setShowInfoUpdate(false);
  wm.setBreakAfterConfig(true);
  wm.setConnectTimeout(20);
  wm.setConfigPortalTimeout(600);
  wm.startConfigPortal(SIEC_USTAWIEN, u.haslo.c_str());
  if (zapisz) {
    auto pole = [&](const char* id) -> String {
      for (auto& x : w) if (x->getID() && !strcmp(x->getID(), id)) return x->getValue();
      return "";
    };
    String adres = katalog(pole("adres")), stop = nazwaPliku(pole("stop"));
    if (adres != u.adres || stop != u.stop) LittleFS.remove(PLIK);   // nie pokazujemy odjazdów z poprzedniego miejsca
    if (adres != u.adres) LittleFS.remove(SPIS);
    Preferences q;
    q.begin("tablica", false);
    q.putString("adres", adres);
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
  lcd.init();
  lcd.setRotation(u.obrot ? 3 : 1);
  if (u.negatyw) lcd.invertDisplay(!lcd.getInvert());
  if (lcd.width() != 320) Serial.println("Nie rozpoznano ekranu. Ustaw PANEL_ILI9341 albo PANEL_ST7789 w platformio.ini.");
  lcd.setBrightness(u.jasnosc * 255 / 100);
  ekran.start();
  if (!LittleFS.begin(true)) Serial.println("Błąd pamięci plików");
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
