/* Host harness: the real PRG32-OS source against a stub firmware (saves, card,
 * slots, pointer and keys in memory), under sanitizers.
 *   host test [dir]    scripted use with checks; writes PPM screens to dir
 *   host fuzz N SEED   N frames of random input
 *   host page URL FILE DIR   a saved web page in the Teletext window
 *   host icon FILE           a PNG as the desktop shows it, 24x24 colour numbers */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#define memset prg32os_memset                    /* keep libc's own */
#define memcpy prg32os_memcpy
#include "../../src/prg32os.c"
#undef memset
#undef memcpy
#include <string.h>
#include "icons.h"

static uint16_t screen[H][W];
static uint32_t t_ms = 1000, buttons;
static uint16_t keyq[256];
static int key_r, key_w, mdx, mdy, mwheel, mbtn, mouse_on, launched = -1, def_slot = -1, card_on = 1;
static struct { uint8_t *p; uint32_t size, schema; } saves[9];
static struct { char name[32]; uint8_t *p; uint32_t size; } card[32];
static int cards;
static struct { int used, file, mode; uint32_t pos; } hnd[4];

uint32_t prg32_ticks_ms(void) { return t_ms; }
uint32_t prg32_input_read(void) { return buttons; }
int32_t prg32_input_axis_x(void) { return buttons & 1 ? -127 : buttons & 2 ? 127 : 0; }
int32_t prg32_input_axis_y(void) { return buttons & 4 ? -127 : buttons & 8 ? 127 : 0; }
int prg32_input_has_analog(void) { return 0; }
uint16_t prg32_read_key(void) { return key_r == key_w ? 0 : keyq[key_r++ & 255]; }
int prg32_read_mouse(prg32_mouse_t *m) {
  memset(m, 0, sizeof *m);
  if (!mouse_on) return 0;
  m->dx = (int16_t)mdx; m->dy = (int16_t)mdy; m->wheel = (int8_t)mwheel; m->buttons = (uint8_t)mbtn;
  mdx = mdy = mwheel = 0;
  return 1;
}
int prg32_save_write(uint32_t s, uint32_t schema, const void *d, uint32_t n) {
  if (s > 8 || n > 16384) return -1;
  saves[s].p = realloc(saves[s].p, n + 1); memcpy(saves[s].p, d, n); saves[s].size = n; saves[s].schema = schema;
  return 0;
}
int prg32_save_read(uint32_t s, void *b, uint32_t cap) {
  if (!saves[s].p) return -2;
  if (saves[s].size > cap) return -3;
  memcpy(b, saves[s].p, saves[s].size);
  return (int)saves[s].size;
}
int prg32_save_size(uint32_t s) { return saves[s].p ? (int)saves[s].size : -2; }
int prg32_save_delete(uint32_t s) { free(saves[s].p); saves[s].p = 0; return 0; }
int prg32_save_info(uint32_t s, prg32_save_info_t *i) { if (!saves[s].p) return -2; i->size = saves[s].size; i->schema = saves[s].schema; return 0; }
int prg32_save_caps(prg32_save_caps_t *c) { c->app_quota = 65536; c->app_used = 1000; return 0; }
int prg32_sd_available(void) { return card_on; }
static int card_find(const char *n) { for (int i = 0; i < cards; i++) if (seqi(card[i].name, n)) return i; return -3; }
int prg32_sd_open(const char *n, uint32_t mode) {
  if (!card_on) return -1;
  int f = card_find(n);
  if (mode == PRG32_SD_READ && f < 0) return f;
  if (mode == PRG32_SD_WRITE) {
    if (f < 0) { f = cards++; snprintf(card[f].name, 32, "%s", n); card[f].p = 0; }
    card[f].size = 0;
  }
  for (int h = 0; h < 4; h++) if (!hnd[h].used) { hnd[h].used = 1; hnd[h].file = f; hnd[h].pos = 0; return h; }
  return -5;
}
int prg32_sd_read(int h, void *b, uint32_t n) {
  int f = hnd[h].file;
  uint32_t left = hnd[h].pos < card[f].size ? card[f].size - hnd[h].pos : 0;
  if (n > left) n = left;
  memcpy(b, card[f].p + hnd[h].pos, n); hnd[h].pos += n;
  return (int)n;
}
int prg32_sd_write(int h, const void *d, uint32_t n) {
  int f = hnd[h].file;
  card[f].p = realloc(card[f].p, card[f].size + n + 1); memcpy(card[f].p + card[f].size, d, n); card[f].size += n;
  return (int)n;
}
int prg32_sd_seek(int h, uint32_t o) { hnd[h].pos = o; return 0; }
int prg32_sd_close(int h) { hnd[h].used = 0; return 0; }
int prg32_sd_delete(const char *n) { int f = card_find(n); if (f < 0) return f; free(card[f].p); card[f] = card[--cards]; return 0; }
int prg32_sd_list(uint32_t i, char *n, uint32_t cap) { if ((int)i >= cards) return -3; snprintf(n, cap, "%s", card[i].name); return (int)card[i].size; }
/* Cartridges on the card, and the network: a page is made up by its address. */
static const char *CARTS[2] = {"snake.prg32", "a-long-cartridge-name-from-a-computer.prg32"};
static char card_ran[64], web_at[256];
static uint8_t *web_p;
static int web_n, web_st = -1, web_wait, web_busy, web_gets, web_garbage, store_rc = 200, store_slot = -9, slots_used = 9;
int prg32_cart_card_list(uint32_t i, char *n, uint32_t cap) { if (!card_on) return -1; if (i > 1) return -3; snprintf(n, cap, "%s", CARTS[i]); return 50000 + (int)i; }
int prg32_cart_card_run(const char *n) { if (!card_on) return -1; if (!strcmp(n, CARTS[1])) return PRG32_SD_ERR_INVALID; snprintf(card_ran, sizeof card_ran, "%s", n); return 0; }
static void web_bytes(const void *p, int n) { free(web_p); web_n = n; web_p = malloc((size_t)n + 1); memcpy(web_p, p, (size_t)n); }
static void web_answer(const char *text) { web_bytes(text, (int)strlen(text)); }
static int icon_gets;
static int (*page_hook)(const char *u);         /* tools/preview/film.c: real pages, beeps, names */
static void (*note_hook)(int note, int ms);
static const char *new_game = "New Game";
static int web_down;
/* One of the three pictures, by the last letter of a name; none for ...x and ...i. */
static const uint8_t *an_icon(int k, int *n) {
  if (k == 'x' || k == 'i') return 0;
  *n = k % 3 == 0 ? (int)sizeof PNG_PALETTE : k % 3 == 1 ? (int)sizeof PNG_RGBA : (int)sizeof PNG_RGB;
  return k % 3 == 0 ? PNG_PALETTE : k % 3 == 1 ? PNG_RGBA : PNG_RGB;
}
static void web_page_text(const char *u) {
  if (page_hook && page_hook(u)) return;
  if (strstr(u, "/icon") && !web_garbage) {
    int n;
    const uint8_t *p = an_icon(strstr(u, "/icon")[-1], &n);
    icon_gets++;
    if (p) web_bytes(p, n); else { web_st = 404; web_answer("none"); }
    return;
  }
  static char b[60000];
  const char *q = strstr(u, "webtekst?p=");
  int n = 0;
#define ADD(...) (n += snprintf(b + n, sizeof b - (size_t)n, __VA_ARGS__))
  static const char junk[] = "<>&;#/=\"'! pretdaliv\n\303\251{}[]:,\\u0123456789";
  if (web_garbage) { for (n = 0; n < 20000; n++) b[n] = junk[(unsigned)rand() % (sizeof junk - 1)]; b[n] = 0; }
  else if (q) {                                 /* a teletext page in a <pre> */
    ADD("<html><head><title>no</title></head><body><script>if (a<b) x('</p>');</script><div class=\"vh\"><a href=\"/x\">skip me</a></div>\n<pre id=\"content\">");
    ADD("            <span class=\"green\"> TEST TEXT </span> <span class=\"yellow\"><a class=\"yellow\" href=\"/webtekst?p=%.3s\">%.3s</a></span>\n", q + 11, q + 11);
    ADD(" <span class=\"blue bg-white\"> Weather &amp; roads %21s<a class=\"blue\" href=\"/webtekst?p=702\">702</a></span>\n", "");
    for (int i = 0; i < 6; i++) ADD("<span class=\"cyan\"> Story number %d </span><span class=\"yellow\">........... <a class=\"yellow\" href=\"/webtekst?p=%d\">%d</a></span>\n", i, 110 + i, 110 + i);
    ADD("%40s\n plain page 345 &eacute;t\351 &#233; &lt;&gt;\n<span class=\"bg-blue\">%40s</span>\n</pre><p>after</p></body>", "", "");
  } else if (strstr(u, "/none")) { web_st = 404; ADD("<h1>gone</h1>"); }
  else if (strstr(u, "/api/games")) {
    int page = atoi(strstr(u, "page=") + 5), count = page == 3 ? 2 : 6;
    ADD("{\"featured\":[{\"id\":\"wrong.one\",\"title\":\"Wrong\",\"latest_version\":\"9\"}],\"games\":[");
    for (int i = 0; i < count; i++)
      ADD("%s{\"architectures\":[\"%s\",\"qemu\"],\"authors\":[{\"name\":\"X\",\"id\":\"no\"}],\"id\":\"org.test.game-%d%d\",\"latest_version\":\"1.%d.0\",\"metadata\":{\"title\":\"no\",\"deep\":[[{\"id\":3}]]},"
          "\"summary\":\"A \\\"small\\\" game \\u00e8 with a summary that is long enough to take a second line in the window.\",\"title\":\"Game %d of page %d\",\"versions\":[{\"id\":\"no\"}]}",
          i ? "," : "", i == 5 ? "other" : "esp32c6", page, i, i, i, page);
    ADD("],\"ok\":true,\"pagination\":{\"has_next\":true,\"page\":%d,\"pages\":3,\"total\":14}}", page);
  } else {
    ADD("<!DOCTYPE html><html><head><style>p{}</style></head><body><!-- <p>no --><h1>A Plain <i>Site</i></h1><p>Words that go on for more than one line of forty columns, \342\200\234quoted\342\200\235.</p><ul>");
    for (int i = 0; i < 30; i++) ADD("<li><a href='story%d?a=1&amp;b=2#top'>Headline number %d of the day</a></li>", i, i);
    ADD("</ul><table><tr><td><p>Left</p></td><td><p>Right</p></td></tr></table><a href=\"//other.example/x\">other</a> <a href=#x>none</a>");
  }
  web_answer(b);
}
int prg32_web_get(const char *u) {
  if (strncmp(u, "http://", 7) && strncmp(u, "https://", 8) && strncmp(u, "store:/", 7)) return PRG32_WEB_ERR_URL;
  if (web_busy) { web_busy--; return PRG32_WEB_ERR_BUSY; }
  web_gets++; web_st = web_down ? PRG32_WEB_ERR_CONNECT : 200; web_wait = 2;
  snprintf(web_at, sizeof web_at, "%s", u);
  if (!card_ran[63] && !web_down) web_page_text(u);
  return 0;
}
int prg32_web_status(void) { return web_st == -1 ? -1 : web_wait > 0 ? (web_wait--, 0) : web_st; }
int prg32_web_size(void) { return web_n; }
int prg32_web_read(uint32_t o, void *b, uint32_t n) { if (web_st == -1) return -1; if (o >= (uint32_t)web_n) return 0; if (n > (uint32_t)web_n - o) n = (uint32_t)web_n - o; memcpy(b, web_p + o, n); return (int)n; }
int prg32_web_url(char *u, uint32_t cap) { if (strlen(web_at) >= cap) return -6; strcpy(u, web_at); return (int)strlen(u); }
void prg32_web_close(void) { web_st = -1; }
int prg32_store_install(const char *id, const char *ver, int slot) {
  if (!page_hook && (strncmp(id, "org.test.game-", 14) || strncmp(ver, "1.", 2))) return web_garbage ? PRG32_WEB_ERR_URL : -99;
  web_st = store_rc; web_wait = 3; store_slot = slot;
  web_answer(store_rc == 200 ? "OK" : "BAD ABI");
  if (store_rc == 200 && slot >= 0) slots_used = slot + 1;
  return 0;
}
int prg32_cart_get_slot_info(uint8_t s, prg32_cart_info_t *i) {
  static const char *names[10] = {"the-nuthacker", "drumfight-napoli97", "FairWind-napoli97", "Skipass Madness", "OutBun-napoli97", "spiriti", "Pompeii", "Soccer", "PRG32-OS", 0};
  if (s >= 32) return -1;
  memset(i, 0, sizeof *i);
  i->slot = s; i->loaded = s == 8;
  if (s < slots_used) { i->stored = 1; snprintf(i->name, 32, "%s", s < 9 ? names[s] : new_game); i->code_size = 50000; i->mem_size = 90000; i->audio_size = 1200; }
  return 0;
}
static int slot_reads, slot_garbage;
static const uint8_t *(*slot_hook)(const char *name, int *n);   /* film.c: the real icons */
int prg32_cart_icon_read(uint8_t s, uint32_t o, void *b, uint32_t n) {
  prg32_cart_info_t i;
  int size = 0;
  if (prg32_cart_get_slot_info(s, &i) || !i.stored) return -1;
  const uint8_t *p = slot_hook ? slot_hook(i.name, &size) : an_icon(i.name[strlen(i.name) - 1], &size);
  if (!p) return -1;
  if (!o) slot_reads++;
  if (o >= (uint32_t)size) return 0;
  if (n > (uint32_t)size - o) n = (uint32_t)size - o;
  memcpy(b, p + o, n);
  if (slot_garbage) for (uint32_t k = 0; k < n; k += 7) ((uint8_t *)b)[k] = (uint8_t)rand();
  return (int)n;
}
int prg32_cart_select_slot(uint8_t s) { if (s >= slots_used) return -1; launched = s; return 0; }
int prg32_cart_default_slot(void) { return def_slot; }
int prg32_cart_set_default_slot(int s) { def_slot = s; return 0; }
uint32_t prg32_random_number(uint32_t a, uint32_t b) { return a + (uint32_t)rand() % (b - a + 1); }
const char *prg32_wifi_current_ip(void) { return "192.0.2.7"; }
void prg32_audio_note(uint8_t a, uint8_t b, uint8_t c, uint8_t d, uint32_t e) { (void)a; (void)b; (void)d; if (note_hook) note_hook(c, (int)e); }
void prg32_sprite_draw_indexed(int x, int y, const prg32_indexed_sprite_t *s, uint32_t f) {
  (void)f; (void)x;
  for (int j = 0; j < s->height; j++) for (int i = 0; i < W; i++) screen[y + j][i] = s->palette[pget(s->pixels + j * W / 2, i)];
}

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static const char *out;
static void run(int n) { while (n--) { t_ms += 33; prg32os_update(); prg32os_draw(); } }
static void shot(const char *name) {
  char p[512];
  run(1);
  if (!out) return;
  snprintf(p, sizeof p, "%s/%s.ppm", out, name);
  FILE *f = fopen(p, "wb");
  fprintf(f, "P6 %d %d 255\n", W, H);
  for (int i = 0; i < W * H; i++) { int c = screen[i / W][i % W]; fputc((c >> 11) * 255 / 31, f); fputc((c >> 5 & 63) * 255 / 63, f); fputc((c & 31) * 255 / 31, f); }
  fclose(f);
}
static void at(int x, int y) { jump(x, y); run(1); }
static void click(int x, int y) { at(x, y); buttons = PRG32_BTN_A; run(2); buttons = 0; run(2); }
static void open2(int x, int y) { click(x, y); click(x, y); }
static void drag(int x0, int y0, int x1, int y1) {
  at(x0, y0); buttons = PRG32_BTN_A; run(1);
  for (int i = 1; i <= 8; i++) at(x0 + (x1 - x0) * i / 8, y0 + (y1 - y0) * i / 8);
  buttons = 0; run(2);
}
static void type(const char *s) { for (; *s; s++) { keyq[key_w++ & 255] = (uint8_t)*s; run(3); } }
static void ctrl(char c) { keyq[key_w++ & 255] = (uint16_t)(c | PRG32_KEY_MOD_CTRL); run(3); }
static void pick(int m, int i) { click(menu_x(m) + 4, 5); CHECK(menu == m); click(menu_x(m) + 20, BAR_H + 7 + i * 12); CHECK(menu < 0); }
static void put_card(const char *n, const void *d, uint32_t size) { int h = prg32_sd_open(n, PRG32_SD_WRITE); prg32_sd_write(h, d, size); prg32_sd_close(h); }
static int64_t calc(const char *s) { type("c"); type(s); return cerr ? INT64_MAX : cur; }

