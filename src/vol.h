/* Volumes. CART: the console's cartridge slots (list and run). DISK: up to
 * eight documents in this cartridge's save memory, slots 1..8; slot 0 holds
 * the settings and the directory. SD: the microSD card, that is the
 * cartridges of PRG32/CARTS (V_CARD, list and run) and then the documents of
 * this cartridge's own folder. */
enum { V_CART, V_DISK, V_SD, V_ROM, V_CARD };
enum { K_TEXT, K_PICTURE, K_CART, K_SOUND, K_DATA };
#define SD_FILES 32
#define CARD_CARTS 32
#define DISK_FILES 8
#define NAME_MAX PRG32_SD_NAME_MAX            /* one naming rule for both volumes */
#define SETTINGS_SCHEMA 0x50334F31u           /* "P3O1" */
#define FILE_MAX 12000                        /* bytes read or written in one piece */

typedef struct { char name[NAME_MAX]; uint32_t size; } fent;
static struct {
  uint8_t pattern, speed, dclick, sound;
  uint8_t prev_boot, spare[3];                /* default slot + 1 before PRG32-OS became it */
  fent disk[DISK_FILES];                      /* size 0: free */
} cfg;
static uint8_t cfg_dirty;
static uint32_t cfg_retry;
static fent sdf[SD_FILES], sdc[CARD_CARTS];   /* documents; cartridges, long names cut */
static int sd_n, sdc_n, sd_ok;
static char cart_name[PRG32_CART_SLOT_COUNT_MAX][24];
static uint8_t cart_slot[PRG32_CART_SLOT_COUNT_MAX];
static int cart_n, slot_n, own_slot = -1;

static const char README[] =
  "Welcome to PRG32-OS\n\n"
  "PRG32-OS is a small graphical desktop for the PRG32 console. It is a cartridge that runs on top of the PRG32 firmware.\n\n"
  "POINTER\nMove it with a USB mouse, the stick or the arrow keys. Click with the left button, A or Space. "
  "Open with a double click, the right button, B or Enter. Tab jumps to the next control. "
  "Drag a window by its title bar and resize it by its lower right corner. The boxes on the right of the bar minimize it to the bottom of the screen and maximize it. Ctrl+T brings up the next one.\n\n"
  "CARTRIDGES\nThe Cartridges window shows the console's slots. Open one to run it: it replaces PRG32-OS. "
  "To come back, hold A+B+Down for two seconds. The console restarts: if Setup opens, choose Run Cartridge, then PRG32-OS.\n\n"
  "DISK\nEight documents of up to 12 KB in the console's save memory. They stay when the power goes.\n\n"
  "SD CARD\nThe cartridges of the microSD card, in PRG32/CARTS: open one to run it. After them, the documents of PRG32-OS's own folder, "
  "PRG32/DATA/org.riscv-prg32.prg32os. Copy files to both with a computer. View, Refresh finds a card you just inserted.\n\n"
  "CARTRIDGE STORE\nThe games of the PRG32 Cartridge Store. Install puts one in an empty slot, or on the card.\n\n"
  "TELETEXT\nText services on the web, in 40 columns. Type three digits for a page, choose a link, or Go to... for any address.\n\n"
  "Text, BMP pictures, cartridges, WAV and MOD sounds open in the Viewer; anything else is shown in hexadecimal.\n";

/* The one file window: every reader asks fptr() for the bytes it needs. */
static uint32_t cache_mem[(FILE_MAX + 3) / 4];
#define CACHE ((uint8_t *)cache_mem)
static int cache_vol = -1, cache_idx, cache_len;
static uint32_t cache_off;

static int ends(const char *s, const char *e) { int a = slen(s), b = slen(e); return a > b && seqi(s + a - b, e); }
static int kind_of(const char *n) {
  static const char ext[][8] = {".TXT", ".MD", ".CSV", ".LOG", ".JSON", ".C", ".H", ".S", ".PY", ".INI", ".XML", ".HTM", ".HTML"};
  for (unsigned i = 0; i < sizeof ext / sizeof ext[0]; i++) if (ends(n, ext[i])) return K_TEXT;
  if (ends(n, ".BMP")) return K_PICTURE;
  if (ends(n, ".PRG32")) return K_CART;
  if (ends(n, ".WAV") || ends(n, ".MOD")) return K_SOUND;
  return K_DATA;
}
static int name_ok(const char *s) {
  if (!*s || *s == '.') return 0;
  for (; *s; s++) {
    char c = up(*s);
    if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')) return 0;
  }
  return 1;
}

/* Settings are written when they change, at most once a second (the
 * firmware refuses faster writes, to spare the flash). */
