/*
 * PRG32-OS -- a GEOS-like graphical desktop for the PRG32 console on the
 * ESP32-P4. It is one portable cartridge (ABI 1.21) that runs over the
 * resident PRG32 firmware.
 *
 * One translation unit, because that is what the cartridge builder takes:
 *   base.h  freestanding helpers       gfx.h     4-bit framebuffer and drawing
 *   vol.h   cartridge slots, documents, SD files
 *   ui.h    events, widgets, windows   dialog.h  modal dialogs
 *   apps_files.h, apps_docs.h, apps_desk.h, apps_net.h       the programs
 *   png.h   cartridge icons
 *   prg32os.c  pointer, menus, desktop, and the three cartridge entries
 * docs/architecture.md explains the design.
 */
#include "prg32.h"
#include "base.h"
#include "assets.h"
#include "gfx.h"
#include "vol.h"
#include "ui.h"
#include "dialog.h"
#include "apps_files.h"
#include "apps_docs.h"
#include "apps_desk.h"
#include "apps_net.h"

/* ---- Pointer and keys ---- */
#define DIRS (PRG32_BTN_LEFT | PRG32_BTN_RIGHT | PRG32_BTN_UP | PRG32_BTN_DOWN)
static int fx = 160 * 256, fy = 90 * 256;     /* pointer, 1/256 pixel */
static uint32_t prev_in, typed_mask, typed_until, mouse_ms, last_ms, click_ms, caret_ms;
static int ramp, was_down, was_b, was_start, click_x, click_y;
static int synth;                             /* a click made by a key or button B: 1 press, 2 release */
static uint8_t synth_dbl;

static void jump(int x, int y) { fx = x * 256 + 128; fy = y * 256 + 128; }
/* Tab: the control after the one under the pointer, in drawing order. */
static void next_hot(void) {
  int best = -1, bd = 1 << 30;
  for (int i = 0; i < hot_n; i++) {
    int d = absi(hot[i].x - ev.x) + absi(hot[i].y - ev.y);
    if (d < bd) { bd = d; best = i; }
  }
  if (best < 0) return;
  if (bd <= 1) best = (best + 1) % hot_n;
  jump(hot[best].x, hot[best].y);
}

