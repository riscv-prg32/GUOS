/* The file windows, Get Info and the Viewer. */
static fref info_ref, vf;
typedef struct { uint8_t vol, dirty; char name[NAME_MAX]; } doc_t;
static doc_t note_doc, paint_doc;
static void doc_new(doc_t *d) { d->name[0] = 0; d->dirty = 0; d->vol = V_DISK; }
static char vname[NAME_MAX];
static uint8_t vkind, vhex, pic_ok;
#define PIC_W 192
#define PIC_H 120
/* One picture is all the memory allows: Paint's, or the one the Viewer shows. */
static uint8_t canvas[PIC_H * PIC_W / 2];
static uint8_t canvas_view;                   /* it is the Viewer's */
static int pic_w, pic_h, bmp_w, bmp_h, bmp_bpp;

static int kind_icon(fref f) {
  if (f.vol == V_CART || f.vol == V_CARD) return I_CART;
  int k = kind_of(file_name(f));
  return k == K_TEXT ? I_TEXT : k == K_PICTURE ? I_PICTURE : k == K_CART ? I_CART : k == K_SOUND ? I_SOUND : I_DATA;
}
static void text_fit(int x, int y, int w, const char *s, int c, int mid) {
  char t[NAME_MAX];
  set(t, sizeof t, s);
  int n = slen(t);
  while (n > 1 && text_w(t) > w) t[--n] = 0;
  if (mid) text_mid(x, y, w, t, c); else text(x, y, t, c);
}

/* An icon's name, on two lines when it is long. */
#define CELL 64
static void label(int x, int y, const char *s, int on) {
  char t[NAME_MAX];
  for (int l = 0; l < 2 && *s; l++) {
    set(t, sizeof t, s);
    int n = slen(t);
    while (n > 1 && text_w(t) > CELL - 3) t[--n] = 0;
    if (!l && s[n])                             /* break after a space or dash, or before the extension */
      for (int i = n; i * 2 > n; i--)
        if (t[i - 1] == ' ' || t[i - 1] == '-' || t[i - 1] == '_' || s[i] == '.') { t[n = i] = 0; break; }
    if (on) fill(x + 1, y, CELL - 2, 10, C_NAVY);
    text_mid(x, y + 1, CELL, t, on ? C_WHITE : C_BLACK);
    s += n;
    while (*s == ' ') s++;
    y += 9;
  }
}

static void launch(int slot);
static void launch_card(int idx);
static void cart_icon(int x, int y, const char *name, const char *id);   /* png.h */
/* A slot shows its cartridge's own icon; PRG32-OS knows its own. */
static void file_icon(int x, int y, fref f) {
  if (f.vol != V_CART) icon(x, y, kind_icon(f)); else if (f.idx == own_slot) icon(x, y, I_CHIP); else cart_icon(x, y, file_name(f), 0);
}
static void view_open(fref f) {
  vf = f;
  set(vname, sizeof vname, file_name(f));
  vkind = (uint8_t)kind_of(vname);
  vhex = vkind == K_DATA;
  pic_ok = 0;
  win[A_VIEW].top = 0;
  win_raise(A_VIEW);
}
static void open_ref(fref f) {
  if (f.idx < 0) return;
  if (f.vol == V_CART) launch(f.idx); else if (f.vol == V_CARD) launch_card(f.idx); else view_open(f);
}
static void info_open(fref f) { if (f.idx >= 0) { info_ref = f; win_raise(A_INFO); } }

