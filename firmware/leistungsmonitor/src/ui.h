#pragma once
#include "model.h"

struct UiActions {
  void (*scan)();
  void (*join)(const char *ssid, const char *pass);
  void (*forget)(const char *ssid);
  void (*leave_wifi)();  // WLAN-Auswahl ohne Änderung verlassen
  void (*brightness)(uint8_t value);
};

void ui_init(const UiActions &actions, uint8_t brightness);
void ui_stats(const Stats &s);
void ui_no_pc();
void ui_info(const DeviceInfo &i);
void ui_show_dashboard();
// Ganzseitige Meldung; percent < 0 blendet den Balken aus
void ui_message(const char *title, const char *text, int percent);
// WLAN-Auswahl. hint steht über der Liste, can_leave zeigt den Zurück-Knopf
void ui_wifi_searching(bool can_leave);
void ui_wifi_list(const Net *nets, int count, const char *hint, bool can_leave);
// Verschiebt das Bild um wenige Pixel gegen Einbrennen
void ui_shift(int step);
