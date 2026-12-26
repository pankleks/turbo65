#include <stdio.h>
unsigned char src[64], dst[64]; unsigned w[40];
void duff(unsigned char* to, const unsigned char* from, unsigned count) {
    unsigned n = (count + 7) / 8;
    switch (count % 8) { case 0: do { *to++ = *from++; case 7: *to++ = *from++; case 6: *to++ = *from++; case 5: *to++ = *from++; case 4: *to++ = *from++; case 3: *to++ = *from++; case 2: *to++ = *from++; case 1: *to++ = *from++; } while (--n > 0); }
}
unsigned g1(unsigned k) { unsigned s = 0, i = 0; if (k > 3) { i = k - 3; goto in; } for (i = 0; i < 8; ++i) { s += w[i]; in: s += i * 2; } return s; }
unsigned g2(unsigned k) { unsigned s = 0; unsigned char i; for (i = 0; i < 4; ++i) { if (i == k) goto out; s += w[i] + 1; } s += 1000; out: return s + i; }
unsigned g3(unsigned k) { unsigned s = 0; unsigned char i = 0; again: for (; i < 6; ++i) { s += w[i]; if (s & k) { k >>= 1; i += 2; goto again; } } return s; }
unsigned g4(void) { unsigned s = 0; unsigned char i, j; for (i = 0; i < 3; ++i) for (j = 0; j < 3; ++j) { if (i == 1 && j == 1) goto next; s += w[i * 3 + j]; continue; next: s += 7; } return s; }
unsigned g5(void) { unsigned s = 0; unsigned char i; for (i = 0; i < 8; ++i) w[i + 20] = w[i] + s, s += w[i + 19]; return s; }
unsigned g6(void) { unsigned s = 0; unsigned char i; unsigned* p = w; for (i = 0; i < 4; ++i) { s += *p; p += 2; if (i == 1) p = w + 1; } return s; }
unsigned g7(unsigned char n) { unsigned s = 0; unsigned char i; for (i = 0; i < 4; ++i) { s += w[i] * n; n += 3; } return s + n; }
unsigned g8(void) { unsigned s = 0; int i; for (i = 3; i >= 0; --i) { s = s * 5 + w[i]; } for (i = 0; i < 4; i += 1) { if (i == 2) i = 2; s += (unsigned)i; } return s; }
unsigned g9(void) { unsigned s = 0; unsigned char i = 4; while (i--) { unsigned char j = 3; do { s += w[i] + j; } while (--j); } return s; }
int main(void) {
    unsigned i, s = 0; for (i = 0; i < 64; ++i) src[i] = (unsigned char)(i * 5 + 1); for (i = 0; i < 40; ++i) w[i] = i * 77 + 3;
    for (i = 1; i < 30; i += 3) { duff(dst + i, src, i); s = s * 3 + dst[i] + dst[2 * i - 1] + dst[2 * i]; }
    printf("%u %u %u %u %u %u %u %u %u %u %u %u %u %u %u\n", s, g1(0), g1(5), g1(9), g2(2), g2(9), g3(1), g3(8), g3(0), g4(), g5(), g6(), g7(250), g8(), g9());
    return 0;
}
