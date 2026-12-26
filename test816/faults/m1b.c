unsigned shared;
unsigned k(unsigned x) { return x ^ 0x1111; }
static unsigned loc(unsigned a) { unsigned t = k(a) + 7, u = k(a + 1); return t * 3 + u; }
unsigned f(unsigned a, unsigned b) { unsigned t = k(a), u = k(b); shared += 1; return t + u + loc(a); }
unsigned g(unsigned a, unsigned b) { unsigned t = k(a) + 2, u = k(b) + 3, v; v = loc(t) + loc(u); shared += 2; return t * u + v; }
unsigned h(unsigned char a, long b, unsigned char c) { long t = b + a; unsigned u = k(c); return (unsigned)(t >> 3) + u + loc(c); }
