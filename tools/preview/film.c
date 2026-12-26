/* The preview video's film: the real PRG32-OS source on the host harness of
 * tests/host/host.c, driven by a script, 1800 frames at 30 a second.
 *   film SITE.html GAMES1.json GAMES2.json ICONS > frames
 * ICONS is a directory with an icon for each id of the Store and for each name
 * of a stored cartridge.
 * Each frame is one byte (caption), one byte (note played, 0 none), one byte
 * (its length in 10 ms) and 320x200 RGB565 pixels, low byte first.
 * make_preview.py turns them into preview.mp4. */
#define HOST_NO_MAIN
#include "../../tests/host/host.c"

#define FRAMES 1800
static int frames, caption, note_now, note_len;
static uint8_t *files[3];
static const char *icon_dir;
static const char SITE_URL[] = "riscv-prg32.github.io/website/";

static void on_note(int n, int ms) { note_now = n; note_len = ms / 10; }
static uint8_t *load(const char *p) {
  FILE *f = fopen(p, "rb");
  if (!f) { perror(p); exit(1); }
  uint8_t *b = calloc(1, 1 << 20);
  if (!fread(b, 1, (1 << 20) - 1, f)) exit(1);
  fclose(f);
  return b;
}
static const uint8_t *real_icon(const char *name, int *n) {
  static uint8_t b[1 << 18];
  char p[512];
  snprintf(p, sizeof p, "%s/%s", icon_dir, name);
  FILE *f = fopen(p, "rb");
  if (!f) return 0;
  *n = (int)fread(b, 1, sizeof b, f);
  fclose(f);
  return b;
}
static int real_page(const char *u) {
  const char *id = strstr(u, "/api/games/"), *end = strstr(u, "/icon");
  if (id && end) {
    char s[256];
    int n = 0;
    snprintf(s, sizeof s, "%.*s", (int)(end - id - 11), id + 11);
    const uint8_t *b = real_icon(s, &n);
    web_wait = 5; web_bytes(b ? b : (const uint8_t *)"", n);
    return 1;
  }
  web_wait = 20;                                /* two thirds of a second, as on the console; less for icons */
  web_answer((const char *)files[strstr(u, "/api/games") ? (strstr(u, "page=2") ? 2 : 1) : 0]);
  return 1;
}
static void step(void) {
  if (frames >= FRAMES) return;
  t_ms += frames % 3 == 2 ? 34 : 33;
  prg32os_update();
  prg32os_draw();
  uint8_t head[3] = {(uint8_t)caption, (uint8_t)note_now, (uint8_t)note_len};
  fwrite(head, 1, 3, stdout);
  fwrite(screen, 1, sizeof screen, stdout);
  note_now = 0;
  frames++;
}
static void hold(int n) { while (n-- > 0) step(); }
static void until(int second) { while (frames < second * 30) step(); }
/* Glide the pointer there, slow at both ends. */
static void go(int x, int y, int n) {
  int x0 = fx >> 8, y0 = fy >> 8;
  for (int i = 1; i <= n; i++) {
    int e = i * i * (3 * n - 2 * i) * 64 / n / n / n * 4;
    jump(x0 + (x - x0) * e / 256, y0 + (y - y0) * e / 256);
    step();
  }
  jump(x, y);
}
static void tap(void) { buttons = PRG32_BTN_A; hold(3); buttons = 0; hold(3); }
static void tap_at(int x, int y, int n) { go(x, y, n); tap(); }
static void twice(int x, int y, int n) { tap_at(x, y, n); tap(); }
static void pull(int x, int y, int n) { buttons = PRG32_BTN_A; hold(2); go(x, y, n); hold(1); buttons = 0; hold(3); }
static void in(int a, int x, int y, int n) { tap_at(win[a].x + 1 + x, win[a].y + TITLE_H + y, n); }
static void keys(const char *s, int pace) { for (; *s; s++) { keyq[key_w++ & 255] = (uint8_t)*s; hold(pace); } }
static void choose(int m, int i) { tap_at(menu_x(m) + 12, 5, 14); hold(5); tap_at(menu_x(m) + 40, BAR_H + 7 + i * 12, 8 + i * 2); }

static void brush(int x0, int y0, int x1, int y1, int n) {
  int x = win[A_PAINT].x + 1 + CX, y = win[A_PAINT].y + TITLE_H + CY;
  go(x + x0, y + y0, 7); pull(x + x1, y + y1, n);
}
static void use(int t) { in(A_PAINT, 10 + t % 2 * 16, 10 + t / 2 * 16, 7); }
static void dip(int c) { in(A_PAINT, 10 + c * 14, 134, 7); }
static void pour(int x, int y) { tap_at(win[A_PAINT].x + 1 + CX + x, win[A_PAINT].y + TITLE_H + CY + y, 7); }

