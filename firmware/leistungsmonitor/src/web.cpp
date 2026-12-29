#include "web.h"
#include "board.h"
#include "login_guard.h"
#include "page.h"
#include "pc_link.h"
#include "store.h"
#include "ui.h"
#include "version.h"
#include <ArduinoJson.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <lvgl.h>

static WebServer server(80);
static uint32_t restart_at;

static LoginGuard guard;

// Zählt nur Anfragen mit falschem Passwort, nicht den ersten Aufruf ohne Anmeldung
static bool logged_in() {
  if (guard.locked(millis())) return false;
  if (server.authenticate("admin", store::password().c_str())) {
    guard.success();
    return true;
  }
  if (server.hasHeader("Authorization")) guard.fail(millis());
  return false;
}

// Der eigene Header verhindert, dass fremde Webseiten im Browser Befehle auslösen
static bool allowed(bool change) {
  if (!logged_in()) {
    if (guard.locked(millis())) {
      server.send(429, "text/plain; charset=utf-8", "Zu viele Fehlversuche. Bitte später erneut versuchen.");
      return false;
    }
    server.requestAuthentication(BASIC_AUTH, "Leistungsmonitor");
    return false;
  }
  if (change && server.header("X-LM") != "1") {
    server.send(403, "text/plain", "Nicht erlaubt");
    return false;
  }
  return true;
}

static void send_info() {
  JsonDocument d;
  d["fw"] = FW_VERSION;
  d["board"] = board_revision();
  d["ssid"] = WiFi.SSID();
  d["rssi"] = WiFi.RSSI();
  d["ip"] = WiFi.localIP().toString();
  d["pc"] = pc_link::host();
  d["brightness"] = store::brightness();
  d["uptime"] = millis() / 1000;
  JsonArray a = d["networks"].to<JsonArray>();
  for (auto &n : store::networks()) a.add(n.ssid);
  String s;
  serializeJson(d, s);
  server.send(200, "application/json", s);
}

// ---------- Update ----------

static struct {
  bool active, ok, marker;
  size_t done, total;
  uint32_t drawn;
  String error;
  uint8_t tail[sizeof FW_MARKER];
  size_t tail_len;
} up;

static bool contains(const uint8_t *p, size_t n) {
  return n >= sizeof FW_MARKER - 1 && memmem(p, n, FW_MARKER, sizeof FW_MARKER - 1);
}

// Sucht die Kennung auch dann, wenn sie genau auf einer Paketgrenze liegt
static void look_for_marker(const uint8_t *p, size_t n) {
  const size_t keep = sizeof FW_MARKER - 2;
  if (up.marker || !n) return;
  uint8_t join[2 * sizeof FW_MARKER];
  size_t head = min(n, keep);
  memcpy(join, up.tail, up.tail_len);
  memcpy(join + up.tail_len, p, head);
  up.marker = contains(join, up.tail_len + head) || contains(p, n);
  if (n >= keep) {
    memcpy(up.tail, p + n - keep, keep);
    up.tail_len = keep;
  } else {
    size_t all = up.tail_len + n, k = min(all, keep);
    memmove(up.tail, join + all - k, k);
    up.tail_len = k;
  }
}

static void fail(const String &why) {
  if (up.error.isEmpty()) up.error = why;
  if (Update.isRunning()) Update.abort();
  up.ok = false;
}

static void on_upload() {
  HTTPUpload &u = server.upload();
  if (u.status == UPLOAD_FILE_START) {
    up = {};
    if (!logged_in() || server.header("X-LM") != "1") return;
    up.active = up.ok = true;
    up.total = server.header("X-Size").toInt();
    pc_link::stop();
    ui_message("Update läuft", "Bitte nicht ausschalten.", 0);
    lv_refr_now(NULL);
    if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) fail(Update.errorString());
  } else if (!up.active) {
    return;
  } else if (u.status == UPLOAD_FILE_WRITE && up.ok) {
    if (up.done == 0) {
      // Die Komplettdatei beginnt mit dem Bootloader und darf hier nicht landen
      uint32_t magic = 0;
      if (u.currentSize >= 36) memcpy(&magic, u.buf + 32, 4);
      if (u.buf[0] != 0xE9 || magic != 0xABCD5432) {
        fail("Falsche Datei. Bitte leistungsmonitor-update.bin verwenden.");
        return;
      }
    }
    look_for_marker(u.buf, u.currentSize);
    if (Update.write(u.buf, u.currentSize) != u.currentSize) {
      fail(Update.errorString());
      return;
    }
    up.done += u.currentSize;
    if (millis() - up.drawn > 250) {
      up.drawn = millis();
      ui_message("Update läuft", "Bitte nicht ausschalten.", up.total ? min<size_t>(100, up.done * 100 / up.total) : 50);
      lv_refr_now(NULL);
    }
  } else if (u.status == UPLOAD_FILE_END && up.ok) {
    if (!up.marker) fail("Diese Firmware gehört nicht zum Leistungsmonitor.");
    else if (!Update.end(true)) fail(Update.errorString());
  } else if (u.status == UPLOAD_FILE_ABORTED) {
    fail("Übertragung abgebrochen");
    ui_show_dashboard();
  }
}

static void on_update_done() {
  if (!allowed(true)) return;
  if (up.active && up.ok) {
    server.send(200, "text/plain", "OK");
    ui_message("Update fertig", "Das Display startet neu.", 100);
    restart_at = millis() + 1500;
  } else {
    server.send(400, "text/plain", up.error.isEmpty() ? String("Keine Datei erhalten") : up.error);
    ui_show_dashboard();
  }
  up.active = false;
}

void web::begin() {
  static const char *headers[] = {"X-LM", "X-Size"};
  server.collectHeaders(headers, 2);
  server.on("/", HTTP_GET, [] {
    if (allowed(false)) server.send_P(200, "text/html; charset=utf-8", PAGE);
  });
  server.on("/api/info", HTTP_GET, [] {
    if (allowed(false)) send_info();
  });
  server.on("/api/brightness", HTTP_POST, [] {
    if (!allowed(true)) return;
    store::set_brightness(constrain(server.arg("value").toInt(), 20, 255));
    send_info();
  });
  server.on("/api/wifi", HTTP_POST, [] {
    if (!allowed(true)) return;
    String s = server.arg("ssid"), p = server.arg("pass");
    if (s.isEmpty() || s.length() > 32 || (!p.isEmpty() && (p.length() < 8 || p.length() > 63))) {
      server.send(400, "text/plain", "Name oder Passwort ist ungültig");
      return;
    }
    store::put(s, p);
    send_info();
  });
  server.on("/api/wifi/delete", HTTP_POST, [] {
    if (!allowed(true)) return;
    store::remove(server.arg("ssid"));
    send_info();
  });
  server.on("/update", HTTP_POST, on_update_done, on_upload);
  server.onNotFound([] { server.send(404, "text/plain", "Nicht gefunden"); });
  server.begin();
}

void web::loop() {
  server.handleClient();
  if (restart_at && millis() > restart_at) ESP.restart();
}
