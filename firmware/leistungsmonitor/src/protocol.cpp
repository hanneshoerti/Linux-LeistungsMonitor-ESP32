#include "model.h"
#include <ArduinoJson.h>
#include <string.h>

static float num(JsonVariantConst v) { return v.is<float>() ? v.as<float>() : NAN; }

static void text(char *dst, size_t n, JsonVariantConst v) {
  strncpy(dst, v | "", n - 1);
  dst[n - 1] = 0;
}

bool parse_stats(const char *json, Stats &out) {
  JsonDocument doc;
  if (deserializeJson(doc, json) || doc["v"] != 1) return false;
  Stats s;
  text(s.host, sizeof s.host, doc["host"]);
  JsonObjectConst c = doc["cpu"], g = doc["gpu"], r = doc["ram"];
  text(s.cpu_name, sizeof s.cpu_name, c["name"]);
  s.cpu_load = num(c["load"]);
  s.cpu_temp = num(c["temp"]);
  s.cpu_watt = num(c["watt"]);
  s.cpu_fan = num(c["fan"]);
  s.cpu_mhz = num(c["mhz"]);
  s.has_gpu = !g.isNull();
  if (s.has_gpu) {
    text(s.gpu_name, sizeof s.gpu_name, g["name"]);
    s.gpu_load = num(g["load"]);
    s.gpu_temp = num(g["temp"]);
    s.gpu_watt = num(g["watt"]);
    // Ältere NVIDIA-Treiber liefern nur Prozent
    s.gpu_fan = num(g["fan"]);
    s.gpu_fan_is_pct = isnan(s.gpu_fan) && !isnan(num(g["fan_pct"]));
    if (s.gpu_fan_is_pct) s.gpu_fan = num(g["fan_pct"]);
    s.gpu_mhz = num(g["mhz"]);
    s.vram_used = num(g["vram_used"]);
    s.vram_total = num(g["vram_total"]);
  }
  s.ram_used = num(r["used"]);
  s.ram_total = num(r["total"]);
  s.fps = num(doc["fps"]);
  out = s;
  return true;
}