static void app_files(int a, int cw, int ch) {
  win_t *w = &win[a];
  int n = vol_count(a), cols = w->list ? 1 : imax(1, (cw - 10) / CELL), rh = w->list ? 11 : 47;
  int rows = (n + cols - 1) / cols, vis = imax(1, (ch - 12) / rh), range = imax(0, rows - vis);
  char s[48];
  fill(0, 0, cw, ch, C_WHITE);
  s[0] = 0;
  putn(s, sizeof s, (uint32_t)n);
  put(s, sizeof s, n == 1 ? " item" : " items");
  if (a == V_DISK) { put(s, sizeof s, ", "); putn(s, sizeof s, (uint32_t)(DISK_FILES + 1 - n)); put(s, sizeof s, " free places"); }
  text(4, 2, s, C_DGREY);
  fill(0, 11, cw, 1, C_BLACK);
  if (a == V_SD && !sd_ok) {
    text_mid(0, 34, cw, "No SD card.", C_BLACK);
    text_mid(0, 50, cw, "Insert one (FAT32), then", C_DGREY);
    text_mid(0, 60, cw, "choose View, Refresh.", C_DGREY);
    return;
  }
  if (a == V_SD && n == 0) {
    text_mid(0, 34, cw, "Copy cartridges to PRG32/CARTS", C_BLACK);
    text_mid(0, 50, cw, "and documents to PRG32/DATA/", C_BLACK);
    text_mid(0, 60, cw, "org.riscv-prg32.prg32os", C_BLACK);
  }
  w->top = clampi(w->top + scrollbar(cw - 10, 12, ch - 22, w->top, range), 0, range);
  clip_to(0, 12, cw - 10, ch - 12);
  if (live && ev.press && over(0, 12, cw - 10, ch - 12)) w->sel = -1;
  for (int i = w->top * cols; i < n && i < (w->top + vis + 1) * cols; i++) {
    int x = i % cols * CELL, y = 13 + (i / cols - w->top) * rh, iw = w->list ? cw - 10 : CELL;
    fref f = vol_ref(a, i);
    if (pressed(x, y, iw, rh)) {
      w->sel = (int16_t)i;
      if (ev.dbl) { open_ref(f); return; }
    }
    int on = w->sel == i, own = a == V_CART && f.idx == own_slot;
    if (w->list) {
      if (on) fill(0, y, cw, rh, C_NAVY);
      int c = on ? C_WHITE : own ? C_MGREY : C_BLACK;
      if (a == V_CART) { s[0] = 0; put2(s, sizeof s, (uint32_t)f.idx); text(4, y + 2, s, c); }
      text_fit(a == V_CART ? 24 : 4, y + 2, cw - 80, file_name(f), c, 0);
      if (a != V_CART) { s[0] = 0; putsize(s, sizeof s, file_size(f)); text(cw - 14 - text_w(s), y + 2, s, c); }
    } else {
      if (on) fill(x + CELL / 2 - 14, y, 28, 26, C_NAVY);
      file_icon(x + CELL / 2 - 12, y + 1, f);
      label(x, y + 27, file_name(f), on);
    }
  }
}

static void row(int y, const char *k, const char *v) { text(8, y, k, C_DGREY); text(76, y, v, C_BLACK); }
static void app_info(int cw, int ch) {
  char s[40];
  fill(0, 0, cw, ch, C_WHITE);
  file_icon(6, 4, info_ref);
  text_fit(38, 6, cw - 44, file_name(info_ref), C_BLACK, 0);
  text_fit(39, 6, cw - 45, file_name(info_ref), C_BLACK, 0);
  if (info_ref.vol == V_CART) {
    static prg32_cart_info_t ci;                /* read once for each slot shown */
    static int shown = -1;
    if (shown != info_ref.idx) { prg32_cart_get_slot_info((uint8_t)info_ref.idx, &ci); shown = info_ref.idx; }
    s[0] = 0; put(s, sizeof s, "cart"); putn(s, sizeof s, (uint32_t)info_ref.idx); text(38, 18, s, C_DGREY);
    s[0] = 0; putsize(s, sizeof s, ci.code_size); row(36, "Code", s);
    s[0] = 0; putsize(s, sizeof s, ci.mem_size); row(47, "Memory", s);
    s[0] = 0; putsize(s, sizeof s, ci.audio_size); row(58, "Audio", s);
    row(69, "Network", ci.flags & PRG32_CART_FLAG_MULTIPLAYER ? "multiplayer" : "none");
    if (button(cw - 60, ch - 20, 52, "Run", 1)) launch(info_ref.idx);
    return;
  }
  s[0] = 0; putsize(s, sizeof s, file_size(info_ref)); row(36, "Size", s);
  row(47, "Where", info_ref.vol == V_CARD ? "SD Card, PRG32/CARTS" : info_ref.vol == V_SD ? "SD Card" : info_ref.vol == V_ROM ? "PRG32-OS, read only" : "Disk");
  if (button(cw - 60, ch - 20, 52, info_ref.vol == V_CARD ? "Run" : "Open", 1)) open_ref(info_ref);
}

/* ---- Viewer ---- */
/* Characters of the line at p that fit in cols (*show), breaking at spaces;
 * returns the bytes the line takes. */