static void poll(void) {
  uint32_t in = prg32_input_read();
  prg32_mouse_t m;
  has_mouse = (uint8_t)(prg32_read_mouse(&m) != 0);
  ev.key = prg32_read_key();
  int dt = clampi((int)(now - last_ms), 1, 100);
  last_ms = now;

  /* A keyboard's letters also press buttons (H is A, W is UP). What arrives
   * with a typed character belongs to it until the key is let go. */
  if (ev.key) typed_until = now + 90;
  if ((int32_t)(typed_until - now) > 0) typed_mask |= in & ~prev_in;
  typed_mask &= in;
  prev_in = in;
  if (!ev.key && inject) { ev.key = inject; inject = 0; }

  /* The firmware also turns mouse movement into directions: ignore those. */
  if (m.dx || m.dy) mouse_ms = now;
  static const int16_t gain[3] = {110, 200, 340};
  int g = gain[cfg.speed % 3], fast = absi(m.dx) + absi(m.dy) > 12 ? 3 : 2;
  fx += m.dx * g * fast / 2;
  fy += m.dy * g * fast / 2;
  int stick = !(typed_mask & DIRS) && (!has_mouse || now - mouse_ms > 200);
  int caret = has_mouse && front() == A_NOTE && !dlg.kind;
  int ax = prg32_input_axis_x(), ay = prg32_input_axis_y();
  caret_dir = 0;
  if (stick && caret) {
    uint32_t d = in & DIRS;
    if (!d) caret_ms = 0;
    else if (!caret_ms) { caret_dir = d; caret_ms = now + 350; }
    else if ((int32_t)(now - caret_ms) >= 0) { caret_dir = d; caret_ms = now + 50; }
  } else if (stick && (absi(ax) > 12 || absi(ay) > 12)) {
    ramp = imin(ramp + dt, 700);
    int v = (60 + ramp) * g / 200;            /* starts at a pixel a frame, for precision */
    fx += ax * v / 127 * dt / 13;
    fy += ay * v / 127 * dt / 13;
  } else ramp = 0;
  fx = clampi(fx, 0, W * 256 - 1);
  fy = clampi(fy, 0, H * 256 - 1);

  in &= ~typed_mask;
  /* A and B together belong to the console's restart keys, A+B+Down. */
  if ((in & (PRG32_BTN_A | PRG32_BTN_B)) == (PRG32_BTN_A | PRG32_BTN_B)) in &= ~(uint32_t)(PRG32_BTN_A | PRG32_BTN_B);
  int start = (in & PRG32_BTN_START) != 0;
  int b = (in & PRG32_BTN_B) || (m.buttons & PRG32_MOUSE_RIGHT);
  int down = (in & PRG32_BTN_A) || (m.buttons & PRG32_MOUSE_LEFT);
  ev.x = fx >> 8;
  ev.y = fy >> 8;
  if ((ev.key & PRG32_KEY_CHAR_MASK) == PRG32_KEY_TAB) { next_hot(); ev.key = 0; ev.x = fx >> 8; ev.y = fy >> 8; }
  ev.wheel = m.wheel;
  ev.dbl = 0;
  if (b && !was_b) {
    if (dlg.kind) ev.key = PRG32_KEY_ESCAPE; else { synth = 1; synth_dbl = 1; }
  }
  if (start && !was_start) { jump(16, 5); synth = 1; synth_dbl = 0; }
  was_b = b;
  was_start = start;
  if (synth == 1) { down = 1; synth = 2; ev.x = fx >> 8; ev.y = fy >> 8; }
  else if (synth == 2) { down = 0; synth = 0; }
  ev.press = down && !was_down;
  ev.release = !down && was_down;
  ev.down = down;
  was_down = down;
  if (ev.press) {
    static const uint16_t ms[3] = {800, 500, 300};
    ev.px = ev.x; ev.py = ev.y;
    ev.dbl = synth_dbl || (now - click_ms < ms[cfg.dclick % 3] && absi(ev.x - click_x) < 5 && absi(ev.y - click_y) < 5);
    click_ms = ev.dbl ? now - 5000 : now;     /* a third click starts a new pair */
    click_x = ev.x; click_y = ev.y;
    synth_dbl = 0;
  }
  if (ev.press || ev.release || ev.down || ev.key || ev.wheel || caret_dir) dirty = 1;
}

/* ---- Menus ---- */
enum { M_ABOUT, M_NOTE, M_PAINT, M_CALC, M_CLOCK, M_PUZZLE, M_KEYS, M_PANEL,
       M_OPEN = 8, M_INFO, M_NEW, M_SAVE, M_SAVEAS, M_DELETE, M_CLOSE,
       M_ICONS = 16, M_LIST, M_REFRESH,
       M_CARTS = 24, M_DISK, M_SD, M_CLEAN, M_CLOSEALL, M_STORE, M_WEB, M_NEXT };
static const char MENU[4][9] = {"PRG32-OS", "File", "View", "Special"};
static const char ITEM[4][8][16] = {
  {"About PRG32-OS", "Notepad", "Paint", "Calculator", "Clock", "Puzzle", "Key Caps", "Control Panel"},
  {"Open", "Get Info", "New", "Save", "Save As...", "Delete...", "Close", ""},
  {"by Icon", "by Name", "Refresh", "", "", "", "", ""},
  {"Cartridges", "Disk", "SD Card", "Clean Up", "Close All", "Cartridge Store", "Teletext", "Next Window"}};
/* The Ctrl key of each command, shown in the menus. */
static const char KEYS[33] = "        OINS  W                T";
static int menu = -1;
static int menu_x(int m) { int x = 6; for (int i = 0; i < m; i++) x += text_w(MENU[i]) + 14; return x; }

