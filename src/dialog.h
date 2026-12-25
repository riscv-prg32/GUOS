/* One modal dialog at a time: a message, a question, or a file name. */
enum { D_NONE, D_ALERT, D_ASK, D_NAME };
enum { ACT_NONE, ACT_DELETE, ACT_LAUNCH, ACT_SAVE_NOTE, ACT_SAVE_PAINT, ACT_NEW_NOTE, ACT_NEW_PAINT, ACT_EDIT, ACT_CARD, ACT_GO, ACT_SHOW };
#define FIELD 128                             /* an address; file names stop at NAME_MAX */
static struct { uint8_t kind, act, vol, over; char msg[2][44]; char field[FIELD]; fref ref; } dlg;
static void act(int a);                       /* prg32os.c: carry out a confirmed action */

static void alert(const char *a, const char *b) {
  dlg.kind = D_ALERT; dlg.act = ACT_NONE;
  set(dlg.msg[0], sizeof dlg.msg[0], a); set(dlg.msg[1], sizeof dlg.msg[1], b);
  beep(48, 120);
  dirty = 1;
}
static void ask(int what, const char *a, const char *b) { alert(a, b); dlg.kind = D_ASK; dlg.act = (uint8_t)what; dlg.over = 0; }
static void ask_name(int what, int vol, const char *name) {
  dlg.kind = D_NAME; dlg.act = (uint8_t)what; dlg.vol = (uint8_t)vol; dlg.over = 0;
  set(dlg.field, NAME_MAX, name);
  dirty = 1;
}
static void dlg_done(int yes) { int a = dlg.act; dlg.kind = D_NONE; dirty = 1; if (yes) act(a); }

static void dialog_run(void) {
  int name = dlg.kind == D_NAME, w = name ? 178 : 236, h = name ? 136 : 72, x = (W - w) / 2, y = name ? 34 : 56;
  clip_all();
  fill(x + 3, y + 3, w, h, C_BLACK);
  box(x, y, w, h, C_WHITE);
  frame(x + 2, y + 2, w - 4, h - 4, C_BLACK);
  int k = live ? ev.key & PRG32_KEY_CHAR_MASK : 0;
  if (live) ev.key = 0;
  if (!name) {
    text_mid(x, y + 14, w, dlg.msg[0], C_BLACK);
    text_mid(x, y + 28, w, dlg.msg[1], C_BLACK);
    int two = dlg.kind == D_ASK;
    if (button(x + w - 66, y + h - 24, 54, "OK", 1) || k == KEY_ENTER) { dlg_done(1); return; }
    if ((two && button(x + 12, y + h - 24, 54, "Cancel", 0)) || k == PRG32_KEY_ESCAPE) dlg_done(0);
    return;
  }
  int go = dlg.act == ACT_GO;                  /* an address, not a file name */
  text(x + 10, y + 8, go ? "Page number or address:" : "Save as:", C_BLACK);
  if (sd_ok && !go) {
    static const char vols[2][8] = {"Disk", "SD Card"};
    dlg.vol = (uint8_t)(V_DISK + choice(x + 64, y + 6, 50, 2, dlg.vol - V_DISK, vols[0], 8));
  }
  box(x + 10, y + 22, w - 20, 13, C_WHITE);
  const char *tail = dlg.field;
  while (text_w(tail) > w - 28) tail++;
  int e = text(x + 13, y + 25, tail, C_BLACK);
  if (now / 400 % 2) fill(e, y + 24, 1, 9, C_BLACK);
  uint16_t c = keypad(x + 11, y + 39);
  if (c) k = c;
  if (button(x + 10, y + h - 22, 54, "Cancel", 0) || k == PRG32_KEY_ESCAPE) { dlg_done(0); return; }
  if (button(x + w - 64, y + h - 22, 54, go ? "Go" : "Save", 1) || k == KEY_ENTER) {
    if (go ? dlg.field[0] != 0 : name_ok(dlg.field)) dlg_done(1); else beep(40, 100);
    return;
  }
  int n = slen(dlg.field);
  if (k == KEY_BACK && n) dlg.field[n - 1] = 0;
  char s[2] = {(char)k, 0};
  if (k > 32 && k < 127 && (go || (n < (int)NAME_MAX - 6 && (k == '.' ? n > 0 : name_ok(s))))) put(dlg.field, FIELD, s);
}