static int wrap(const uint8_t *p, int n, int cols, int *show) {
  int i = 0, sp = -1;
  while (i < n && i < cols && p[i] != '\n') { if (p[i] == ' ') sp = i; i++; }
  *show = i;
  if (i == n) return n;
  if (p[i] == '\n' || p[i] == ' ') return i + 1;
  if (sp > 0) { *show = sp; return sp + 1; }
  return i;
}
static uint32_t line_before(fref f, uint32_t top, int cols) {
  uint32_t from = top > 1024 ? top - 1024 : 0;
  int n, show, i;
  const uint8_t *p = fptr(f, from, (int)(top - from), &n);
  if (n <= 0) return 0;
  for (i = n - 1; i > 0 && p[i - 1] != '\n'; i--) ;
  for (;;) {
    int step = wrap(p + i, n - i, cols, &show);
    if (step <= 0 || i + step >= n) return from + (uint32_t)i;
    i += step;
  }
}
static void view_text(win_t *w, int cw, int ch, int hex) {
  uint32_t size = file_size(vf);
  int cols = hex ? 8 : (cw - 16) / MONO, lines = (ch - 16) / 9, n, show, step = 0;
  int go = scrollbar(cw - 10, 15, ch - 25, (int)((uint32_t)w->top >> 4), (int)((size > 1 ? size - 1 : 0) >> 4));
  for (int k = absi(go) == 2 ? lines - 1 : absi(go); k > 0; k--) {
    if (go < 0) w->top = hex ? imax(0, w->top - 8) : w->top ? (int32_t)line_before(vf, (uint32_t)w->top, cols) : 0;
    else {
      const uint8_t *p = fptr(vf, (uint32_t)w->top, 256, &n);
      step = hex ? 8 : wrap(p, n, cols, &show);
      if ((uint32_t)(w->top + step) < size) w->top += step;
    }
  }
  if (live) return;
  const uint8_t *p = fptr(vf, (uint32_t)w->top, hex ? lines * 8 : 2048, &n);
  if (n <= 0) text(6, 20, size ? "This file cannot be read." : "This file is empty.", C_RED);
  for (int l = 0, i = 0; l < lines && i < n; l++, i += step) {
    int y = 17 + l * 9;
    if (!hex) {
      step = wrap(p + i, n - i, cols, &show);
      for (int k = 0; k < show; k++) if (p[i + k] >= 32) mono(4 + k * MONO, y, (char)p[i + k], C_BLACK);
      continue;
    }
    char s[12];
    step = 8;
    s[0] = 0; puthex(s, sizeof s, (uint32_t)(w->top + i), 5);
    for (int k = 0; k < 5; k++) mono(2 + k * 6, y, s[k], C_BLUE);
    for (int k = 0; k < 8 && i + k < n; k++) {
      s[0] = 0; puthex(s, sizeof s, p[i + k], 2);
      mono(36 + k * 17, y, s[0], C_BLACK); mono(43 + k * 17, y, s[1], C_BLACK);
      mono(175 + k * 6, y, p[i + k] >= 32 && p[i + k] < 127 ? (char)p[i + k] : '.', C_DGREY);
    }
  }
}

/* Nearest palette colour, with a 4x4 ordered dither unless it is exact. */
static int nearest(int r, int g, int b, int *dist) {
  int best = 0, bd = 1 << 30;
  for (int i = 0; i < 16; i++) {
    int dr = r - RGB[i][0], dg = g - RGB[i][1], db = b - RGB[i][2], d = 2 * dr * dr + 4 * dg * dg + db * db;
    if (d < bd) { bd = d; best = i; }
  }
  *dist = bd;
  return best;
}
static int to_palette(int r, int g, int b, int x, int y) {
  static const uint8_t bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
  int d, c = nearest(r, g, b, &d), t = (bayer[(y & 3) * 4 + (x & 3)] - 7) * 6;
  return d < 200 ? c : nearest(r + t, g + t, b + t, &d);
}
/* Decode an uncompressed BMP into a PIC_W x PIC_H canvas, scaled down to
 * fit when it is larger. Returns 0 for a file that is not one. */
