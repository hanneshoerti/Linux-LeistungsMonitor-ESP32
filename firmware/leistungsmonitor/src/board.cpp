#include "board.h"
#include <Arduino_GFX_Library.h>
#include <Wire.h>
#include <lvgl.h>

static const uint8_t EXPANDER = 0x20, FT3168 = 0x38, CST820 = 0x15;

static Arduino_GFX *gfx;
static uint8_t touch_addr;
static uint32_t last_touch;
static uint8_t level = 0;
static bool swallow = false;  // Die Berührung zum Aufwecken löst nichts aus

static bool write_reg(uint8_t dev, uint8_t reg, uint8_t val) {
  Wire.beginTransmission(dev);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

static bool present(uint8_t dev) {
  Wire.beginTransmission(dev);
  return Wire.endTransmission() == 0;
}

static bool read_touch(uint16_t &x, uint16_t &y) {
  // Beide Touch-Chips legen Anzahl und Koordinaten ab Register 2 gleich ab
  Wire.beginTransmission(touch_addr);
  Wire.write(0x02);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(touch_addr, (uint8_t)5) != 5) return false;
  uint8_t n = Wire.read() & 0x0F;
  uint8_t xh = Wire.read(), xl = Wire.read(), yh = Wire.read(), yl = Wire.read();
  if (n == 0 || n > 5) return false;
  x = (xh & 0x0F) << 8 | xl;
  y = (yh & 0x0F) << 8 | yl;
  return x < LCD_W && y < LCD_H;
}

static void touch_cb(lv_indev_drv_t *, lv_indev_data_t *d) {
  static uint16_t x, y;
  bool on = read_touch(x, y);
  if (on) {
    if (level < 30) swallow = true;
    last_touch = millis();
  } else {
    swallow = false;
  }
  d->point.x = x;
  d->point.y = y;
  d->state = on && !swallow ? LV_INDEV_STATE_PR : LV_INDEV_STATE_REL;
}

static void flush_cb(lv_disp_drv_t *d, const lv_area_t *a, lv_color_t *c) {
  gfx->draw16bitRGBBitmap(a->x1, a->y1, (uint16_t *)c, a->x2 - a->x1 + 1, a->y2 - a->y1 + 1);
  lv_disp_flush_ready(d);
}

// Beide Anzeigen verlangen gerade Startpunkte und gerade Breiten
static void round_cb(lv_disp_drv_t *, lv_area_t *a) {
  a->x1 &= ~1;
  a->y1 &= ~1;
  a->x2 |= 1;
  a->y2 |= 1;
}

void board_init() {
  Wire.begin(15, 14, 400000);
  // Anzeige und Touch hängen mit ihren Reset-Leitungen am Portbaustein
  const uint8_t pins = 0b01000111;
  write_reg(EXPANDER, 1, (uint8_t)~pins);
  write_reg(EXPANDER, 3, (uint8_t)~pins);
  delay(20);
  write_reg(EXPANDER, 1, 0xFF);
  delay(60);

  // Der CST820 antwortet nach dem Reset nur kurz sicher, deshalb mehrmals fragen
  for (int i = 0; i < 25 && !touch_addr; i++) {
    if (present(CST820)) touch_addr = CST820;
    else if (present(FT3168)) touch_addr = FT3168;
    else delay(20);
  }
  if (!touch_addr) touch_addr = CST820;
  if (touch_addr == CST820) write_reg(CST820, 0xFE, 1);  // Ruhezustand des Touch-Chips aus

  Arduino_DataBus *bus = new Arduino_ESP32QSPI(12, 11, 4, 5, 6, 7);
  if (board_revision() == 2) gfx = new Arduino_CO5300(bus, GFX_NOT_DEFINED, 0, LCD_W, LCD_H, 16, 0, 0, 0);
  else gfx = new Arduino_SH8601(bus, GFX_NOT_DEFINED, 0, LCD_W, LCD_H);
  gfx->begin();
  gfx->fillScreen(RGB565_BLACK);

  lv_init();
  static const uint32_t PX = LCD_W * 40;
  static lv_disp_draw_buf_t db;
  lv_color_t *buf = (lv_color_t *)heap_caps_malloc(PX * sizeof(lv_color_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  lv_disp_draw_buf_init(&db, buf, NULL, PX);
  static lv_disp_drv_t dd;
  lv_disp_drv_init(&dd);
  dd.hor_res = LCD_W;
  dd.ver_res = LCD_H;
  dd.flush_cb = flush_cb;
  dd.rounder_cb = round_cb;
  dd.draw_buf = &db;
  lv_disp_drv_register(&dd);
  static lv_indev_drv_t id;
  lv_indev_drv_init(&id);
  id.type = LV_INDEV_TYPE_POINTER;
  id.read_cb = touch_cb;
  lv_indev_drv_register(&id);
}

int board_revision() { return touch_addr == FT3168 ? 1 : 2; }

void board_brightness(uint8_t value) {
  if (value == level) return;
  level = value;
  if (board_revision() == 2) static_cast<Arduino_CO5300 *>(gfx)->setBrightness(value);
  else static_cast<Arduino_SH8601 *>(gfx)->setBrightness(value);
}

uint32_t board_last_touch() { return last_touch; }
