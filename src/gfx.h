/* Drawing. PRG32-OS composes the whole screen in its own 4-bit framebuffer, with
 * a clip rectangle and an origin, then sends only the rows that changed to
 * the firmware, as one indexed sprite per run of rows. */
/* The two are one block because the PNG reader (png.h) borrows it whole; the
 * hashes have room to spare for a BMP's colours (apps_files.h). Whoever
 * borrows the hashes sets blit_all. */
static struct { uint32_t fb[W * H / 8], hash[256]; } vram;   /* two pixels a byte, left one high */
#define fbw vram.fb
#define row_hash vram.hash
#define FB ((uint8_t *)fbw)
static uint8_t blit_all;
static uint16_t pal565[16];
static uint8_t glyph_l[95], glyph_w[95];      /* proportional metrics of FONT */
static int ox, oy, cx0, cy0, cx1, cy1;        /* origin and clip, in screen pixels */
static uint8_t muted;                         /* input pass: widgets run, nothing is drawn */

static void gfx_init(void) {
  for (int i = 0; i < 16; i++)
    pal565[i] = (uint16_t)((RGB[i][0] >> 3) << 11 | (RGB[i][1] >> 2) << 5 | RGB[i][2] >> 3);
  for (int g = 0; g < 95; g++) {
    int m = 0;
    for (int r = 0; r < 8; r++) m |= FONT[g][r];
    int l = 0, e = 7;
    if (!m) { glyph_l[g] = 0; glyph_w[g] = 4; continue; }
    while (!(m & (0x80 >> l))) l++;
    while (!(m & (0x80 >> e))) e--;
    glyph_l[g] = (uint8_t)l;
    glyph_w[g] = (uint8_t)(e - l + 2);
  }
  for (int g = '0' - 32; g <= '9' - 32; g++) { glyph_l[g] = 1; glyph_w[g] = 7; } /* columns of figures */
  blit_all = 1;
}

static void clip_all(void) { ox = oy = cx0 = cy0 = 0; cx1 = W; cy1 = H; }
/* Narrow the clip to a rectangle given in local coordinates. */
static void clip_to(int x, int y, int w, int h) {
  cx0 = imax(cx0, ox + x); cy0 = imax(cy0, oy + y);
  cx1 = imin(cx1, ox + x + w); cy1 = imin(cy1, oy + y + h);
}

static void pset(uint8_t *p, int x, int c) { p += x >> 1; *p = (uint8_t)(x & 1 ? (*p & 0xF0) | c : (*p & 0x0F) | c << 4); }
static int pget(const uint8_t *p, int x) { return x & 1 ? p[x >> 1] & 15 : p[x >> 1] >> 4; }

static void pixel(int x, int y, int c) {
  x += ox; y += oy;
  if (!muted && x >= cx0 && x < cx1 && y >= cy0 && y < cy1) pset(FB + y * (W / 2), x, c);
}
/* Fill with a checkerboard of two colours (the same one twice for solid). */
static void fill2(int x, int y, int w, int h, int a, int b) {
  if (muted) return;
  int x0 = imax(x + ox, cx0), x1 = imin(x + ox + w, cx1);
  int y0 = imax(y + oy, cy0), y1 = imin(y + oy + h, cy1);
  for (; y0 < y1; y0++) {
    int l = y0 & 1 ? b : a, r = y0 & 1 ? a : b, i = x0;
    uint8_t *p = FB + y0 * (W / 2);
    if (i < x1 && (i & 1)) pset(p, i++, r);
    int n = (x1 - i) >> 1;
    if (n > 0) { memset(p + (i >> 1), l << 4 | r, (size_t)n); i += n * 2; }
    if (i < x1) pset(p, i, l);
  }
}
static void fill(int x, int y, int w, int h, int c) { fill2(x, y, w, h, c, c); }
static void frame(int x, int y, int w, int h, int c) {
  fill(x, y, w, 1, c); fill(x, y + h - 1, w, 1, c);
  fill(x, y, 1, h, c); fill(x + w - 1, y, 1, h, c);
}
static void box(int x, int y, int w, int h, int c) { fill(x, y, w, h, c); frame(x, y, w, h, C_BLACK); }
static void line(int x0, int y0, int x1, int y1, int c) {
  int dx = absi(x1 - x0), dy = -absi(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy;
  for (;;) {
    pixel(x0, y0, c);
    if (x0 == x1 && y0 == y1) return;
    int f = 2 * e;
    if (f >= dy) { e += dy; x0 += sx; }
    if (f <= dx) { e += dx; y0 += sy; }
  }
}

static int glyph(char ch) { int g = (uint8_t)ch - 32; return g < 0 || g > 94 ? '?' - 32 : g; }
static void draw_glyph(int x, int y, int g, int shift, int c) {
  if (muted || x + ox >= cx1 || x + ox + 8 <= cx0) return;
  for (int r = 0; r < 8; r++)
    for (int b = (uint8_t)(FONT[g][r] << shift), i = 0; b & 255; b <<= 1, i++)
      if (b & 128) pixel(x + i, y + r, c);
}
static int text_w(const char *s) { int w = 0; while (*s) w += glyph_w[glyph(*s++)]; return w; }
static int text(int x, int y, const char *s, int c) {
  for (; *s; s++) { int g = glyph(*s); draw_glyph(x, y, g, glyph_l[g], c); x += glyph_w[g]; }
  return x;
}
static void text_mid(int x, int y, int w, const char *s, int c) { text(x + (w - text_w(s)) / 2, y, s, c); }
static void bold_mid(int x, int y, int w, const char *s, int c) { text_mid(x, y, w, s, c); text_mid(x + 1, y, w, s, c); }
/* Fixed pitch, 7 pixels a character: documents and hex dumps. */
#define MONO 7
static void mono(int x, int y, char ch, int c) { draw_glyph(x, y, glyph(ch), 1, c); }

/* A packed 4-bit picture; skip is a transparent colour or -1. */
static void picture(int x, int y, int w, int h, const uint8_t *p, int stride, int skip) {
  for (int j = 0; j < h; j++, p += stride)
    for (int i = 0; i < w; i++) { int c = pget(p, i); if (c != skip) pixel(x + i, y + j, c); }
}
static void icon(int x, int y, int n) {
  const uint8_t *p = ICONS;
  for (int at = n * -576; at < 576; p++)
    for (int l = *p & 15; l >= 0; l--, at++) if (at >= 0 && *p >> 4 != C_PINK) pixel(x + at % 24, y + at / 24, *p >> 4);
}

static void blit(void) {
  static prg32_indexed_sprite_t s;
  int from = -1;
  for (int y = 0; y <= H; y++) {
    int changed = 0;
    if (y < H) {
      uint32_t h = 2166136261u;
      for (int i = 0; i < W / 8; i++) { h = (h ^ fbw[y * (W / 8) + i]) * 16777619u; h ^= h >> 15; }
      changed = blit_all || h != row_hash[y];
      row_hash[y] = h;
    }
    if (changed && from < 0) from = y;
    if (!changed && from >= 0) {
      s.pixels = FB + from * (W / 2); s.palette = pal565;
      s.width = W; s.height = (uint16_t)(y - from);
      s.frame_count = 1; s.palette_count = 16; s.bits_per_pixel = 4; s.transparent_index = -1;
      prg32_sprite_draw_indexed(0, from, &s, 0);
      from = -1;
    }
  }
  blit_all = 0;
}