static void cfg_flush(uint32_t now) {
  if (!cfg_dirty || (int32_t)(now - cfg_retry) < 0) return;
  if (prg32_save_write(0, SETTINGS_SCHEMA, &cfg, sizeof cfg) == 0) cfg_dirty = 0;
  cfg_retry = now + 1100;
}

static void scan_carts(void) {
  static prg32_cart_info_t info;
  cart_n = slot_n = 0;
  own_slot = -1;
  for (int s = 0; s < PRG32_CART_SLOT_COUNT_MAX; s++) {
    if (prg32_cart_get_slot_info((uint8_t)s, &info) != 0) break;   /* fewer slots on this console */
    slot_n = s + 1;
    if (info.loaded) own_slot = s;
    if (!info.stored) continue;
    set(cart_name[cart_n], sizeof cart_name[0], info.name[0] ? info.name : info.slot_name);
    cart_slot[cart_n++] = (uint8_t)s;
  }
}
/* mount: also look for a card inserted since the console started. */
static void scan_sd(int mount) {
  static char name[PRG32_CART_CARD_NAME_MAX];
  sd_n = sdc_n = 0;
  if (mount) prg32_cart_card_list(0, name, sizeof name);
  sd_ok = prg32_sd_available();
  while (sd_ok && sdc_n < CARD_CARTS) {
    int size = prg32_cart_card_list((uint32_t)sdc_n, name, sizeof name);
    if (size < 0) break;
    set(sdc[sdc_n].name, NAME_MAX, name);
    sdc[sdc_n++].size = (uint32_t)size;
  }
  while (sd_ok && sd_n < SD_FILES) {
    int size = prg32_sd_list((uint32_t)sd_n, sdf[sd_n].name, NAME_MAX);
    if (size < 0) break;
    sdf[sd_n++].size = (uint32_t)size;
  }
}
static void vol_init(void) {
  prg32_save_info_t info;
  if (prg32_save_info(0, &info) != 0 || info.schema != SETTINGS_SCHEMA || info.size != sizeof cfg ||
      prg32_save_read(0, &cfg, sizeof cfg) != (int)sizeof cfg) {
    memset(&cfg, 0, sizeof cfg);
    cfg.speed = 1; cfg.dclick = 1; cfg.sound = 1;
  }
  /* The saves are the truth: a document is written before the directory, so
   * a power cut can leave one without a name. */
  for (int i = 0; i < DISK_FILES; i++) {
    int size = prg32_save_size((uint32_t)i + 1);
    cfg.disk[i].name[NAME_MAX - 1] = 0;
    if (size > 0 && !name_ok(cfg.disk[i].name)) {
      set(cfg.disk[i].name, NAME_MAX, "RESCUED");
      putn(cfg.disk[i].name, NAME_MAX, (uint32_t)i + 1);
      cfg_dirty = 1;
    }
    cfg.disk[i].size = size > 0 ? (uint32_t)size : 0;
  }
  scan_carts();
  scan_sd(0);
}

/* Directory order: the DISK lists the read-only README first. */
static int vol_count(int v) {
  if (v == V_CART) return cart_n;
  if (v == V_SD) return sdc_n + sd_n;
  int n = 1;
  for (int i = 0; i < DISK_FILES; i++) n += cfg.disk[i].size != 0;
  return n;
}
static int disk_index(int item) {                        /* item 1.. to a disk entry */
  for (int i = 0; i < DISK_FILES; i++) if (cfg.disk[i].size && --item == 0) return i;
  return -1;
}
typedef struct { int vol, idx; } fref;                   /* idx: slot, disk entry or card entry */
static fref vol_ref(int v, int item) {
  fref f = {v, item};
  if (v == V_CART) f.idx = item >= 0 && item < cart_n ? cart_slot[item] : -1;
  else if (v == V_DISK) { if (item == 0) f.vol = V_ROM; else f.idx = disk_index(item); }
  else if (v == V_SD) { if (item < sdc_n) f.vol = V_CARD; else f.idx = item - sdc_n; }
  return f;
}
static const char *file_name(fref f) {
  if (f.idx < 0) return "";
  if (f.vol == V_ROM) return "README.TXT";
  if (f.vol == V_DISK) return cfg.disk[f.idx].name;
  if (f.vol == V_SD) return sdf[f.idx].name;
  if (f.vol == V_CARD) return f.idx < sdc_n ? sdc[f.idx].name : "";
  for (int i = 0; i < cart_n; i++) if (cart_slot[i] == f.idx) return cart_name[i];
  return "";
}
static uint32_t file_size(fref f) {
  if (f.idx < 0) return 0;
  return f.vol == V_ROM ? sizeof README - 1 : f.vol == V_DISK ? cfg.disk[f.idx].size : f.vol == V_SD ? sdf[f.idx].size : f.vol == V_CARD && f.idx < sdc_n ? sdc[f.idx].size : 0;
}