/* The desktop: volumes on the right, programs on the left. */
static const struct { int16_t x, y; uint8_t icon, app; char name[14]; } DESK[8] = {
  {268, 16, I_CHIP, A_CART, "Carts"}, {268, 58, I_DISK, A_DISK, "Disk"}, {268, 100, I_SDCARD, A_SD, "SD Card"}, {268, 142, I_STORE, A_STORE, "Store"},
  {0, 16, I_TELETEXT, A_WEB, "Teletext"}, {0, 58, I_NOTE, A_NOTE, "Notepad"}, {0, 100, I_PAINT, A_PAINT, "Paint"}, {0, 142, I_PANEL, A_PANEL, "Control"}};
static int desk_sel = -1;

static int files_front(void) { int a = front(); return a >= A_CART && a <= A_SD ? a : -1; }
static fref selection(void) {
  fref none = {V_CART, -1};
  int a = files_front();
  if (a >= 0) return win[a].sel >= 0 && win[a].sel < vol_count(a) ? vol_ref(a, win[a].sel) : none;
  if (front() == A_INFO) return info_ref;
  if (front() == A_VIEW) return vf;
  return none;
}
static int menu_on(int id) {
  int a = front();
  fref f = selection();
  switch (id) {
    case M_OPEN: return f.idx >= 0 || (a < 0 && desk_sel >= 0);
    case M_INFO: return f.idx >= 0;
    case M_DELETE: return f.idx >= 0 && (f.vol == V_DISK || f.vol == V_SD);
    case M_NEW: case M_SAVE: case M_SAVEAS: return a == A_NOTE || a == A_PAINT;
    case M_CLOSE: return a >= 0;
    case M_NEXT: return zn > 1;
    case M_ICONS: case M_LIST: return files_front() >= 0;
  }
  return 1;
}
static void open_app(int a) {
  if (a == A_PANEL) { panel_open(); return; }
  if (a == A_CART && !win[a].open) scan_carts();
  if (a == A_STORE) { shop_open(); return; }
  if (a == A_PAINT) { paint_open(); return; }
  if (a == A_SD && !win[a].open) scan_sd(1);
  win_raise(a);
}

static int launch_slot, launch_idx;
/* Run a cartridge, unless that would lose something. */
static void launch_as(int what) {
  if (installing()) return;
  if (note_doc.dirty || paint_doc.dirty) ask(what, "You have unsaved work. Run the", "cartridge and lose it?");
  else act(what);
}
static void launch_card(int idx) { launch_idx = idx; launch_as(ACT_CARD); }
static void launch(int slot) {
  if (slot == own_slot) { alert("PRG32-OS is already running.", ""); return; }
  launch_slot = slot;
  launch_as(ACT_LAUNCH);
}
static void finish_save(int rc, doc_t *d) {
  if (rc != 0) { alert(err_text(dlg.vol, rc), "The document was not saved."); return; }
  set(d->name, NAME_MAX, dlg.field);
  d->vol = dlg.vol;
  d->dirty = 0;
  beep(79, 60);
}
static void save_doc(int what) {
  int paint = what == ACT_SAVE_PAINT;
  doc_t *d = paint ? &paint_doc : &note_doc;
  if (!ends(dlg.field, ".BMP") && paint) put(dlg.field, NAME_MAX, ".BMP");
  if (!paint && kind_of(dlg.field) != K_TEXT) put(dlg.field, NAME_MAX, ".TXT");
  int same = d->name[0] && d->vol == dlg.vol && seqi(d->name, dlg.field);
  if (!dlg.over && !same && file_find(dlg.vol, dlg.field) >= 0) {
    ask(what, "There is a document of that name.", "Replace it?");
    dlg.over = 1;
    return;
  }
  dlg.over = 0;
  if (!paint && !note_n) { alert("There is nothing to save.", ""); return; }
  int rc = paint ? file_save(dlg.vol, dlg.field, CACHE, paint_bmp()) : file_save(dlg.vol, dlg.field, (const uint8_t *)note, note_n);
  finish_save(rc, d);
}
static void save_cmd(int what, int as) {
  doc_t *d = what == ACT_SAVE_PAINT ? &paint_doc : &note_doc;
  if (d->name[0] && !as) { dlg.vol = d->vol; dlg.over = 0; set(dlg.field, NAME_MAX, d->name); save_doc(what); }
  else ask_name(what, d->vol == V_SD && sd_ok ? V_SD : V_DISK, d->name);
}
static void act(int a) {
  int rc;
  switch (a) {
    case ACT_LAUNCH:
      cfg_retry = now;
      cfg_flush(now);
      if (prg32_cart_select_slot((uint8_t)launch_slot) != 0) alert("The console cannot start it.", "");
      break;                                  /* the firmware switches when this frame's update returns */
    case ACT_CARD: {
      char name[PRG32_CART_CARD_NAME_MAX];
      cfg_retry = now;
      cfg_flush(now);
      rc = prg32_cart_card_list((uint32_t)launch_idx, name, sizeof name);
      if (rc >= 0) rc = prg32_cart_card_run(name);
      if (rc == PRG32_SD_ERR_INVALID) alert("This console cannot run that", "cartridge.");
      else if (rc < 0) { alert("The cartridge could not be read.", "Is the card still there?"); scan_sd(0); }
      break;
    }
    case ACT_SHOW: doc_new(&paint_doc); win_close(A_PAINT); pic_ok = 0; break;
    case ACT_GO: web_typed(dlg.field); break;
    case ACT_SAVE_NOTE: case ACT_SAVE_PAINT: save_doc(a); break;
    case ACT_NEW_NOTE: note_new(); break;
    case ACT_NEW_PAINT: paint_new(); break;
    case ACT_EDIT: if (vkind == K_TEXT) note_load(); else paint_load(); break;
    case ACT_DELETE:
      rc = file_delete(dlg.ref);
      if (rc != 0) alert(err_text(dlg.ref.vol, rc), "It was not deleted.");
      win[dlg.ref.vol].sel = -1;
      if (win[A_INFO].open) win_close(A_INFO);
      break;
  }
}

