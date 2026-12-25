/* Desk accessories: Calculator, Clock, Control Panel, Puzzle, Key Caps, About. */

/* ---- Calculator: decimal fixed point, six places, up to 999,999,999 ---- */
#define UNIT 1000000
#define CALC_MAX ((int64_t)1000000000 * UNIT)
static int64_t acc, cur;
static int cdec;                              /* 0: whole part, else places typed + 1 */
static uint8_t cop, cfresh = 1, cerr;

static uint64_t udiv64(uint64_t n, uint64_t d, uint64_t *rem) {   /* no libgcc in a cartridge */
  uint64_t q = 0, r = 0;
  for (int i = 0; i < 64; i++) {
    r = r << 1 | n >> 63;
    n <<= 1; q <<= 1;
    if (r >= d) { r -= d; q |= 1; }
  }
  *rem = r;
  return q;
}
static void calc_apply(void) {
  int neg = (acc < 0) != (cur < 0);
  uint64_t a = (uint64_t)(acc < 0 ? -acc : acc), b = (uint64_t)(cur < 0 ? -cur : cur), r = 0, af, bf;
  if (cop == '+') acc += cur;
  else if (cop == '-') acc -= cur;
  else if (cop == '*') {
    uint64_t ai = udiv64(a, UNIT, &af), bi = udiv64(b, UNIT, &bf);
    if (ai * bi >= 1000000000u) { cerr = 1; return; }
    r = ai * bi * UNIT + ai * bf + af * bi + udiv64(af * bf + UNIT / 2, UNIT, &a);
    acc = neg ? -(int64_t)r : (int64_t)r;
  } else if (cop == '/') {
    if (!b) { cerr = 1; return; }
    uint64_t q = udiv64(a, b, &r);
    if (q >= 1000000000u) { cerr = 1; return; }
    for (int i = 0; i < 6; i++) { r *= 10; q = q * 10 + udiv64(r, b, &r); }
    acc = neg ? -(int64_t)q : (int64_t)q;
  } else acc = cur;
  if (acc >= CALC_MAX || acc <= -CALC_MAX) cerr = 1;
}
static void calc_key(int k) {
  if (k == KEY_ENTER) k = '=';
  k = up((char)k);
  if (k == 'C' || k == PRG32_KEY_DELETE || k == PRG32_KEY_ESCAPE) { acc = cur = 0; cdec = cop = cerr = 0; cfresh = 1; return; }
  if (cerr) return;
  if ((k >= '0' && k <= '9') || k == '.') {
    if (cfresh) { cur = 0; cdec = 0; cfresh = 0; }
    if (k == '.') { if (!cdec) cdec = 1; return; }
    int sign = cur < 0 ? -1 : 1, d = k - '0';
    if (!cdec) { if (cur * sign < CALC_MAX / 10) cur = cur * 10 + (int64_t)(sign * d) * UNIT; }
    else if (cdec <= 6) { int p = UNIT; for (int i = 0; i < cdec; i++) p /= 10; cur += sign * d * p; cdec++; }
  } else if (k == 'N') cur = -cur;
  else if (k == '+' || k == '-' || k == '*' || k == '/' || k == '=') {
    if (!cfresh || k == '=') calc_apply();
    if (k == '=' && !cop) acc = cur;
    if (!cerr) cur = acc;
    cop = k == '=' ? 0 : (uint8_t)k;
    cfresh = 1;
    cdec = 0;
  }
}
static void app_calc(int cw, int ch) {
  static const char keys[5][5] = {"CN/*", "789-", "456+", "123=", "0.  "};
  char s[24];
  if (live && ev.key) {
    int k = ev.key & PRG32_KEY_CHAR_MASK;
    if (k != ' ') { calc_key(k); ev.key = 0; }
  }
  fill(0, 0, cw, ch, C_LGREY);
  box(4, 4, cw - 8, 14, C_WHITE);
  s[0] = 0;
  if (cerr) put(s, sizeof s, "Error");
  else {
    uint64_t f, i = udiv64((uint64_t)(cur < 0 ? -cur : cur), UNIT, &f);
    uint32_t v = (uint32_t)f;
    int n;
    if (cur < 0) put(s, sizeof s, "-");
    putn(s, sizeof s, (uint32_t)i);
    int typing = cdec && !cfresh, places = 6, keep = typing ? cdec - 1 : 0;
    for (uint32_t t = v; places > keep && t % 10 == 0; t /= 10) places--;
    if (places || typing) put(s, sizeof s, ".");
    n = slen(s);
    for (int k = 0, p = UNIT / 10; k < places; k++, p /= 10) s[n++] = (char)('0' + v / (uint32_t)p % 10);
    s[n] = 0;
  }
  text(cw - 8 - text_w(s), 7, s, cerr ? C_RED : C_BLACK);
  for (int r = 0; r < 5; r++)
    for (int c = 0; c < 4; c++) {
      char k[4] = {keys[r][c], 0};
      if (k[0] == ' ') continue;
      int code = k[0];
      if (code == 'N') { k[0] = '+'; k[1] = '-'; }
      if (button(5 + c * 21, 22 + r * 16, 19, k, 0)) { calc_key(code); beep(72, 20); }
    }
}

