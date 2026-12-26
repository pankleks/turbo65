/* function addresses that are only in initializers inside of functions */
#include <stdio.h>
typedef unsigned (*fn)(unsigned, unsigned);
unsigned k1(unsigned x) { return x ^ 0x55; }
unsigned a1(unsigned a, unsigned b) { unsigned t = k1(a) + k1(b), u = k1(a + b); return t * 3 + u; }
unsigned a2(unsigned a, unsigned b) { unsigned t = k1(a) * k1(b), u = k1(a - b); return t + u * 5; }
unsigned a3(unsigned a, unsigned b) { unsigned t = k1(a) - k1(b), u = k1(a * b); return t ^ u; }
unsigned a4(unsigned a, unsigned b) { unsigned t = k1(a) | k1(b), u = k1(a & b); return t - u; }
unsigned a5(unsigned a, unsigned b) { unsigned t = k1(b) + 9, u = k1(a ^ 7); return t * u; }
unsigned a6(unsigned a, unsigned b) { unsigned t = k1(b) + 11, u = k1(a ^ 9); return t * u + 1; }
struct S { unsigned k; fn f; };
unsigned u1(unsigned i, unsigned x) { fn t[2] = { a1, a2 }; unsigned l = k1(x) + 1, m = k1(x + 3); return t[i](l, m) + l + m; }
unsigned u2(unsigned i, unsigned x) { static const fn t[2] = { a3, a4 }; unsigned l = k1(x) + 2, m = k1(x + 5); return t[i](l, m) + l + m; }
unsigned u3(unsigned x) { struct S s = { 5, a5 }; unsigned l = k1(x) + 2, m = k1(x + 5); return s.f(l, m) + l + m + s.k; }
unsigned u4(unsigned x) { fn f = x & 1 ? a6 : a1; unsigned l = k1(x) + 2, m = k1(x + 5); return f(l, m) + l + m; }
int main(void) { printf("%u %u %u %u %u %u\n", u1(0, 7), u1(1, 8), u2(0, 9), u2(1, 10), u3(11), u4(13)); return 0; }
