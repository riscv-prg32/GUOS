/* Freestanding helpers. Portable cartridges have no libc, no heap, no libgcc
 * (so no 64-bit '/' or '%') and no relocations: a static table must never
 * hold pointers, which is why every string table here is a char array. */
#define W 320
#define H 200

/* The 16-colour palette; tools/gen_assets.py uses the same order. */
enum { C_BLACK, C_WHITE, C_LGREY, C_MGREY, C_DGREY, C_BLUE, C_SKY, C_RED,
       C_ORANGE, C_YELLOW, C_GREEN, C_DGREEN, C_BROWN, C_PINK, C_CYAN, C_NAVY };
static const uint8_t RGB[16][3] = {
  {0,0,0}, {255,255,255}, {204,204,204}, {153,153,153}, {102,102,102},
  {0,102,204}, {102,178,255}, {204,0,0}, {255,153,0}, {255,238,102},
  {51,204,51}, {0,102,51}, {153,102,51}, {255,102,204}, {0,204,204}, {0,0,102}};

#if defined(__riscv)
#pragma GCC optimize("no-tree-loop-distribute-patterns") /* memset must not call itself */
#pragma GCC optimize("ipa-pta", "conserve-stack", "no-move-loop-invariants", "no-tree-fre") /* smaller code */
/* The cartridge is linked without relaxation, which leaves 8 bytes to a call.
 * One jump reaches all of its 128 KB. */
__asm__(".macro call a:req, b\n .ifb \\b\n jal \\a\n .else\n jal \\a, \\b\n .endif\n.endm\n.macro tail f:req\n j \\f\n.endm");
/* What -msave-restore (build.sh) calls to begin and end a function: libgcc's
 * routines, which a cartridge has to bring itself. s0..s(n-1) and ra. */
__asm__(
  "__riscv_save_12:\n addi sp,sp,-64\n li t1,0\n sw s11,12(sp)\n j 1f\n"
  "__riscv_save_11:\n__riscv_save_10:\n__riscv_save_9:\n__riscv_save_8:\n addi sp,sp,-64\n li t1,-16\n"
  "1: sw s10,16(sp)\n sw s9,20(sp)\n sw s8,24(sp)\n sw s7,28(sp)\n j 2f\n"
  "__riscv_save_7:\n__riscv_save_6:\n__riscv_save_5:\n__riscv_save_4:\n addi sp,sp,-64\n li t1,-32\n"
  "2: sw s6,32(sp)\n sw s5,36(sp)\n sw s4,40(sp)\n sw s3,44(sp)\n sw s2,48(sp)\n sw s1,52(sp)\n sw s0,56(sp)\n sw ra,60(sp)\n sub sp,sp,t1\n jr t0\n"
  "__riscv_save_3:\n__riscv_save_2:\n__riscv_save_1:\n__riscv_save_0:\n"
  " addi sp,sp,-16\n sw s2,0(sp)\n sw s1,4(sp)\n sw s0,8(sp)\n sw ra,12(sp)\n jr t0\n"
  "__riscv_restore_12:\n lw s11,12(sp)\n addi sp,sp,16\n"
  "__riscv_restore_11:\n__riscv_restore_10:\n__riscv_restore_9:\n__riscv_restore_8:\n"
  " lw s10,0(sp)\n lw s9,4(sp)\n lw s8,8(sp)\n lw s7,12(sp)\n addi sp,sp,16\n"
  "__riscv_restore_7:\n__riscv_restore_6:\n__riscv_restore_5:\n__riscv_restore_4:\n"
  " lw s6,0(sp)\n lw s5,4(sp)\n lw s4,8(sp)\n lw s3,12(sp)\n addi sp,sp,16\n"
  "__riscv_restore_3:\n__riscv_restore_2:\n__riscv_restore_1:\n__riscv_restore_0:\n"
  " lw s2,0(sp)\n lw s1,4(sp)\n lw s0,8(sp)\n lw ra,12(sp)\n addi sp,sp,16\n ret\n");
#endif
void *memset(void *d, int v, size_t n) { uint8_t *p = d; while (n--) *p++ = (uint8_t)v; return d; }
void *memcpy(void *d, const void *s, size_t n) { uint8_t *a = d; const uint8_t *b = s; while (n--) *a++ = *b++; return d; }

static int imin(int a, int b) { return a < b ? a : b; }
static int imax(int a, int b) { return a > b ? a : b; }
static int clampi(int v, int a, int b) { return v < a ? a : v > b ? b : v; }
static int absi(int v) { return v < 0 ? -v : v; }
static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static char up(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }
static int seqi(const char *a, const char *b) { while (*a && up(*a) == up(*b)) a++, b++; return up(*a) == up(*b); }

/* Bounded string building: put(buffer, size, text) appends. */
static void put(char *d, int cap, const char *s) {
  int n = slen(d);
  while (*s && n < cap - 1) d[n++] = *s++;
  d[n] = 0;
}
static void set(char *d, int cap, const char *s) { d[0] = 0; put(d, cap, s); }
static void putn(char *d, int cap, uint32_t v) {
  char t[11];
  int i = 10;
  t[10] = 0;
  do { t[--i] = (char)('0' + v % 10); v /= 10; } while (v);
  put(d, cap, t + i);
}
static void put2(char *d, int cap, uint32_t v) { if (v < 10) put(d, cap, "0"); putn(d, cap, v); }
static void puthex(char *d, int cap, uint32_t v, int digits) {
  char t[9];
  t[digits] = 0;
  for (int i = digits - 1; i >= 0; i--, v >>= 4) t[i] = (char)((v & 15) < 10 ? '0' + (v & 15) : 'A' + (v & 15) - 10);
  put(d, cap, t);
}
static void putsize(char *d, int cap, uint32_t v) {
  if (v < 1024) { putn(d, cap, v); put(d, cap, " B"); }
  else if (v < 1024 * 1024) { putn(d, cap, (v + 512) / 1024); put(d, cap, " KB"); }
  else { putn(d, cap, v >> 20); put(d, cap, " MB"); }
}
static uint32_t rd16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return rd16(p) | rd16(p + 2) << 16; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
