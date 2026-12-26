#include <stdio.h>
static unsigned char big[100u];
static unsigned wide[10u];            /* 36000 bytes */
struct R { unsigned char k[7]; };
static struct R recs[5000];              /* 35000 bytes */
unsigned char* volatile vp = big;
unsigned sumb(unsigned from, unsigned to) { unsigned s = 0, i; for (i = from; i < to; ++i) s += big[i]; return s; }
unsigned sumdown(unsigned n) { unsigned s = 0; while (n--) s += big[n] ^ (unsigned char)n; return s; }
unsigned sumw(int from, int to) { unsigned s = 0; int i; for (i = from; i < to; ++i) s += wide[i] >> 3; return s; }
unsigned at(unsigned i, int d) { return big[i + d]; }
unsigned atl(long i) { return big[i]; }
unsigned ats(int i) { return big[i + 20000]; }
unsigned rk(unsigned i, unsigned char j) { return recs[i].k[j]; }
unsigned pdiff(void) { unsigned char* p = vp + 99u; unsigned char* q = vp + 100; return (unsigned)(p - q) + (p > q) + 2 * (q < p) + 4 * (p - q > 0); }
int main(void) {
    unsigned i; unsigned char* p;
    for (i = 0; i < 100u; ++i) big[i] = (unsigned char)(i * 7 + (i >> 8));
    for (i = 0; i < 10u; ++i) wide[i] = i * 3 + 1;
    for (i = 0; i < 5000u; ++i) recs[i].k[i % 7] = (unsigned char)i;
    printf("%u %u %u %u\n", sumb(20, 30), sumb(50u, 100u), sumdown(100u), sumw(3, 5));
    printf("%u %u %u %u %u %u %u\n", at(67, 1), at(99u, -1), at(0, 67), at(100u, -100), atl(98L), ats(-19999), ats(-20000));
    printf("%u %u %u %u\n", rk(4999, 1), rk(4681, 5), rk(4682, 6), rk(4999 - 3, (4999 - 3) % 7));
    p = big + 80u; for (i = 0; i < 10; ++i) *p++ = (unsigned char)i; p -= 5;
    printf("%u %u %u %u\n", p[-5], p[4], pdiff(), (unsigned)(&big[99u] - &big[1]));
    for (p = big + 99u, i = 0; p >= big + 60u; --p) i += *p;
    printf("%u\n", i);
    return 0;
}
