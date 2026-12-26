#include <stdio.h>
void call_it(void (*f)(void));
unsigned g;
unsigned k(unsigned x);
void h(void) { unsigned a = k(g + 1), b = k(g + 2), c = k(g + 3), d = k(g + 4); g = a * b + c * d + k(a) + k(b) + k(c) + k(d); }
unsigned f(unsigned x) { unsigned a = k(x + 1), b = k(x + 2), c = k(x + 3), d = k(x + 4); call_it(h); return a + b + c + d + k(1); }
int main(void) { g = 100; printf("%u\n", f(5)); return 0; }
