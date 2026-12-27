/* #pragma static-locals in a function that calls itself: only its own variables are static, no values of the compiler */
#include <stdio.h>
#pragma static-locals (on)
unsigned char map[64]; unsigned n;
void fill (unsigned char x, unsigned char y) { if (x > 7 || y > 7 || map[y * 8 + x]) return; map[y * 8 + x] = 1; ++n; fill (x + 1, y); fill (x - 1, y); fill (x, y + 1); fill (x, y - 1); }
unsigned fib (unsigned char k) { return k < 2 ? k : fib (k - 1) + fib (k - 2); }
unsigned adr (unsigned a, unsigned b) { unsigned* p = &a; unsigned buf[3]; buf[0] = b; if (b) adr (a + 1, b - 1); p = &a; buf[1] = *p; return buf[1] + b; }
#pragma static-locals (off)
unsigned hanoi (unsigned char k, unsigned char a, unsigned char b) { unsigned r; if (k == 0) return 0; r = hanoi (k - 1, a, 6 - a - b); r += a * 3 + b; r += hanoi (k - 1, 6 - a - b, b); return r + 1; }
int main (void) { unsigned char i; for (i = 0; i < 8; ++i) map[i * 8 + 3] = i != 5; fill (0, 0); printf ("%u %u %u %u\n", n, fib (12), adr (5, 4), hanoi (5, 1, 3)); return 0; }
