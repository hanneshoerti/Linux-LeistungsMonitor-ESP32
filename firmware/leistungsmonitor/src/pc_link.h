#pragma once
#include <Arduino.h>

// Nimmt die Messwerte der PC-App auf Port 4210 an
namespace pc_link {
void begin();
void loop();
bool active();
const char *host();
void stop();
}
