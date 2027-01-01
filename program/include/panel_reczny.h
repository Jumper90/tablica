// Ekran płytki ESP32-2432S028R. Krótkie naciśnięcie BOOT wybiera następny sterownik z panele.h i zapamiętuje go.
#pragma once
#include "panele.h"
class EkranCYD : public lgfx::LGFX_Device {
  tab::Panele panele_;
  lgfx::Bus_SPI bus_;
  lgfx::Light_PWM swiatlo_;
  lgfx::Touch_XPT2046 dotyk_;
 public:
  static const int WERSJE = tab::WERSJE_EKRANU;
  static const char* nazwa(int w) { return tab::Panele::nazwa(w); }
  void wybierz(int w) {                      // wywołaj przed init()
    { auto c = bus_.config(); c.spi_host = HSPI_HOST; c.spi_mode = 0; c.freq_write = 40000000; c.freq_read = 16000000;
      c.pin_sclk = 14; c.pin_mosi = 13; c.pin_miso = 12; c.pin_dc = 2; bus_.config(c); }
    { auto c = swiatlo_.config(); c.pin_bl = 21; c.freq = 12000; c.pwm_channel = 7; swiatlo_.config(c); }
    { auto c = dotyk_.config(); c.x_min = 300; c.x_max = 3900; c.y_min = 3700; c.y_max = 200; c.pin_int = -1; c.bus_shared = false;
      c.spi_host = -1; c.pin_sclk = 25; c.pin_mosi = 32; c.pin_miso = 39; c.pin_cs = 33; dotyk_.config(c); }
    lgfx::Panel_LCD* p = panele_.wybierz(w);
    p->setBus(&bus_);
    p->setLight(&swiatlo_);
    p->setTouch(&dotyk_);                    // dotyk liczy się tylko jako „dotknięto”, miejsce nie ma znaczenia
    setPanel(p);
  }
};
