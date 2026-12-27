/* What the assembler gets: the low byte of an address, an offset below 0 in the zero page, a static local that __asm__ names,
** a frame of more than 16 KB */
#include <stdio.h>
unsigned char arr[10], x, y, o; signed char q = -2; unsigned char u = 203;
#pragma bss-name (push, "ZEROPAGE")
unsigned char z[6]; unsigned zw[3];
#pragma bss-name (pop)
unsigned char a1 (unsigned char k) { y = k; return (unsigned char) ((unsigned) &arr[3] + k); }
unsigned char a2 (unsigned char k) { y = k; return (unsigned char) ((unsigned) arr ^ k); }
void a3 (unsigned char k) { y = k; x = (unsigned char) ((unsigned) arr ^ y); y = x; }
unsigned char z1 (signed char i) { return z[i + 3]; }
unsigned char z2 (unsigned char i) { return z[i - 200]; }
unsigned z3 (unsigned char i) { return zw[i - 1]; }
void z4 (signed char i) { z[i + 3] <<= 1; ++z[i + 2]; z[i + 1] = 0; }
void s1 (unsigned char a) { static unsigned char s; s = a; __asm__ ("lda %v", s); __asm__ ("sta %v", o); }
void s2 (unsigned char a) { static unsigned char s; s = a; __asm__ ("ldx %v", s); __asm__ ("lda %v,x", arr); __asm__ ("sta %v", o); }
int fill (char* p, int n) { int i, s = 0; for (i = 0; i < n; ++i) { p[i] = i * n; s += p[i]; } return s; }
int f1 (int x, int y, int z) { char buf[17000]; int k = fill (buf, 170), l = fill (buf, x), m = fill (buf, y); l += fill (buf, z); return buf[x] + k * l - m; }
int main (void)
{
    unsigned a = (unsigned) arr;
    unsigned char k;
    a3 (7); printf ("%d %d %d\n", (unsigned char) (a1 (4) - a), (unsigned char) (x ^ a), (unsigned char) (a2 (0) - a));
    for (k = 0; k < 6; ++k) z[k] = k * 3;
    for (k = 0; k < 3; ++k) zw[k] = k * 300;
    printf ("%d %d %d ", z1 (q), z2 (u), z3 (2)); z4 (q + 2); printf ("%d %d %d\n", z[3], z[2], z[1]);
    arr[5] = 77; s1 (200); printf ("%u ", o); s2 (5); printf ("%u ", o); printf ("%d\n", f1 (3, 4, 5));
    return 0;
}
