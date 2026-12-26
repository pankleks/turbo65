/* setjmp in a function that may call itself, with more than 256 bytes on the stack */
#include <stdio.h>
#include <setjmp.h>
static jmp_buf jb; static unsigned char deep;
static void leave (unsigned char n) { longjmp (jb, n); }
static long f (long a, unsigned b, unsigned char c)
{
    unsigned char big[300]; unsigned i; long s = a; unsigned char volatile w = 0;
    for (i = 0; i < 300; ++i) { big[i] = (unsigned char) (i + c); }
    if (deep < 2) { ++deep; s += f (a * 3 + b, b ^ i, (unsigned char) (c + 1)); --deep; }
    if (setjmp (jb) == 0) { w = 5; s += (a + b) * (c + 2L) - (s >> 3) * (a - c); leave (3); }
    for (i = 0; i < 300; i += 7) { s = s * 5 + big[i] + w; }
    return s;
}
int main (void) { printf ("%ld\n", f (12345L, 678, 9)); return 0; }
