/* Cartridge icons: a PNG reader, and the few icons kept in memory.
 *
 * A cartridge's icon is a PNG of any size. It is read straight from the slot,
 * or from the web answer for a game of the Store, and averaged down to 24x24
 * in the desktop's colours. The reader has no memory of its own: the last 32 KB unpacked, which a PNG may
 * refer back to, go over the framebuffer (every frame is painted anew), and
 * the tables go into the upper part of the file cache. */
#define PNG_MAX 512                           /* pixels a side */
#define PNG_INPUT 4096                        /* bytes of the cache left for reading */
static struct png_t {
  uint16_t lit_n[16], lit[288], dist_n[16], dist[32];   /* Huffman codes: how many of each length; symbols */
  uint32_t sum[24][4];                        /* red, green, blue (times alpha), alpha */
  uint8_t len[320], pal[256][4], left[4], row[PNG_MAX * 4];
  uint32_t bits, chunk, at;                   /* bits read ahead; bytes left in the IDAT; bytes unpacked */
  int nbits, w, h, depth, type, bpp, stride, x, y, filter, bad;
  uint8_t *out;
} *z;
typedef char png_fits[sizeof(struct png_t) <= FILE_MAX - PNG_INPUT ? 1 : -1];
#define WINDOW ((uint8_t *)&vram)
typedef char png_window[sizeof vram >= 32768 ? 1 : -1];

static uint32_t be32(void) { uint32_t v = 0; for (int i = 0; i < 4; i++) v = v << 8 | (uint32_t)(getb() & 255); return v; }
static void png_skip(uint32_t n) { while (n-- && getb() >= 0) ; }
static int png_bits(int n) {
  while (z->nbits < n) {
    while (!z->chunk && !z->bad) {             /* the data may come in several chunks */
      be32();
      z->chunk = be32();
      if (be32() != 0x49444154) z->bad = 1;
    }
    int c = z->bad ? -1 : getb();
    if (c < 0) { z->bad = 1; return 0; }
    z->chunk--;
    z->bits |= (uint32_t)c << z->nbits;
    z->nbits += 8;
  }
  int v = (int)(z->bits & ((1u << n) - 1));
  z->bits >>= n;
  z->nbits -= n;
  return v;
}

/* One row of 24 is full: average it. */
static void png_flush(int y) {
  for (int x = 0; x < 24; x++) {
    uint32_t *s = z->sum[x], a = s[3];
    int d, c = C_PINK;                         /* transparent, so the colour itself becomes red */
    if (a >= (uint32_t)(((x + 1) * z->w + 23) / 24 - (x * z->w + 23) / 24) * (uint32_t)(((y + 1) * z->h + 23) / 24 - (y * z->h + 23) / 24) * 128) {
      c = nearest((int)(s[0] / a), (int)(s[1] / a), (int)(s[2] / a), &d);
      if (c == C_PINK) c = C_RED;
    }
    pset(z->out + y * 12, x, c);
  }
  memset(z->sum, 0, sizeof z->sum);
}
static void png_line(void) {
  for (int x = 0; x < z->w; x++) {
    const uint8_t *p = z->row + x * z->bpp;
    int a = 255;
    if (z->type == 3) {
      p = z->pal[z->row[x * z->depth >> 3] >> (8 - z->depth - (x * z->depth & 7)) & ((1 << z->depth) - 1)];
      a = p[3];
    } else if (z->type == 6) a = p[3];
    uint32_t *s = z->sum[x * 24 / z->w];
    for (int i = 0; i < 3; i++) s[i] += (uint32_t)(p[i] * a);
    s[3] += (uint32_t)a;
  }
  int y = z->y++ * 24 / z->h;
  if (z->y * 24 / z->h != y) png_flush(y);
}
/* The next byte unpacked: a filter type, or a byte of the row. */
static void png_byte(int c) {
  WINDOW[z->at++ & 32767] = (uint8_t)c;
  if (z->y >= z->h) return;
  int i = z->x++ - 1;
  if (i < 0) { z->filter = c; memset(z->left, 0, 4); return; }
  int a = i >= z->bpp ? z->row[i - z->bpp] : 0, b = z->row[i], k = i % z->bpp, d = z->left[k], p = 0;
  z->left[k] = (uint8_t)b;                     /* above now, above left for the next pixel */
  if (z->filter == 1) p = a;
  if (z->filter == 2) p = b;
  if (z->filter == 3) p = (a + b) / 2;
  if (z->filter == 4) { int pa = absi(b - d), pb = absi(a - d), pc = absi(a + b - 2 * d); p = pa <= pb && pa <= pc ? a : pb <= pc ? b : d; }
  z->row[i] = (uint8_t)(c + p);
  if (z->x > z->stride) { z->x = 0; png_line(); }
}

