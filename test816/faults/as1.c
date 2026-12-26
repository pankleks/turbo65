#include <stdio.h>
unsigned char m[4]; unsigned gw;
unsigned f(unsigned a, unsigned b) {
    unsigned c = a * 3 + b, d = a ^ b; unsigned char e = (unsigned char)(a >> 4);
    __asm__("lda #$5A"); __asm__("sta %v", m); __asm__("ldx #$11"); __asm__("ldy #$22"); __asm__("stx %v+1", m); __asm__("sty %v+2", m);
    c += d;
    __asm__("php"); __asm__("sei"); __asm__("plp"); __asm__("sec"); __asm__("lda #$FF"); __asm__("adc #$01"); __asm__("sta %v+3", m);
    return c + d + e + m[0] + m[1] + m[2] + m[3];
}
unsigned long h(unsigned long x) { unsigned long y = x * 5; __asm__("ldy #$FF"); __asm__("ldx #$FF"); __asm__("lda #$FF"); __asm__("clc"); __asm__("cld"); return y + x; }
int main(void) { gw = 0xFE; printf("%u %u %lu\n", f(1000, 77), 0, h(0x01020304ul)); return 0; }
