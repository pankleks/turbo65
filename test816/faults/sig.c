/* callback from the library: raise() calls the handler while f is active */
#include <signal.h>
unsigned g, v[8];
unsigned k(unsigned x) { return x ^ 0x55; }
void h(int s) {
    unsigned a = k(g + 1), b = k(g + 2), c = k(g + 3), d = k(g + 4);
    g = a * b + c * d + s + k(a) + k(b) + k(c) + k(d);
}
unsigned f(unsigned x) {
    unsigned a = k(x + 1), b = k(x + 2), c = k(x + 3), d = k(x + 4);
    raise(SIGINT);
    return a + b + c + d + k(1);
}
int main(void) { signal(SIGINT, h); g = 100; return f(5) == (unsigned)((6^0x55)+(7^0x55)+(8^0x55)+(9^0x55)+(1^0x55)) ? 0 : 1; }