/* ---- Inflate (RFC 1951) ---- */
static void huff_make(uint16_t *count, uint16_t *symbol, const uint8_t *len, int n) {
  uint16_t at[16];
  memset(count, 0, 32);
  for (int i = 0; i < n; i++) count[len[i]]++;
  at[1] = count[0] = 0;
  for (int i = 1; i < 15; i++) at[i + 1] = (uint16_t)(at[i] + count[i]);
  for (int i = 0; i < n; i++) if (len[i]) symbol[at[len[i]]++] = (uint16_t)i;
}
static int huff_read(const uint16_t *count, const uint16_t *symbol, int size) {
  int code = 0, first = 0, index = 0;
  for (int l = 1; l < 16; l++) {
    code |= png_bits(1);
    int n = count[l];
    if (code - first < n) { index += code - first; if (index < size) return symbol[index]; break; }
    index += n;
    first = (first + n) << 1;
    code <<= 1;
  }
  z->bad = 1;
  return 0;
}
static int lit_read(void) { return huff_read(z->lit_n, z->lit, 288); }
static void inflate(void) {
  static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
  int last = 0;
  png_bits(16);
  while (!last && !z->bad && z->y < z->h) {
    last = png_bits(1);
    int kind = png_bits(2), n = 288, nd = 30;
    if (kind == 3) z->bad = 1;
    if (!kind) {                               /* stored as it is */
      png_bits(z->nbits & 7);
      n = png_bits(16);
      png_bits(16);
      while (n-- > 0 && !z->bad) png_byte(png_bits(8));
      continue;
    }
    if (kind == 1) for (int i = 0; i < 318; i++) z->len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : i < 288 ? 8 : 5;
    else {
      n = png_bits(5) + 257; nd = png_bits(5) + 1;
      int nc = png_bits(4) + 4;
      memset(z->len, 0, 19);
      for (int i = 0; i < nc; i++) z->len[order[i]] = (uint8_t)png_bits(3);
      huff_make(z->lit_n, z->lit, z->len, 19);
      for (int i = 0; i < n + nd && !z->bad;) {
        int s = lit_read(), rep = 1, v = s;
        if (s == 16) { v = i ? z->len[i - 1] : 0; rep = 3 + png_bits(2); }
        if (s > 16) { v = 0; rep = s == 17 ? 3 + png_bits(3) : 11 + png_bits(7); }
        while (rep-- && i < n + nd) z->len[i++] = (uint8_t)v;
      }
      if (n > 288 || nd > 30) z->bad = 1;
    }
    if (z->bad) return;
    huff_make(z->lit_n, z->lit, z->len, n);
    huff_make(z->dist_n, z->dist, z->len + n, nd);
    while (!z->bad && z->y < z->h) {
      int s = lit_read();
      if (s < 256) { png_byte(s); continue; }
      if (s == 256) break;
      s -= 257;                                /* a copy: lengths and distances grow by powers of two */
      int e = s < 8 || s == 28 ? 0 : (s >> 2) - 1, len = s == 28 ? 258 : s < 8 ? s + 3 : ((4 + (s & 3)) << e) + 3;
      len += png_bits(e);
      s = huff_read(z->dist_n, z->dist, 32);
      e = s < 4 ? 0 : (s >> 1) - 1;
      uint32_t dist = (uint32_t)(s < 4 ? s + 1 : ((2 + (s & 1)) << e) + 1);
      dist += (uint32_t)png_bits(e);
      if (dist > z->at) z->bad = 1;
      while (len-- && !z->bad) png_byte(WINDOW[(z->at - dist) & 32767]);
    }
  }
}

