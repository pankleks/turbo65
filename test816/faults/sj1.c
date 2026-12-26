#include <setjmp.h>
#include <stdio.h>
jmp_buf jb;
unsigned depth;
void deep(unsigned n) { unsigned a = n * 3, b = n + 7; if (n == 0) longjmp(jb, a + b + 5); deep(n - 1); depth += a + b; }
unsigned work(unsigned x) {
    volatile unsigned v = x; unsigned k = x * 2, m = x + 100; int r;
    r = setjmp(jb);
    if (r == 0) { v = v + 1; deep(k & 7); return 9999; }
    return v + k + m + r;
}
unsigned long lw(unsigned long x) {
    volatile unsigned long v = x; unsigned long k = x * 3; unsigned char c = (unsigned char)x; int r;
    if ((r = setjmp(jb)) != 0) return v + k + c + r;
    v ^= 0x55AA55AAul; longjmp(jb, 0);
    return 1;
}
int main(void) {
    unsigned i; unsigned s = 0;
    for (i = 0; i < 20; ++i) s += work(i);
    printf("%u %u %lu\n", s, depth, lw(0x12345678ul));
    return 0;
}
