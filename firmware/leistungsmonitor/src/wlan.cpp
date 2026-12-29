#include "wlan.h"
#include "store.h"
#include "ui.h"
#include <WiFi.h>
#include <lvgl.h>
#include <algorithm>
#include <vector>

enum State { SCAN_AUTO, TRYING, ONLINE, SCAN_LIST, LIST };
static State state;
static uint32_t since;
static std::vector<Net> seen;
static std::vector<Saved> queue;  // noch zu probierende Netze
static Saved current;
static bool manual;               // Netz wurde von Hand gewählt
static const char *HINT_NONE = "Bitte wähle ein WLAN aus.\nNur 2,4 GHz wird unterstützt.";
static const char *HINT_LOST = "Kein bekanntes WLAN erreichbar.\nBitte wähle ein Netzwerk aus.";
static const char *HINT_FAIL = "Verbindung fehlgeschlagen.\nBitte prüfe das Passwort.";
static const char *hint = HINT_NONE;

static void go(State s) {
  state = s;
  since = millis();
}

static void start_scan(State s) {
  go(s);
  WiFi.scanDelete();
  WiFi.scanNetworks(true);
}

// true, sobald ein Ergebnis (auch ein leeres) vorliegt
static bool scan_done() {
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING && millis() - since < 15000) return false;
  if (n == WIFI_SCAN_FAILED && millis() - since < 15000) {
    static uint32_t retry;
    if (millis() - retry > 1000) {
      retry = millis();
      WiFi.scanNetworks(true);
    }
    return false;
  }
  seen.clear();
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i);
    if (s.isEmpty()) continue;
    // Mehrere Access Points mit gleichem Namen nur einmal zeigen; stärkster zählt
    auto dup = std::find_if(seen.begin(), seen.end(), [&](const Net &x) { return s == x.ssid; });
    if (dup != seen.end()) {
      dup->rssi = std::max<int8_t>(dup->rssi, WiFi.RSSI(i));
      continue;
    }
    Net x{};
    strlcpy(x.ssid, s.c_str(), sizeof x.ssid);
    x.rssi = WiFi.RSSI(i);
    x.secured = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
    x.known = store::find(s) != nullptr;
    seen.push_back(x);
  }
  WiFi.scanDelete();
  std::sort(seen.begin(), seen.end(), [](const Net &a, const Net &b) {
    return a.known != b.known ? a.known : a.rssi > b.rssi;
  });
  return true;
}

static void show_list() {
  go(LIST);
  ui_wifi_list(seen.data(), seen.size(), seen.empty() ? "Keine Netzwerke gefunden." : hint, wlan::connected());
}

static void try_next() {
  if (queue.empty()) {
    show_list();
    return;
  }
  current = queue.front();
  queue.erase(queue.begin());
  go(TRYING);
  ui_message("Verbinde …", current.ssid.c_str(), -1);
  // Abwarten, sonst gilt noch die Verbindung zum vorherigen Netz als Erfolg
  WiFi.disconnect(false, false, 1000);
  WiFi.begin(current.ssid.c_str(), current.pass.isEmpty() ? nullptr : current.pass.c_str());
}

static void auto_connect() {
  if (store::networks().empty()) {
    hint = HINT_NONE;
    wlan::open_selection();
    return;
  }
  manual = false;
  ui_message("Suche WLAN …", "Bekannte Netzwerke werden probiert.", -1);
  WiFi.disconnect();
  start_scan(SCAN_AUTO);
}

void wlan::begin() {
  WiFi.persistent(false);
  WiFi.setHostname("leistungsmonitor");
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  auto_connect();
}

void wlan::loop() {
  switch (state) {
    case SCAN_AUTO:
      if (!scan_done()) break;
      // Erst sichtbare Netze nach Signalstärke, danach versteckte und nicht gesehene
      queue.clear();
      for (auto &n : seen)
        if (const Saved *k = store::find(n.ssid)) queue.push_back(*k);
      for (auto &k : store::networks())
        if (std::none_of(queue.begin(), queue.end(), [&](const Saved &q) { return q.ssid == k.ssid; })) queue.push_back(k);
      hint = HINT_LOST;
      try_next();
      break;
    case TRYING:
      if (WiFi.status() == WL_CONNECTED) {
        store::put(current.ssid, current.pass);
        queue.clear();
        go(ONLINE);
        ui_show_dashboard();
      } else if (millis() - since > 15000) {
        WiFi.disconnect();
        if (manual) {
          hint = HINT_FAIL;
          start_scan(SCAN_LIST);
          ui_wifi_searching(false);
        } else {
          try_next();
        }
      }
      break;
    case ONLINE:
      if (WiFi.status() == WL_CONNECTED) since = millis();
      else if (millis() - since > 20000) auto_connect();
      break;
    case SCAN_LIST:
      if (scan_done()) show_list();
      break;
    case LIST:
      if (connected() && lv_disp_get_inactive_time(NULL) > 60000) leave();
      // Etwa nach einem Stromausfall startet der Router langsamer als das Display
      if (!connected() && !store::networks().empty() && millis() - since > 60000 && lv_disp_get_inactive_time(NULL) > 60000)
        auto_connect();
      break;
  }
}

bool wlan::connected() { return WiFi.status() == WL_CONNECTED; }
bool wlan::selecting() { return state == SCAN_LIST || state == LIST; }

void wlan::open_selection() {
  if (state != LIST) hint = HINT_NONE;
  ui_wifi_searching(connected());
  start_scan(SCAN_LIST);
}

void wlan::join(const char *ssid, const char *pass) {
  const Saved *k = store::find(ssid);
  Saved n{ssid, pass ? String(pass) : k ? k->pass : String()};
  manual = true;
  queue.assign(1, n);
  try_next();
}

void wlan::forget(const char *ssid) {
  store::remove(ssid);
  open_selection();
}

void wlan::leave() {
  if (!connected()) return;
  WiFi.scanDelete();
  go(ONLINE);
  ui_show_dashboard();
}
