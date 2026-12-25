/* The programs that use the network: Teletext, a 40-column browser for text
 * services, and the Cartridge Store. The firmware does one request at a time
 * and keeps its answer; both programs read it from there, in pieces. */
#define WURL 160                              /* longest address kept, with the NUL */
enum { N_NONE, N_PAGE, N_LIST, N_INSTALL, N_ICON };
static uint8_t net_job, net_wait, net_body;   /* running; not accepted yet; whose answer the firmware holds */

/* ---- Teletext: state ---- */
#define COLS 40
#define ROWS 18
#define LINKS 63
#define NAV_MAX 4
static uint8_t cell_ch[ROWS][COLS], cell_at[ROWS][COLS], cell_ln[ROWS][COLS];   /* letter, paper << 4 | ink, link */
static struct { uint32_t at; uint8_t len; } wlink[LINKS + 1];   /* where the address is in the page */
static char web_url[WURL], nav[NAV_MAX][WURL], web_msg[2][44];
static uint8_t nav_n, web_digits, web_ok;      /* web_ok: a page is laid out */
static uint16_t web_num;
static int web_lines;
static const struct { char name[16], land[14], url[42]; uint8_t pages; } SITE[4] = {
  {"NOS Teletekst", "Netherlands", "https://teletekst-data.nos.nl/webtekst?p=", 1},
  {"SVT Text", "Sweden", "https://www.svt.se/text-tv/", 1},
  {"ARD Text", "Germany", "https://www.ard-text.de/mobil/", 1},
  {"CBC Lite", "Canada", "https://www.cbc.ca/lite/news", 0}};

/* ---- Store: state ---- */
#define SHELF 6
static struct { char id[64], title[32], ver[16], sum[112]; uint8_t runs; } shelf[SHELF + 1];   /* the last: a search's */
static int shelf_n, shop_page = 1, shop_pages, shop_sel, shop_slot, got_slot = -1;
static char shop_msg[48];

/* ---- Requests ---- */
static void net_error(int st, char *s, int cap) {
  s[0] = 0;
  if (st > 0) { put(s, cap, st == 404 ? "There is no such page (" : "The server refused ("); putn(s, cap, (uint32_t)st); put(s, cap, ")."); }
  else if (st == PRG32_WEB_ERR_URL) put(s, cap, "That is not a web address.");
  else if (st == PRG32_WEB_ERR_CONNECT) put(s, cap, "No answer. Is the network on?");
  else if (st == PRG32_WEB_ERR_TOO_LARGE) put(s, cap, "That page is too large.");
  else if (st == PRG32_WEB_ERR_MEMORY) put(s, cap, "The console is out of memory.");
  else if (st == PRG32_WEB_ERR_SLOT) put(s, cap, "That place is not free.");
  else put(s, cap, "The answer broke off. Try again.");
}
static int installing(void) {
  if (net_job != N_INSTALL) return 0;
  alert("Wait until the cartridge", "is installed.");
  return 1;
}
static void net_begin(int job) {
  if (net_job == N_LIST && job != N_LIST) set(shop_msg, sizeof shop_msg, "Stopped. Choose Refresh.");
  net_job = (uint8_t)job; net_wait = 1; net_body = N_NONE; dirty = 1;
}

/* The answer, a byte at a time, through the file cache. */
static uint32_t rd_base;
static int rd_at, rd_n, rd_max = FILE_MAX;
static void rd_open(void) { cache_vol = -1; rd_base = 0; rd_at = rd_n = 0; }
static int getb(void) {
  if (rd_at >= rd_n) {
    rd_base += (uint32_t)rd_n;
    rd_at = 0;
    rd_n = prg32_web_read(rd_base, CACHE, (uint32_t)rd_max);
    if (rd_n <= 0) { rd_n = 0; return -1; }
  }
  return CACHE[rd_at++];
}
static int peekb(void) { int c = getb(); if (c >= 0) rd_at--; return c; }
static uint32_t rd_tell(void) { return rd_base + (uint32_t)rd_at; }