static void command(int id) {
  int a = front(), f = files_front();
  if (!menu_on(id)) return;
  switch (id) {
    case M_ABOUT: win_raise(A_ABOUT); break;
    case M_NOTE: win_raise(A_NOTE); break;
    case M_PAINT: paint_open(); break;
    case M_CALC: win_raise(A_CALC); break;
    case M_CLOCK: win_raise(A_CLOCK); break;
    case M_PUZZLE: win_raise(A_PUZZLE); break;
    case M_KEYS: win_raise(A_KEYS); break;
    case M_PANEL: panel_open(); break;
    case M_OPEN: if (a < 0) open_app(DESK[desk_sel].app); else open_ref(selection()); break;
    case M_INFO: info_open(selection()); break;
    case M_NEW:
      if (a == A_NOTE) { if (note_doc.dirty) ask(ACT_NEW_NOTE, "The text is not saved.", "Start a new one?"); else note_new(); }
      else { if (paint_doc.dirty) ask(ACT_NEW_PAINT, "The picture is not saved.", "Start a new one?"); else paint_new(); }
      break;
    case M_SAVE: case M_SAVEAS: save_cmd(a == A_NOTE ? ACT_SAVE_NOTE : ACT_SAVE_PAINT, id == M_SAVEAS); break;
    case M_DELETE:
      dlg.ref = selection();
      ask(ACT_DELETE, "Delete this document for good?", file_name(dlg.ref));
      break;
    case M_CLOSE: win_close(a); break;
    case M_ICONS: case M_LIST: win[f].list = id == M_LIST; win[f].top = 0; break;
    case M_REFRESH: scan_carts(); scan_sd(1); memset(pics, 0, sizeof pics); pic_wait = now; break;
    case M_CARTS: open_app(A_CART); break;
    case M_DISK: open_app(A_DISK); break;
    case M_SD: open_app(A_SD); break;
    case M_STORE: open_app(A_STORE); break;
    case M_WEB: open_app(A_WEB); break;
    case M_NEXT: win_raise(zord[0]); break;   /* the one furthest back: repeated, all of them in turn */
    case M_CLEAN: for (int i = 0; i < A_COUNT; i++) win_reset(i); break;
    case M_CLOSEALL: for (int i = 0; i < A_COUNT; i++) win_close(i); break;
  }
  dirty = 1;
}