static int bmp_decode(fref f, uint8_t *out) {
  uint8_t *pal = (uint8_t *)row_hash;
  int n;
  blit_all = 1;
  const uint8_t *h = fptr(f, 0, 54, &n);
  if (n < 54 || h[0] != 'B' || h[1] != 'M') return 0;
  uint32_t data = rd32(h + 10), hs = rd32(h + 14), used = rd32(h + 46), comp = rd32(h + 30);
  int32_t sw = (int32_t)rd32(h + 18), sh = (int32_t)rd32(h + 22);
  int bpp = (int)rd16(h + 28), flip = sh > 0;
  if (sh < 0) sh = -sh;
  if (hs < 40 || hs > 1024 || sw < 1 || sw > 4096 || sh < 1 || sh > 4096) return 0;
  if (!(bpp == 1 || bpp == 4 || bpp == 8 || bpp == 24 || bpp == 32) || !(comp == 0 || (comp == 3 && bpp == 32))) return 0;
  int stride = ((sw * bpp + 31) >> 5) * 4;
  if (stride > FILE_MAX) return 0;
  if (bpp <= 8) {
    int count = used && used < 256 ? (int)used : 1 << bpp;
    memset(pal, 0, sizeof row_hash);
    h = fptr(f, 14 + hs, count * 4, &n);
    memcpy(pal, h, (size_t)n);
  }
  bmp_w = sw; bmp_h = sh; bmp_bpp = bpp;
  pic_w = sw; pic_h = sh;
  if (pic_w > PIC_W) { pic_h = imax(1, pic_h * PIC_W / pic_w); pic_w = PIC_W; }
  if (pic_h > PIC_H) { pic_w = imax(1, pic_w * PIC_H / pic_h); pic_h = PIC_H; }
  memset(out, C_WHITE * 17, PIC_H * PIC_W / 2);
  for (int y = 0; y < pic_h; y++) {
    int sy = y * sh / pic_h;
    const uint8_t *p = fptr(f, data + (uint32_t)((flip ? sh - 1 - sy : sy) * stride), stride, &n);
    for (int x = 0; x < pic_w; x++) {
      int sx = x * sw / pic_w;
      if (((sx + 1) * bpp + 7) / 8 > n) break;       /* a file cut short: the rest stays white */
      const uint8_t *q;
      if (bpp >= 24) q = p + sx * (bpp / 8);
      else {
        int v = bpp == 8 ? p[sx] : bpp == 4 ? pget(p, sx) : p[sx >> 3] >> (7 - (sx & 7)) & 1;
        q = pal + v * 4;
      }
      pset(out + y * (PIC_W / 2), x, to_palette(q[2], q[1], q[0], x, y));
    }
  }
  return 1;
}

