// Gemeinsame Daten von Netzwerk, Oberfläche und Simulator. Ohne Arduino-Abhängigkeit.
#pragma once
#include <math.h>
#include <stdint.h>

// NAN steht für „Wert nicht vorhanden“
struct Stats {
  char host[40] = "";
  char cpu_name[40] = "";
  float cpu_load = NAN, cpu_temp = NAN, cpu_watt = NAN, cpu_fan = NAN, cpu_mhz = NAN;
  bool has_gpu = false;
  char gpu_name[40] = "";
  float gpu_load = NAN, gpu_temp = NAN, gpu_watt = NAN, gpu_fan = NAN, gpu_mhz = NAN;
  bool gpu_fan_is_pct = false;
  float vram_used = NAN, vram_total = NAN;  // MB
  float ram_used = NAN, ram_total = NAN;    // MB
  float fps = NAN;
};

struct Net {
  char ssid[33];
  int8_t rssi;
  bool secured;
  bool known;
};

struct DeviceInfo {
  char ssid[33] = "";
  char ip[16] = "";
  char password[12] = "";
  char fw[16] = "";
  char pc[40] = "";
};

// Eine Zeile JSON von der PC-App lesen
bool parse_stats(const char *json, Stats &out);