static void menu_bar(void) {
  clip_all();
  fill(0, 0, W, BAR_H - 1, C_WHITE);
  fill(0, BAR_H - 1, W, 1, C_BLACK);
  for (int m = 0; m < 4; m++) {
    int x = menu_x(m), w = text_w(MENU[m]);
    if (menu < 0 && live && ev.press && over(x - 6, 0, w + 13, BAR_H)) { menu = m; ev.press = 0; }
    add_hot(x - 6, 0, w + 13, BAR_H);
    if (menu == m) fill(x - 6, 0, w + 13, BAR_H - 1, C_NAVY);
    text(x, 2, MENU[m], menu == m ? C_WHITE : C_BLACK);
    if (!m) text(x + 1, 2, MENU[m], menu == m ? C_WHITE : C_BLACK);
  }
  char s[8];
  clock_text(s, sizeof s, 0);
  int x = W - 20 - text_w(s);
  text(x + 14, 2, s, C_BLACK);
  /* Signs: a card is in; the network is up (orange: at work). */
  if (sd_ok) { fill(x, 2, 7, 8, C_NAVY); fill(x + 1, 3, 4, 2, C_YELLOW); fill(x + 6, 2, 1, 2, C_WHITE); }
  if (prg32_wifi_current_ip()[0])
    for (int i = 0; i < 3; i++) fill(x - 14 + i * 3, 7 - i * 2, 2, 3 + i * 2, net_job ? C_ORANGE : C_NAVY);
}
static void menu_drop(void) {
  int x = menu_x(menu) - 6, n = 0, hit = -1;
  while (n < 8 && ITEM[menu][n][0]) n++;
  clip_all();
  fill(x + 2, BAR_H + 1, 100, n * 12 + 4, C_BLACK);
  box(x, BAR_H - 1, 100, n * 12 + 4, C_WHITE);
  for (int i = 0; i < n; i++) {
    int y = BAR_H + 1 + i * 12, on = menu_on(menu * 8 + i), here = on && over(x + 1, y, 98, 12);
    if (on) add_hot(x + 1, y, 98, 12);
    if (here) { hit = menu * 8 + i; fill(x + 1, y, 98, 12, C_NAVY); }
    text(x + 8, y + 2, ITEM[menu][i], here ? C_WHITE : on ? C_BLACK : C_MGREY);
    char s[3] = {'^', KEYS[menu * 8 + i], 0};
    if (s[1] != ' ') text(x + 82, y + 2, s, here ? C_YELLOW : C_MGREY);
  }
  if (!live) return;
  int k = ev.key & PRG32_KEY_CHAR_MASK;
  if (k == PRG32_KEY_ESCAPE) { menu = -1; ev.key = 0; return; }
  if (ev.release && hit >= 0) { menu = -1; command(hit); return; }
  if (ev.press)                               /* another title, or away from the menu */
    for (int m = 0, old = menu; m < 4; m++) {
      menu = -1;
      if (over(menu_x(m) - 6, 0, text_w(MENU[m]) + 13, BAR_H)) { if (m != old) menu = m; return; }
      if (hit >= 0 || over(x, BAR_H, 100, n * 12 + 4)) menu = old;
    }
}