static void fill_card(void) {
  static uint8_t b[70000];
  int w = 256, h = 160;
  memset(b, 0, 54);
  b[0] = 'B'; b[1] = 'M'; wr32(b + 10, 54); wr32(b + 14, 40); wr32(b + 18, (uint32_t)w); wr32(b + 22, (uint32_t)h); b[26] = 1; b[28] = 24;
  static uint8_t big[54 + 256 * 160 * 3];
  memcpy(big, b, 54);
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
    uint8_t *p = big + 54 + (h - 1 - y) * w * 3 + x * 3;
    int sun = (x - 180) * (x - 180) + (y - 60) * (y - 60) < 900, sea = y > 100;
    p[2] = (uint8_t)(sun ? 255 : sea ? 20 : 120 + y); p[1] = (uint8_t)(sun ? 230 : sea ? 60 + y / 3 : 90 + y / 2); p[0] = (uint8_t)(sun ? 90 : sea ? 150 : 200 - y);
  }
  put_card("SUNSET.BMP", big, sizeof big);
  put_card("BROKEN.BMP", big, 90);
  put_card("FAKE.BMP", "not a picture", 13);
  memset(b, 0, 200);
  memcpy(b, "RIFF    WAVEfmt ", 16);
  b[22] = 1; wr32(b + 24, 8000); wr32(b + 28, 8000); b[34] = 8;
  for (int i = 44; i < 8044; i++) b[i] = (uint8_t)(128 + sin60(i * (1 + i / 3000)) * (8044 - i) / 20000);
  put_card("BEEP.WAV", b, 8044);
  memset(b, 0, 128);
  memcpy(b, "PRG2", 4); b[4] = b[6] = 1; b[8] = 100; wr32(b + 16, 50000); wr32(b + 20, 90000); wr32(b + 36, 0x1234ABCD); memcpy(b + 40, "Snake", 5);
  put_card("SNAKE.PRG32", b, 128);
  for (int i = 0; i < 70000; i++) b[i] = (uint8_t)("The quick brown fox jumps over the lazy dog.\n"[i % 45]);
  put_card("LONG.TXT", b, 70000);
  for (int i = 0; i < 300; i++) b[i] = (uint8_t)i;
  put_card("DUMP.BIN", b, 300);
  put_card("EMPTY.TXT", b, 0);
}
static void open_card(const char *n) {
  int i = card_find(n);
  scan_sd(0);
  view_open((fref){V_SD, i});
  run(2);
}

