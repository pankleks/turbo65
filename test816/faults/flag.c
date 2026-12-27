/* Flags and the carry: Z of 16 bits is not that of the low byte, code behind two ways that knows the carry only in one of them,
** a carry that does not live until its byte */
#include <stdio.h>
unsigned r, g, w, top, y, z, b; unsigned char c, d, hits, lt;
void a1 (unsigned* p) { unsigned v = *p; unsigned char t = v; w = v; c = t; if (t) hits |= 1; }
void a2 (unsigned* p) { unsigned v = *p, t; w = v; t = v & 0xFF; c = t; if (t == 0) hits |= 2; }
void a3 (unsigned a, unsigned b) { unsigned v = a + b, t; w = v; t = v & 0xFF; c = t; if (t) hits |= 4; }
void a4 (unsigned* p) { unsigned v = *p; unsigned char t; w = v; t = v; c = t; d = t; if (t) hits |= 8; }
void a5 (unsigned a) { unsigned v = a << 1; unsigned char t; w = v; t = v; d = t; c = t + 1; if (t) hits |= 16; }
void b1 (unsigned char k, unsigned char c, unsigned w) { if (k) r = (c << 1) + g; else r = (w << 1) + g; }
void b2 (unsigned char k, unsigned char c, unsigned char d, unsigned w) { if (k) r = (unsigned) (c + d) + g; else r = (w + d) + g; }
void b3 (unsigned char k, unsigned char c, unsigned w) { if (k) r = (w << 1) + g; else r = (c << 1) + g; }
void b4 (unsigned char k, unsigned char c, unsigned w) { if (k) r = g + (c << 1); else r = g + (w << 1); }
void __fastcall__ c1 (unsigned p) { y = p + 0x300; z = (p + 0x300) + b; }
void __fastcall__ c2 (unsigned p) { y = p + 0x300; lt = (unsigned) (p + 0x300) < b; }
void __fastcall__ c3 (unsigned p) { y = p ^ 0x300; z = (p + 0x300) << 1; }
void __fastcall__ c4 (unsigned p) { y = p + 0x300; z = (p + 0x300) - b; }
unsigned char __fastcall__ d1 (unsigned p) { top = p + 256; if ((unsigned) (p + 256) > b) return 1; return 0; }
unsigned char __fastcall__ d2 (unsigned p) { top = p + 256; return (unsigned) (p + 256) < b; }
unsigned __fastcall__ d3 (unsigned p) { top = p - 0x200; return (unsigned) (p - 0x200) - b; }
/* (not inlined) */
void (* const pc[]) (unsigned) = { c1, c2, c3, c4 };
unsigned char (* const pd[]) (unsigned) = { d1, d2 };
unsigned (* const pe[]) (unsigned) = { d3 };
int main (void)
{
    static unsigned x = 0x0100;
    static const unsigned t[] = { 0, 1, 0xFF, 0x100, 0x1FF, 0x8000, 0xFCFF, 0xFDFF, 0xFFFF, 0x1234, 0x80, 0x1000, 0x10FF, 0x1101, 0x1200 };
    unsigned char i, j;
    unsigned s = 0;
    a1 (&x); a2 (&x); a3 (0x80, 0x80); a4 (&x); a5 (0x80);
    printf ("%u ", hits);
    g = 5; b1 (0, 1, 0x8001); printf ("%u ", r); b2 (0, 1, 2, 0xFFFF); printf ("%u ", r); b3 (1, 1, 0x8001); printf ("%u ", r); b4 (0, 1, 0x8001); printf ("%u\n", r);
    for (i = 0; i < 15; ++i) {
        for (j = 0; j < 15; ++j) {
            unsigned a = t[i];
            b = t[j];
            pc[0] (a); s = s * 3 + z; pc[1] (a); s = s * 3 + lt; pc[2] (a); s = s * 3 + z; pc[3] (a); s = s * 3 + z;
            s = s * 3 + pd[0] (a); s = s * 3 + pd[1] (a); s = s * 3 + pe[0] (a) + top;
        }
        printf ("%u ", s);
    }
    printf ("\n");
    return 0;
}