/* ---- Windows ---- */
static void window_title(int a, char *t, int cap) {
  static const char names[A_COUNT][16] = {"Cartridges", "Disk", "SD Card", "Info", "", "", "", "Calc",
                                          "Clock", "Control Panel", "Puzzle", "Key Caps", "About", "Cartridge Store", "Teletext"};
  if (a == A_VIEW) set(t, cap, vname);
  else if (a == A_NOTE) doc_title(t, cap, "Notepad", &note_doc);
  else if (a == A_PAINT) doc_title(t, cap, "Paint", &paint_doc);
  else set(t, cap, names[a]);
}
static void content(int a) {
  win_t *w = &win[a];
  int cw = w->w - 2, ch = w->h - TITLE_H - 1;
  clip_all();
  clip_to(0, BAR_H, W, H - BAR_H);
  ox = w->x + 1; oy = w->y + TITLE_H;
  clip_to(0, 0, cw, ch);
  if (w->max && !resizable(a)) {               /* a program of one size: in the middle */
    int nw = GEOM[a][2] - 2, nh = GEOM[a][3] - TITLE_H - 1;
    fill(0, 0, cw, ch, C_LGREY);
    ox += (cw - nw) / 2; oy += (ch - nh) / 2;
    cw = nw; ch = nh;
    clip_to(0, 0, cw, ch);
  }
  switch (a) {
    case A_CART: case A_DISK: case A_SD: app_files(a, cw, ch); break;
    case A_INFO: app_info(cw, ch); break;
    case A_VIEW: app_view(w, cw, ch); break;
    case A_NOTE: app_note(w, cw, ch); break;
    case A_PAINT: app_paint(cw, ch); break;
    case A_CALC: app_calc(cw, ch); break;
    case A_CLOCK: app_clock(cw, ch); break;
    case A_PANEL: app_panel(cw, ch); break;
    case A_PUZZLE: app_puzzle(cw, ch); break;
    case A_KEYS: app_keys(cw, ch); break;
    case A_ABOUT: app_about(cw, ch); break;
    case A_STORE: app_store(cw, ch); break;
    case A_WEB: app_web(w, cw, ch); break;
  }
}
static void draw_window(int a, int active) {
  win_t *w = &win[a];
  char t[48];
  clip_all();
  clip_to(0, BAR_H, W, H - BAR_H);
  ox = w->x; oy = w->y;
  fill(3, 3, w->w, w->h, C_BLACK);
  box(0, 0, w->w, w->h, C_WHITE);
  if (active) {
    fill(1, 1, w->w - 2, 2, C_BLUE);
    fill(1, 3, w->w - 2, 9, C_NAVY);
    int x = w->w - 17;                         /* close; minimize; maximize, or back to a window */
    for (int i = 0; i < 3; i++) { int bx = i == 2 ? 8 : x - i * 12; box(bx, 2, 9, 9, C_WHITE); add_hot(bx, 2, 9, 9); }
    fill(x - 10, 7, 5, 2, C_BLACK);
    if (w->max) { frame(x + 3, 4, 4, 4, C_BLACK); box(x + 2, 5, 4, 4, C_WHITE); }
    else { frame(x + 2, 4, 5, 5, C_BLACK); fill(x + 2, 5, 5, 1, C_BLACK); }
  } else fill(1, 1, w->w - 2, 11, C_LGREY);
  fill(0, TITLE_H - 1, w->w, 1, C_BLACK);
  window_title(a, t, sizeof t);
  int tw = imin(text_w(t), w->w - 52), tx = 19 + (w->w - 51 - tw) / 2;
  text_fit(tx, 3, tw, t, active ? C_WHITE : C_DGREY, 0);
  if (active) text_fit(tx + 1, 3, tw, t, C_WHITE, 0);
  content(a);
  if (resizable(a) && active && !w->max) {
    clip_all();
    ox = w->x; oy = w->y;
    box(w->w - 11, w->h - 11, 11, 11, C_WHITE);
    for (int i = 2; i < 9; i += 3) line(w->w - 2 - i, w->h - 2, w->w - 2, w->h - 2 - i, C_NAVY);
  }
}

