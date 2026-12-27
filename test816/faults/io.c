/* A register of the hardware without 'volatile': the byte behind it is not read */
#include <stdio.h>
#define S (*(unsigned char*)0xB000)
#define C (*(signed char*)0xB000)
unsigned w = 100; int i; unsigned char c; long l; unsigned a[256]; unsigned char b[300];
unsigned f1 (unsigned x) { return x + S; }
unsigned f2 (unsigned x) { return x - S; }
unsigned f3 (unsigned x) { return x & S; }
unsigned f4 (unsigned x) { return x > S ? 1 : 2; }
unsigned f5 (unsigned x) { return a[S] + x; }
unsigned f6 (unsigned x) { return b[S] + x; }
unsigned f7 (unsigned x) { return x + C; }
unsigned f8 (unsigned x) { return (S << 8 | S) + x; }
unsigned g1 (unsigned x) { a[S] = x; return x; }
unsigned g2 (unsigned x) { b[S + 1] = x; return S * 40; }
unsigned g4 (unsigned x) { return x * S; }
unsigned g5 (unsigned x) { switch (S) { case 1: return 4; case 2: return 7; case 3: return 9; case 8: return 2; } return x << S; }
unsigned g6 (unsigned x) { w = S & 0xF0; i = C; l = C; c = S + S; return x; }
unsigned g7 (unsigned x) { return S == S ? x : S; }
unsigned g8 (unsigned x) { return S > 300 - w ? 5 : C < 0 ? x : 4; }
unsigned g9 (unsigned x) { w += S; w ^= S; a[3] -= S; S |= 4; S += x; return S; }
long h1 (void) { return S; }
unsigned (*const f[]) (unsigned) = {f1, f2, f3, f4, f5, f6, f7, f8, g1, g2, g4, g5, g6, g7, g8, g9};
int main (void) {
    unsigned char k;
    *(volatile unsigned char*)0xB001 = 0x77;
    S = 7;
    for (k = 0; k < sizeof (f) / sizeof (f[0]); ++k) printf ("%u ", f[k] (k * 3));
    printf ("%ld %u %d %ld %u\n", h1 (), w, i, l, c);
    return 0;
}
