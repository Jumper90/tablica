// Ręczny wybór sterownika ekranu, gdy automat go nie rozpozna. Piny płytki ESP32-2432S028R.
#pragma once
class PanelReczny : public lgfx::LGFX_Device {
#ifdef PANEL_ST7789
  lgfx::Panel_ST7789 panel_;
#else
  lgfx::Panel_ILI9341 panel_;
#endif
  lgfx::Bus_SPI bus_;
  lgfx::Light_PWM swiatlo_;
  lgfx::Touch_XPT2046 dotyk_;
 public:
  PanelReczny() {
    { auto c = bus_.config(); c.spi_host = HSPI_HOST; c.spi_mode = 0; c.freq_write = 40000000; c.freq_read = 16000000;
      c.pin_sclk = 14; c.pin_mosi = 13; c.pin_miso = 12; c.pin_dc = 2; bus_.config(c); panel_.setBus(&bus_); }
    { auto c = panel_.config(); c.pin_cs = 15; c.pin_rst = -1; c.pin_busy = -1; c.panel_width = 240; c.panel_height = 320;
#ifndef PANEL_ST7789
      c.offset_rotation = 2;
#endif
      c.bus_shared = false; panel_.config(c); }
    { auto c = swiatlo_.config(); c.pin_bl = 21; c.freq = 12000; c.pwm_channel = 7; swiatlo_.config(c); panel_.setLight(&swiatlo_); }
    { auto c = dotyk_.config(); c.x_min = 300; c.x_max = 3900; c.y_min = 3700; c.y_max = 200; c.pin_int = -1; c.bus_shared = false;
      c.spi_host = -1; c.pin_sclk = 25; c.pin_mosi = 32; c.pin_miso = 39; c.pin_cs = 33; dotyk_.config(c); panel_.setTouch(&dotyk_); }
    setPanel(&panel_);
  }
};
