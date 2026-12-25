/* Notepad and Paint: the two programs that make documents. */
#define NOTE_MAX 4096
static char note[NOTE_MAX];
static int note_n, note_cur, note_follow;

static void doc_title(char *t, int cap, const char *app, const doc_t *d) {
  set(t, cap, app);
  put(t, cap, ": ");
  put(t, cap, d->name[0] ? d->name : "untitled");
  if (d->dirty) put(t, cap, " *");
}
static void doc_from(doc_t *d, fref f) {
  set(d->name, NAME_MAX, file_name(f));
  d->vol = (uint8_t)(f.vol == V_SD ? V_SD : V_DISK);
  d->dirty = 0;
}

static void note_new(void) { doc_new(&note_doc); note_n = note_cur = 0; win[A_NOTE].top = 0; win_raise(A_NOTE); }
static void note_load(void) {
  int n;
  const uint8_t *p = fptr(vf, 0, NOTE_MAX, &n);
  note_n = 0;
  for (int i = 0; i < n; i++) if (p[i] == '\n' || p[i] >= 32) note[note_n++] = (char)p[i];   /* drops CR and controls */
  note_cur = 0;
  win[A_NOTE].top = 0;
  doc_from(&note_doc, vf);
  win_raise(A_NOTE);
}
static void note_edit(void) {
  if (file_size(vf) > NOTE_MAX) alert("Notepad holds 4 KB: this text is", "too long to edit.");
  else if (note_doc.dirty) ask(ACT_EDIT, "Notepad has unsaved text.", "Replace it?");
  else note_load();
}
static void note_key(int k) {
  if (k == KEY_BACK) {
    if (!note_cur) return;
    for (int i = note_cur--; i < note_n; i++) note[i - 1] = note[i];
    note_n--;
  } else if (k == PRG32_KEY_DELETE) {
    if (note_cur >= note_n) return;
    for (int i = note_cur + 1; i < note_n; i++) note[i - 1] = note[i];
    note_n--;
  } else if (k == KEY_ENTER || (k >= 32 && k < 127)) {
    if (note_n >= NOTE_MAX) { beep(40, 80); return; }
    for (int i = note_n++; i > note_cur; i--) note[i] = note[i - 1];
    note[note_cur++] = (char)k;
  } else return;
  note_doc.dirty = 1;
  note_follow = 1;
}
static uint32_t caret_dir;                    /* arrow keys meant for the text, PRG32_BTN_* */
static void app_note(win_t *w, int cw, int ch) {
  int cols = (cw - 16) / MONO, lines = (ch - 4) / 9, y = 0, i = 0, cur_line = 0, cur_col = 0, show;
  if (live && ev.key) { note_key(ev.key & PRG32_KEY_CHAR_MASK); ev.key = 0; }
  if (live && caret_dir) {
    if (caret_dir & PRG32_BTN_LEFT) note_cur = imax(0, note_cur - 1);
    if (caret_dir & PRG32_BTN_RIGHT) note_cur = imin(note_n, note_cur + 1);
  }
  fill(0, 0, cw, ch, C_WHITE);
  /* One walk over the lines finds the caret, takes the click and draws. */
  int want = -1, prev_start = 0, prev_len = 0, up_to = -1, down_to = -1, found = 0;
  if (live && ev.down && held(0, 0, cw - 10, ch)) want = w->top + (ev.y - oy - 2) / 9;
  for (;;) {
    int step = wrap((const uint8_t *)note + i, note_n - i, cols, &show), last = i + step >= note_n;
    /* A final newline opens one more, empty line. */
    int tail = last && step > show, end = last && !tail ? note_n : i + step - 1;
    if (found && down_to < 0) down_to = i + imin(cur_col, show);
    if (!found && note_cur >= i && note_cur <= imax(end, i)) {
      found = 1; cur_line = y; cur_col = note_cur - i;
      up_to = y ? prev_start + imin(cur_col, prev_len) : note_cur;
    }
    if (want == y) { note_cur = i + clampi((ev.x - ox - 4 + 3) / MONO, 0, show); want = -2; }
    int sy = 2 + (y - w->top) * 9;
    if (!live && y >= w->top && sy < ch) for (int k = 0; k < show; k++) mono(4 + k * MONO, sy, note[i + k], C_BLACK);
    prev_start = i; prev_len = show;
    y++;
    if (step <= 0 || (last && !tail)) break;
    i += step;
  }
  if (want >= y) note_cur = note_n;
  if (live && (caret_dir & PRG32_BTN_UP) && up_to >= 0) note_cur = up_to;
  if (live && (caret_dir & PRG32_BTN_DOWN) && down_to >= 0) note_cur = down_to;
  int range = imax(0, y - lines);
  w->top = clampi(w->top + scrollbar(cw - 10, 0, ch - 10, w->top, range), 0, range);
  if (!live && note_follow) {
    int t = clampi(w->top, imax(0, cur_line - lines + 1), cur_line);
    if (t != w->top) { w->top = t; dirty = 1; }
    note_follow = 0;
  }
  if (now / 400 % 2 && cur_line >= w->top) fill(4 + imin(cur_col, cols) * MONO, 1 + (cur_line - w->top) * 9, 1, 9, C_RED);
}