/* ---- Clock: the console has no calendar clock, so it is set by hand ---- */
static uint32_t clock_add;                    /* seconds added to the time since power-on */
static uint32_t clock_secs(void) { return (now / 1000 + clock_add) % 86400; }
static void clock_text(char *s, int cap, int seconds) {
  uint32_t t = clock_secs();
  s[0] = 0;
  put2(s, cap, t / 3600); put(s, cap, ":"); put2(s, cap, t / 60 % 60);
  if (seconds) { put(s, cap, ":"); put2(s, cap, t % 60); }
}
static int sin60(int k) {                     /* 256 * sin(6 degrees * k) */
  static const int16_t q[16] = {0, 27, 53, 79, 104, 128, 150, 171, 190, 207, 222, 234, 243, 250, 255, 256};
  k = ((k % 60) + 60) % 60;
  int s = k >= 30 ? -1 : 1;
  k %= 30;
  return s * q[k > 15 ? 30 - k : k];
}
static void app_clock(int cw, int ch) {
  int x = cw / 2, y = 38, t = (int)clock_secs();
  char s[12];
  fill(0, 0, cw, ch, C_WHITE);
  for (int k = 0; k < 60; k++) {
    int r0 = k % 5 ? 33 : 29;
    line(x + sin60(k) * r0 / 256, y - sin60(k + 15) * r0 / 256, x + sin60(k) * 34 / 256, y - sin60(k + 15) * 34 / 256, k % 5 ? C_MGREY : C_BLACK);
  }
  const int hand[3][3] = {{t / 720 % 60, 18, C_NAVY}, {t / 60 % 60, 27, C_NAVY}, {t % 60, 29, C_RED}};
  for (int i = 0; i < 3; i++)
    for (int d = 0; d < (i == 2 ? 1 : 2); d++)
      line(x + d, y, x + d + sin60(hand[i][0]) * hand[i][1] / 256, y - sin60(hand[i][0] + 15) * hand[i][1] / 256, hand[i][2]);
  clock_text(s, sizeof s, 1);
  text_mid(0, 74, cw, s, C_BLACK);
  if (button(8, 83, 32, "Hour", 0)) clock_add += 3600;
  if (button(cw - 40, 83, 32, "Min", 0)) clock_add += 60;
}

/* ---- Control Panel ---- */
static int boot_slot = -1;                    /* the console's default slot, read when the panel opens */
static void panel_open(void) { boot_slot = prg32_cart_default_slot(); win_raise(A_PANEL); }
static void app_panel(int cw, int ch) {
  static const char pat[4][6] = {"Blue", "Grey", "Mint", "Night"}, spd[3][5] = {"Slow", "Med", "Fast"};
  int p = cfg.pattern, s = cfg.speed, d = cfg.dclick;
  fill(0, 0, cw, ch, C_WHITE);
  text(8, 9, "Desktop", C_BLACK); cfg.pattern = (uint8_t)choice(88, 7, 36, 4, p, pat[0], 6);
  text(8, 27, "Pointer", C_BLACK); cfg.speed = (uint8_t)choice(88, 25, 48, 3, s, spd[0], 5);
  text(8, 45, "Double click", C_BLACK); cfg.dclick = (uint8_t)choice(88, 43, 48, 3, d, spd[0], 5);
  if (p != cfg.pattern || s != cfg.speed || d != cfg.dclick) cfg_dirty = 1;
  if (checkbox(8, 64, "Sound", cfg.sound)) { cfg.sound ^= 1; cfg_dirty = 1; beep(72, 60); }
  fill(0, 80, cw, 1, C_BLACK);
  int on = own_slot >= 0 && boot_slot == own_slot;
  if (checkbox(8, 86, "PRG32-OS is the default cartridge", on) && own_slot >= 0) {
    /* Turned off, the default from before PRG32-OS comes back. */
    if (!on) { cfg.prev_boot = (uint8_t)(boot_slot + 1); cfg_dirty = 1; }
    if (prg32_cart_set_default_slot(on ? cfg.prev_boot - 1 : own_slot) != 0 &&
        !(on && prg32_cart_set_default_slot(-1) == 0)) alert("The console refused the change.", "");
    boot_slot = prg32_cart_default_slot();
  }
  text(8, 100, "It starts at power-on. If Setup", C_DGREY);
  text(8, 109, "opens first: Run Cartridge, PRG32-OS.", C_DGREY);
}

