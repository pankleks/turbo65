/* Loops: one that begins a function and changes its parameter, counters and steps of a char beside limits of 16 bits, two variables
** that become one, statements that an unrolled loop has twice */
#include <stdio.h>
typedef unsigned char U8; typedef signed char S8;
unsigned r, nn = 5, zero, big = 65535u, lim = 300, w[32], tab[4], s; U8 b8[64]; int n1, n2, sum, gv[4] = { 261, 5, 256, 0 }, neg = -3, up = 150;
unsigned ext (unsigned x) { r = r * 2 + x; return r; }
void out (unsigned x) { printf ("%u ", x); }
unsigned a1 (unsigned n) { do { r += n; r ^= 5; n -= 2; r += n; } while (n > 9); { unsigned v = ext (n); return v + n; } }
unsigned a2 (U8* p, unsigned n) { do { *p++ ^= n; --n; } while (n); { unsigned v = ext (*p); r += v; } return p - b8 + r + n; }
unsigned a3 (unsigned n) { while (n < 1000) { r += n; n += 77; w[n & 31] ^= n; } ext (n); return n; }
unsigned a4 (unsigned n) { for (;;) { r += w[n & 7]; if (n & 0x100) break; n = n * 3 + 1; if (n > 60000u) return n; } ext (n); r ^= n; return n; }
unsigned c1 (unsigned n) { U8 c; unsigned r = 0; for (c = 0; c < n; ++c) { r += 3; if (r == 3000) break; } return r; }
unsigned c2 (unsigned n) { U8 c; unsigned r = 0; for (c = 0; c != n; ++c) { r += 3; if (r == 3000) break; } return r; }
unsigned c3 (int n) { S8 i; unsigned r = 0; for (i = 0; i != n; ++i) { if (++r > 400) break; } return r; }
unsigned c4 (void) { int i; unsigned r = 0; for (i = 0; i < 300; i = (U8) (i + 1)) { if (++r > 900) break; } return r; }
unsigned c5 (void) { int i; unsigned r = 0; for (i = 5; i < 255; i = (U8) (i + 1)) { if (++r > 900) break; } return r; }
unsigned c6 (void) { int i; unsigned r = 0; for (i = 100; i < 130; i = (S8) (i + 1)) { if (++r > 900) break; } return r; }
unsigned c7 (void) { int i; unsigned r = 0; for (i = -3; (unsigned) i < 9; ++i) { if (++r > 900) break; } return r; }
unsigned c8 (void) { int i; unsigned r = 0; for (i = -32767; i < 32767; ++i) { ++r; } return r; }
unsigned c9 (void) { unsigned i, r = 0; for (i = 0; i < 65535u; i += 5) ++r; return r; }
unsigned d1 (unsigned n) { unsigned i, r = 0; for (i = 0; i < n; ++i) ++r; return r; }
void e1 (int v) { int i; for (i = 0; i < 4; ++i) { int w; v = gv[i]; w = v; v = (U8) v - 1; if (w == 5) ++n1; sum += v; } }
void e2 (int v) { while (v) { int w = v; v = (U8) v - 1; if (w != 5) ++n2; if (v < 0) break; } sum += v; }
int e3 (int v) { int n = 0; for (;;) { int w = v; v = (U8) v + 1; ++n; if (w == 300) break; if (n > 1000) break; } return n + v; }
void u1 (void) {
    int i, j;
    for (j = 0; j < up; ++j) { s += j * 5; w[j & 7] ^= j * 5; s ^= j * 5; }
    if (j < 0 || j >= 200) return;
    s += j;
    if (j > 50) j -= 110;
    if (j < 0 || j > 50) return;
    for (i = j; i > 0; --i) { s += i * 5; w[i & 7] ^= i * 5; s ^= i * 5; }
}
void u2 (int j) {
    int i;
    for (; j < up; ++j) { s += j * 5; w[j & 7] ^= j * 5; s ^= j * 5; if (s == 1) break; }
    if (j >= 0 && j < 50) { for (i = j; i > 0; --i) { s += i * 5; w[i & 7] ^= i * 5; s ^= i * 5; } }
}
void t1 (unsigned x) { U8 i; if (x > 32000) return; for (i = 0; i < 2; ++i) { tab[i] = x / 10; if (x > 900) return; } }
void t2 (unsigned x, U8 d) { U8 i; if (x > 32000) return; for (i = 0; i < 2; ++i) { tab[i] += x * d; if (x > 200) return; } }
void t3 (unsigned x) { U8 i; if (x > 32000) return; for (i = 0; i < 2; ++i) { tab[i] ^= x % 10; if (x > 900) return; } }
unsigned t4 (unsigned x) { U8 i; unsigned y = 0; if (x > 32000) return 0; for (i = 0; i < 2; ++i) { y += ((x / 100) ^ 7) + lim; if (x > 900) return y; } return y; }
void t (unsigned x) { t1 (x); t2 (x, 10); out (tab[0]); out (tab[1]); t3 (x); out (tab[0]); out (tab[1]); out (t4 (x)); }
int main (void)
{
    U8 i;
    out (a1 (100)); out (a1 (50)); out (r); out (a2 (b8, 20)); out (r); out (a3 (1)); out (r); out (a4 (1)); out (r);
    out (c1 (lim)); out (c2 (lim)); out (c1 (nn)); out (c3 (neg)); out (c3 (nn)); out (c3 (lim)); out (c4 ()); out (c5 ()); out (c6 ()); out (c7 ()); out (c8 ()); out (c9 ());
    out (d1 (nn)); out (d1 (zero)); out (d1 (big));
    e1 (gv[0]); e2 (gv[0]); out (n1); out (n2); out (sum); out (e3 (gv[0] + 39));
    u1 (); u2 (3); up = 40; u2 (2); out (s);
    t (big / 2 - 2000); t (700);
    for (i = 0; i < 64; ++i) r = r * 3 + b8[i];
    for (i = 0; i < 32; ++i) r = r * 3 + w[i];
    printf ("%u\n", r);
    return 0;
}
