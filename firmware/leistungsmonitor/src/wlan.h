#pragma once
#include <Arduino.h>

// Probiert beim Start alle gespeicherten Netze durch und zeigt sonst die Auswahl
namespace wlan {
void begin();
void loop();
bool connected();
bool selecting();  // Auswahl oder Passwortseite ist offen
void open_selection();
void join(const char *ssid, const char *pass);  // pass == nullptr: gespeichertes Passwort
void forget(const char *ssid);
void leave();
}
