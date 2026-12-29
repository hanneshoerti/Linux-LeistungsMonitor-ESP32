#include "ui.h"
#include <lvgl.h>
#include <stdio.h>
#include <string.h>

LV_FONT_DECLARE(font_16);
LV_FONT_DECLARE(font_20);
LV_FONT_DECLARE(font_28);
LV_FONT_DECLARE(font_48);

#define SYM_OK "\xEF\x80\x8C"
#define SYM_BACK "\xEF\x81\x93"
#define SYM_REFRESH "\xEF\x80\xA1"
#define SYM_LOCK "\xEF\x80\xA3"
#define SYM_SHIFT "\xEF\x81\xA2"
#define SYM_WIFI "\xEF\x87\xAB"
#define SYM_DEL "\xEF\x95\x9A"

static const lv_color_t INK = LV_COLOR_MAKE(0xFF, 0xFF, 0xFF);
static const lv_color_t MUTED = LV_COLOR_MAKE(0xA8, 0xA7, 0xA0);
static const lv_color_t TRACK = LV_COLOR_MAKE(0x2C, 0x2C, 0x2A);
static const lv_color_t PANEL = LV_COLOR_MAKE(0x1C, 0x1C, 0x1A);
static const lv_color_t C_CPU = LV_COLOR_MAKE(0x39, 0x87, 0xE5);
static const lv_color_t C_GPU = LV_COLOR_MAKE(0x19, 0x9E, 0x70);
static const lv_color_t C_MEM = LV_COLOR_MAKE(0x8A, 0x89, 0x83);
static const lv_color_t WARN = LV_COLOR_MAKE(0xFA, 0xB2, 0x19);
static const lv_color_t CRIT = LV_COLOR_MAKE(0xF0, 0x5A, 0x5A);

static UiActions act;

struct Gauge { lv_obj_t *box, *arc, *value, *temp; };
struct Bar { lv_obj_t *box, *text, *bar; };

static lv_obj_t *scr_main, *tiles, *dots[3], *waiting, *wait_ip;
static Gauge g_cpu, g_gpu;
static Bar b_ram, b_vram;
static lv_obj_t *fps_value, *fps_unit;
static lv_obj_t *d_cpu_name, *d_gpu_name, *d_cpu[3], *d_gpu[3], *d_gpu_panel;
static lv_obj_t *i_pc, *i_ssid, *i_ip, *i_pass, *i_fw;
static lv_obj_t *scr_msg, *msg_title, *msg_text, *msg_bar;
static lv_obj_t *scr_wifi, *wifi_back, *wifi_hint, *wifi_list, *wifi_spin;
static lv_obj_t *scr_pass, *pass_title, *pass_area, *pass_keys;
static char sel_ssid[33];
static Net nets[24];
static int net_count;

// ---------- Hilfen ----------

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h) {
  lv_obj_t *o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
  return o;
}

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, const char *text) {
  lv_obj_t *l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, color, 0);
  lv_label_set_text(l, text);
  return l;
}

static lv_obj_t *button(lv_obj_t *parent, const char *text, lv_event_cb_t cb) {
  lv_obj_t *b = lv_btn_create(parent);
  lv_obj_set_style_bg_color(b, TRACK, 0);
  lv_obj_set_style_shadow_width(b, 0, 0);
  lv_obj_set_style_radius(b, 14, 0);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
  lv_obj_center(label(b, &font_20, INK, text));
  return b;
}

static lv_obj_t *screen() {
  lv_obj_t *s = lv_obj_create(NULL);
  lv_obj_set_style_bg_color(s, lv_color_black(), 0);
  lv_obj_clear_flag(s, LV_OBJ_FLAG_SCROLLABLE);
  return s;
}

// Setzt Text nur bei Änderung, damit nicht unnötig neu gezeichnet wird
static void set(lv_obj_t *l, const char *text) {
  if (strcmp(lv_label_get_text(l), text)) lv_label_set_text(l, text);
}

static void num(lv_obj_t *l, float v, const char *unit) {
  char b[32];
  if (isnan(v)) snprintf(b, sizeof b, "–");
  else snprintf(b, sizeof b, "%d%s", (int)lroundf(v), unit);
  set(l, b);
}

