#pragma once
#include <stdint.h>

// Waveshare ESP32-S3-Touch-AMOLED-1.8
//   V1: Anzeige SH8601, Touch FT3168 (0x38)
//   V2: Anzeige CO5300, Touch CST820 (0x15)
static const int LCD_W = 368, LCD_H = 448;

void board_init();                     // Reset, Erkennung, Anzeige und LVGL starten
int board_revision();                  // 1 oder 2
void board_brightness(uint8_t value);  // 0 schaltet das Bild aus
uint32_t board_last_touch();           // millis() der letzten Berührung
