// Zeigt die echte Oberfläche am PC: Bilder speichern oder als Display im Netz auftreten.
//   sim bilder <ordner>            alle Ansichten als PPM speichern
//   sim server <datei.ppm> <sek>   wie das Display auf Port 4210 antworten
#include "../leistungsmonitor/src/ui.h"
#include "../leistungsmonitor/src/login_guard.h"
#include "../leistungsmonitor/src/version.h"
#include <arpa/inet.h>
#include <lvgl.h>
#include <poll.h>
#include <stdio.h>
#include <string>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static const int W = 368, H = 448;
static lv_color_t fb[W * H], buf[W * 40];
static lv_point_t finger;
static bool down;
static std::string joined;

static void flush(lv_disp_drv_t *d, const lv_area_t *a, lv_color_t *c) {
  for (int y = a->y1; y <= a->y2; y++)
    for (int x = a->x1; x <= a->x2; x++) fb[y * W + x] = *c++;
  lv_disp_flush_ready(d);
}
static void touch(lv_indev_drv_t *, lv_indev_data_t *d) {
  d->point = finger;
  d->state = down ? LV_INDEV_STATE_PR : LV_INDEV_STATE_REL;
}
static void run(int ms) {
  for (int i = 0; i < ms; i += 5) { lv_tick_inc(5); lv_timer_handler(); }
}
static void tap(int x, int y) {
  finger = {(lv_coord_t)x, (lv_coord_t)y};
  down = true; run(60); down = false; run(60);
}
static void swipe(int dx) {
  down = true;
  for (int i = 0; i <= 10; i++) { finger = {(lv_coord_t)(184 + dx * (i - 5) / 10), 390}; run(20); }
  down = false; run(700);
}
static void save(const std::string &path) {
  lv_obj_invalidate(lv_scr_act());
  run(60);
  FILE *f = fopen(path.c_str(), "wb");
  fprintf(f, "P6 %d %d 255\n", W, H);
  for (auto &c : fb) {
    lv_color32_t k; k.full = lv_color_to32(c);
    fputc(k.ch.red, f); fputc(k.ch.green, f); fputc(k.ch.blue, f);
  }
  fclose(f);
}

static void a_scan() {}
static void a_join(const char *s, const char *p) { joined = std::string(s) + "|" + (p ? p : "(gespeichert)"); }
static void a_forget(const char *s) { joined = std::string("vergessen|") + s; }
static void a_leave() {}
static void a_bright(uint8_t) {}

#define CHECK(c) do { if (!(c)) { printf("FEHLER Zeile %d: %s\n", __LINE__, #c); return 1; } } while (0)

