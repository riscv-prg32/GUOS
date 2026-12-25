/* Input, widgets and windows. Widgets are immediate: the same function runs
 * in the input pass (muted, the events live) and in the draw pass (events
 * hidden), so what is drawn is always what can be clicked. */
#define TITLE_H 13
#define BAR_H 12
#define KEY_ENTER PRG32_KEY_ENTER
#define KEY_BACK PRG32_KEY_BACKSPACE

/* Windows: one of each kind, so an index is an identity. */
enum { A_CART, A_DISK, A_SD, A_INFO, A_VIEW, A_NOTE, A_PAINT, A_CALC, A_CLOCK, A_PANEL, A_PUZZLE, A_KEYS, A_ABOUT, A_STORE, A_WEB, A_COUNT };
enum { CLOSED, SHOWN, MINIMIZED };             /* win_t.open */
typedef struct { int16_t x, y, w, h, back[4]; int32_t top; int16_t sel; uint8_t open, list, max; } win_t;   /* back: x..h from before max */
static win_t win[A_COUNT];
static uint8_t zord[A_COUNT];                 /* open windows, back to front */
static int zn;

static struct {
  int x, y;                                   /* pointer */
  int down, press, release, dbl, wheel;       /* this frame */
  int px, py;                                 /* where the button went down */
  uint16_t key;                               /* typed key, 0 once used */
} ev;
static uint8_t live;                          /* input pass */
static uint8_t dirty = 1;
static uint32_t now;

/* Places Tab can jump to: the controls drawn in the front layer. */
#define HOTS 72
static struct { int16_t x, y; } hot[HOTS];
static int hot_n, hot_on;
static void add_hot(int x, int y, int w, int h) {
  int sx = ox + x + w / 2, sy = oy + y + h / 2;
  if (!live && hot_on && hot_n < HOTS && sx >= cx0 && sx < cx1 && sy >= cy0 && sy < cy1) { hot[hot_n].x = (int16_t)sx; hot[hot_n++].y = (int16_t)sy; }
}

static void beep(int note, int ms) { if (cfg.sound) prg32_audio_note(0, 0, (uint8_t)note, 60, (uint32_t)ms); }

static int in_clip(int x, int y) { return x >= cx0 && x < cx1 && y >= cy0 && y < cy1; }
static int inside(int px, int py, int x, int y, int w, int h) { return px >= ox + x && py >= oy + y && px < ox + x + w && py < oy + y + h; }
static int over(int x, int y, int w, int h) { return inside(ev.x, ev.y, x, y, w, h) && in_clip(ev.x, ev.y); }
static int held(int x, int y, int w, int h) { return inside(ev.px, ev.py, x, y, w, h) && over(x, y, w, h); }
/* Pressed now; pressed and released on the same control. */
static int pressed(int x, int y, int w, int h) { add_hot(x, y, w, h); return live && ev.press && over(x, y, w, h); }
static int clicked(int x, int y, int w, int h) { add_hot(x, y, w, h); return live && ev.release && held(x, y, w, h); }

static int button(int x, int y, int w, const char *s, int is_default) {
  int hit = clicked(x, y, w, 14), dn = ev.down && held(x, y, w, 14);
  if (is_default) frame(x - 2, y - 2, w + 4, 18, C_BLACK);
  box(x, y, w, 14, dn ? C_NAVY : C_WHITE);
  if (!dn) { fill(x + 1, y + 12, w - 2, 1, C_LGREY); fill(x + w - 2, y + 1, 1, 12, C_LGREY); }
  bold_mid(x, y + 3, w, s, dn ? C_WHITE : C_BLACK);
  return hit;
}
static int checkbox(int x, int y, const char *s, int on) {
  int w = 14 + text_w(s), hit = clicked(x, y, w, 10);
  box(x, y, 9, 9, C_WHITE);
  if (on) { line(x + 2, y + 2, x + 6, y + 6, C_BLACK); line(x + 6, y + 2, x + 2, y + 6, C_BLACK); }
  text(x + 13, y + 1, s, C_BLACK);
  return hit;
}
/* A row of choices; returns the new one. */
static int choice(int x, int y, int w, int n, int value, const char *labels, int stride) {
  for (int i = 0; i < n; i++) {
    int bx = x + i * w;
    if (clicked(bx, y, w, 12)) value = i;
    box(bx, y, w + 1, 12, value == i ? C_NAVY : C_WHITE);
    text_mid(bx, y + 2, w, labels + i * stride, value == i ? C_WHITE : C_BLACK);
  }
  return value;
}
/* Vertical scroll bar, 10 wide: arrows step, the trough pages. Returns -2..2. */
static int scrollbar(int x, int y, int h, int pos, int range) {
  int r = 0;
  fill2(x, y, 10, h, range > 0 ? C_LGREY : C_WHITE, C_WHITE);
  frame(x, y, 10, h, C_BLACK);
  int track = h - 20, th = imax(8, track / 4), ty = y + 10;
  if (range > 0 && track > th) {
    ty += (int)((uint32_t)clampi(pos, 0, range) * 256u / (uint32_t)range * (uint32_t)(track - th) / 256u);
    box(x, ty, 10, th, C_WHITE);
    if (pressed(x, y + 10, 10, ty - y - 10)) r = -2;
    if (pressed(x, ty + th, 10, y + h - 10 - ty - th)) r = 2;
  }
  for (int i = 0; i < 2; i++) {
    int by = i ? y + h - 10 : y;
    if (pressed(x, by, 10, 10)) r = i ? 1 : -1;
    box(x, by, 10, 10, C_WHITE);
    for (int k = 0; k < 4; k++) fill(x + 4 - k, i ? by + 6 - k : by + 3 + k, 2 + 2 * k, 1, range > 0 ? C_BLACK : C_MGREY);
  }
  if (live && ev.wheel) { r = ev.wheel > 0 ? -1 : 1; ev.wheel = 0; }
  return r;
}

