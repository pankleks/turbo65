#include <stdio.h>
unsigned f();                      /* no prototype */
unsigned g(unsigned a, unsigned b);
unsigned h(unsigned char a, long b, unsigned char c);
extern unsigned shared;
unsigned k(unsigned x);
static unsigned loc(unsigned a) { unsigned t = k(a) + 1; return t * 2; }      /* a static of the same name in both files */
int main(void) {
    unsigned r = f(3, 4);
    r += g(g(1, 2), g(3, g(4, 5)));
    r += (unsigned)h(200, 100000L, 7) + loc(5);
    printf("%u %u\n", r, shared);
    return 0;
}