static void put_field(char *d, int cap, const uint8_t *p, int n) {   /* text of a binary header */
  int at = slen(d);
  while (n-- > 0 && *p && at < cap - 1) { d[at++] = *p >= 32 && *p < 127 ? (char)*p : ' '; p++; }
  d[at] = 0;
}
static int view_cart(int cw) {
  char s[40];
  int n;
  const uint8_t *h = fptr(vf, 0, 72, &n);
  if (n < 72 || h[0] != 'P' || h[1] != 'R' || h[2] != 'G' || h[3] != '2') return 0;
  icon(8, 20, I_CART);
  s[0] = 0; put_field(s, sizeof s, h + 40, 32); text(40, 28, s, C_BLACK); text(41, 28, s, C_BLACK);
  s[0] = 0; putn(s, sizeof s, rd16(h + 4)); put(s, sizeof s, "."); putn(s, sizeof s, rd16(h + 6)); row(52, "Format", s);
  s[0] = 0; putsize(s, sizeof s, rd32(h + 16)); row(63, "Code", s);
  s[0] = 0; putsize(s, sizeof s, rd32(h + 20)); row(74, "Memory", s);
  s[0] = 0; puthex(s, sizeof s, rd32(h + 36), 8); row(85, "CRC-32", s);
  row(96, "Audio", rd16(h + 10) & PRG32_CART_FLAG_AUDIO_BLOCK ? "yes" : "no");
  text_mid(0, 116, cw - 10, "To run it, move it to PRG32/CARTS", C_DGREY);
  text_mid(0, 126, cw - 10, "on the card.", C_DGREY);
  return 1;
}
static int view_sound(int cw) {
  char s[40];
  int n;
  const uint8_t *h = fptr(vf, 0, 1084, &n);
  if (n >= 44 && h[0] == 'R' && h[1] == 'I' && h[2] == 'F' && h[3] == 'F' && h[8] == 'W') {
    uint32_t ch = rd16(h + 22), rate = rd32(h + 24), bits = rd16(h + 34), bps = rd32(h + 28);
    s[0] = 0; putn(s, sizeof s, rate); put(s, sizeof s, " Hz, "); putn(s, sizeof s, bits); put(s, sizeof s, ch == 2 ? " bit, stereo" : " bit, mono");
    row(22, "WAV", s);
    s[0] = 0; if (bps) { uint32_t t = (file_size(vf) - 44) / (bps / 10 + 1); putn(s, sizeof s, t / 10); put(s, sizeof s, "."); putn(s, sizeof s, t % 10); put(s, sizeof s, " s"); }
    row(33, "Length", s);
    int step = imax(1, (int)(ch * bits / 8)), x;
    h = fptr(vf, 44, FILE_MAX, &n);
    int count = n / step, last = 0;
    fill(8, 50, cw - 26, 82, C_NAVY);
    for (x = 0; count && x < cw - 26; x++) {
      const uint8_t *q = h + x * count / (cw - 26) * step;
      int v = bits == 16 ? (int8_t)q[1] : (int)q[0] - 128;
      if (x) line(8 + x - 1, 91 - last * 40 / 128, 8 + x, 91 - v * 40 / 128, C_GREEN);
      last = v;
    }
    return 1;
  }
  if (n >= 1084 && ends(vname, ".MOD")) {
    s[0] = 0; put_field(s, sizeof s, h, 20); row(18, "Module", s);
    s[0] = 0; put_field(s, sizeof s, h + 1080, 4); row(28, "Format", s);
    for (int i = 0, k = 0; i < 31 && k < 22; i++) {
      s[0] = 0; put_field(s, sizeof s, h + 20 + i * 30, 22);
      if (s[0]) { text_fit(8 + k % 2 * 108, 41 + k / 2 * 10, 104, s, C_BLUE, 0); k++; }
    }
    return 1;
  }
  return 0;
}
static void note_edit(void);
static void paint_edit(void);
static int paint_busy(void);
static void app_view(win_t *w, int cw, int ch) {
  if (!seqi(file_name(vf), vname)) {                    /* the directory changed under us */
    vf.idx = vf.vol == V_ROM ? 0 : file_find(vf.vol, vname);
    pic_ok = 0;
    if (vf.idx < 0) { win_close(A_VIEW); return; }
  }
  fill(0, 0, cw, ch, C_WHITE);
  fill(0, 14, cw, 1, C_BLACK);
  char s[24];
  s[0] = 0; putsize(s, sizeof s, file_size(vf));
  text(4, 3, s, C_DGREY);
  static const char modes[2][5] = {"View", "Hex"};
  int h = choice(cw - 62, 1, 30, 2, vhex, modes[0], 5);
  if (h != vhex) { vhex = (uint8_t)h; w->top = 0; }
  if ((vkind == K_TEXT || vkind == K_PICTURE) && clicked(cw - 96, 1, 31, 12)) { if (vkind == K_TEXT) note_edit(); else paint_edit(); return; }
  if (vkind == K_TEXT || vkind == K_PICTURE) { box(cw - 96, 1, 31, 12, C_WHITE); text_mid(cw - 96, 3, 31, "Edit", C_BLACK); }
  clip_to(0, 0, cw, ch);
  if (vhex || vkind == K_TEXT || vkind == K_DATA) { view_text(w, cw, ch, vhex); return; }
  if (vkind == K_PICTURE && pic_ok != 2 && !canvas_view && paint_busy()) {
    text_mid(0, 50, cw, "Paint is using the memory", C_BLACK);
    text_mid(0, 60, cw, "for pictures.", C_BLACK);
    if (button((cw - 110) / 2, 80, 110, "Close Paint", 1)) {
      if (paint_doc.dirty) ask(ACT_SHOW, "Paint has an unsaved picture.", "Lose it?"); else act(ACT_SHOW);
    }
    return;
  }
  if (live) return;
  if (vkind == K_PICTURE) {
    if (!pic_ok || (pic_ok == 1 && !canvas_view)) {
      pic_ok = bmp_decode(vf, canvas) ? 1 : 2;
      if (pic_ok == 1) { canvas_view = 1; doc_new(&paint_doc); }
    }
    if (pic_ok == 1) {
      picture((cw - pic_w) / 2, 16 + (ch - 27 - pic_h) / 2, pic_w, pic_h, canvas, PIC_W / 2, -1);
      s[0] = 0; putn(s, sizeof s, (uint32_t)bmp_w); put(s, sizeof s, " x "); putn(s, sizeof s, (uint32_t)bmp_h);
      put(s, sizeof s, ", "); putn(s, sizeof s, (uint32_t)bmp_bpp); put(s, sizeof s, " bit");
      text_mid(0, ch - 10, cw, s, C_DGREY);
      return;
    }
  }
  if ((vkind == K_CART && view_cart(cw)) || (vkind == K_SOUND && view_sound(cw))) return;
  vhex = 1;                                     /* not what its name says: show the bytes */
  dirty = 1;
}