static int window_at(int x, int y) {
  if (y < BAR_H) return -1;
  for (int i = zn - 1; i >= 0; i--) {
    win_t *w = &win[zord[i]];
    if (x >= w->x && y >= w->y && x < w->x + w->w && y < w->y + w->h) return zord[i];
  }
  return -1;
}
static void desktop(void) {
  static const uint8_t pat[4][2] = {{C_BLUE, C_SKY}, {C_LGREY, C_MGREY}, {C_DGREEN, C_GREEN}, {C_NAVY, C_BLACK}};
  clip_all();
  clip_to(0, BAR_H, W, H - BAR_H);
  fill2(0, BAR_H, W, H - BAR_H, pat[cfg.pattern & 3][0], pat[cfg.pattern & 3][1]);
  if (live && ev.press) desk_sel = -1;
  for (int i = 0; i < 8; i++) {
    int x = DESK[i].x, y = DESK[i].y, w = 52, tw = text_w(DESK[i].name);
    if (i >= 4) w = 58;
    if (window_at(x + w / 2, y + 18) < 0 && pressed(x, y, w, 36)) {
      desk_sel = i;
      if (ev.dbl) open_app(DESK[i].app);
    }
    int on = desk_sel == i, tx = clampi(x + (w - tw) / 2, 2, W - tw - 1);
    if (on) fill(x + w / 2 - 14, y, 28, 26, C_NAVY);
    icon(x + w / 2 - 12, y + 1, DESK[i].icon);
    fill(tx - 1, y + 27, tw + 1, 9, on ? C_NAVY : C_WHITE);
    text(tx, y + 28, DESK[i].name, on ? C_WHITE : C_BLACK);
  }
  /* Minimized windows wait along the bottom edge. */
  int n = 0, x = 2, y = H - 14;
  for (int a = 0; a < A_COUNT; a++) n += win[a].open == MINIMIZED;
  for (int a = 0; a < A_COUNT; a++) {
    if (win[a].open != MINIMIZED) continue;
    char t[48];
    int w = imin(78, (W - 4) / n), hit = window_at(x + w / 2, y + 6) < 0 && pressed(x, y, w - 2, 13);
    box(x, y, w - 2, 13, C_WHITE);
    window_title(a, t, sizeof t);
    text_fit(x + 3, y + 3, w - 7, t, C_BLACK, 0);
    x += w;
    if (hit) { win_raise(a); return; }
  }
}

/* ---- Events ---- */
static int cap_win = -1, drag_win = -1, size_win = -1, drag_dx, drag_dy;
static void press_window(int a) {
  win_t *w = &win[a];
  int x = ev.x - w->x, y = ev.y - w->y, r = w->w - x, was_front = front() == a;
  if (!was_front) win_raise(a);
  if (y < TITLE_H) {
    if (x >= 6 && x < 19) { win_close(a); return; }
    if (was_front && r >= 7 && r < 31) { if (r < 19) win_zoom(w); else win_hide(a, MINIMIZED); return; }   /* the other bars show no boxes */
    if (w->max) return;
    drag_win = a; drag_dx = x; drag_dy = y;
  } else if (resizable(a) && !w->max && x >= w->w - 11 && y >= w->h - 11) { size_win = a; drag_dx = w->w - x; drag_dy = w->h - y; }
  else cap_win = a;
}
static void shortcut(void) {
  if (!(ev.key & PRG32_KEY_MOD_CTRL)) return;
  int k = up((char)(ev.key & PRG32_KEY_CHAR_MASK));
  ev.key = 0;
  for (int i = 0; i < 32; i++) if (k > ' ' && KEYS[i] == k) { command(i); return; }
}
static void events(void) {
  int k = ev.key & PRG32_KEY_CHAR_MASK;
  if (dlg.kind) { cap_win = drag_win = size_win = -1; dialog_run(); return; }
  if (menu >= 0) menu_drop();
  else {
    shortcut();
    menu_bar();
    if (ev.press && menu < 0) {
      int a = window_at(ev.x, ev.y);
      if (a >= 0) press_window(a); else desktop();
    }
    if (drag_win >= 0) { win[drag_win].x = (int16_t)(ev.x - drag_dx); win[drag_win].y = (int16_t)(ev.y - drag_dy); win_place(&win[drag_win]); }
    if (size_win >= 0) {
      win_t *w = &win[size_win];
      w->w = (int16_t)clampi(ev.x - w->x + drag_dx, 130, W);
      w->h = (int16_t)clampi(ev.y - w->y + drag_dy, 76, H - BAR_H);
    }
    /* The pointer's events go to the window it was pressed in, the wheel to
     * the one under it, the keys to the front one (under the Key Caps). */
    uint16_t key = ev.key;
    ev.key = 0;
    int wheel = ev.wheel;
    ev.wheel = 0;
    if (cap_win >= 0 && win[cap_win].open && (ev.press || ev.down || ev.release)) content(cap_win);
    int p = ev.press, d = ev.down, r = ev.release, a = wheel ? window_at(ev.x, ev.y) : -1;
    ev.press = ev.down = ev.release = 0;
    if (a >= 0 && !dlg.kind) { ev.wheel = wheel; content(a); ev.wheel = 0; }
    int t = zn - 1;
    if (t > 0 && zord[t] == A_KEYS) t--;
    if ((key || caret_dir) && t >= 0 && !dlg.kind) { ev.key = key; content(zord[t]); key = ev.key; }
    ev.key = key;
    ev.press = p; ev.down = d; ev.release = r;
  }
  if (ev.release) cap_win = drag_win = size_win = -1;
  /* Enter and Space no program wanted are the double and the single click. */
  k = ev.key & PRG32_KEY_CHAR_MASK;
  if (!synth && !ev.down && (k == KEY_ENTER || k == ' ')) { synth = 1; synth_dbl = k == KEY_ENTER; }
  ev.key = 0;
}