static void gb(char *b, size_t n, float mb) {
  int t = (int)lroundf(mb / 102.4f);
  snprintf(b, n, "%d,%d", t / 10, t % 10);
}

static lv_color_t temp_color(float t) {
  if (t >= 90) return CRIT;
  if (t >= 80) return WARN;
  return INK;
}

// ---------- Seite 1: Dashboard ----------

static Gauge gauge(lv_obj_t *p, int x, const char *name, lv_color_t color) {
  Gauge g;
  g.box = box(p, x, 14, 164, 222);
  g.arc = lv_arc_create(g.box);
  lv_obj_set_size(g.arc, 164, 164);
  lv_arc_set_rotation(g.arc, 135);
  lv_arc_set_bg_angles(g.arc, 0, 270);
  lv_arc_set_range(g.arc, 0, 100);
  lv_obj_remove_style(g.arc, NULL, LV_PART_KNOB);
  lv_obj_clear_flag(g.arc, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(g.arc, 12, LV_PART_MAIN);
  lv_obj_set_style_arc_width(g.arc, 12, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(g.arc, TRACK, LV_PART_MAIN);
  lv_obj_set_style_arc_color(g.arc, color, LV_PART_INDICATOR);
  g.value = label(g.arc, &font_48, INK, "–");
  lv_obj_align(g.value, LV_ALIGN_CENTER, 0, -6);
  lv_obj_align(label(g.arc, &font_20, MUTED, "%"), LV_ALIGN_CENTER, 0, 32);
  lv_obj_align(label(g.arc, &font_20, INK, name), LV_ALIGN_BOTTOM_MID, 0, -4);
  g.temp = label(g.box, &font_28, INK, "–");
  lv_obj_align(g.temp, LV_ALIGN_BOTTOM_MID, 0, -10);
  return g;
}

static void gauge_set(Gauge &g, float load, float temp) {
  num(g.value, load, "");
  lv_arc_set_value(g.arc, isnan(load) ? 0 : (int)lroundf(load));
  char b[24];
  if (isnan(temp)) snprintf(b, sizeof b, "– °C");
  else snprintf(b, sizeof b, "%s%d °C", temp >= 80 ? "! " : "", (int)lroundf(temp));
  set(g.temp, b);
  lv_obj_set_style_text_color(g.temp, temp_color(isnan(temp) ? 0 : temp), 0);
}

static Bar meter(lv_obj_t *p, int y, const char *name) {
  Bar b;
  b.box = box(p, 16, y, 336, 50);
  label(b.box, &font_20, INK, name);
  b.text = label(b.box, &font_20, MUTED, "–");
  lv_obj_align(b.text, LV_ALIGN_TOP_RIGHT, 0, 0);
  b.bar = lv_bar_create(b.box);
  lv_obj_set_size(b.bar, 336, 12);
  lv_obj_align(b.bar, LV_ALIGN_BOTTOM_MID, 0, -6);
  lv_obj_set_style_bg_color(b.bar, TRACK, LV_PART_MAIN);
  lv_obj_set_style_bg_opa(b.bar, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_color(b.bar, C_MEM, LV_PART_INDICATOR);
  lv_obj_set_style_radius(b.bar, 4, LV_PART_MAIN);
  lv_obj_set_style_radius(b.bar, 4, LV_PART_INDICATOR);
  return b;
}

static void meter_set(Bar &b, float used, float total) {
  if (isnan(used) || isnan(total) || total <= 0) {
    set(b.text, "–");
    lv_bar_set_value(b.bar, 0, LV_ANIM_OFF);
    return;
  }
  char u[12], t[12], s[48];
  int pct = (int)lroundf(used / total * 100);
  gb(u, sizeof u, used);
  gb(t, sizeof t, total);
  snprintf(s, sizeof s, "%s / %s GB   %d %%", u, t, pct);
  set(b.text, s);
  lv_bar_set_value(b.bar, pct, LV_ANIM_OFF);
}

static void build_dashboard(lv_obj_t *p) {
  g_cpu = gauge(p, 12, "CPU", C_CPU);
  g_gpu = gauge(p, 192, "GPU", C_GPU);
  b_ram = meter(p, 238, "RAM");
  b_vram = meter(p, 296, "VRAM");
  lv_obj_t *f = box(p, 16, 356, 336, 62);
  lv_obj_set_flex_flow(f, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(f, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(f, 10, 0);
  fps_value = label(f, &font_48, INK, "–");
  fps_unit = label(f, &font_20, MUTED, "FPS");
  lv_obj_set_style_pad_bottom(fps_unit, 8, 0);
}

// ---------- Seite 2: Details ----------

static lv_obj_t *detail_panel(lv_obj_t *p, int y, lv_color_t color, lv_obj_t **name, lv_obj_t **vals) {
  lv_obj_t *b = box(p, 12, y, 344, 194);
  lv_obj_set_style_bg_color(b, PANEL, 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(b, 18, 0);
  lv_obj_t *mark = box(b, 18, 19, 8, 22);
  lv_obj_set_style_bg_color(mark, color, 0);
  lv_obj_set_style_bg_opa(mark, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(mark, 4, 0);
  *name = label(b, &font_20, INK, "–");
  lv_obj_set_pos(*name, 36, 17);
  lv_obj_set_width(*name, 290);
  lv_label_set_long_mode(*name, LV_LABEL_LONG_DOT);
  const char *rows[] = {"Leistung", "Takt", "Lüfter"};
  for (int i = 0; i < 3; i++) {
    lv_obj_set_pos(label(b, &font_20, MUTED, rows[i]), 18, 62 + i * 42);
    vals[i] = label(b, &font_28, INK, "–");
    lv_obj_align(vals[i], LV_ALIGN_TOP_RIGHT, -18, 57 + i * 42);
  }
  return b;
}

// ---------- Seite 3: Info ----------

static void on_wifi(lv_event_t *) { act.scan(); }
static void on_bright(lv_event_t *e) { act.brightness(lv_slider_get_value(lv_event_get_target(e))); }

static lv_obj_t *info_row(lv_obj_t *p, int y, const char *name) {
  lv_obj_set_pos(label(p, &font_16, MUTED, name), 20, y + 2);
  lv_obj_t *v = label(p, &font_20, INK, "–");
  lv_obj_set_pos(v, 128, y);
  lv_obj_set_width(v, 226);
  lv_label_set_long_mode(v, LV_LABEL_LONG_DOT);
  return v;
}

static void build_info(lv_obj_t *p, uint8_t brightness) {
  lv_obj_set_pos(label(p, &font_28, INK, "Info"), 20, 16);
  i_pc = info_row(p, 64, "PC");
  i_ssid = info_row(p, 98, "WLAN");
  i_ip = info_row(p, 132, "Adresse");
  i_pass = info_row(p, 166, "Passwort");
  i_fw = info_row(p, 200, "Firmware");
  lv_obj_t *n = label(p, &font_16, MUTED, "Adresse im Browser öffnen.\nBenutzername: admin");
  lv_obj_set_pos(n, 20, 232);
  lv_obj_set_pos(label(p, &font_16, MUTED, "Helligkeit"), 20, 282);
  lv_obj_t *s = lv_slider_create(p);
  lv_slider_set_range(s, 20, 255);
  lv_slider_set_value(s, brightness, LV_ANIM_OFF);
  lv_obj_set_size(s, 296, 16);
  lv_obj_set_pos(s, 36, 316);
  lv_obj_set_ext_click_area(s, 18);
  lv_obj_set_style_bg_color(s, TRACK, LV_PART_MAIN);
  lv_obj_set_style_bg_opa(s, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_color(s, C_CPU, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(s, INK, LV_PART_KNOB);
  lv_obj_clear_flag(s, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_SCROLL_CHAIN);
  lv_obj_add_event_cb(s, on_bright, LV_EVENT_VALUE_CHANGED, NULL);
  lv_obj_t *b = button(p, SYM_WIFI "  WLAN wählen", on_wifi);
  lv_obj_set_size(b, 328, 54);
  lv_obj_set_pos(b, 20, 354);
}

static void on_tile(lv_event_t *) {
  int n = lv_obj_get_index(lv_tileview_get_tile_act(tiles));
  for (int i = 0; i < 3; i++) lv_obj_set_style_bg_color(dots[i], i == n ? INK : TRACK, 0);
}

static void build_main(uint8_t brightness) {
  scr_main = screen();
  tiles = lv_tileview_create(scr_main);
  lv_obj_set_style_bg_opa(tiles, LV_OPA_TRANSP, 0);
  lv_obj_set_scrollbar_mode(tiles, LV_SCROLLBAR_MODE_OFF);
  lv_obj_t *t1 = lv_tileview_add_tile(tiles, 0, 0, LV_DIR_HOR);
  lv_obj_t *t2 = lv_tileview_add_tile(tiles, 1, 0, LV_DIR_HOR);
  lv_obj_t *t3 = lv_tileview_add_tile(tiles, 2, 0, LV_DIR_HOR);
  build_dashboard(t1);
  detail_panel(t2, 14, C_CPU, &d_cpu_name, d_cpu);
  d_gpu_panel = detail_panel(t2, 220, C_GPU, &d_gpu_name, d_gpu);
  build_info(t3, brightness);
  for (int i = 0; i < 3; i++) {
    dots[i] = box(scr_main, 160 + i * 20, 430, 8, 8);
    lv_obj_set_style_radius(dots[i], 4, 0);
    lv_obj_set_style_bg_opa(dots[i], LV_OPA_COVER, 0);
  }
  lv_obj_add_event_cb(tiles, on_tile, LV_EVENT_VALUE_CHANGED, NULL);
  on_tile(NULL);

  // Liegt auf Seite 1, solange keine Daten kommen. Info bleibt erreichbar.
  waiting = box(t1, 0, 0, 368, 426);
  lv_obj_set_style_bg_color(waiting, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(waiting, LV_OPA_COVER, 0);
  lv_obj_align(label(waiting, &font_28, INK, "Warte auf den PC"), LV_ALIGN_CENTER, 0, -50);
  lv_obj_t *h = label(waiting, &font_20, MUTED, "Starte den Leistungsmonitor\nauf deinem PC.");
  lv_obj_set_style_text_align(h, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(h, LV_ALIGN_CENTER, 0, 10);
  wait_ip = label(waiting, &font_20, MUTED, "");
  lv_obj_align(wait_ip, LV_ALIGN_BOTTOM_MID, 0, -24);
}

// ---------- Meldungen ----------

static void build_msg() {
  scr_msg = screen();
  msg_title = label(scr_msg, &font_28, INK, "");
  lv_obj_set_width(msg_title, 336);
  lv_obj_set_style_text_align(msg_title, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(msg_title, LV_ALIGN_CENTER, 0, -60);
  msg_text = label(scr_msg, &font_20, MUTED, "");
  lv_obj_set_width(msg_text, 330);
  lv_obj_set_style_text_align(msg_text, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(msg_text, LV_ALIGN_CENTER, 0, 6);
  msg_bar = lv_bar_create(scr_msg);
  lv_obj_set_size(msg_bar, 280, 12);
  lv_obj_align(msg_bar, LV_ALIGN_CENTER, 0, 74);
  lv_obj_set_style_bg_color(msg_bar, TRACK, LV_PART_MAIN);
  lv_obj_set_style_bg_opa(msg_bar, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_bg_color(msg_bar, C_CPU, LV_PART_INDICATOR);
}

// ---------- WLAN ----------

static void open_pass() {
  char t[64];
  snprintf(t, sizeof t, "Passwort für %s", sel_ssid);
  lv_label_set_text(pass_title, t);
  lv_textarea_set_text(pass_area, "");
  lv_scr_load(scr_pass);
}

static void on_known(lv_event_t *e) {
  lv_obj_t *m = lv_event_get_current_target(e);
  uint16_t b = lv_msgbox_get_active_btn(m);
  if (b == LV_BTNMATRIX_BTN_NONE) return;
  lv_msgbox_close(m);
  if (b == 0) act.join(sel_ssid, NULL);
  if (b == 1) act.forget(sel_ssid);
}

static void on_net(lv_event_t *e) {
  const Net &n = nets[(intptr_t)lv_event_get_user_data(e)];
  strcpy(sel_ssid, n.ssid);
  if (n.known) {
    static const char *btns[] = {"Verbinden", "Vergessen", ""};
    lv_obj_t *m = lv_msgbox_create(NULL, sel_ssid, "Dieses WLAN ist gespeichert.", btns, true);
    lv_obj_set_width(m, 330);
    lv_obj_set_style_bg_color(m, PANEL, 0);
    lv_obj_set_style_text_color(m, INK, 0);
    lv_obj_set_style_text_font(m, &font_20, 0);
    lv_obj_set_style_border_width(m, 0, 0);
    lv_obj_t *bm = lv_msgbox_get_btns(m);
    lv_obj_set_size(bm, 290, 56);
    lv_obj_set_style_bg_color(bm, TRACK, LV_PART_ITEMS);
    lv_obj_set_style_text_color(bm, INK, LV_PART_ITEMS);
    lv_obj_center(m);
    lv_obj_add_event_cb(m, on_known, LV_EVENT_VALUE_CHANGED, NULL);
  } else if (n.secured) {
    open_pass();
  } else {
    act.join(sel_ssid, "");
  }
}

static void on_wifi_back(lv_event_t *) { act.leave_wifi(); }

static void build_wifi() {
  scr_wifi = screen();
  wifi_back = button(scr_wifi, SYM_BACK, on_wifi_back);
  lv_obj_set_size(wifi_back, 54, 50);
  lv_obj_set_pos(wifi_back, 12, 10);
  lv_obj_align(label(scr_wifi, &font_28, INK, "WLAN"), LV_ALIGN_TOP_MID, 0, 18);
  lv_obj_t *r = button(scr_wifi, SYM_REFRESH, on_wifi);
  lv_obj_set_size(r, 54, 50);
  lv_obj_set_pos(r, 302, 10);
  wifi_hint = label(scr_wifi, &font_16, MUTED, "");
  lv_obj_set_width(wifi_hint, 340);
  lv_obj_set_style_text_align(wifi_hint, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_pos(wifi_hint, 14, 68);
  wifi_list = box(scr_wifi, 12, 112, 344, 330);
  lv_obj_add_flag(wifi_list, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(wifi_list, LV_DIR_VER);
  lv_obj_set_flex_flow(wifi_list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(wifi_list, 8, 0);
  wifi_spin = lv_spinner_create(scr_wifi, 1200, 70);
  lv_obj_set_size(wifi_spin, 80, 80);
  lv_obj_center(wifi_spin);
  lv_obj_set_style_arc_color(wifi_spin, TRACK, LV_PART_MAIN);
  lv_obj_set_style_arc_color(wifi_spin, C_CPU, LV_PART_INDICATOR);
}

// Sechs Spalten statt QWERTZ: Auf 29 mm Breite sind die Tasten sonst zu klein
static const char *K_LOWER[] = {"a","b","c","d","e","f","\n","g","h","i","j","k","l","\n","m","n","o","p","q","r","\n",
  "s","t","u","v","w","x","\n","y","z",SYM_SHIFT,"123",SYM_DEL,SYM_OK,""};
static const char *K_UPPER[] = {"A","B","C","D","E","F","\n","G","H","I","J","K","L","\n","M","N","O","P","Q","R","\n",
  "S","T","U","V","W","X","\n","Y","Z",SYM_SHIFT,"123",SYM_DEL,SYM_OK,""};
static const char *K_NUM[] = {"1","2","3","4","5","6","\n","7","8","9","0",".","-","\n","_","!","?","@","#","$","\n",
  "%","&","/","+","=","*","\n",",",":","#+=","abc",SYM_DEL,SYM_OK,""};
static const char *K_SYM[] = {";","(",")","<",">","[","\n","]","{","}","\"","'","\\","\n","^","`","|","~","Leer","\n",
  "123","abc",SYM_DEL,SYM_OK,""};

static void set_keys(const char **map) {
  lv_btnmatrix_set_map(pass_keys, map);
  lv_btnmatrix_set_btn_ctrl_all(pass_keys, LV_BTNMATRIX_CTRL_CLICK_TRIG | LV_BTNMATRIX_CTRL_NO_REPEAT);
}

static void on_key(lv_event_t *) {
  uint16_t id = lv_btnmatrix_get_selected_btn(pass_keys);
  const char *t = lv_btnmatrix_get_btn_text(pass_keys, id);
  if (!t) return;
  if (!strcmp(t, SYM_SHIFT)) set_keys(lv_btnmatrix_get_map(pass_keys) == K_LOWER ? K_UPPER : K_LOWER);
  else if (!strcmp(t, "123")) set_keys(K_NUM);
  else if (!strcmp(t, "abc")) set_keys(K_LOWER);
  else if (!strcmp(t, "#+=")) set_keys(K_SYM);
  else if (!strcmp(t, "Leer")) lv_textarea_add_char(pass_area, ' ');
  else if (!strcmp(t, SYM_DEL)) lv_textarea_del_char(pass_area);
  else if (!strcmp(t, SYM_OK)) {
    // WPA verlangt mindestens acht Zeichen
    if (strlen(lv_textarea_get_text(pass_area)) >= 8) act.join(sel_ssid, lv_textarea_get_text(pass_area));
    else lv_label_set_text(pass_title, "Mindestens 8 Zeichen");
  } else lv_textarea_add_text(pass_area, t);
}

static void on_pass_back(lv_event_t *) { lv_scr_load(scr_wifi); }

static void build_pass() {
  scr_pass = screen();
  lv_obj_t *b = button(scr_pass, SYM_BACK, on_pass_back);
  lv_obj_set_size(b, 54, 46);
  lv_obj_set_pos(b, 10, 8);
  pass_title = label(scr_pass, &font_16, MUTED, "");
  lv_obj_set_pos(pass_title, 76, 21);
  lv_obj_set_width(pass_title, 280);
  lv_label_set_long_mode(pass_title, LV_LABEL_LONG_DOT);
  lv_obj_set_height(pass_title, 22);
  pass_area = lv_textarea_create(scr_pass);
  lv_textarea_set_one_line(pass_area, true);
  lv_textarea_set_max_length(pass_area, 63);
  lv_obj_set_pos(pass_area, 10, 60);
  lv_obj_set_width(pass_area, 348);
  lv_obj_set_style_text_font(pass_area, &font_20, 0);
  lv_obj_set_style_bg_color(pass_area, PANEL, 0);
  lv_obj_set_style_text_color(pass_area, INK, 0);
  lv_obj_set_style_border_width(pass_area, 0, 0);
  lv_obj_add_state(pass_area, LV_STATE_FOCUSED);
  lv_obj_set_style_border_color(pass_area, INK, (int)LV_PART_CURSOR | (int)LV_STATE_FOCUSED);
  pass_keys = lv_btnmatrix_create(scr_pass);
  lv_obj_set_pos(pass_keys, 0, 114);
  lv_obj_set_size(pass_keys, 368, 334);
  lv_obj_set_style_bg_opa(pass_keys, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(pass_keys, 0, 0);
  lv_obj_set_style_pad_all(pass_keys, 5, 0);
  lv_obj_set_style_pad_gap(pass_keys, 5, 0);
  lv_obj_set_style_text_font(pass_keys, &font_28, LV_PART_ITEMS);
  lv_obj_set_style_text_color(pass_keys, INK, LV_PART_ITEMS);
  lv_obj_set_style_bg_color(pass_keys, TRACK, LV_PART_ITEMS);
  lv_obj_set_style_bg_color(pass_keys, C_CPU, (int)LV_PART_ITEMS | (int)LV_STATE_PRESSED);
  lv_obj_set_style_shadow_width(pass_keys, 0, LV_PART_ITEMS);
  lv_obj_set_style_radius(pass_keys, 10, LV_PART_ITEMS);
  set_keys(K_LOWER);
  lv_obj_add_event_cb(pass_keys, on_key, LV_EVENT_VALUE_CHANGED, NULL);
}

// ---------- Öffentliche Funktionen ----------

void ui_init(const UiActions &actions, uint8_t brightness) {
  act = actions;
  lv_theme_t *th = lv_theme_default_init(lv_disp_get_default(), C_CPU, C_GPU, true, &font_20);
  lv_disp_set_theme(lv_disp_get_default(), th);
  build_main(brightness);
  build_msg();
  build_wifi();
  build_pass();
}

void ui_stats(const Stats &s) {
  lv_obj_add_flag(waiting, LV_OBJ_FLAG_HIDDEN);
  gauge_set(g_cpu, s.cpu_load, s.cpu_temp);
  gauge_set(g_gpu, s.gpu_load, s.gpu_temp);
  meter_set(b_ram, s.ram_used, s.ram_total);
  // Die eingebaute Grafik nutzt den normalen RAM, dann entfällt der Balken
  if (isnan(s.vram_total)) lv_obj_add_flag(b_vram.box, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_clear_flag(b_vram.box, LV_OBJ_FLAG_HIDDEN);
  meter_set(b_vram, s.vram_used, s.vram_total);
  num(fps_value, s.fps, "");

  set(d_cpu_name, s.cpu_name);
  num(d_cpu[0], s.cpu_watt, " W");
  num(d_cpu[1], s.cpu_mhz, " MHz");
  num(d_cpu[2], s.cpu_fan, " U/min");
  set(d_gpu_name, s.has_gpu ? s.gpu_name : "Keine GPU erkannt");
  num(d_gpu[0], s.gpu_watt, " W");
  num(d_gpu[1], s.gpu_mhz, " MHz");
  num(d_gpu[2], s.gpu_fan, s.gpu_fan_is_pct ? " %" : " U/min");
}

void ui_no_pc() { lv_obj_clear_flag(waiting, LV_OBJ_FLAG_HIDDEN); }

void ui_info(const DeviceInfo &i) {
  set(i_pc, i.pc[0] ? i.pc : "nicht verbunden");
  set(i_ssid, i.ssid[0] ? i.ssid : "nicht verbunden");
  set(i_ip, i.ip[0] ? i.ip : "–");
  set(i_pass, i.password);
  set(i_fw, i.fw);
  set(wait_ip, i.ip);
}

void ui_show_dashboard() {
  if (lv_scr_act() != scr_main) lv_scr_load(scr_main);
}

void ui_message(const char *title, const char *text, int percent) {
  set(msg_title, title);
  set(msg_text, text);
  if (percent < 0) lv_obj_add_flag(msg_bar, LV_OBJ_FLAG_HIDDEN);
  else {
    lv_obj_clear_flag(msg_bar, LV_OBJ_FLAG_HIDDEN);
    lv_bar_set_value(msg_bar, percent, LV_ANIM_OFF);
  }
  if (lv_scr_act() != scr_msg) lv_scr_load(scr_msg);
}

static void show_back(bool on) {
  if (on) lv_obj_clear_flag(wifi_back, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(wifi_back, LV_OBJ_FLAG_HIDDEN);
}

void ui_wifi_searching(bool can_leave) {
  show_back(can_leave);
  net_count = 0;
  lv_obj_clean(wifi_list);
  set(wifi_hint, "Suche Netzwerke …");
  lv_obj_clear_flag(wifi_spin, LV_OBJ_FLAG_HIDDEN);
  lv_scr_load(scr_wifi);
}

void ui_wifi_list(const Net *list, int count, const char *hint, bool can_leave) {
  show_back(can_leave);
  lv_obj_add_flag(wifi_spin, LV_OBJ_FLAG_HIDDEN);
  lv_obj_clean(wifi_list);
  set(wifi_hint, hint);
  net_count = count > 24 ? 24 : count;
  for (int i = 0; i < net_count; i++) {
    nets[i] = list[i];
    lv_obj_t *b = button(wifi_list, "", on_net);
    lv_obj_remove_event_cb(b, on_net);
    lv_obj_add_event_cb(b, on_net, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    lv_obj_set_size(b, 344, 56);
    lv_obj_set_style_bg_color(b, PANEL, 0);
    lv_obj_t *name = lv_obj_get_child(b, 0);
    lv_label_set_text(name, nets[i].ssid);
    lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
    lv_obj_set_size(name, 200, 24);
    lv_obj_align(name, LV_ALIGN_LEFT_MID, 0, 0);
    char r[32];
    int q = nets[i].rssi >= -50 ? 100 : nets[i].rssi <= -100 ? 0 : 2 * (nets[i].rssi + 100);
    snprintf(r, sizeof r, "%s  %d %%", nets[i].known ? SYM_OK : nets[i].secured ? SYM_LOCK : "", q);
    lv_obj_align(label(b, &font_16, MUTED, r), LV_ALIGN_RIGHT_MID, 0, 0);
  }
  lv_scr_load(scr_wifi);
}

void ui_shift(int step) {
  static const int8_t pos[][2] = {{0, 0}, {2, 0}, {2, 2}, {0, 2}, {-2, 2}, {-2, 0}, {-2, -2}, {0, -2}, {2, -2}};
  lv_obj_set_pos(tiles, pos[step % 9][0], pos[step % 9][1]);
}
