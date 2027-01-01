// Sterowniki ekranu dla różnych partii płytki ESP32-2432S028R. Osobny plik, żeby sprawdzić je też na PC.
#pragma once
#include <cstring>
#include <lgfx/v1/panel/Panel_ILI9341.hpp>
#include <lgfx/v1/panel/Panel_ST7789.hpp>
namespace tab {
// Sterownik, który nie umie sam zamienić szerokości z wysokością. Zamieniamy je w programie:
// każdy wiersz obrazu wysyłamy jako kolumnę wyświetlacza.
struct PanelObrocony : public lgfx::Panel_ILI9341_2 {
  typedef lgfx::Panel_ILI9341_2 B;
  void setRotation(uint_fast8_t r) override {
    r &= 7;
    B::setRotation(0);
    _rotation = r;
    _internal_rotation = r;
    std::swap(_width, _height);
    update_madctl();
  }
  uint8_t getMadCtl(uint8_t r) const override { return r & 2 ? MAD_MX | MAD_MY : 0; }
  void setWindow(uint_fast16_t xs, uint_fast16_t ys, uint_fast16_t xe, uint_fast16_t ye) override {
    xs_ = x_ = xs; xe_ = xe; ys_ = y_ = ys; ye_ = ye;
  }
  void drawPixelPreclipped(uint_fast16_t x, uint_fast16_t y, uint32_t k) override { writeFillRectPreclipped(x, y, 1, 1, k); }
  void writeFillRectPreclipped(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w, uint_fast16_t h, uint32_t k) override {
    bool tr = _in_transaction;
    if (!tr) begin_transaction();
    set_window_8(y, x, y + h - 1, x + w - 1, CMD_RAMWR);
    _bus->writeDataRepeat(k, _write_bits, (uint32_t)w * h);
    if (!tr) end_transaction();
  }
  void writeBlock(uint32_t k, uint32_t ile) override {
    while (ile) {
      uint32_t n = kawalek(ile);
      writeFillRectPreclipped(x_, y_, n, 1, k);
      przesun(n); ile -= n;
    }
  }
  void writePixels(lgfx::pixelcopy_t* p, uint32_t ile, bool) override {
    while (ile) {
      uint32_t n = kawalek(ile);
      p->fp_copy(buf_, 0, n, p);
      wiersz(x_, y_, n, p->dst_bits >> 3);
      przesun(n); ile -= n;
    }
  }
  void writeImage(uint_fast16_t x, uint_fast16_t y, uint_fast16_t w, uint_fast16_t h, lgfx::pixelcopy_t* p, bool) override {
    auto sx = p->src_x;
    for (; h; h--, y++) {
      if (p->no_convert) {
        uint32_t b = p->dst_bits >> 3;
        memcpy(buf_, (const uint8_t*)p->src_data + (sx + p->src_y * p->src_bitwidth) * b, w * b);
        wiersz(x, y, w, b);
      } else if (p->transp == lgfx::pixelcopy_t::NON_TRANSP) {
        p->fp_copy(buf_, 0, w, p);
        wiersz(x, y, w, p->dst_bits >> 3);
      } else {
        uint32_t i = 0;
        while (w != (i = p->fp_skip(i, w, p))) {
          uint32_t n = p->fp_copy(buf_, 0, w - i, p);
          wiersz(x + i, y, n, p->dst_bits >> 3);
          if (w == (i += n)) break;
        }
      }
      p->src_x = sx;
      p->src_y++;
    }
  }
  void readRect(uint_fast16_t, uint_fast16_t, uint_fast16_t w, uint_fast16_t h, void* d, lgfx::pixelcopy_t* p) override {
    memset(d, 0, (size_t)w * h * (p->dst_bits >> 3));
  }
 private:
  uint16_t xs_ = 0, xe_ = 0, ys_ = 0, ye_ = 0, x_ = 0, y_ = 0;
  uint8_t buf_[320 * 3];
  uint32_t kawalek(uint32_t ile) const { uint32_t n = xe_ - x_ + 1; return n < ile ? n : ile; }
  void przesun(uint32_t n) { if ((x_ += n) > xe_) { x_ = xs_; if (++y_ > ye_) y_ = ys_; } }
  void wiersz(int x, int y, uint32_t n, uint32_t b) {
    bool tr = _in_transaction;
    if (!tr) begin_transaction();
    set_window_8(y, x, y, x + n - 1, CMD_RAMWR);
    _bus->writeBytes(buf_, n * b, true, false);
    _bus->wait();                            // bufor zaraz użyjemy znowu
    if (!tr) end_transaction();
  }
};

static const int WERSJE_EKRANU = 6;
struct Panele {
  lgfx::Panel_ILI9341_2 ili2;
  lgfx::Panel_ILI9341 ili;
  lgfx::Panel_ST7789 st;
  PanelObrocony obr;
  static const char* nazwa(int w) {
    static const char* const n[] = {"poziomy", "obrot w programie", "ILI9341 nowy", "poziomy lustro", "ST7789", "ILI9341 stary"};
    return n[w];
  }
  lgfx::Panel_LCD* wybierz(int w) {
    switch (w) {
      case 1: return ustaw(obr, 240, 320, 0, true);
      case 2: return ustaw(ili2, 240, 320, 4, false);
      case 3: return ustaw(ili2, 320, 240, 5, true);
      case 4: return ustaw(st, 240, 320, 0, false);
      case 5: return ustaw(ili, 240, 320, 2, false);
      default: return ustaw(ili2, 320, 240, 3, true);
    }
  }
 private:
  template <class P> lgfx::Panel_LCD* ustaw(P& p, int sz, int wy, int obrot, bool rgb) {
    auto c = p.config();
    c.pin_cs = 15; c.pin_rst = -1; c.pin_busy = -1;
    c.panel_width = c.memory_width = sz; c.panel_height = c.memory_height = wy;
    c.offset_rotation = obrot; c.rgb_order = rgb; c.bus_shared = false;
    p.config(c);
    return &p;
  }
};
}  // namespace tab