/* ---- Frame ---- */
static void draw_pointer(void) {
  static const uint8_t edge[12] = {0x80, 0xC0, 0xA0, 0x90, 0x88, 0x84, 0x82, 0x8F, 0xA8, 0xD4, 0x14, 0x0C};
  static const uint8_t body[12] = {0x00, 0x00, 0x40, 0x60, 0x70, 0x78, 0x7C, 0x70, 0x50, 0x08, 0x08, 0x00};
  clip_all();
  for (int y = 0; y < 12; y++)
    for (int x = 0; x < 8; x++) {
      if (body[y] & (0x80 >> x)) pixel(ev.x + x, ev.y + y, C_WHITE);
      if (edge[y] & (0x80 >> x)) pixel(ev.x + x, ev.y + y, C_BLACK);
    }
}
static void render(void) {
  int d = ev.down;
  live = muted = 0;
  hot_n = 0;
  dirty = 0;
  hot_on = !dlg.kind && menu < 0;
  ev.down = 0;
  menu_bar();
  desktop();
  int from = 0;                                /* nothing shows behind a maximized window */
  for (int i = 0; i < zn; i++) if (win[zord[i]].max) from = i;
  for (int i = from; i < zn; i++) {
    int a = zord[i];
    hot_on = !dlg.kind && menu < 0 && i == zn - 1;
    ev.down = d && a == cap_win;
    draw_window(a, i == zn - 1);
  }
  ev.down = d;
  if (menu >= 0) { hot_on = 1; menu_bar(); menu_drop(); }
  if (dlg.kind) { hot_on = 1; hot_n = 0; dialog_run(); }
  draw_pointer();
  blit();
}

void prg32os_init(void) {
  now = last_ms = prg32_ticks_ms();
  ev.x = 160; ev.y = 90;
  gfx_init();
  vol_init();
  for (int i = 0; i < A_COUNT; i++) { win_reset(i); win[i].sel = -1; }
  doc_new(&note_doc);
  doc_new(&paint_doc);
  memset(canvas, C_WHITE * 17, sizeof canvas);
  tool = T_BRUSH; ink = C_BLUE;
  prev_in = typed_mask = prg32_input_read();  /* keys still held from the setup menu do nothing */
  win_raise(A_CART);
  beep(72, 80);
}

void prg32os_update(void) {
  static uint32_t tick, card;
  int x = ev.x, y = ev.y;
  now = prg32_ticks_ms();
  poll();
  if (x != ev.x || y != ev.y) dirty = 1;
  if (now / 200 != tick) { tick = now / 200; dirty = 1; }   /* clocks and carets */
  if (now - card > 3000) {
    card = now;
    if (prg32_sd_available() != sd_ok) scan_sd(0);
  }
  net_poll();
  live = muted = 1;
  events();
  live = muted = 0;
  cfg_flush(now);
}

void prg32os_draw(void) { if (dirty || blit_all) render(); }
