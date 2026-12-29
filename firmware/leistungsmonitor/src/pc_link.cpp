#include "pc_link.h"
#include "ui.h"
#include "version.h"
#include <ArduinoJson.h>
#include <WiFi.h>

static NetworkServer server(4210);
static NetworkClient client;
static char line[2048];
static size_t len;
static uint32_t last;
static bool has_data;
static Stats stats;

static void hello(NetworkClient &c, const char *busy) {
  JsonDocument d;
  d["dev"] = "leistungsmonitor";
  d["name"] = "Leistungsmonitor";
  d["fw"] = FW_VERSION;
  if (busy) d["busy"] = busy;
  String s;
  serializeJson(d, s);
  c.print(s + "\n");
}

void pc_link::begin() {
  server.begin();
  server.setNoDelay(true);
}

void pc_link::stop() {
  client.stop();
  len = 0;
  if (has_data) ui_no_pc();
  has_data = false;
  stats = Stats();
}

void pc_link::loop() {
  NetworkClient n = server.accept();
  if (n) {
    if (client.connected() && has_data) {
      hello(n, stats.host);
      n.stop();
    } else {
      stop();
      client = n;
      last = millis();
      hello(client, nullptr);
    }
  }
  if (!client) return;

  // Höchstens ein Puffer pro Durchlauf, damit die Bedienung flüssig bleibt
  for (int i = client.available(); i > 0; i--) {
    int c = client.read();
    if (c < 0) break;
    if (c != '\n') {
      if (len < sizeof line - 1) line[len++] = c;
      continue;
    }
    line[len] = 0;
    len = 0;
    if (parse_stats(line, stats)) {
      last = millis();
      has_data = true;
      ui_stats(stats);
    }
  }
  if (!client.connected() || millis() - last > 6000) stop();
}

bool pc_link::active() { return has_data; }
const char *pc_link::host() { return has_data ? stats.host : ""; }