static int shots(const std::string &dir) {
  LoginGuard g;
  for (int k = 0; k < 4; k++) g.fail(1000);
  CHECK(!g.locked(1000));
  g.fail(1000);
  CHECK(g.locked(1000) && g.locked(60999) && !g.locked(61000));
  g.fail(61000);
  CHECK(g.locked(180999) && !g.locked(181000));
  g.success();
  CHECK(!g.locked(181000));
  DeviceInfo i;
  strcpy(i.ssid, "FRITZ!Box Büro"); strcpy(i.ip, "192.168.178.42"); strcpy(i.password, "4821"); strcpy(i.fw, FW_VERSION);
  ui_info(i);
  ui_show_dashboard(); run(100); save(dir + "/01-warten.ppm");
  Stats s;
  CHECK(!parse_stats("kaputt", s));
  CHECK(!parse_stats("{\"v\":2}", s));
  CHECK(parse_stats("{\"v\":1,\"host\":\"gaming-pc\",\"cpu\":{\"name\":\"Core i7-12700K\",\"load\":47.4,\"temp\":63,\"watt\":88.2,\"fan\":1240,\"mhz\":4900},"
    "\"gpu\":{\"name\":\"RTX 4070\",\"load\":98,\"temp\":81,\"watt\":196,\"fan_pct\":54,\"fan\":1580,\"mhz\":2745,\"vram_used\":8420,\"vram_total\":12282},"
    "\"ram\":{\"used\":15974,\"total\":31980},\"fps\":144}", s));
  CHECK(lroundf(s.cpu_load) == 47 && !s.gpu_fan_is_pct && s.gpu_fan == 1580 && s.fps == 144);
  ui_stats(s); strcpy(i.pc, s.host); ui_info(i); run(100);
  save(dir + "/02-dashboard.ppm");
  swipe(-240); save(dir + "/03-info.ppm");
  swipe(240);
  CHECK(parse_stats("{\"v\":1,\"host\":\"x\",\"cpu\":{\"name\":\"Core i5\",\"load\":100,\"temp\":52,\"watt\":null},\"gpu\":{\"name\":\"Intel Grafik\",\"load\":3,\"temp\":null},\"ram\":{\"used\":127000,\"total\":128000},\"fps\":null}", s));
  CHECK(isnan(s.cpu_watt) && isnan(s.fps));
  ui_stats(s); save(dir + "/05-ohne-nvidia.ppm");
  CHECK(parse_stats("{\"v\":1,\"cpu\":{\"load\":100,\"temp\":100,\"watt\":253,\"mhz\":5800,\"fan\":2100},\"gpu\":{\"load\":100,\"temp\":68,\"watt\":450,\"mhz\":2900,\"fan_pct\":100},\"ram\":{\"used\":25000,\"total\":32000},\"fps\":1240}", s));
  CHECK(s.gpu_fan_is_pct && s.gpu_fan == 100);
  ui_stats(s); save(dir + "/04-volllast.ppm");
  ui_message("Verbinde …", "FRITZ!Box Büro", -1); save(dir + "/06-verbinden.ppm");
  ui_message("Update läuft", "Bitte nicht ausschalten.", 63); save(dir + "/07-update.ppm");
  ui_wifi_searching(true); run(300); save(dir + "/08-suche.ppm");
  Net n[] = {{"FRITZ!Box Büro", -48, true, true}, {"Ein sehr langer Netzwerkname 24", -60, true, false},
             {"Gastnetz", -71, false, false}, {"Nachbar", -80, true, false}, {"Drucker", -84, true, false}, {"TV", -90, true, false}};
  ui_wifi_list(n, 6, "Kein bekanntes WLAN erreichbar.\nBitte wähle ein Netzwerk aus.", false); run(50);
  save(dir + "/09-wlan-liste.ppm");
  tap(150, 268); CHECK(joined == "Gastnetz|");
  tap(150, 140); run(400); save(dir + "/10-gespeichert.ppm");
  lv_obj_t *mb = lv_obj_get_child(lv_layer_top(), 0);
  CHECK(mb); lv_area_t a; lv_obj_get_coords(lv_msgbox_get_btns(lv_obj_get_child(mb, 0) ? lv_obj_get_child(mb, 0) : mb), &a);
  tap(a.x1 + 50, (a.y1 + a.y2) / 2); CHECK(joined == "FRITZ!Box Büro|(gespeichert)");
  run(400);
  tap(150, 204);
  int cx[] = {34, 94, 154, 214, 274, 334}, ry[] = {148, 212, 278, 344, 412};
  auto key = [&](int col, int row) { tap(cx[col], ry[row]); };
  key(0, 0); key(5, 3); key(1, 4); save(dir + "/11-tastatur.ppm");  // a x z
  key(5, 4); CHECK(joined != "Ein sehr langer Netzwerkname 24|axz");  // zu kurz
  key(2, 4); key(0, 0);                                                // A
  key(3, 4); key(0, 0); key(3, 2); key(0, 4); key(5, 1); save(dir + "/12-ziffern.ppm");  // 1 @ , -
  key(2, 4); key(5, 0); key(4, 2); save(dir + "/13-zeichen.ppm");      // [ Leer
  lv_obj_t *sc = lv_scr_act(); (void)sc;
  tap(130, 412); // abc
  key(4, 4);     // Leerzeichen löschen
  key(5, 4);
  printf("%s\n", joined.c_str());
  CHECK(joined == "Ein sehr langer Netzwerkname 24|axzA1@,-[");
  puts("OK");
  return 0;
}

static int server(const char *out, int secs) {
  int l = socket(AF_INET, SOCK_STREAM, 0), one = 1, c = -1;
  setsockopt(l, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(4210);
  if (bind(l, (sockaddr *)&a, sizeof a) || listen(l, 4)) { perror("bind"); return 1; }
  std::string in; int n = 0;
  ui_show_dashboard();
  time_t end = time(NULL) + secs;
  while (time(NULL) < end) {
    pollfd p{c < 0 ? l : c, POLLIN, 0};
    poll(&p, 1, 50);
    if (p.revents && c < 0) {
      c = accept(l, NULL, NULL);
      const char h[] = "{\"dev\":\"leistungsmonitor\",\"name\":\"Simulator\",\"fw\":\"1.0.0\"}\n";
      if (write(c, h, sizeof h - 1) < 0) return 1;
    } else if (p.revents) {
      char b[4096]; ssize_t r = read(c, b, sizeof b);
      if (r <= 0) { close(c); c = -1; in.clear(); ui_no_pc(); continue; }
      in.append(b, r);
      for (size_t k; (k = in.find('\n')) != std::string::npos; in.erase(0, k + 1)) {
        Stats s;
        if (parse_stats(in.substr(0, k).c_str(), s)) { ui_stats(s); n++; }
        else printf("ungültig: %s\n", in.c_str());
      }
    }
    run(50);
  }
  save(out);
  printf("%d Datensätze empfangen\n", n);
  return n ? 0 : 1;
}

int main(int argc, char **argv) {
  lv_init();
  static lv_disp_draw_buf_t db; lv_disp_draw_buf_init(&db, buf, NULL, W * 40);
  static lv_disp_drv_t dd; lv_disp_drv_init(&dd);
  dd.hor_res = W; dd.ver_res = H; dd.flush_cb = flush; dd.draw_buf = &db; lv_disp_drv_register(&dd);
  static lv_indev_drv_t id; lv_indev_drv_init(&id);
  id.type = LV_INDEV_TYPE_POINTER; id.read_cb = touch; lv_indev_drv_register(&id);
  ui_init({a_scan, a_join, a_forget, a_leave, a_bright}, 200);
  if (argc == 3 && !strcmp(argv[1], "bilder")) return shots(argv[2]);
  if (argc == 4 && !strcmp(argv[1], "server")) return server(argv[2], atoi(argv[3]));
  fprintf(stderr, "sim bilder <ordner> | sim server <datei.ppm> <sekunden>\n");
  return 2;
}
