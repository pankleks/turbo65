#include <stdio.h>
static unsigned g1, g2; static int* keep;
static unsigned sq(unsigned x) { return x * x; }
static void bump(unsigned* p) { *p += 1; }
static unsigned addr(unsigned x) { unsigned* p = &x; bump(p); *p += g1; return x; }              /* address of a parameter */
static unsigned twice(unsigned x) { x += x; return x; }                                         /* parameter changed */
static unsigned char nar(unsigned char x) { return x + 200; }                                   /* result cut to a byte */
static signed char snar(int x) { return (signed char)x; }
static unsigned cnt(void) { static unsigned n; return ++n; }
static unsigned first(unsigned char set, unsigned v) { static unsigned s; if (set) s = v; return s; }
static unsigned rec(unsigned n) { return n ? n + rec(n - 1) : 0; }
static void setg(unsigned v) { g1 = v; }
static unsigned getg(void) { return g1; }
static unsigned order(unsigned a, unsigned b) { g2 = a; return b - g2; }
static int early(int x) { if (x < 0) return -1; if (x == 0) return 0; while (x > 10) x -= 7; return x; }
static long lmix(unsigned char a, long b, int c) { return b - a + c; }
static void swap(int* a, int* b) { int t = *a; *a = *b; *b = t; }
static int mx(int a, int b) { return a > b ? a : b; }
static unsigned vol(volatile unsigned* p) { return *p + *p; }
volatile unsigned vv = 21;
int main(void) {
    unsigned x = 3, y; int p = 5, q = -9; unsigned i, s = 0;
    g1 = 40;
    printf("%u %u %u %u %d %d ", sq(x + 1), addr(x), twice(x), nar(100), snar(200), snar(-129));
    printf("%u %u %u ", cnt(), cnt() + cnt() * 10, first(1, 77)); printf("%u %u ", first(0, 5), rec(10));
    setg(5); y = getg(); setg(y + 1); printf("%u %u %u ", y, getg(), order(g2 + 1, g2 + 9));
    for (i = 0; i < 5; ++i) { s += sq(i) + twice(i) + (unsigned)early((int)i * 9 - 9) + (unsigned)mx((int)i, 2); swap(&p, &q); }
    printf("%u %d %d %ld %u %u\n", s, p, q, lmix(200, -70000L, -3), vol(&vv), x);
    return 0;
}
