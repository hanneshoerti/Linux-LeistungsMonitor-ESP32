#include "store.h"
#include <ArduinoJson.h>
#include <Preferences.h>
#include <algorithm>

static Preferences prefs;
static std::vector<Saved> list;
static String pw;
static uint8_t bright;

static void save() {
  JsonDocument d;
  for (auto &n : list) {
    JsonObject o = d.add<JsonObject>();
    o["s"] = n.ssid;
    o["p"] = n.pass;
  }
  String s;
  serializeJson(d, s);
  prefs.putString("wlan", s);
}

void store::begin() {
  prefs.begin("lmonitor");
  JsonDocument d;
  if (!deserializeJson(d, prefs.getString("wlan", "[]")))
    for (JsonObject o : d.as<JsonArray>()) list.push_back({o["s"].as<String>(), o["p"].as<String>()});
  pw = prefs.getString("pw", "");
  if (pw.length() != 4) {  // auch alte achtstellige Passwörter ersetzen
    char b[5];
    snprintf(b, sizeof b, "%04u", (unsigned)(esp_random() % 10000));
    pw = b;
    prefs.putString("pw", pw);
  }
  bright = prefs.getUChar("hell", 180);
}

const std::vector<Saved> &store::networks() { return list; }

const Saved *store::find(const String &ssid) {
  for (auto &n : list)
    if (n.ssid == ssid) return &n;
  return nullptr;
}

static void drop(const String &ssid) {
  list.erase(std::remove_if(list.begin(), list.end(), [&](const Saved &n) { return n.ssid == ssid; }), list.end());
}

void store::put(const String &ssid, const String &pass) {
  const Saved *old = find(ssid);
  if (old && old->pass == pass) return;
  String s = ssid, p = pass;
  drop(s);
  if (list.size() >= 10) list.erase(list.begin());
  list.push_back({s, p});
  save();
}

void store::remove(const String &ssid) {
  String s = ssid;
  drop(s);
  save();
}

String store::password() { return pw; }
uint8_t store::brightness() { return bright; }
void store::set_brightness(uint8_t v) {
  bright = v;
  prefs.putUChar("hell", v);
}