/* ---- Puzzle ---- */
static uint8_t tile[16];
static int puzzle_ready;
static int puzzle_move(int i) {
  int e = 0;
  while (tile[e]) e++;
  if (absi(i % 4 - e % 4) + absi(i / 4 - e / 4) != 1) return 0;
  tile[e] = tile[i];
  tile[i] = 0;
  return 1;
}
static void puzzle_shuffle(void) {
  for (int i = 0; i < 16; i++) tile[i] = (uint8_t)((i + 1) % 16);
  for (int n = 0; n < 150;) n += puzzle_move((int)(prg32_random_number(0, 15) & 15));
  puzzle_ready = 1;
}
static void app_puzzle(int cw, int ch) {
  int solved = 1;
  if (!puzzle_ready) puzzle_shuffle();
  fill(0, 0, cw, ch, C_DGREY);
  for (int i = 0; i < 16; i++) {
    int x = 4 + i % 4 * 22, y = 4 + i / 4 * 22;
    if (tile[i] != (i + 1) % 16) solved = 0;
    if (!tile[i]) continue;
    if (pressed(x, y, 22, 22)) { if (puzzle_move(i)) beep(60, 20); return; }
    char s[3] = {0};
    putn(s, sizeof s, tile[i]);
    box(x, y, 22, 22, (i % 4 + i / 4) % 2 ? C_YELLOW : C_ORANGE);
    bold_mid(x, y + 7, 21, s, C_BLACK);
  }
  if (button(20, 94, cw - 40, solved ? "Solved!" : "Shuffle", 0)) puzzle_shuffle();
}

static uint16_t inject;                       /* a key pressed on the screen */
static void app_keys(int cw, int ch) {
  fill(0, 0, cw, ch, C_LGREY);
  uint16_t k = keypad(3, 2);
  if (k) { inject = k; beep(76, 15); }
}

static uint8_t has_mouse;
static void app_about(int cw, int ch) {
  static prg32_save_caps_t caps;
  static uint32_t read_at;
  char s[40];
  if (!read_at || now - read_at > 5000) { prg32_save_caps(&caps); read_at = now | 1; }
  fill(0, 0, cw, ch, C_WHITE);
  fill(0, 0, cw, 32, C_NAVY);
  icon(8, 4, I_CHIP);
  bold_mid(30, 6, cw - 30, "PRG32-OS 1.2", C_WHITE);
  text_mid(30, 18, cw - 30, "The desktop of PRG32", C_YELLOW);
  s[0] = 0; putn(s, sizeof s, (uint32_t)cart_n); put(s, sizeof s, " cartridges stored"); row(38, "Slots", s);
  s[0] = 0; putsize(s, sizeof s, caps.app_quota > caps.app_used ? caps.app_quota - caps.app_used : 0); put(s, sizeof s, " free"); row(49, "Disk", s);
  row(60, "SD Card", sd_ok ? "ready" : "none");
  row(71, "Pointer", has_mouse ? "mouse" : prg32_input_has_analog() ? "analog stick" : "stick or keys");
  s[0] = 0; put(s, sizeof s, prg32_wifi_current_ip()); row(82, "Address", s[0] ? s : "no network");
  s[0] = 0; putn(s, sizeof s, now / 60000); put(s, sizeof s, " min"); row(93, "Running", s);
  row(104, "PRG32", "cartridge ABI 1.21");
  fill(8, 116, cw - 16, 1, C_LGREY);
  text_mid(0, 120, cw, "A cartridge for PRG32, the", C_BLACK);
  text_mid(0, 129, cw, "RISC-V console. MIT licence.", C_BLACK);
  text_mid(0, 138, cw, "github.com/riscv-prg32/PRG32", C_BLUE);
}
