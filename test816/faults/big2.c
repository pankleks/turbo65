#include <stdio.h>
static unsigned char big[34000u];
static unsigned wide[2000u];            /* 36000 bytes */
struct R { unsigned char k[7]; };
static struct R recs[10];              /* 35000 bytes */
unsigned char* volatile vp = big;
unsigned sumb(unsigned from, unsigned to) { unsigned s = 0, i; for (i = from; i < to; ++i) s += big[i]; return s; }
unsigned sumdown(unsigned n) { unsigned s = 0; while (n--) s += big[n] ^ (unsigned char)n; return s; }
unsigned sumw(int from, int to) { unsigned s = 0; int i; for (i = from; i < to; ++i) s += wide[i] >> 3; return s; }
unsigned at(unsigned i, int d) { return big[i + d]; }
unsigned atl(long i) { return big[i]; }
unsigned ats(int i) { return big[i + 20000]; }
unsigned rk(unsigned i, unsigned char j) { return recs[i].k[j]; }
unsigned pdiff(void) { unsigned char* p = vp + 33999u; unsigned char* q = vp + 100; return (unsigned)(p - q) + (p > q) + 2 * (q < p) + 4 * (p - q > 0); }
int main(void) {
    unsigned i; unsigned char* p;
    for (i = 0; i < 34000u; ++i) big[i] = (unsigned char)(i * 7 + (i >> 8));
    for (i = 0; i < 2000u; ++i) wide[i] = i * 3 + 1;
    for (i = 0; i < 10; ++i) recs[i].k[i % 7] = (unsigned char)i;
    printf("%u %u %u %u\n", sumb(32700u, 32900u), sumb(33000u, 34000u), sumdown(34000u), sumw(1300, 1500));
    printf("%u %u %u %u %u %u %u\n", at(32767u, 1), at(33999u, -1), at(0, 32767), at(34000u, -34000), atl(33998L), ats(13999), ats(-20000));
    printf("%u %u %u %u\n", rk(9,1), rk(8,1), rk(3,3), rk(6,6));
    p = big + 33990u; for (i = 0; i < 10; ++i) *p++ = (unsigned char)i; p -= 5;
    printf("%u %u %u %u\n", p[-5], p[4], pdiff(), (unsigned)(&big[33999u] - &big[1]));
    for (p = big + 33999u, i = 0; p >= big + 32760u; --p) i += *p;
    printf("%u\n", i);
    return 0;
}