/* Read the web answer, or a slot's icon, into 24x24 pixels of 4 bits; C_PINK is transparent. */
static int pic_slot = -1;                     /* the wanted icon's slot; -1: in the Store */
static int png_read(uint8_t *out) {
  rd_open();
  rd_slot = pic_slot;
  rd_max = PNG_INPUT;
  z = (struct png_t *)(cache_mem + PNG_INPUT / 4);
  memset(z, 0, sizeof *z);
  z->out = out;
  blit_all = dirty = 1;
  if (be32() != 0x89504E47) z->bad = 1;
  png_skip(12);
  z->w = (int)be32(); z->h = (int)be32();
  z->depth = getb(); z->type = getb();
  int more = getb() | getb() | getb();         /* interlaced, or what does not exist */
  png_skip(4);
  z->bpp = z->type == 3 ? 1 : z->type == 2 ? 3 : 4;
  if (more || z->w < 24 || z->w > PNG_MAX || z->h < 24 || z->h > PNG_MAX || (z->type == 3 ? z->depth < 1 || z->depth > 8 : z->depth != 8 || (z->type != 2 && z->type != 6))) z->bad = 1;
  else z->stride = z->type == 3 ? (z->w * z->depth + 7) / 8 : z->w * z->bpp;
  for (int i = 0; i < 256; i++) z->pal[i][3] = 255;
  while (!z->bad) {
    uint32_t n = be32(), t = be32();
    if (t == 0x49444154) { z->chunk = n; inflate(); break; }
    if (peekb() < 0 || n > 1 << 20) z->bad = 1;
    if (t == 0x504C5445) for (int i = 0; n && i < 768; i++, n--) z->pal[i / 3][i % 3] = (uint8_t)getb();
    if (t == 0x74524E53) for (int i = 0; n && i < 256; i++, n--) z->pal[i][3] = (uint8_t)getb();
    png_skip(n + 4);
  }
  rd_max = FILE_MAX;
  rd_slot = -1;
  return !z->bad && z->y == z->h;
}

/* ---- The icons kept ----
 * Drawing asks for them, one at a time, and net_poll() gets what was asked
 * for: from its slot at once, from the Store when nothing else uses the line. */
#define PICS 16                               /* as many as the largest window shows */
#define PIC_HOLD 900                          /* ms the front window's icons count as newer */
static struct { uint32_t key, seen; uint8_t ok, px[288]; } pics[PICS];
static char pic_id[64];                       /* the wanted icon's id in the Store */
static uint32_t pic_key, pic_wait;            /* 0: nothing wanted; no request before then */
static int pic_at;                            /* its place in pics */
static uint8_t pic_front;                     /* the front window asked */

static void cart_icon(int x, int y, int slot, const char *name) {   /* name: in the Store, the id */
  uint32_t key = (uint32_t)slot;
  if (muted) return;
  for (const char *s = name; *s; s++) key = key * 33 + (uint8_t)*s;
  key |= 1;
  int old = 0;
  for (int i = 0; i < PICS; i++) {
    if (pics[i].key == key) {
      pics[i].seen = now + (hot_on ? PIC_HOLD : 0);
      if (pics[i].ok) picture(x, y, 24, 24, pics[i].px, 12, C_PINK); else icon(x, y, I_CART);
      return;
    }
    if (pics[i].seen < pics[old].seen) old = i;
  }
  icon(x, y, I_CART);
  /* The front window, drawn last, goes before the others, and a slot, which
   * takes no time, before the Store. An icon replaces the one not drawn for
   * longest: never one of the front window, and only for the front window one
   * that is on the screen behind it. */
  if ((pic_key && (net_job == N_ICON || pic_slot >= 0 || (slot < 0 && (pic_front || !hot_on)))) || (pics[old].key && (int32_t)(now - pics[old].seen) < (hot_on ? 0 : 1000))) return;
  pic_key = key;
  pic_at = old;
  pic_front = (uint8_t)hot_on;
  pic_slot = slot;
  set(pic_id, sizeof pic_id, name);
}
static void pic_done(int found) {              /* the answer is the icon, or there is none */
  pics[pic_at].ok = (uint8_t)(found && png_read(pics[pic_at].px));
  pics[pic_at].key = pic_key;
  pics[pic_at].seen = now + (pic_front ? PIC_HOLD : 0);
  pic_key = 0;
}