/* ---- Paint: a 192x120 canvas in the 16 colours, saved as a 4-bit BMP ---- */
#define CX 37
#define CY 2
static uint8_t tool, ink;
static int last_x, last_y;
enum { T_PENCIL, T_BRUSH, T_LINE, T_BOX, T_FILL, T_ERASE };

static void dot(int x, int y, int r, int c) {
  for (int j = -r; j <= r; j++)
    for (int i = -r; i <= r; i++)
      if (x + i >= 0 && x + i < PIC_W && y + j >= 0 && y + j < PIC_H && i * i + j * j <= r * r + 1)
        pset(canvas + (y + j) * (PIC_W / 2), x + i, c);
}
static void stroke(int x0, int y0, int x1, int y1, int r, int c) {
  int n = imax(imax(absi(x1 - x0), absi(y1 - y0)), 1);
  for (int i = 0; i <= n; i++) dot(x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n, r, c);
}
/* Flood fill; the file cache serves as the queue of pixels to visit. */
static void flood(int x, int y, int c) {
  int old = pget(canvas + y * (PIC_W / 2), x), in = 0, out = 0, count = 1;
  enum { CAP = FILE_MAX / 2 };
  if (old == c) return;
  cache_vol = -1;
  CACHE[0] = (uint8_t)x; CACHE[1] = (uint8_t)y; in = 1;
  pset(canvas + y * (PIC_W / 2), x, c);
  while (count) {
    x = CACHE[out * 2]; y = CACHE[out * 2 + 1];
    out = out + 1 == CAP ? 0 : out + 1;
    count--;
    for (int k = 0; k < 4; k++) {
      int nx = x + (k == 0) - (k == 1), ny = y + (k == 2) - (k == 3);
      if (nx < 0 || nx >= PIC_W || ny < 0 || ny >= PIC_H || count >= CAP) continue;
      if (pget(canvas + ny * (PIC_W / 2), nx) != old) continue;
      pset(canvas + ny * (PIC_W / 2), nx, c);
      CACHE[in * 2] = (uint8_t)nx; CACHE[in * 2 + 1] = (uint8_t)ny;
      in = in + 1 == CAP ? 0 : in + 1;
      count++;
    }
  }
}
static void paint_new(void) { canvas_view = 0; doc_new(&paint_doc); memset(canvas, C_WHITE * 17, sizeof canvas); win_raise(A_PAINT); }
static void paint_open(void) { if (canvas_view) paint_new(); else win_raise(A_PAINT); }
static int paint_busy(void) { return win[A_PAINT].open || paint_doc.dirty; }
static void paint_load(void) {
  if (!bmp_decode(vf, canvas)) { alert("This picture cannot be read.", ""); return; }
  canvas_view = 0;
  doc_from(&paint_doc, vf);
  win_raise(A_PAINT);
}
static void paint_edit(void) {
  if (paint_doc.dirty) ask(ACT_EDIT, "Paint has an unsaved picture.", "Replace it?"); else paint_load();
}
static int paint_bmp(void) {                  /* compose the file in the cache; its size */
  uint8_t *p = CACHE;
  const int head = 54 + 64, size = head + (int)sizeof canvas;
  cache_vol = -1;
  memset(p, 0, (size_t)head);
  p[0] = 'B'; p[1] = 'M';
  wr32(p + 2, (uint32_t)size); wr32(p + 10, (uint32_t)head); wr32(p + 14, 40);
  wr32(p + 18, PIC_W); wr32(p + 22, PIC_H);
  p[26] = 1; p[28] = 4;
  wr32(p + 34, sizeof canvas); wr32(p + 46, 16);
  for (int i = 0; i < 16; i++) for (int k = 0; k < 3; k++) p[54 + i * 4 + k] = RGB[i][2 - k];
  for (int y = 0; y < PIC_H; y++) memcpy(p + head + y * (PIC_W / 2), canvas + (PIC_H - 1 - y) * (PIC_W / 2), PIC_W / 2);
  return size;
}
static void tool_icon(int t, int x, int y, int c) {
  if (t == T_PENCIL) line(x + 3, y + 12, x + 12, y + 3, c);
  if (t == T_BRUSH) for (int i = 0; i < 3; i++) line(x + 3 + i, y + 12, x + 10 + i, y + 4, c);
  if (t == T_LINE) line(x + 2, y + 5, x + 13, y + 10, c);
  if (t == T_BOX) frame(x + 3, y + 4, 10, 8, c);
  if (t == T_FILL) { fill(x + 4, y + 6, 7, 6, c); line(x + 5, y + 5, x + 10, y + 2, c); fill(x + 12, y + 8, 1, 4, c); }
  if (t == T_ERASE) { frame(x + 3, y + 5, 10, 6, c); fill(x + 3, y + 8, 10, 3, c); }
}
static void app_paint(int cw, int ch) {
  fill(0, 0, cw, ch, C_LGREY);
  for (int t = 0; t < 6; t++) {
    int x = 2 + t % 2 * 16, y = 2 + t / 2 * 16;
    if (pressed(x, y, 16, 16)) tool = (uint8_t)t;
    box(x, y, 17, 17, tool == t ? C_NAVY : C_WHITE);
    tool_icon(t, x, y, tool == t ? C_WHITE : C_BLACK);
  }
  box(4, 56, 28, 20, ink);
  if (button(2, 84, 33, "Clear", 0)) { memset(canvas, C_WHITE * 17, sizeof canvas); paint_doc.dirty = 1; }
  if (button(2, 104, 33, "Save", 0)) act(ACT_SAVE_PAINT);
  for (int i = 0; i < 16; i++) {
    int x = 3 + i * 14;
    if (pressed(x, 127, 14, 15)) ink = (uint8_t)i;
    box(x, 127, 15, 15, i);
    if (ink == i) frame(x + 1, 128, 13, 13, i == C_WHITE || i == C_YELLOW ? C_RED : C_WHITE);
  }
  frame(CX - 1, CY - 1, PIC_W + 2, PIC_H + 2, C_BLACK);
  int x = ev.x - ox - CX, y = ev.y - oy - CY, sx = ev.px - ox - CX, sy = ev.py - oy - CY;
  int mine = inside(ev.px, ev.py, CX, CY, PIC_W, PIC_H);
  if (live && mine && (ev.press || ev.down || ev.release)) {
    if (ev.press) { last_x = x; last_y = y; if (tool == T_FILL) flood(x, y, ink); }
    if (tool == T_PENCIL || tool == T_BRUSH || tool == T_ERASE)
      stroke(last_x, last_y, x, y, tool == T_PENCIL ? 0 : tool == T_BRUSH ? 2 : 4, tool == T_ERASE ? C_WHITE : ink);
    if (ev.release && tool == T_LINE) stroke(sx, sy, x, y, 0, ink);
    if (ev.release && tool == T_BOX) { stroke(sx, sy, x, sy, 0, ink); stroke(x, sy, x, y, 0, ink); stroke(x, y, sx, y, 0, ink); stroke(sx, y, sx, sy, 0, ink); }
    last_x = x; last_y = y;
    paint_doc.dirty = 1;
  }
  clip_to(CX, CY, PIC_W, PIC_H);
  picture(CX, CY, PIC_W, PIC_H, canvas, PIC_W / 2, -1);
  if (!live && ev.down && mine && tool == T_LINE) line(CX + sx, CY + sy, CX + x, CY + y, ink);
  if (!live && ev.down && mine && tool == T_BOX) frame(CX + imin(sx, x), CY + imin(sy, y), absi(x - sx) + 1, absi(y - sy) + 1, ink);
}
