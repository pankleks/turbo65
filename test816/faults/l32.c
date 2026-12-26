/* long arithmetic whose ranges need more than 32 bits in the compiler */
#include <stdio.h>
volatile long va = 5, vb = 7; volatile unsigned long vc = 0xF0000000ul, vd = 0x20000000ul;
int main(void) {
    long a = va, b = vb; unsigned long c = vc, d = vd; unsigned r = 0;
    if (a + b < 0) r |= 1;
    if (a - b > 0) r |= 2;
    if ((long)(c + d) < 0) r |= 4;
    if (c + d < c) r |= 8;
    if (a * 3 > b * 2) r |= 16;
    if ((unsigned long)a + 0xFFFFFFF0ul < 16) r |= 32;
    if (-a > 0) r |= 64;
    if ((a << 1) + (b << 1) < 0) r |= 128;
    printf("%u\n", r);
    return 0;
}
