// Leistungsmonitor für Waveshare ESP32-S3-Touch-AMOLED-1.8
#include "src/board.h"
#include "src/pc_link.h"
#include "src/store.h"
#include "src/ui.h"
#include "src/version.h"
#include "src/web.h"
#include "src/wlan.h"
#include <ESPmDNS.h>
#include <WiFi.h>
#include <esp_ota_ops.h>
#include <lvgl.h>

SET_LOOP_TASK_STACK_SIZE(16 * 1024);  // Zeichnen läuft auch aus dem Upload heraus

static uint8_t shown_brightness;
static uint32_t slider_at;
static bool services;

// Neue Firmware gilt erst nach 20 Sekunden stabilem Lauf als gut.
// Stürzt sie vorher ab, startet der Bootloader wieder die alte.
extern "C" bool verifyRollbackLater() { return true; }

static void on_brightness(uint8_t v) {
  shown_brightness = v;
  slider_at = millis();  // erst speichern, wenn der Regler ruht
}

static void update_info() {
  DeviceInfo i;
  if (wlan::connected()) {
    strlcpy(i.ssid, WiFi.SSID().c_str(), sizeof i.ssid);
    strlcpy(i.ip, WiFi.localIP().toString().c_str(), sizeof i.ip);
  }
  strlcpy(i.password, store::password().c_str(), sizeof i.password);
  strlcpy(i.fw, FW_VERSION, sizeof i.fw);
  strlcpy(i.pc, pc_link::host(), sizeof i.pc);
  ui_info(i);
}

// AMOLED schonen: ohne PC nach zwei Minuten dunkler, nach zehn Minuten aus
static void update_brightness(uint32_t now) {
  static uint32_t active;
  if (slider_at && now - slider_at > 1000) {
    slider_at = 0;
    store::set_brightness(shown_brightness);
  }
  if (!slider_at) shown_brightness = store::brightness();
  if (pc_link::active()) active = now;
  uint32_t idle = min(now - active, now - board_last_touch());
  board_brightness(idle > 600000 ? 0 : idle > 120000 ? 25 : shown_brightness);
}

void setup() {
  Serial.begin(115200);
  store::begin();
  board_init();
  Serial.printf("Leistungsmonitor %s, Board V%d\n", FW_VERSION, board_revision());
  ui_init({wlan::open_selection, wlan::join, wlan::forget, wlan::leave, on_brightness}, store::brightness());
  update_info();
  wlan::begin();
}

void loop() {
  static uint32_t second, minute;
  static int step;
  static bool confirmed;
  uint32_t now = millis();

  wlan::loop();
  if (wlan::connected() && !services) {
    services = true;
    pc_link::begin();
    web::begin();
    if (MDNS.begin("leistungsmonitor")) {
      MDNS.addService("lmonitor", "tcp", 4210);
      MDNS.addService("http", "tcp", 80);
    }
  }
  if (services) {
    pc_link::loop();
    web::loop();
  }
  if (now - second >= 1000) {
    second = now;
    update_info();
    if (!confirmed && now > 20000) {
      confirmed = true;
      esp_ota_mark_app_valid_cancel_rollback();
    }
  }
  if (now - minute >= 60000) {
    minute = now;
    ui_shift(++step);
  }
  update_brightness(now);
  lv_timer_handler();
  delay(3);
}
