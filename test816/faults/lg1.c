#include <stdio.h>
volatile long va[6] = { 0, 1, -1, 2147483647L, -2147483647L - 1, 123456789L };
volatile unsigned long vb[6] = { 0, 1, 0xFFFFFFFFul, 0x80000000ul, 0x10000ul, 0xFFFFul };
int main(void) { unsigned char i, j; unsigned long h = 0;
    for (i = 0; i < 6; ++i) for (j = 0; j < 6; ++j) { long a = va[i], b = va[j]; unsigned long c = vb[i], d = vb[j];
        h = h * 31 + (unsigned long)(a + b); h = h * 31 + (unsigned long)(a - b); h = h * 31 + (unsigned long)(a * b); h = h * 31 + (c * d);
        if (b != 0 && !(a == -2147483647L - 1 && b == -1)) { h = h * 31 + (unsigned long)(a / b); h = h * 31 + (unsigned long)(a % b); }
        if (d) { h = h * 31 + c / d; h = h * 31 + c % d; }
        h = h * 31 + (a < b) + 2 * (a <= b) + 4 * (c < d) + 8 * (c <= d) + 16 * (a == b) + 32 * (c > d) + 64 * (a > b);
        h = h * 31 + (c & d) + (c | d) + (c ^ d) + ~c + (unsigned long)-a;
        h = h * 31 + (unsigned long)(a >> (j * 5)) + (c >> (j * 5)) + (c << (j * 6));
        h += (unsigned)(a) * 3u + (unsigned char)c + (unsigned long)(int)a + (unsigned long)(signed char)c + (unsigned long)(unsigned)a * (unsigned)b + (long)(int)a * (int)b;
        printf("%08lx ", h); }
    printf("\n"); return 0; }