static int pic_ok_for(const char *s);
static int seen(int r, int c, const char *s) { return !memcmp(cell_ch[r] + c, s, strlen(s)); }
static void cell(int r, int c) { win_t *w = &win[A_WEB]; click(w->x + 2 + c * MONO + 3, w->y + TITLE_H + 17 + r * 8 + 4); run(5); }
static void net(void) {
  while (zn) win_close(front());
  /* Teletext: the start page, a service, a link, a typed page, a bare number */
  open2(28, 30); CHECK(front() == A_WEB && !web_url[0]); shot("21-teletext-home");
  win_t *w = &win[A_WEB];
  click(w->x + 60, w->y + TITLE_H + 59); run(5);
  CHECK(web_ok && !strcmp(web_url, "https://teletekst-data.nos.nl/webtekst?p=100")); shot("22-teletext");
  CHECK(seen(0, 13, "TEST TEXT") && seen(0, 24, "100") && cell_at[0][13] == C_GREEN && cell_at[0][24] == C_YELLOW);
  CHECK(seen(1, 2, "Weather & roads") && cell_at[1][2] == (C_WHITE << 4 | C_BLUE) && links == 8);
  CHECK(seen(9, 1, "plain page 345 ete e <>") && cell_at[9][1] == C_WHITE && cell_at[10][39] == (C_BLUE << 4 | C_WHITE) && web_lines == 11);
  cell(2, 29); CHECK(strstr(web_url, "p=110") && nav_n == 1);
  cell(9, 13); CHECK(strstr(web_url, "p=345"));
  type("7"); CHECK(web_digits == 1); type("02"); run(5); CHECK(strstr(web_url, "p=702"));
  click(w->x + 192, w->y + TITLE_H + 8); run(5); CHECK(strstr(web_url, "p=703"));
  click(w->x + 138, w->y + TITLE_H + 8); run(5); CHECK(strstr(web_url, "p=702"));
  CHECK(nav_n == NAV_MAX); type("\b"); run(5); CHECK(strstr(web_url, "p=703"));
  /* an address: wrapping, blank lines, relative links, scrolling */
  click(w->x + 100, w->y + TITLE_H + 8); CHECK(dlg.kind == D_NAME && dlg.act == ACT_GO); type("example.org/news/index.html"); shot("23-address"); type("\n"); run(5);
  CHECK(!strcmp(web_url, "https://example.org/news/index.html") && seen(0, 0, "A Plain Site") && cell_at[0][0] == C_YELLOW); shot("24-plain-page");
  CHECK(seen(1, 0, "   ") && seen(2, 0, "Words that go on for more than one line ") && seen(3, 0, "of forty columns, \"quoted\".") && seen(5, 0, "- Headline number 0"));
  char u[WURL]; CHECK(link_url(cell_ln[6][4], u) && !strcmp(u, "https://example.org/news/story1?a=1&b=2"));
  for (int i = 0; i < 12; i++) click(w->x + w->w - 6, w->y + w->h - 14);
  CHECK(w->top == web_lines - ROWS && seen(ROWS - 2, 0, "Left Right") && seen(ROWS - 1, 0, "other none")); shot("25-plain-end");
  CHECK(link_url(cell_ln[ROWS - 1][0], u) && !strcmp(u, "https://other.example/x") && !cell_ln[ROWS - 1][6]);
  static const char *rel[5][3] = {{"https://h.x", "a", "https://h.x/a"}, {"https://h.x/p/q?r/s", "a", "https://h.x/p/a"}, {"https://h.x/p/q?r", "/a", "https://h.x/a"},
                                  {"https://h.x/p?r", "?a", "https://h.x/p?a"}, {"https://h.x/p/", "http://y/z", "http://y/z"}};
  for (int i = 0; i < 5; i++) { web_answer(rel[i][1]); set(web_url, WURL, rel[i][0]); wlink[1].at = 0; wlink[1].len = (uint8_t)web_n; CHECK(link_url(1, u) && !strcmp(u, rel[i][2])); }
  /* errors, a retry, a request that has to wait for the last one */
  web_typed("example.org/none"); run(5); CHECK(!web_ok && web_msg[0][0]); shot("26-not-found");
  web_busy = 3; web_typed("example.org/"); run(12); CHECK(web_ok);
  web_typed("ftp://x"); run(5); CHECK(web_ok);
  /* Store: the catalog, pages, installing into the first empty slot */
  win_close(A_WEB); open2(294, 160); run(5); CHECK(front() == A_STORE && shelf_n == SHELF && shop_pages == 3); shot("27-store");
  CHECK(!strcmp(shelf[2].id, "org.test.game-12") && !strcmp(shelf[2].ver, "1.2.0") && !strcmp(shelf[2].title, "Game 2 of page 1") && !strncmp(shelf[2].sum, "A \"small\" game e with", 21));
  CHECK(shelf[0].runs && !shelf[5].runs);
  run(60); CHECK(pic_ok_for("org.test.game-10") && pic_ok_for("org.test.game-15") && pget(FB + (win[A_STORE].y + TITLE_H + 24) * W / 2, win[A_STORE].x + 1 + 8) == C_RED); shot("27b-store-icons");
  win_t *g = &win[A_STORE];
  click(g->x + 181, g->y + TITLE_H + 8); run(5); CHECK(shop_page == 2 && !strcmp(shelf[0].id, "org.test.game-20"));
  shop_load(3); run(5); CHECK(shelf_n == 2);
  click(g->x + 160, g->y + TITLE_H + 34); CHECK(shop_sel == 1);
  click(g->x + g->w - 40, g->y + g->h - 12); CHECK(net_job == N_INSTALL); launch(0); CHECK(launched != 0 && dlg.kind == D_ALERT); type("\n");
  run(6); CHECK(store_slot == 9 && got_slot == 9 && cart_n == 10); shot("28-installed");
  click(g->x + g->w - 40, g->y + g->h - 12); CHECK(launched == 9);
  store_rc = PRG32_WEB_ERR_CARTRIDGE; shop_sel = 0; got_slot = -1; click(g->x + 50, g->y + g->h - 12); run(6); CHECK(store_slot == PRG32_STORE_TO_CARD && !strcmp(shop_msg, "Not installed: BAD ABI")); shot("29-refused");
  store_rc = 200; slots_used = 32; shop_get(0); CHECK(dlg.kind == D_ALERT && net_job == N_NONE); type("\n"); slots_used = 10;
  /* the page is still there after the Store used the line, and reloads to scroll */
  open_app(A_WEB); int gets = web_gets; w->top = 0; run(2); CHECK(web_ok && web_gets == gets);
  click(w->x + w->w - 6, w->y + w->h - 7); run(5); CHECK(web_gets == gets + 1 && web_ok && w->top == 2);
  shot("30-both");
}
/* The windows' own controls: minimize, maximize, back to a window. */
static void bar(int a, int right) { click(win[a].x + win[a].w - right, win[a].y + 6); }
static void windows(void) {
  win_t *w = &win[A_CART];
  click(w->x + w->w - 13, w->y + 6); CHECK(w->max && w->x == 0 && w->y == BAR_H && w->w == W && w->h == H - BAR_H); shot("31-maximized");
  drag(100, 18, 150, 80); CHECK(w->x == 0 && w->max);              /* it stays */
  drag(W - 4, H - 4, 200, 150); CHECK(w->w == W);
  desk_sel = -1; click(28, 30); CHECK(front() == A_CART && desk_sel < 0);         /* the desktop is not under it */
  bar(A_CART, 13); CHECK(!w->max && w->x == GEOM[A_CART][0] && w->y == GEOM[A_CART][1] && w->w == GEOM[A_CART][2] && w->h == GEOM[A_CART][3]);
  bar(A_CART, 25); CHECK(w->open == MINIMIZED && zn == 0); shot("32-minimized");
  command(M_CALC); bar(A_CALC, 25); command(M_NOTE); run(1);
  type("\t"); CHECK(zn == 1);
  click(100, H - 8); CHECK(win[A_CALC].open == SHOWN && front() == A_CALC && w->open == MINIMIZED);   /* the second waiting */
  /* a program of one size keeps it, in the middle, and works there */
  bar(A_CALC, 13); CHECK(win[A_CALC].max); type("c"); click(114 + 5 + 9, 12 + 13 + 36 + 22 + 16 + 7); shot("33-calculator-max"); CHECK(cur == 7 * (int64_t)UNIT);
  bar(A_CALC, 13); type("c");
  /* boxes a window behind does not show do nothing but raise it */
  win_raise(A_NOTE); win[A_CALC].x = 200; win[A_CALC].y = 150; run(1); CHECK(front() == A_NOTE);
  bar(A_CALC, 25); CHECK(front() == A_CALC && win[A_CALC].open == SHOWN);
  click(20, H - 8); CHECK(front() == A_CART);
  bar(A_CART, 25); command(M_CLOSEALL); CHECK(!zn && w->open == CLOSED && !win[A_CALC].open);
  command(M_CLEAN); note_new(); command(M_CARTS); run(1);
}
static int pic_in(int slot, const char *s) { uint32_t k = (uint32_t)slot; while (*s) k = k * 33 + (uint8_t)*s++; for (int i = 0; i < PICS; i++) if (pics[i].key == (k | 1)) return i; return -1; }
static int pic_ok_for(const char *s) { int i = pic_in(-1, s); return i >= 0 && pics[i].ok; }   /* in the Store */
static int slot_ok(int slot) { prg32_cart_info_t c; prg32_cart_get_slot_info((uint8_t)slot, &c); int i = pic_in(slot, c.name); return i < 0 ? -1 : pics[i].ok; }
static int decode(const void *p, int n, uint8_t *px) { web_bytes(p, n); web_st = 200; pic_slot = -1; return png_read(px); }
static void icons(void) {
  uint8_t px[288];
  CHECK(decode(PNG_PALETTE, sizeof PNG_PALETTE, px) && pget(px, 0) == C_RED && pget(px, 12) == C_BLUE && pget(px + 23 * 12, 11) == C_RED && pget(px + 23 * 12, 12) == C_PINK && pget(px + 11 * 12, 23) == C_BLUE);
  CHECK(decode(PNG_RGBA, sizeof PNG_RGBA, px) && pget(px, 11) == C_RED && pget(px + 12 * 12, 12) == C_PINK && pget(px + 11 * 12, 12) == C_BLUE);
  CHECK(decode(PNG_RGB, sizeof PNG_RGB, px) && pget(px, 11) == C_RED && pget(px + 12 * 12, 12) == C_BLACK);
  for (int n = 0; n < (int)sizeof PNG_RGB - 24; n++) CHECK(!decode(PNG_RGB, n, px));   /* cut short; what is after the picture may be missing */
  static uint8_t b[sizeof PNG_PALETTE];
  for (int i = 0; i < 3000; i++) {             /* damaged: any answer, no crash */
    int k = i % 3, n = k == 0 ? (int)sizeof PNG_PALETTE : k == 1 ? (int)sizeof PNG_RGBA : (int)sizeof PNG_RGB;
    memcpy(b, k == 0 ? PNG_PALETTE : k == 1 ? PNG_RGBA : PNG_RGB, (size_t)n);
    for (int j = 0; j < 1 + i % 4; j++) b[8 + rand() % (n - 8)] = (uint8_t)rand();
    decode(b, n, px);
  }
  CHECK(rd_max == FILE_MAX);
  /* the Cartridges window reads them from the slots, one a frame, without the network */
  memset(pics, 0, sizeof pics); pic_key = 0; net_body = N_NONE;
  while (zn) win_close(front());
  web_down = 1; slot_reads = 0;
  int g0 = web_gets;
  win[A_CART].top = 0; win[A_CART].list = 0; open_app(A_CART); run(12);
  CHECK(slot_ok(0) == 1 && slot_ok(3) == 1 && slot_ok(5) == 0 && web_gets == g0); shot("34-cart-icons");
  int reads = slot_reads; run(120); CHECK(slot_reads == reads && !pic_key);   /* once each */
  win_zoom(&win[A_CART]); run(12); shot("35-cart-icons-max"); CHECK(slot_ok(7) == 1 && slot_ok(8) < 0);
  win_zoom(&win[A_CART]);
  /* two slots with the same name are two icons; what the slot holds is not trusted */
  slots_used = 11; scan_carts(); win_zoom(&win[A_CART]); run(20); CHECK(slot_ok(9) == 1 && slot_ok(10) == 1 && pic_in(9, new_game) != pic_in(10, new_game));
  slots_used = 9; scan_carts(); win_zoom(&win[A_CART]);
  slot_garbage = 1; command(M_REFRESH); run(20); slot_garbage = 0; CHECK(slot_ok(0) >= 0 && rd_slot == -1);
  command(M_REFRESH); run(20); CHECK(slot_ok(0) == 1);
  /* the Store out of reach in front does not keep them; it is tried again later */
  web_down = 0; shelf_n = 0; shop_page = 1; open_app(A_STORE); run(10); web_down = 1; run(5); command(M_REFRESH); g0 = web_gets; run(30);
  CHECK(slot_ok(0) == 1 && !pic_ok_for(shelf[0].id) && web_gets <= g0 + 1);
  web_down = 0; run(1000); CHECK(pic_ok_for(shelf[0].id));
  command(M_REFRESH); icon_gets = 0;
  int all = 0;
  for (int i = 0; i < 200 && all < SHELF; i++) { run(1); all = 0; for (int k = 0; k < SHELF; k++) all += pic_ok_for(shelf[k].id); }
  CHECK(all == SHELF && icon_gets <= SHELF + 1);   /* one may have been on its way */
  /* a full window behind it does not keep the Store from its icons */
  slots_used = 20; scan_carts(); win_raise(A_CART); win_zoom(&win[A_CART]); win[A_CART].top = 0; command(M_REFRESH); run(40);
  int held = 0;
  for (int i = 0; i < PICS; i++) held += pics[i].key != 0;
  CHECK(held >= PICS - 1);
  win_raise(A_STORE); run(200); all = 0; for (int k = 0; k < SHELF; k++) all += pic_ok_for(shelf[k].id);
  CHECK(all == SHELF); reads = slot_reads; g0 = web_gets; run(200); CHECK(slot_reads == reads && web_gets == g0); shot("36-store-over-carts");
  win_raise(A_CART); run(40); CHECK(slot_ok(0) == 1 && slot_ok(12) == 1); win_zoom(&win[A_CART]); slots_used = 9; scan_carts(); win_raise(A_STORE); run(60);
  /* while the Store waits for an answer, a slot's icon does not disturb it */
  shop_load(2); run(1); memset(pics, 0, sizeof pics); run(8); CHECK(shelf_n == SHELF && !strcmp(shelf[0].id, "org.test.game-20") && slot_ok(0) == 1);
  /* Teletext keeps its page while its window is open */
  open_app(A_WEB); web_typed("example.org/"); run(10); CHECK(web_ok); command(M_REFRESH); g0 = web_gets; run(60);
  CHECK(web_gets == g0 && net_body == N_PAGE && slot_ok(0) == 1 && !pic_ok_for(shelf[0].id));
  win_close(A_WEB); run(60); CHECK(web_gets > g0);
  win_close(A_STORE);
}
static void test(void) {
  fill_card();
  prg32os_init();
  shot("01-desktop");
  CHECK(front() == A_CART && cart_n == 9 && own_slot == 8);
  /* launching: a slot with a double click, not itself, not with unsaved work */
  open2(80, 60); CHECK(launched == 0); launched = -1;
  win[A_CART].top = 1; open2(220, 98); CHECK(launched == -1 && dlg.kind == D_ALERT); shot("02-alert"); type("\n"); CHECK(!dlg.kind);
  /* the restart keys open nothing */
  at(80, 60); buttons = PRG32_BTN_A | PRG32_BTN_B; run(4); buttons = 0; run(4); CHECK(launched == -1 && !dlg.kind);
  /* menus, info */
  win[A_CART].top = 0; click(80, 60); click(menu_x(1) + 4, 5); shot("03-menu"); type("\x1b"); CHECK(menu < 0);
  pick(1, 1); CHECK(front() == A_INFO); shot("04-info");
  ctrl('w'); CHECK(front() == A_CART);
  pick(2, 1); CHECK(win[A_CART].list); shot("05-list");
  /* the whole menu without a mouse: START, Tab, Space; Tab skips grey items */
  buttons = PRG32_BTN_START; run(4); buttons = 0; run(4); CHECK(menu == 0);
  type("\t\t "); CHECK(menu == 1);
  type("\t\t\t\t "); CHECK(menu < 0 && front() == A_INFO); ctrl('w');
  /* Ctrl+T, or Special > Next Window, goes round the open windows */
  CHECK(!menu_on(M_NEXT)); ctrl('t'); CHECK(front() == A_CART);
  command(M_DISK); command(M_CLOCK); CHECK(menu_on(M_NEXT)); ctrl('t'); CHECK(front() == A_CART); pick(3, 7); CHECK(front() == A_DISK);
  ctrl('t'); CHECK(front() == A_CLOCK && zn == 3); ctrl('w'); win_raise(A_DISK); ctrl('w'); CHECK(front() == A_CART && zn == 1);
  /* the menu bar's signs: a card, the network at rest and at work */
  { int x = W - 20; char s[8]; clock_text(s, sizeof s, 0); x -= text_w(s); run(1);
    CHECK(pget(FB + 6 * W / 2, x) == C_NAVY && pget(FB + 8 * W / 2, x - 14) == C_NAVY);
    net_job = N_PAGE; render(); CHECK(pget(FB + 8 * W / 2, x - 14) == C_ORANGE); net_job = N_NONE;
    sd_ok = 0; render(); CHECK(pget(FB + 6 * W / 2, x) == C_WHITE); sd_ok = 1; }
  /* moving, resizing, closing */
  drag(150, 24, 130, 54); CHECK(win[A_CART].x == 40 && win[A_CART].y == 48);
  drag(40 + 203, 48 + 147, 40 + 173, 48 + 117); CHECK(win[A_CART].w == 176 && win[A_CART].h == 120);
  click(52, 54); CHECK(zn == 0);
  /* README, text, wrapping, scrolling back to where it was */
  open2(294, 74); CHECK(front() == A_DISK); shot("06-disk");
  open2(80, 72); CHECK(front() == A_VIEW && vkind == K_TEXT); shot("07-viewer");
  int32_t tops[120];
  int n = 0;
  win_t *v = &win[A_VIEW];
  while (n < 120) { tops[n++] = v->top; click(v->x + v->w - 6, v->y + v->h - 16); if (v->top == tops[n - 1]) break; }
  CHECK(n > 5 && n < 120); shot("07b-viewer-end");
  for (n -= 2; n >= 0; n--) { click(v->x + v->w - 6, v->y + TITLE_H + 19); CHECK(v->top == tops[n]); }
  /* notepad: typing does not press buttons, save under a name, reopen */
  pick(0, 1); CHECK(front() == A_NOTE);
  int px = ev.x, py = ev.y;
  keyq[key_w++ & 255] = 'h'; buttons = PRG32_BTN_A | PRG32_BTN_RIGHT; run(4); buttons = 0; run(4);
  CHECK(note_n == 1 && note[0] == 'h' && ev.x == px && ev.y == py);
  type("ello world\nsecond line"); CHECK(note_n == 23);
  type("\b\b"); CHECK(note_n == 21); shot("08-notepad");
  click(win[A_NOTE].x + 5, win[A_NOTE].y + TITLE_H + 5); CHECK(note_cur == 0); type("X"); CHECK(note[0] == 'X');
  mouse_on = 1; buttons = PRG32_BTN_DOWN; run(1); buttons = PRG32_BTN_RIGHT; run(1); buttons = 0; run(1); CHECK(note_cur == 14); mouse_on = 0;
  win_raise(A_CART); win_reset(A_CART); win[A_CART].list = 0; run(1);
  open2(80, 60); CHECK(launched == -1 && dlg.kind == D_ASK); type("\x1b"); CHECK(!dlg.kind && launched == -1);
  win_raise(A_NOTE); ctrl('s'); CHECK(dlg.kind == D_NAME); type("my note?"); CHECK(!strcmp(dlg.field, "mynote")); shot("09-save-as");
  type("\n"); CHECK(!dlg.kind && !note_doc.dirty && cfg.disk[0].size == 22 && !strcmp(cfg.disk[0].name, "mynote.TXT"));
  pick(1, 2); CHECK(note_n == 0);
  type("other"); ctrl('s'); type("MYNOTE\n"); CHECK(dlg.kind == D_ASK); type("\x1b"); CHECK(cfg.disk[0].size == 22 && note_doc.dirty);
  ctrl('s'); type("MYNOTE\n\n"); CHECK(!dlg.kind && cfg.disk[0].size == 5 && !note_doc.dirty);
  /* note full, caret on every line shape */
  note_new(); for (int i = 0; i < NOTE_MAX + 5; i++) note_key(i % 97 ? 'a' : '\n'); CHECK(note_n == NOTE_MAX); run(2);
  note_doc.dirty = 0;
  /* paint: draw, fill, save, view, edit again */
  pick(0, 2); CHECK(front() == A_PAINT);
  win_t *p = &win[A_PAINT];
  int ax = p->x + 1 + CX, ay = p->y + TITLE_H + CY;
  drag(ax + 10, ay + 10, ax + 60, ay + 40); CHECK(pget(canvas + 10 * PIC_W / 2, 10) == C_BLUE);
  click(p->x + 1 + 2 + 24, p->y + TITLE_H + 2 + 24); CHECK(tool == T_BOX); drag(ax + 80, ay + 20, ax + 150, ay + 90);
  click(p->x + 1 + 2 + 8, p->y + TITLE_H + 2 + 40); CHECK(tool == T_FILL);
  click(p->x + 1 + 3 + 14 * 9 + 7, p->y + TITLE_H + 134); CHECK(ink == C_YELLOW);
  click(ax + 100, ay + 50); CHECK(pget(canvas + 60 * PIC_W / 2, 120) == C_YELLOW && pget(canvas + 100 * PIC_W / 2, 170) == C_WHITE);
  shot("10-paint");
  static uint8_t before[sizeof canvas];
  memcpy(before, canvas, sizeof canvas);
  ctrl('s'); type("art\n"); CHECK(!paint_doc.dirty && file_find(V_DISK, "art.bmp") >= 0);
  view_open((fref){V_DISK, file_find(V_DISK, "art.bmp")}); run(2); CHECK(!canvas_view && !memcmp(canvas, before, sizeof canvas)); shot("10b-paint-busy");
  dot(1, 1, 0, C_RED); paint_doc.dirty = 1; click(win[A_VIEW].x + win[A_VIEW].w / 2, win[A_VIEW].y + TITLE_H + 87); CHECK(dlg.kind == D_ASK); type("\x1b"); CHECK(pget(canvas + PIC_W / 2, 1) == C_RED);
  click(win[A_VIEW].x + win[A_VIEW].w / 2, win[A_VIEW].y + TITLE_H + 87); type("\n"); run(2);
  CHECK(pic_ok == 1 && canvas_view && !win[A_PAINT].open && !paint_doc.dirty && !memcmp(canvas, before, sizeof canvas));
  paint_open(); CHECK(!canvas_view && canvas[0] == C_WHITE * 17 && front() == A_PAINT); run(2);
  memset(canvas, 0, sizeof canvas); paint_edit(); CHECK(!memcmp(canvas, before, sizeof canvas));
  flood(0, 0, C_RED); flood(0, 0, C_BLACK);
  while (zn) win_close(front());
  /* card files */
  open_app(A_SD); run(1); CHECK(sd_n == 8 && sdc_n == 2 && vol_count(V_SD) == 10);
  open_ref(vol_ref(V_SD, 0)); CHECK(!strcmp(card_ran, "snake.prg32"));
  open_ref(vol_ref(V_SD, 1)); CHECK(dlg.kind == D_ALERT); type("\n");
  info_open(vol_ref(V_SD, 1)); run(1); CHECK(!menu_on(M_DELETE)); win_close(A_INFO);
  CHECK(vol_ref(V_SD, 2).vol == V_SD && vol_ref(V_SD, 2).idx == 0); shot("11-sd");
  open_card("SUNSET.BMP"); CHECK(pic_ok == 1 && pic_w == 192 && pic_h == 120); shot("12-picture");
  open_card("BROKEN.BMP"); open_card("FAKE.BMP"); CHECK(vhex); shot("13-hex");
  open_card("BEEP.WAV"); CHECK(!vhex); shot("14-sound");
  open_card("SNAKE.PRG32"); CHECK(!vhex); shot("15-cartridge");
  open_card("DUMP.BIN"); CHECK(vhex); open_card("EMPTY.TXT");
  open_card("LONG.TXT"); for (int i = 0; i < 100; i++) click(v->x + v->w - 6, v->y + v->h - 26); CHECK(v->top > 20000);
  int32_t top = v->top; click(v->x + v->w - 6, v->y + v->h - 16); click(v->x + v->w - 6, v->y + TITLE_H + 19); CHECK(v->top == top);
  /* delete asks, then the viewer of the file closes */
  dlg.ref = vf; command(M_DELETE); CHECK(dlg.kind == D_ASK); type("\n"); run(2); CHECK(card_find("LONG.TXT") < 0 && !win[A_VIEW].open);
  card_on = 0; run(120); CHECK(!sd_ok); card_on = 1;
  while (zn) win_close(front());
  /* calculator */
  pick(0, 3); CHECK(front() == A_CALC);
  CHECK(calc("12.5*4=") == 50 * (int64_t)UNIT);
  CHECK(calc("1/3=") == 333333);
  CHECK(calc("2-5=") == -3 * (int64_t)UNIT);
  CHECK(calc("0.1+0.2=") == 300000);
  CHECK(calc("2+3*4=") == 20 * (int64_t)UNIT);
  CHECK(calc("999999999*2=") == INT64_MAX && calc("5/0=") == INT64_MAX);
  CHECK(calc("123456.789*1000=") == (int64_t)123456789 * UNIT);
  CHECK(calc("3.10") == 3100000); shot("16-calculator");
  /* accessories, the panel's startup switch, Tab from control to control */
  command(M_CLOCK); command(M_PUZZLE); shot("17-accessories");
  while (zn) win_close(front());
  def_slot = 2; command(M_PANEL); run(1); click(win[A_PANEL].x + 14, win[A_PANEL].y + TITLE_H + 91); CHECK(def_slot == 8); shot("18-panel");
  click(win[A_PANEL].x + 14, win[A_PANEL].y + TITLE_H + 91); CHECK(def_slot == 2);
  type("\t"); px = ev.x; py = ev.y; type("\t"); CHECK(px != ev.x || py != ev.y);
  command(M_ABOUT); shot("19-about");
  command(M_NOTE); note_new(); command(M_KEYS); run(1);
  click(win[A_KEYS].x + 1 + 3 + 7, win[A_KEYS].y + TITLE_H + 2 + 19); CHECK(note_n == 1 && note[0] == 'Q'); shot("20-keycaps");
  /* a document whose directory entry was lost comes back */
  run(60); CHECK(!cfg_dirty);
  prg32_save_write(5, 1, "orphan", 6); vol_init(); CHECK(cfg.disk[4].size == 6 && seqi(cfg.disk[4].name, "RESCUED5"));
  CHECK(cfg.disk[0].size && seqi(cfg.disk[0].name, "MYNOTE.TXT"));
  for (int i = 0; i < 4; i++) CHECK(!hnd[i].used);
  note_new();
  net();
  slots_used = 9; scan_carts();
  icons();
  while (zn) win_close(front());
  command(M_CLEAN); win_raise(A_CART);
  windows();
}
static void fuzz(int n) {
  fill_card();
  prg32os_init();
  for (int i = 0; i < n; i++) {
    int r = rand() % 100;
    if (r < 25) jump(rand() % W, rand() % H);
    if (r > 40 && r < 60) buttons ^= PRG32_BTN_A;
    if (r == 61) buttons ^= PRG32_BTN_B;
    if (r == 62) buttons ^= PRG32_BTN_START;
    if (r == 63) buttons ^= 1u << rand() % 4;
    if (r == 64) mouse_on ^= 1;
    if (r > 95) keyq[key_w++ & 255] = (uint16_t)(rand() % 128 | (rand() % 4 ? 0 : PRG32_KEY_MOD_CTRL));
    if (r == 65) mwheel = rand() % 3 - 1;
    if (r == 66) card_on = rand() % 8 != 0;
    if (r == 67) open_card(card[rand() % (cards ? cards : 1)].name);
    if (cards < 4) fill_card();
    if (r == 68) web_garbage = slot_garbage = rand() % 2;
    if (r == 69) store_rc = rand() % 2 ? 200 : -(rand() % 9) - 1;
    if (r == 70) web_busy = rand() % 3;
    if (r == 71) open_app(rand() % 2 ? A_WEB : A_STORE);
    if (r == 73 && zn) { if (rand() % 3) win_zoom(&win[front()]); else win_hide(front(), MINIMIZED); }
    if (r == 72 && !installing()) { char u[40]; snprintf(u, sizeof u, rand() % 2 ? "teletekst-data.nos.nl/webtekst?p=%d" : "example.org/%d", rand() % 900); web_typed(u); }
    if (i % 1000 == 0) slots_used = 9 + rand() % 24;
    if (i % 50000 == 0) t_ms += 1000;
    run(1);
  }
}
#ifndef HOST_NO_MAIN
int main(int c, char **v) {
  if (c > 3 && !strcmp(v[1], "fuzz")) { srand((unsigned)atoi(v[3])); fuzz(atoi(v[2])); printf("fuzz seed %s ok\n", v[3]); return 0; }
  if (c > 4 && !strcmp(v[1], "page")) {
    FILE *f = fopen(v[3], "rb");
    web_p = malloc(1 << 20); web_n = (int)fread(web_p, 1, 1 << 20, f); fclose(f);
    card_ran[63] = 1; out = v[4];
    prg32os_init(); win_close(A_CART); open_app(A_WEB); web_typed(v[2]); run(6);
    printf("%d lines, %d links\n", web_lines, links);
    for (int i = 0; i < 3; i++) { char n[8] = "page0"; n[4] = (char)('0' + i); shot(n); click(win[A_WEB].x + win[A_WEB].w - 6, win[A_WEB].y + win[A_WEB].h - 26); }
    return 0;
  }
  if (c > 2 && !strcmp(v[1], "icon")) {
    static uint8_t b[1 << 18];
    uint8_t px[288];
    FILE *f = fopen(v[2], "rb");
    int n = (int)fread(b, 1, sizeof b, f), ok; fclose(f);
    gfx_init(); ok = decode(b, n, px);
    for (int i = 0; ok && i < 576; i++) printf("%x", pget(px, i));
    return !ok;
  }
  out = c > 2 ? v[2] : 0;
  test();
  printf("%d checks, %d failed\n", checks, fails);
  return fails != 0;
}
#endif