/* The on-screen keyboard, for consoles without one: 11 x 4 keys of 14x13. */
static uint8_t key_low;
static uint16_t keypad(int x, int y) {
  static const char keys[4][12] = {"1234567890-", "QWERTYUIOP.", "ASDFGHJKL_,", "ZXCVBNM!?'/"};
  uint16_t out = 0;
  for (int r = 0; r < 4; r++)
    for (int c = 0; c < 11; c++) {
      int kx = x + c * 14, ky = y + r * 13, dn = ev.down && held(kx, ky, 14, 13);
      char s[2] = {keys[r][c], 0};
      if (key_low && s[0] >= 'A' && s[0] <= 'Z') s[0] = (char)(s[0] + 32);
      if (clicked(kx, ky, 14, 13)) out = (uint8_t)s[0];
      box(kx, ky, 15, 14, dn ? C_NAVY : C_WHITE);
      text_mid(kx + 1, ky + 3, 14, s, dn ? C_WHITE : C_BLACK);
    }
  if (button(x, y + 54, 34, "Shift", 0)) key_low ^= 1;
  if (button(x + 36, y + 54, 46, "Space", 0)) out = ' ';
  if (button(x + 84, y + 54, 34, "Del", 0)) out = KEY_BACK;
  if (button(x + 120, y + 54, 35, "Enter", 0)) out = KEY_ENTER;
  return out;
}

/* ---- Window list ---- */
static int front(void) { return zn ? zord[zn - 1] : -1; }
static void win_raise(int a) {
  int i = 0;
  while (i < zn && zord[i] != a) i++;
  if (i == zn) zn++;
  for (; i < zn - 1; i++) zord[i] = zord[i + 1];
  zord[zn - 1] = (uint8_t)a;
  win[a].open = SHOWN;
  dirty = 1;
}
static void win_hide(int a, int how) {        /* CLOSED or MINIMIZED */
  int j = 0;
  for (int i = 0; i < zn; i++) if (zord[i] != a) zord[j++] = zord[i];
  zn = j;
  win[a].open = (uint8_t)how;
  dirty = 1;
}
static void win_close(int a) { win_hide(a, CLOSED); }
/* Fill the screen under the menu bar, or go back to a window. */
static void win_zoom(win_t *w) {
  if (w->max) memcpy(w, w->back, sizeof w->back);
  else { memcpy(w->back, w, sizeof w->back); w->x = 0; w->y = BAR_H; w->w = W; w->h = H - BAR_H; }
  w->max ^= 1;
}
static void win_place(win_t *w) {
  w->x = (int16_t)clampi(w->x, 20 - w->w, W - 20);
  w->y = (int16_t)clampi(w->y, BAR_H, H - TITLE_H);
}
/* Sizes, positions and resizing limits. */
static const int16_t GEOM[A_COUNT][4] = {
  {60, 18, 206, 150}, {60, 30, 206, 130}, {60, 42, 206, 130}, {60, 40, 200, 118}, {30, 16, 236, 170},
  {36, 22, 230, 140}, {44, 14, 232, 160}, {190, 40, 94, 116}, {206, 30, 86, 112}, {40, 30, 240, 134},
  {110, 40, 98, 124}, {80, 104, 163, 87}, {54, 26, 212, 160}, {30, 15, 250, 180}, {13, 18, 294, 176}};
static int resizable(int a) { return a <= A_SD || a == A_VIEW || a == A_NOTE; }
static void win_reset(int a) {
  win[a].max = 0;
  win[a].x = GEOM[a][0]; win[a].y = GEOM[a][1]; win[a].w = GEOM[a][2]; win[a].h = GEOM[a][3];
}
