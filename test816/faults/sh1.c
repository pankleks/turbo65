#include <stdio.h>
volatile unsigned vu; volatile int vi; volatile unsigned long vl; volatile long vsl; volatile unsigned char vc; volatile signed char vsc;
unsigned shl(unsigned x, unsigned char n) { return x << n; }
unsigned shr(unsigned x, unsigned char n) { return x >> n; }
int sar(int x, unsigned char n) { return x >> n; }
unsigned long lshl(unsigned long x, unsigned char n) { return x << n; }
unsigned long lshr(unsigned long x, unsigned char n) { return x >> n; }
long lsar(long x, unsigned char n) { return x >> n; }
int main(void) {
    unsigned char n; unsigned a = 0xA5C3; int b = -23165; unsigned long c = 0xA5C3F00Ful; long d = -1513885681L;
    for (n = 0; n < 16; ++n) printf("%04x %04x %04x ", shl(a, n), shr(a, n), (unsigned)sar(b, n));
    printf("\n");
    for (n = 0; n < 32; ++n) printf("%08lx %08lx %08lx ", lshl(c, n), lshr(c, n), (unsigned long)lsar(d, n));
    printf("\n");
    vu = 0x8001; vi = -32768; vl = 0x80000001ul; vsl = -2147483647L - 1; vc = 0x81; vsc = -128;
#define P(e) printf("%d ", (int)(e))
    P(vi < 0); P(vi <= -32768); P(vi < -32767); P(vi > 32767); P(vi >= 32767); P(vi - 1 < 0); P(vu > 32768u); P(vu >= 0x8001u); P(vu < 0x8002u); P(vu <= 0xFFFFu); P(vu > 0xFFFFu);
    P(vsl < 0); P(vsl <= -2147483647L - 1); P(vl > 0x80000000ul); P(vl <= 0xFFFFFFFFul); P(vl > 0xFFFFFFFFul); P(vl >= 0x80000001ul); P(vl < 0x80000001ul);
    P(vc > 128); P(vc >= 129); P(vc < 129); P(vsc < -127); P(vsc <= -128); P(vsc < 0); P(vsc > 127); P(vc - 130 < 0); P((unsigned char)(vc + 127) == 0); P(vc + 127 == 256);
    P((vi >> 15)); P(vu >> 15); P((int)vu >> 15); P(vi / 2); P(vi % 7); P(-vi == vi); P(vu / 3); P(vu % 255); P(vsl / 65536L); P(vsl % 65537L); P(vl / 65537ul); P(vl % 3ul);
    P(vsc / 2); P(vsc % 3); P(vsc >> 1); P((signed char)(vsc - 1)); P((unsigned char)(vc << 1)); P(vc << 1); P(vc << 8); P((vc << 8) >> 8); P(((int)vc << 8) < 0);
    P(vi == (int)0x8000); P(vu == 0x8001); P((long)vi == -32768L); P((long)vu == 32769L); P((unsigned long)vi == 0xFFFF8000ul); P((long)vsc == -128L); P((unsigned)vsc == 0xFF80u);
    printf("\n");
    return 0;
}
