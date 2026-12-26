#include <stdio.h>
int s1(int x) { switch (x) { case -32768: return 1; case -1: return 2; case 0: return 3; case 1: return 4; case 32767: return 5; case 255: return 6; case 256: return 7; case -256: return 8; default: return 0; } }
int s2(unsigned char x) { switch (x) { case 0: return 10; case 1: return 11; case 2: return 12; case 3: return 13; case 4: return 14; case 5: return 15; case 6: return 16; case 255: return 17; case 128: return 18; case 127: return 19; } return -1; }
int s3(long x) { switch (x) { case 0x10000L: return 1; case 0: return 2; case -1L: return 3; case 0x7FFFFFFFL: return 4; case -2147483647L - 1: return 5; case 65535L: return 6; case 0x10001L: return 7; case 1: return 8; } return 9; }
int s4(unsigned x) { switch (x) { case 65535u: return 1; case 65534u: return 2; case 65533u: return 3; case 65532u: return 4; case 65531u: return 5; case 65530u: return 6; case 32768u: return 7; case 32767u: return 8; case 0: return 9; } return 0; }
int s5(signed char x) { switch (x) { case -128: return 1; case -127: return 2; case -126: return 3; case -125: return 4; case -124: return 5; case 127: return 6; case 126: return 7; case 0: return 8; case -1: return 9; } return 0; }
int s6(int x) { int r = 0; switch (x) { case 100: r += 1; case 101: r += 2; case 102: r += 4; break; case 103: r += 8; case 104: case 105: case 106: r += 16; case 107: r += 32; default: r += 64; case 108: r += 128; } return r; }
int s7(int x) { switch (x & 0x3FF) {
#define C(n) case n: return n * 3 + 1;
#define D(n) C(n) C(n + 1) C(n + 2) C(n + 3) C(n + 4) C(n + 5) C(n + 6) C(n + 7)
#define E(n) D(n) D(n + 8) D(n + 16) D(n + 24) D(n + 32) D(n + 40) D(n + 48) D(n + 56)
  E(0) E(64) E(128) E(192) E(256) D(320) D(600) C(1000) C(1023) } return -7; }
int s8(int x) { switch (x) { case 7: return 1; case 9: return 2; case 11: return 3; case 13: return 4; case 15: return 5; case 17: return 6; case 19: return 7; case 21: return 8; case 23: return 9; } return 0; }
int main(void) {
    static const int t1[] = { -32768, -32767, -1, 0, 1, 2, 255, 256, 257, -256, -255, 32767, 32766 };
    static const long t3[] = { 0x10000L, 0, -1L, 0x7FFFFFFFL, -2147483647L - 1, 65535L, 0x10001L, 1, 2, -65536L, 0x20000L, 0x7FFFFFFEL, -2147483647L };
    static const unsigned t4[] = { 65535u, 65534u, 65533u, 65532u, 65531u, 65530u, 65529u, 32768u, 32767u, 32769u, 0, 1 };
    unsigned i; long h = 0;
    for (i = 0; i < 13; ++i) printf("%d%d ", s1(t1[i]), s3(t3[i]));
    for (i = 0; i < 12; ++i) printf("%d", s4(t4[i]));
    printf("\n");
    for (i = 0; i < 256; ++i) h = h * 3 + s2((unsigned char)i) + s5((signed char)i) * 7;
    for (i = 90; i < 120; ++i) h = h * 3 + s6(i) + s8(i - 90);
    for (i = 0; i < 2100; ++i) h = h * 5 + s7(i);
    printf("%ld\n", h);
    return 0;
}
