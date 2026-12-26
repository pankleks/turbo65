#include <stdio.h>
unsigned char a[300]; unsigned w[64]; volatile unsigned vn = 10; volatile int vs = -3;
unsigned d1(unsigned char n) { unsigned s = 0; unsigned char i; for (i = n; i > 0; --i) s += a[i]; return s; }
unsigned d2(unsigned char n) { unsigned s = 0; unsigned char i; for (i = n; i != 255; --i) s += a[i]; return s; }
unsigned d3(int n) { unsigned s = 0; int i; for (i = n; i >= 0; --i) s += a[i]; return s; }
unsigned d4(unsigned n) { unsigned s = 0, i; for (i = n; i-- > 0;) s += a[i] * 2; return s; }
unsigned d5(unsigned char n) { unsigned s = 0; unsigned char i; for (i = 0; i <= n; ++i) { s += a[i]; if (i == 255) break; } return s; }
unsigned d6(unsigned char n) { unsigned s = 0; unsigned char i = 0; do { s += a[i]; } while (++i != n); return s; }      /* n = 0: 256 rounds */
unsigned d7(int lo, int hi) { unsigned s = 0; int i; for (i = lo; i < hi; i += 3) s += (unsigned)i; return s; }
unsigned d8(unsigned lo, unsigned hi) { unsigned s = 0, i; for (i = lo; i <= hi; i += 16384u) { s += i >> 3; if (s > 60000u) break; } return s; }   /* i wraps */
unsigned d9(void) { unsigned s = 0, i, n = vn; for (i = 0; i < n; ++i) { if (i == 3) n += 4; s += a[i] + n; } return s; }      /* bound changes */
unsigned d10(void) { unsigned s = 0; int i; for (i = 0; i < 8; ++i) { s += a[i]; if (a[i] & 1) i++; } return s; }      /* counter changes in the body */
unsigned d11(void) { unsigned s = 0; unsigned char i; for (i = 0; i < 4; ++i) { unsigned char j; for (j = i; j < 4; ++j) s += w[i * 4 + j] ^ s; } return s; }
unsigned d12(int x) { unsigned s = 0; int i = 0; if (x & 1) goto mid; for (i = 0; i < 6; ++i) { s += 10; mid: s += a[i + 1]; if (x & 2) continue; s ^= 3; } return s; }
unsigned d13(int x) { unsigned s = 1; int i = x; goto test; do { s = s * 3 + (unsigned)i; --i; test:; } while (i > 0); return s; }
unsigned d14(void) { unsigned s = 0; signed char i; for (i = 120; i > 0; i += 5) s += (unsigned char)i; return s; } /* signed char wraps via int conversion: implementation-defined, -128.. */
unsigned d15(void) { unsigned s = 0; unsigned char i; for (i = 250; i >= 250 || i < 3; ++i) s += i; return s; }
unsigned d16(unsigned n) { unsigned s = 0; long i; for (i = 70000L; i > 69990L - (long)n; --i) s += (unsigned)(i & 0xFF); return s; }
unsigned d17(void) { unsigned s = 0; int i; for (i = 32760; i < 32767; ++i) s += (unsigned)i; for (i = -32760; i > -32768; --i) s ^= (unsigned)i; return s; }
unsigned d18(void) { unsigned s = 0, i; for (i = 65530u; i != 4; ++i) s += i; for (i = 3; i != 65533u; --i) s += i * 3; return s; }
unsigned d19(void) { unsigned s = 0; int i, j; for (i = 0, j = 20; i < j; i += 2, --j) s += w[i] + w[j]; return s * 4 + (unsigned)i + (unsigned)j; }
unsigned d20(void) { unsigned s = 0; unsigned char i; for (i = 0; i < 16; i++) { w[i] = w[i + 1] + 1; s += w[i]; } return s; }   /* reads what the next round writes */
unsigned d21(void) { unsigned s = 0; unsigned char i; for (i = 1; i < 16; i++) { w[i] = w[i - 1] + 1; s += w[i]; } return s; }   /* carries over */
unsigned d22(void) { unsigned char* p = a + 8; unsigned s = 0; unsigned char i; for (i = 0; i < 8; i++) { *p = p[-1] + 1; s += *p++; } return s; }
int main(void) {
    unsigned i; for (i = 0; i < 300; ++i) a[i] = (unsigned char)(i * 37 + 11); for (i = 0; i < 64; ++i) w[i] = i * 1001u + 7;
    printf("%u %u %u %u %u %u %u %u ", d1(0), d1(255), d2(0), d2(254), d3(-1), d3(299), d4(0), d4(300));
    printf("%u %u %u %u %u %u %u %u ", d5(0), d5(255), d6(0), d6(1), d7(-7, 8), d7(32760, 32766), d8(0, 49152u), d8(1, 65535u));
    printf("%u %u %u %u %u %u %u %u %u %u ", d9(), d10(), d11(), d12(0), d12(1), d12(2), d12(3), d13(0), d13(5), d13(-4));
    printf("%u %u %u %u %u %u %u ", d14(), d15(), d16(5), d17(), d18(), d19(), d20());
    printf("%u %u\n", d21(), d22());
    return 0;
}
