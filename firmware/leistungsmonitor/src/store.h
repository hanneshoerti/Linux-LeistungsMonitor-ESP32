#pragma once
#include <Arduino.h>
#include <vector>

struct Saved { String ssid, pass; };

// Dauerhaft gespeicherte Einstellungen
namespace store {
void begin();
const std::vector<Saved> &networks();
const Saved *find(const String &ssid);
void put(const String &ssid, const String &pass);  // höchstens zehn, das älteste fällt weg
void remove(const String &ssid);
String password();  // Zugang zur Weboberfläche, beim ersten Start gewürfelt
uint8_t brightness();
void set_brightness(uint8_t v);
}
