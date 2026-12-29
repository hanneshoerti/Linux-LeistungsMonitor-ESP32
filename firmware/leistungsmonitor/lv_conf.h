// LVGL-Einstellungen. Nicht genannte Werte nutzen die Vorgaben von LVGL 8.4.
#ifndef LV_CONF_H
#define LV_CONF_H
#include <stdint.h>
#define LV_COLOR_DEPTH 16
#define LV_COLOR_16_SWAP 0
#define LV_MEM_CUSTOM 0
#define LV_MEM_SIZE (96U * 1024U)
#define LV_DISP_DEF_REFR_PERIOD 20
#define LV_INDEV_DEF_READ_PERIOD 20
#define LV_USE_LOG 0
#define LV_TXT_ENC LV_TXT_ENC_UTF8
#define LV_FONT_MONTSERRAT_14 1
#define LV_USE_THEME_DEFAULT 1
#define LV_USE_PERF_MONITOR 0
#ifdef ARDUINO
// Interner Speicher bleibt für WLAN frei, die Oberfläche liegt im PSRAM
#define LV_MEM_POOL_INCLUDE "esp32-hal-psram.h"
#define LV_MEM_POOL_ALLOC ps_malloc
#define LV_TICK_CUSTOM 1
#define LV_TICK_CUSTOM_INCLUDE "Arduino.h"
#define LV_TICK_CUSTOM_SYS_TIME_EXPR (millis())
#endif
#endif
