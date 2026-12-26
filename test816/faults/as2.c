/* inline assembly: the registers and the flags at its border, variables around it */
#include <stdio.h>
unsigned char m[8]; unsigned gw; unsigned tab[4] = { 1, 2, 3, 4 };
unsigned f1(unsigned n) { unsigned s = 0, i; for (i = 0; i < n; ++i) { __asm__("inc %v", gw); s += gw + tab[i & 3]; } return s; }
unsigned f2(unsigned char k) { unsigned char i; unsigned s = 0; for (i = 0; i < k; ++i) { __asm__("ldx #$00"); __asm__("ldy #$00"); __asm__("lda #$00"); s += i * 3; } return s; }
unsigned f3(unsigned a) { unsigned b = a + 1; __asm__("lda #$12"); __asm__("ldx #$34"); __asm__("sta %v", m); __asm__("stx %v+1", m); return b + *(unsigned*)m; }
unsigned f4(unsigned a) { gw = a; __asm__("lda %v", gw); __asm__("clc"); __asm__("adc #$01"); __asm__("sta %v", gw); __asm__("lda %v+1", gw); __asm__("adc #$00"); __asm__("sta %v+1", gw); return gw; }
int f6(void) { __asm__("lda #$80"); __asm__("ldx #$FF"); return __AX__; }
unsigned char f7(unsigned char x) { m[2] = x; __asm__("asl %v+2", m); __asm__("rol %v+3", m); return m[2] + m[3]; }
int main(void) { printf("%u %u %u %u %d %u\n", f1(7), f2(9), f3(100), f4(0x12FF), f6(), f7(0xC1)); return 0; }