/* Up to want bytes of a file from off; *got says how many are there. */
static const uint8_t *fptr(fref f, uint32_t off, int want, int *got) {
  uint32_t size = file_size(f);
  *got = 0;
  if (off >= size) return CACHE;
  if (want > FILE_MAX) want = FILE_MAX;
  if (off + (uint32_t)want > size) want = (int)(size - off);
  if (f.vol == V_ROM) { *got = want; return (const uint8_t *)README + off; }
  if (cache_vol != f.vol || cache_idx != f.idx || off < cache_off || off + (uint32_t)want > cache_off + (uint32_t)cache_len) {
    cache_vol = -1;
    cache_len = 0;
    if (f.vol == V_DISK) {
      cache_off = 0;
      cache_len = prg32_save_read((uint32_t)f.idx + 1, CACHE, FILE_MAX);
    } else {
      int h = prg32_sd_open(sdf[f.idx].name, PRG32_SD_READ);
      if (h < 0) return CACHE;
      cache_off = off & ~511u;
      if (off + (uint32_t)want > cache_off + FILE_MAX) cache_off = off;
      cache_len = prg32_sd_seek(h, cache_off) < 0 ? -1 : prg32_sd_read(h, CACHE, FILE_MAX);
      prg32_sd_close(h);
    }
    if (cache_len <= 0) { cache_len = 0; return CACHE; }
    cache_vol = f.vol;
    cache_idx = f.idx;
  }
  int have = (int)(cache_off + (uint32_t)cache_len - off);
  *got = clampi(want, 0, imax(have, 0));
  return CACHE + (off - cache_off);
}

/* Save a whole document, replacing one of the same name. 0, or a negative
 * PRG32_SAVE_ERR_* / PRG32_SD_ERR_* value. */
static int file_find(int v, const char *name) {
  for (int i = 0; i < (v == V_DISK ? DISK_FILES : sd_n); i++)
    if (v == V_DISK ? cfg.disk[i].size && seqi(cfg.disk[i].name, name) : seqi(sdf[i].name, name)) return i;
  return -1;
}
static int file_save(int v, const char *name, const uint8_t *data, int size) {
  int rc;
  cache_vol = -1;
  if (v == V_DISK) {
    int i = file_find(v, name);
    for (int k = 0; i < 0 && k < DISK_FILES; k++) if (!cfg.disk[k].size) i = k;
    if (i < 0) return PRG32_SAVE_ERR_FULL;
    rc = prg32_save_write((uint32_t)i + 1, 1, data, (uint32_t)size);
    if (rc != 0) return rc;
    set(cfg.disk[i].name, NAME_MAX, name);
    cfg.disk[i].size = (uint32_t)size;
    cfg_dirty = 1;
    return 0;
  }
  int h = prg32_sd_open(name, PRG32_SD_WRITE);
  if (h < 0) return h;
  rc = prg32_sd_write(h, data, (uint32_t)size);
  int end = prg32_sd_close(h);
  scan_sd(0);
  return rc < 0 ? rc : end < 0 ? end : 0;
}
static int file_delete(fref f) {
  int rc;
  cache_vol = -1;
  if (f.vol == V_DISK) {
    rc = prg32_save_delete((uint32_t)f.idx + 1);
    if (rc < 0) return rc;
    cfg.disk[f.idx].size = 0;
    cfg.disk[f.idx].name[0] = 0;
    cfg_dirty = 1;
    return 0;
  }
  rc = prg32_sd_delete(sdf[f.idx].name);
  scan_sd(0);
  return rc < 0 ? rc : 0;
}
static const char *err_text(int v, int rc) {
  if (v == V_DISK) {
    if (rc == PRG32_SAVE_ERR_BUSY) return "Saved a moment ago. Wait a second.";
    if (rc == PRG32_SAVE_ERR_FULL || rc == PRG32_SAVE_ERR_QUOTA) return "The disk is full.";
    return "The disk could not be used.";
  }
  if (rc == PRG32_SD_ERR_UNAVAILABLE) return "There is no SD card.";
  if (rc == PRG32_SD_ERR_FULL) return "The SD card is full.";
  if (rc == PRG32_SD_ERR_NAME) return "The card refuses that name.";
  return "The SD card could not be used.";
}