int main(int c, char **v) {
  if (c < 5) return 2;
  for (int i = 0; i < 3; i++) files[i] = load(v[i + 1]);
  icon_dir = v[4];
  srand(7);
  page_hook = real_page; slot_hook = real_icon; note_hook = on_note; new_game = "Breakout";
  fill_card();
  prg32_sd_delete("BROKEN.BMP"); prg32_sd_delete("FAKE.BMP"); prg32_sd_delete("DUMP.BIN"); prg32_sd_delete("EMPTY.TXT"); prg32_sd_delete("LONG.TXT"); prg32_sd_delete("SNAKE.PRG32");
  CARTS[1] = "tetris.prg32";
  prg32os_init();
  jump(160, 150);
  hold(50);                                     /* 0: the desktop */
  until(3); caption = 1;                        /* 3: cartridges */
  tap_at(win[A_CART].x + 40, win[A_CART].y + 40, 16); hold(8);
  choose(1, 1); hold(35);
  tap_at(win[A_INFO].x + 12, win[A_INFO].y + 6, 14); hold(4);
  choose(2, 1); hold(24); choose(2, 0);
  until(11); caption = 2;                       /* 11: windows */
  twice(DESK[1].x + 26, DESK[1].y + 14, 14); hold(4);
  go(win[A_DISK].x + 110, win[A_DISK].y + 6, 10); pull(130, 74, 20);
  go(win[A_DISK].x + win[A_DISK].w - 5, win[A_DISK].y + win[A_DISK].h - 5, 10); pull(win[A_DISK].x + 165, win[A_DISK].y + 105, 14);
  win_t *d = &win[A_DISK];
  tap_at(d->x + d->w - 13, d->y + 6, 8); hold(18); tap_at(d->x + d->w - 13, d->y + 6, 8); hold(6);
  tap_at(d->x + d->w - 25, d->y + 6, 6); hold(10); tap_at(30, H - 8, 10); hold(8); command(M_CLOSEALL);
  until(17); caption = 3;                       /* 17: teletext */
  twice(DESK[4].x + 28, DESK[4].y + 14, 12); hold(28);
  in(A_WEB, 100, 8, 12); hold(5); keys(SITE_URL, 2); hold(5); keys("\n", 40);
  go(win[A_WEB].x + win[A_WEB].w - 6, win[A_WEB].y + win[A_WEB].h - 7, 10);
  for (int i = 0; i < 5; i++) { tap(); hold(28); }
  until(28); tap_at(win[A_WEB].x + 12, win[A_WEB].y + 6, 12);
  caption = 4;                                  /* 28: the Store */
  twice(DESK[3].x + 26, DESK[3].y + 14, 12); hold(26);
  in(A_STORE, 178, 8, 10); hold(30); in(A_STORE, 157, 8, 6); hold(26);
  in(A_STORE, 180, 80, 12); hold(20);
  in(A_STORE, win[A_STORE].w - 40, 155, 12); hold(34);
  until(37); tap_at(win[A_STORE].x + 12, win[A_STORE].y + 6, 10);
  caption = 5;                                  /* 37: the card */
  twice(DESK[2].x + 26, DESK[2].y + 14, 12); hold(16);
  { int i = 0, k; while (!seqi(card[i].name, "SUNSET.BMP")) i++;
    k = i + sdc_n; twice(win[A_SD].x + 1 + k % 3 * CELL + 32, win[A_SD].y + TITLE_H + 13 + k / 3 * 47 + 12, 12); }
  until(41); choose(3, 4); caption = 6;         /* 41: programs */
  twice(DESK[6].x + 28, DESK[6].y + 14, 8);
  use(T_FILL); dip(C_SKY); pour(20, 20);
  use(T_BOX); dip(C_BLACK); brush(60, 56, 130, 104, 8);
  use(T_LINE); brush(52, 56, 95, 24, 6); brush(95, 24, 138, 56, 6); brush(52, 56, 138, 56, 6);
  use(T_FILL); dip(C_YELLOW); pour(90, 80); dip(C_RED); pour(95, 45);
  go(win[A_PAINT].x + 200, win[A_PAINT].y + 120, 10); hold(28);
  paint_doc.dirty = 0; command(M_CLOSEALL);
  command(M_CLOCK); command(M_PUZZLE); command(M_CALC); hold(5);
  win[A_NOTE].x = 8; win[A_NOTE].y = 24; win[A_NOTE].w = 180; win[A_NOTE].h = 90; command(M_NOTE);
  keys("Hello from PRG32-OS!", 1); hold(8);
  until(57); note_doc.dirty = 0; caption = 7;   /* 57: about */
  command(M_CLOSEALL); command(M_ABOUT); go(290, 180, 20);
  if (frames >= FRAMES) { fprintf(stderr, "the script is too long\n"); return 1; }
  until(60);
  return 0;
}