/* The nearest ASCII letter for a Unicode character; 0 for none. */
static int fold(uint32_t c) {
  static const char latin[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
  if (c < 127) return (int)c;
  if (c >= 0xC0 && c < 0x100) return latin[c - 0xC0];
  if (c == 0xA0 || (c >= 0x2000 && c <= 0x200A)) return ' ';
  if (c >= 0x2010 && c <= 0x2015) return '-';
  if (c == 0x2018 || c == 0x2019) return '\'';
  if ((c >= 0x201C && c <= 0x201E) || c == 0xAB || c == 0xBB) return '"';
  if (c == 0xB7 || c == 0x2022 || c == 0xB0) return '*';
  if (c == 0x2026) return '.';
  if (c == 0x20AC) return 'E';
  if (c == 0xA9) return 'c';
  if (c == 0xAD || (c >= 0x200B && c <= 0x200F) || c == 0xFEFF) return 0;
  return '?';
}
/* The rest of a character whose first byte is c: UTF-8, else Latin-1. */
static uint32_t utf8(int c) {
  int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC2 ? 1 : 0;
  if (c < 0xC2 || (peekb() & ~63) != 0x80) return (uint32_t)c;
  uint32_t u = (uint32_t)c & (0x3Fu >> more);
  while (more-- > 0 && (peekb() & ~63) == 0x80) u = u << 6 | (uint32_t)(getb() & 63);
  return u;
}
static int find_word(const char *w, const char *table, int stride, int n) {
  for (int i = 0; i < n; i++) if (seqi(w, table + i * stride)) return i;
  return -1;
}

/* ---- HTML to a 40-column page ----
 * One pass over the page: lines are filled word by word, and only those in
 * the window are kept. A page with a <pre> is a teletext page, and nothing
 * else of it is shown. */
static uint8_t lb_ch[COLS], lb_at[COLS], lb_ln[COLS];           /* the line being filled */
static int lb_n, lb_line, lb_blank, lb_top;
static uint8_t cur_at, cur_ln, links, is_pre, in_row;
#define TAGS_OPEN 24
static struct { uint16_t hash, nest; uint8_t at, ln; } tg[TAGS_OPEN];   /* open tags that changed ink, paper or link */
static int tg_n;

static void lb_emit(int n) {                  /* the first n cells become a line */
  int r = lb_line - lb_top;
  if (!is_pre && !n && lb_blank) return;       /* one empty line is enough */
  if (r >= 0 && r < ROWS)
    for (int i = 0; i < n; i++) { cell_ch[r][i] = lb_ch[i]; cell_at[r][i] = lb_at[i]; cell_ln[r][i] = lb_ln[i]; }
  lb_line++;
  lb_blank = !n;
}
static void lb_break(void) { lb_emit(lb_n); lb_n = 0; }
static void lb_block(void) { if (in_row) { if (lb_n && lb_ch[lb_n - 1] != ' ' && lb_n < COLS) { lb_ch[lb_n] = ' '; lb_at[lb_n] = cur_at; lb_ln[lb_n++] = 0; } } else if (lb_n) lb_break(); }
static void lb_put(int c) {
  if (!is_pre && c == ' ' && (!lb_n || lb_ch[lb_n - 1] == ' ')) return;
  if (lb_n == COLS) {
    if (is_pre) return;                        /* teletext lines are never longer */
    if (c == ' ') { lb_break(); return; }
    int k = COLS;
    while (k > 0 && lb_ch[k - 1] != ' ') k--;
    if (!k) k = COLS;                          /* a word as long as the line */
    lb_emit(k);
    lb_n = 0;
    for (int i = k; i < COLS; i++, lb_n++) { lb_ch[lb_n] = lb_ch[i]; lb_at[lb_n] = lb_at[i]; lb_ln[lb_n] = lb_ln[i]; }
  }
  lb_ch[lb_n] = (uint8_t)c; lb_at[lb_n] = cur_at; lb_ln[lb_n++] = cur_ln;
}

static int word_char(int c) { c = up((char)c); return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }
static void entity(void) {
  static const char names[][7] = {"amp", "lt", "gt", "quot", "apos", "nbsp", "euro", "szlig", "copy", "hellip",
                                  "ndash", "mdash", "lsquo", "rsquo", "ldquo", "rdquo", "middot", "bull", "laquo", "raquo"};
  static const char as[] = "&<>\"' Esc.--''\"\"**\"\"";
  char w[10] = {0};
  int n = 0, c;
  uint32_t v = 0;
  if (peekb() == '#') w[n++] = (char)getb();
  while (n < 9 && (c = peekb()) >= 0 && word_char(c)) w[n++] = (char)getb();
  if (peekb() == ';') getb();
  else if (n < 2) { lb_put('&'); for (int i = 0; i < n; i++) lb_put(w[i]); return; }
  if (w[0] == '#') {
    int hex = up(w[1]) == 'X';
    for (int i = 1 + hex; i < n; i++) { char d = up(w[i]); v = v * (hex ? 16 : 10) + (uint32_t)(d >= 'A' ? d - 'A' + 10 : d - '0'); }
    c = fold(v);
    if (c >= 32) lb_put(c);
    return;
  }
  c = find_word(w, names[0], 7, sizeof names / sizeof names[0]);
  lb_put(c >= 0 ? as[c] : n > 2 ? w[0] : '?'); /* &eacute; and the like are named after their letter */
}

/* The colour words of the services' class names, and the parts of a page
 * that are for screen readers and menus. */
static const char INKS[8][9] = {"black", "red", "green", "yellow", "blue", "magenta", "cyan", "white"};
static const uint8_t INK[8] = {C_BLACK, C_RED, C_GREEN, C_YELLOW, C_BLUE, C_PINK, C_CYAN, C_WHITE};
static const char HIDE[5][16] = {"vh", "visuallyhidden", "menuWrapper", "browse", "tt-paginatie"};
/* Order matters: skipped with what is in them; without an end tag; blocks; cells. */
enum { T_SKIP = 8, T_VOID = 16, T_LI = 16, T_TR, T_PRE, T_P, T_H1, T_H4 = T_H1 + 3, T_TD = 34 };
static const char TAG[36][11] = {"script", "style", "head", "svg", "nav", "form", "noscript", "template",
  "br", "hr", "img", "input", "meta", "link", "source", "wbr",
  "li", "tr", "pre", "p", "h1", "h2", "h3", "h4",
  "div", "ul", "ol", "table", "section", "article", "header", "footer", "main", "dt",
  "td", "th"};

static uint16_t skip_hash, skip_nest;          /* inside an element that is not shown */
static int one_tag(void) {                     /* after '<'; returns 1 when the page is complete */
  char w[16];
  int n = 0, c, close = 0, hide = 0, at = cur_at, quote;
  uint16_t hash = 7;
  uint32_t href = 0;
  int href_n = 0;
  if (peekb() == '/') { getb(); close = 1; }
  if (peekb() == '!') {                        /* a comment ends at -->, a declaration at > */
    int a = 0, b = 0;
    getb();
    if (peekb() != '-') { do c = getb(); while (c >= 0 && c != '>'); return 0; }
    while ((c = getb()) >= 0 && !(a == '-' && b == '-' && c == '>')) { a = b; b = c; }
    return 0;
  }
  if (!word_char(peekb()) || peekb() < 0) { if (!skip_hash) lb_put(close ? '/' : '<'); return 0; }
  while ((c = peekb()) >= 0 && c != '>' && c != '/' && c > ' ') {
    getb();
    hash = (uint16_t)(hash * 31 + up((char)c));
    if (n < 15) w[n++] = (char)c;
  }
  w[n] = 0;
  int t = find_word(w, TAG[0], 11, 36);
  while ((c = getb()) >= 0 && c != '>') {      /* the attributes */
    if (c <= ' ' || c == '/') continue;
    for (n = 0; c >= 0 && c != '=' && c != '>' && c > ' '; c = getb()) if (n < 15) w[n++] = (char)c;
    w[n] = 0;
    if (c == '>') break;
    if (c != '=') continue;
    c = getb();
    quote = c == '"' || c == '\'' ? c : 0;
    int is_class = seqi(w, "class");
    if (seqi(w, "href")) { href = rd_tell() - !quote; href_n = -1; }
    if (quote) c = getb();
    for (n = 0; ; c = getb()) {
      int end = c < 0 || c == (quote ? quote : '>') || (!quote && c <= ' ');
      if (is_class && (end || c <= ' ')) {     /* one class name */
        w[n] = 0;
        int paper = w[0] == 'b' && w[1] == 'g' && w[2] == '-', k = find_word(w + paper * 3, INKS[0], 9, 8);
        if (k >= 0) at = paper ? INK[k] << 4 | (at & 15) : (at & 0xF0) | INK[k];
        if (find_word(w, HIDE[0], 16, 5) >= 0) hide = 1;
        n = 0;
      } else if (is_class && n < 15) w[n++] = (char)c;
      if (end) break;
    }
    if (href_n < 0) href_n = (int)(rd_tell() - 1 - href);
    if (c == '>' && !quote) break;
  }
  if (skip_hash) {
    if (hash == skip_hash) { if (!close) skip_nest++; else if (skip_nest) skip_nest--; else skip_hash = 0; }
    return 0;
  }
  if (!close && ((t >= 0 && t < T_SKIP) || (hide && !(t >= T_SKIP && t < T_VOID)))) { skip_hash = hash; skip_nest = 0; return 0; }

  if (t == T_PRE) {
    if (close) { if (is_pre) { if (lb_n) lb_break(); return 1; } }
    else { is_pre = 1; lb_n = lb_line = lb_blank = 0; links = 0; memset(cell_ch, ' ', sizeof cell_ch); memset(cell_at, C_WHITE, sizeof cell_at); memset(cell_ln, 0, sizeof cell_ln); }
  } else if (t == T_SKIP) lb_break();          /* br */
  else if (t == T_TR) { in_row = 0; lb_block(); in_row = !close; }
  else if (t >= T_TD) { if (!close) lb_put(' '); }
  else if (t >= T_LI) {
    lb_block();
    if (t >= T_P && t <= T_H4 && !in_row && lb_line) lb_emit(0);
    if (t == T_LI && !close) { lb_put('-'); lb_put(' '); }
  }
  if (t >= T_SKIP && t < T_VOID) return 0;

  int k = tg_n - 1;                            /* the innermost open tag of this name that is kept */
  while (k >= 0 && tg[k].hash != hash) k--;
  if (close) {
    if (k >= 0 && tg[k].nest) tg[k].nest--;
    else if (k >= 0) { cur_at = tg[k].at; cur_ln = tg[k].ln; tg_n = k; }
    return 0;
  }
  int first = href_n > 0 ? (rd_base <= href ? CACHE[href - rd_base] : 0) : '#';
  int is_a = href_n > 0 && href_n < WURL && first != '#' && first != 'j';
  if (t >= T_H1 && t <= T_H4) at = (at & 0xF0) | C_YELLOW;
  if (at == cur_at && !is_a) { if (k >= 0) tg[k].nest++; return 0; }
  if (tg_n == TAGS_OPEN) return 0;
  tg[tg_n].hash = hash; tg[tg_n].nest = 0; tg[tg_n].at = cur_at; tg[tg_n++].ln = cur_ln;
  if (is_a) {
    if (at == C_WHITE && !is_pre) at = C_CYAN;
    cur_ln = 0;
    if (links < LINKS && lb_line >= lb_top - 1 && lb_line < lb_top + ROWS) { cur_ln = ++links; wlink[links].at = href; wlink[links].len = (uint8_t)href_n; }
  }
  cur_at = (uint8_t)at;
  return 0;
}

static void web_layout(int top) {
  int c;
  memset(cell_ch, ' ', sizeof cell_ch);
  memset(cell_at, C_WHITE, sizeof cell_at);
  memset(cell_ln, 0, sizeof cell_ln);
  lb_n = lb_line = tg_n = 0;
  lb_blank = 1; lb_top = top;
  cur_at = C_WHITE; cur_ln = links = is_pre = in_row = 0;
  skip_hash = 0;
  rd_open();
  while ((c = getb()) >= 0) {
    if (c == '<') { if (one_tag()) break; }
    else if (skip_hash) continue;
    else if (c == '&') entity();
    else if (c == '\n' && is_pre) lb_break();
    else if (c <= ' ') { if (c != '\r') lb_put(' '); }
    else { c = fold(utf8(c)); if (c) lb_put(c); }
  }
  if (lb_n) lb_break();
  web_lines = lb_line;
  dirty = 1;
}

/* ---- Addresses ---- */
static int starts(const char *s, const char *p) { while (*p) if (up(*s++) != up(*p++)) return 0; return 1; }
/* Which service an address belongs to, and its page number (0: none). */
static int site_of(const char *u, int *page) {
  *page = 0;
  for (int i = 0; i < 4; i++) {
    if (!SITE[i].pages || !starts(u, SITE[i].url)) continue;
    u += slen(SITE[i].url);
    for (int k = 0; k < 3 && u[k] >= '0' && u[k] <= '9'; k++) *page = *page * 10 + u[k] - '0';
    if (*page < 100) *page = 0;
    return i;
  }
  return -1;
}
/* The address of link number n, relative to the page it is on; 0 if too long. */
static int link_url(int n, char *out) {
  char h[WURL];
  int len = wlink[n].len, j = 0, e = 0;
  if (prg32_web_read(wlink[n].at, h, (uint32_t)len) != len) return 0;
  for (int i = 0; i < len && h[i] != '#'; i++) {
    h[j++] = h[i];
    if (j >= 5 && h[j - 5] == '&' && h[j - 4] == 'a' && h[j - 3] == 'm' && h[j - 2] == 'p' && h[j - 1] == ';') j -= 4;
  }
  h[j] = 0;
  out[0] = 0;
  if (!starts(h, "http://") && !starts(h, "https://")) {
    set(out, WURL, web_url);
    while (out[e] && out[e] != ':') e++;
    if (h[0] == '/' && h[1] == '/') e++;
    else {
      int host = e + 3, last;
      if (host > slen(out)) return 0;
      for (e = host; out[e] && out[e] != '/' && out[e] != '?'; e++) ;
      if (h[0] == '?') while (out[e] && out[e] != '?') e++;
      else if (h[0] != '/') {
        for (last = e; out[e] && out[e] != '?'; e++) if (out[e] == '/') last = e + 1;
        if (last == e && out[last - 1] != '/') { out[e = last] = 0; put(out, WURL, "/"); last = e + 1; }
        e = last;
      }
    }
    out[e] = 0;
  }
  if (slen(out) + j >= WURL) return 0;
  put(out, WURL, h);
  return 1;
}

static void web_load(void) {                   /* fetch web_url, keeping the scroll position */
  if (installing()) return;
  web_msg[0][0] = web_msg[1][0] = 0;
  web_digits = web_ok = 0;
  net_begin(N_PAGE);
}
static void web_go(const char *url) {
  char u[WURL];
  if (installing()) return;
  set(u, WURL, url);                           /* url may be web_url itself, or an entry of nav */
  if (web_url[0]) {
    if (nav_n == NAV_MAX) { for (int i = 1; i < NAV_MAX; i++) memcpy(nav[i - 1], nav[i], WURL); nav_n--; }
    memcpy(nav[nav_n++], web_url, WURL);
  }
  set(web_url, WURL, u);
  win[A_WEB].top = 0;
  web_load();
}
static void web_page(int page) {               /* of the service on screen */
  int now_at, s = site_of(web_url, &now_at);
  char u[WURL];
  if (s < 0 || page < 100 || page > 899) { beep(40, 100); return; }
  set(u, WURL, SITE[s].url);
  putn(u, WURL, (uint32_t)page);
  web_go(u);
}
static void web_back(void) {
  if (installing()) return;
  if (nav_n) { set(web_url, WURL, nav[--nav_n]); win[A_WEB].top = 0; web_load(); return; }
  web_url[0] = 0;
  if (net_job == N_PAGE) { prg32_web_close(); net_job = N_NONE; }
  dirty = 1;
}
/* What was typed: a page number, or an address with or without its scheme. */
static void web_typed(const char *s) {
  char u[WURL];
  if (slen(s) == 3 && s[0] >= '1' && s[0] <= '8' && s[1] >= '0' && s[1] <= '9' && s[2] >= '0' && s[2] <= '9' && web_url[0]) {
    web_page((s[0] - '0') * 100 + (s[1] - '0') * 10 + s[2] - '0');
    return;
  }
  u[0] = 0;
  if (!starts(s, "http://") && !starts(s, "https://")) put(u, WURL, "https://");
  put(u, WURL, s);
  web_go(u);
}

static void app_web(win_t *w, int cw, int ch) {
  char s[WURL];
  int page, site = site_of(web_url, &page), busy = net_job == N_PAGE;
  fill(0, 0, cw, ch, C_BLACK);
  fill(0, 0, cw, 16, C_LGREY);
  if (button(1, 1, 36, "Back", 0) && web_url[0]) { web_back(); return; }
  if (button(38, 1, 40, "Home", 0)) { web_url[0] = 0; nav_n = 0; if (busy) { prg32_web_close(); net_job = N_NONE; } return; }
  if (button(79, 1, 48, "Go to...", 0)) { ask_name(ACT_GO, V_DISK, ""); return; }
  if (site >= 0 && page) {
    if (button(130, 1, 16, "<", 0)) { web_page(page - 1); return; }
    if (button(184, 1, 16, ">", 0)) { web_page(page + 1); return; }
    s[0] = 0;
    if (web_digits) { putn(s, sizeof s, web_num); put(s, sizeof s, web_digits == 1 ? "__" : "_"); } else putn(s, sizeof s, (uint32_t)page);
    box(146, 1, 38, 14, C_BLACK);
    text_mid(146, 4, 38, s, C_YELLOW);
    text_fit(206, 4, cw - 208, SITE[site].name, C_BLACK, 0);
  } else if (web_url[0]) {
    int e = 0;
    while (web_url[e] && web_url[e] != ':') e++;
    text_fit(132, 4, cw - 134, web_url + imin(e + 3, slen(web_url)), C_BLACK, 0);
  }
  if (live) {                                  /* a page number typed on the keyboard */
    int k = ev.key & PRG32_KEY_CHAR_MASK;
    if (k == KEY_BACK && web_url[0]) { ev.key = 0; web_back(); return; }
    if (k >= '0' && k <= '9' && site >= 0) {
      ev.key = 0;
      web_num = (uint16_t)((web_digits ? web_num * 10 : 0) + k - '0');
      if (++web_digits == 3) { web_digits = 0; web_page(web_num); return; }
    }
  }
  clip_to(0, 16, cw, ch - 16);
  if (!web_url[0]) {
    text(12, 24, "TELETEXT", C_YELLOW); text(13, 24, "TELETEXT", C_YELLOW);
    text(12, 36, "Text services on the web, in 40 columns", C_CYAN);
    for (int i = 0; i < 4; i++) {
      int y = 52 + i * 18;
      if (button(12, y, 110, SITE[i].name, 0)) { set(s, sizeof s, SITE[i].url); if (SITE[i].pages) put(s, sizeof s, "100"); web_go(s); return; }
      text(132, y + 3, SITE[i].land, C_WHITE);
    }
    text(12, 130, "Type a page number, or choose Go to... for", C_GREEN);
    text(12, 140, "any address. Pages are shown as text only.", C_GREEN);
    return;
  }
  if (!web_ok) {
    text_mid(0, 60, cw, busy ? "Loading..." : web_msg[0], busy ? C_CYAN : C_YELLOW);
    if (!busy) { text_mid(0, 74, cw, web_msg[1], C_WHITE); if (button(cw / 2 - 40, 92, 80, "Try again", 1)) web_load(); }
    return;
  }
  int range = imax(0, web_lines - ROWS), go = scrollbar(cw - 10, 16, ch - 16, w->top, range);
  int top = clampi(w->top + (absi(go) == 2 ? go / 2 * (ROWS - 1) : go * 2), 0, range);
  if (live && top != w->top) { w->top = top; if (net_body == N_PAGE) web_layout(top); else web_load(); return; }
  int gx = 1, gy = 17, col = -1, row = -1;
  if (over(gx, gy, COLS * MONO, ROWS * 8)) { col = (ev.x - ox - gx) / MONO; row = (ev.y - oy - gy) / 8; }
  int on = col >= 0 ? cell_ln[row][col] : 0, last = 0;
  for (int r = 0; r < ROWS; r++)
    for (int c = 0; c < COLS; c++) {
      int x = gx + c * MONO, y = gy + r * 8, a = cell_at[r][c], ln = cell_ln[r][c], ink = a & 15;
      if (ln && ln != last) {
        int e = c;
        while (e < COLS && cell_ln[r][e] == ln) e++;
        add_hot(x, y, (e - c) * MONO, 8);
      }
      last = ln;
      if (live) continue;
      if (ln && ln == on) { ink = a >> 4 == C_WHITE ? C_WHITE : C_BLACK; a = (a >> 4 == C_WHITE ? C_NAVY : C_YELLOW) << 4; }
      if (a >> 4 != C_BLACK) fill(x, y, MONO, 8, a >> 4);
      if (cell_ch[r][c] != ' ') mono(x, y, (char)cell_ch[r][c], ink);
    }
  if (live && ev.release && held(gx, gy, COLS * MONO, ROWS * 8) && col >= 0) {
    if (on) {
      if (net_body != N_PAGE) web_load();      /* the Store used the line since: fetch the page again */
      else if (link_url(on, s)) web_go(s); else alert("That address is too long.", "");
      return;
    }
    /* A page number that is not a link still opens its page. */
    int a = col, b = col, n = 0;
    const uint8_t *l = cell_ch[row];
    while (a > 0 && l[a - 1] >= '0' && l[a - 1] <= '9') a--;
    while (b < COLS && l[b] >= '0' && l[b] <= '9') { b++; }
    if (site >= 0 && b - a == 3 && l[a] >= '1' && l[a] <= '8') { for (; a < b; a++) n = n * 10 + l[a] - '0'; web_page(n); }
  }
}

#include "png.h"
/* ---- Cartridge Store ----
 * The catalog is JSON with far more in it than a list needs. This reads the
 * top-level strings of the objects in "games", and "pagination". */
static int json_string(char *d, int cap) {     /* after the opening quote; returns its end, or -1 */
  int n = 0, c;
  while ((c = getb()) >= 0 && c != '"') {
    if (c == '\\') {
      c = getb();
      if (c == 'u') {
        uint32_t v = 0;
        for (int i = 0; i < 4; i++) { int k = up((char)getb()); v = v << 4 | (uint32_t)((k >= 'A' ? k - 'A' + 10 : k - '0') & 15); }
        c = fold(v);
      } else if (c == 'n' || c == 't' || c == 'r') c = ' ';
    } else if (c >= 0x80) c = fold(utf8(c));
    if (c >= 32 && n < cap - 1) d[n++] = (char)c;
  }
  d[n] = 0;
  return c < 0 ? -1 : n;
}
static int json_number(int c) { int v = c - '0'; while ((c = peekb()) >= '0' && c <= '9') v = clampi(v * 10 + getb() - '0', 0, 9999); return v; }
/* The catalog goes to the shelf; or, to find an icon, the id of the game called
 * pic_name goes to pic_id. Returns 1 when the catalog was complete. */
static int shop_read(int find) {
  static const char keys[8][15] = {"games", "pagination", "id", "title", "latest_version", "summary", "architectures", "pages"};
  char s[112];
  int depth = 0, c, root = -1, field = -1, key, n = find ? SHELF : 0, end = find ? SHELF + 1 : SHELF, best = 0;
  uint32_t obj = 0;                            /* a bit for each open level: an object? */
  uint8_t want = 0;                            /* the next string is a key */
  rd_open();
  if (!find) { shelf_n = 0; shop_pages = 1; }
  while ((c = getb()) >= 0) {
    int entry = root == 0 && n < end;
    if (c == '{' || c == '[') {
      if (depth == 31) return 0;
      obj = obj << 1 | (c == '{');
      depth++;
      want = c == '{';
      if (depth == 3 && entry && want) memset(&shelf[n], 0, sizeof shelf[0]);
    } else if (c == '}' || c == ']') {
      if (!depth) return 0;
      if (depth == 3 && entry && c == '}' && shelf[n].id[0]) {
        if (!find) shelf_n = ++n;
        else {
          const char *id = shelf[n].id;
          int k = slen(id);
          while (k && id[k - 1] != '.') k--;   /* org.example.the-game */
          k = imax(same_name(pic_name, shelf[n].title), same_name(pic_name, id + k));
          if (k > best) { best = k; set(pic_id, sizeof pic_id, id); }
        }
      }
      obj >>= 1;
      want = 0;
      if (!--depth) return 1;
    } else if (c == ',') want = obj & 1;
    else if (c == '"') {
      if (json_string(s, sizeof s) < 0) return 0;
      if (want) {
        want = 0;
        key = find_word(s, keys[0], 15, 8);
        if (depth == 1) root = key;
        if (depth == 2 || depth == 3) field = key;
      } else if (depth == 3 && entry) {
        if (field == 2 && slen(s) < 64) set(shelf[n].id, 64, s);
        if (field == 3) set(shelf[n].title, 32, s);
        if (field == 4 && slen(s) < 16) set(shelf[n].ver, 16, s);
        if (field == 5) set(shelf[n].sum, sizeof shelf[0].sum, s);
      } else if (depth == 4 && entry && field == 6 && seqi(s, "esp32c6")) shelf[n].runs = 1;
    } else if (c >= '0' && c <= '9') {
      int v = json_number(c);
      if (!find && depth == 2 && root == 1 && field == 7) shop_pages = imax(1, v);
    }
  }
  return 0;
}
static void shop_load(int page) {
  if (installing()) return;
  shop_page = page;
  shelf_n = shop_sel = 0;
  got_slot = -1;
  set(shop_msg, sizeof shop_msg, "Reading the catalog...");
  net_begin(N_LIST);
}
static void shop_open(void) { win_raise(A_STORE); if (!shelf_n && net_job != N_LIST && net_job != N_INSTALL) shop_load(shop_page); }
static void shop_get(int to_card) {
  shop_slot = PRG32_STORE_TO_CARD;
  if (installing()) return;
  if (!to_card) {
    int i = 0;
    scan_carts();
    for (shop_slot = 0; i < cart_n && cart_slot[i] == shop_slot; i++) shop_slot++;
    if (shop_slot >= slot_n) { alert("Every slot is in use. Free one in", "the console's Setup."); return; }
  }
  got_slot = -1;
  set(shop_msg, sizeof shop_msg, "Installing...");
  net_begin(N_INSTALL);
}
/* Proportional text in at most `lines` lines, broken at spaces. */
static void paragraph(int x, int y, int w, int lines, const char *s, int c) {
  while (lines-- > 0 && *s) {
    int n = 0, sp = 0, tw = 0;
    char t[64];
    while (s[n] && n < 63 && (tw += glyph_w[glyph(s[n])]) <= w) { if (s[n] == ' ') sp = n; n++; }
    if (s[n] && sp) n = sp;
    for (int i = 0; i < n; i++) t[i] = s[i];
    t[n] = 0;
    text(x, y, t, c);
    s += imax(n, 1);
    while (*s == ' ') s++;
    y += 9;
  }
}
static void launch(int slot);
static void app_store(int cw, int ch) {
  char s[40];
  int busy = net_job == N_LIST || net_job == N_INSTALL;
  fill(0, 0, cw, ch, C_WHITE);
  fill(0, 0, cw, 17, C_NAVY);
  s[0] = 0; put(s, sizeof s, "Page "); putn(s, sizeof s, (uint32_t)shop_page);
  if (shop_pages) { put(s, sizeof s, " of "); putn(s, sizeof s, (uint32_t)shop_pages); }
  text(6, 5, s, C_WHITE);
  if (button(cw - 100, 1, 20, "<", 0) && shop_page > 1) { shop_load(shop_page - 1); return; }
  if (button(cw - 79, 1, 20, ">", 0) && shop_page < shop_pages) { shop_load(shop_page + 1); return; }
  if (button(cw - 58, 1, 56, "Refresh", 0)) { shop_load(shop_page); return; }
  for (int i = 0; i < shelf_n; i++) {
    int w = cw / 2, x = i % 2 * w, y = 18 + i / 2 * 27, on = i == shop_sel;
    if (pressed(x, y, w, 27) && net_job != N_INSTALL) { shop_sel = i; got_slot = -1; shop_msg[0] = 0; }
    if (on) fill(x, y, w, 27, C_BLUE);
    cart_icon(x + 4, y + 1, 0, shelf[i].id);
    paragraph(x + 32, y + 5, w - 34, 2, shelf[i].title, on ? C_WHITE : C_BLACK);
  }
  fill(0, 99, cw, 1, C_BLACK);
  if (shelf_n) {
    paragraph(6, 103, cw - 12, 3, shelf[shop_sel].sum, C_BLACK);
    text(cw - 6 - text_w(shelf[shop_sel].ver), 133, shelf[shop_sel].ver, C_DGREY);
  }
  text_fit(6, 133, cw - 60, shop_msg, busy || got_slot >= 0 ? C_DGREEN : C_RED, 0);
  if (busy || !shelf_n) return;
  if (!shelf[shop_sel].runs) { text(6, 146, "Not for this console.", C_RED); return; }
  if (got_slot >= 0) { if (button(cw - 60, ch - 18, 54, "Run", 1)) launch(got_slot); return; }
  if (sd_ok && button(6, ch - 18, 100, "Put on SD card", 0)) { shop_get(1); return; }
  if (button(cw - 72, ch - 18, 66, "Install", 1)) shop_get(0);
}

/* ---- Once a frame ---- */
static void net_done(int st) {
  int job = net_job;
  net_job = N_NONE;
  net_body = st >= 0 ? (uint8_t)job : N_NONE;
  dirty = 1;
  if (job == N_ICON) {
    if (st < 0) { pic_key = 0; pic_wait = now + 30000; }   /* no network: later */
    else if (st == 200 && !pic_id[0] && (shop_read(1), pic_id[0])) net_begin(N_ICON);
    else pic_done(st == 200 && pic_id[0]);
    return;
  }
  if (job == N_PAGE) {
    if (st == 200) {
      char u[WURL];
      if (prg32_web_url(u, WURL) > 0) set(web_url, WURL, u);
      web_layout(win[A_WEB].top);
      int top = clampi(win[A_WEB].top, 0, imax(0, web_lines - ROWS));
      if (top != win[A_WEB].top) web_layout(win[A_WEB].top = top);
      web_ok = web_lines > 0;
      if (web_ok) return;
      set(web_msg[0], sizeof web_msg[0], "There is no text on that page.");
      return;
    }
    net_error(st, web_msg[0], sizeof web_msg[0]);
    set(web_msg[1], sizeof web_msg[1], web_url);
    return;
  }
  if (job == N_LIST) {
    shop_msg[0] = 0;
    if (st != 200) net_error(st, shop_msg, sizeof shop_msg);
    else if (!shop_read(0) && !shelf_n) set(shop_msg, sizeof shop_msg, "The Store's answer makes no sense.");
    else if (!shelf_n) set(shop_msg, sizeof shop_msg, "The Store is empty.");
    return;
  }
  if (st == 200) {
    set(shop_msg, sizeof shop_msg, "Installed ");
    if (shop_slot < 0) put(shop_msg, sizeof shop_msg, "on the SD card.");
    else { put(shop_msg, sizeof shop_msg, "in cart"); putn(shop_msg, sizeof shop_msg, (uint32_t)shop_slot); put(shop_msg, sizeof shop_msg, "."); got_slot = shop_slot; }
    scan_carts();
    scan_sd(0);
    beep(79, 60);
    return;
  }
  net_error(st, shop_msg, sizeof shop_msg);
  if (st == PRG32_WEB_ERR_CARTRIDGE) {
    char t[32];
    int n = prg32_web_read(0, t, sizeof t - 1);
    t[clampi(n, 0, sizeof t - 1)] = 0;
    set(shop_msg, sizeof shop_msg, "Not installed: ");
    put(shop_msg, sizeof shop_msg, t);
  }
}
static void net_poll(void) {
  int st;
  if (net_job == N_NONE) {
    /* An icon can wait: not while Teletext still needs its page. */
    if (pic_key && (int32_t)(now - pic_wait) >= 0 && !(net_body == N_PAGE && win[A_WEB].open)) net_begin(N_ICON);
    return;
  }
  if (net_wait) {
    char u[WURL];
    if (net_job == N_PAGE) st = prg32_web_get(web_url);
    else if (net_job == N_INSTALL) st = prg32_store_install(shelf[shop_sel].id, shelf[shop_sel].ver, shop_slot);
    else {
      set(u, sizeof u, "store:/api/games");
      if (net_job == N_LIST) { put(u, sizeof u, "?limit=6&page="); putn(u, sizeof u, (uint32_t)shop_page); }
      else if (pic_id[0]) { put(u, sizeof u, "/"); put(u, sizeof u, pic_id); put(u, sizeof u, "/icon"); }
      else {
        put(u, sizeof u, "?limit=20&q=");
        for (const char *s = pic_name; *s; s++) { put(u, sizeof u, "%"); puthex(u, sizeof u, (uint8_t)*s, 2); }
      }
      st = prg32_web_get(u);
    }
    if (st == PRG32_WEB_ERR_BUSY) return;      /* the one before is still winding down: next frame */
    net_wait = 0;
    if (st != 0) net_done(st);
    return;
  }
  st = prg32_web_status();
  if (st != 0) net_done(st);
}
