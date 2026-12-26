/* functions that run in the interrupt and outside of it, or only there */
void __fastcall__ on_irq (void (*fn) (void)); void off_irq (void);
unsigned ticks, s2; unsigned char a[20];
unsigned k (unsigned x, unsigned y) { unsigned a = x ^ 0x55, b = y + 3; return a * b + (a >> 2); }
unsigned deep (unsigned x, unsigned y) { unsigned i, s = 0; for (i = 0; i < 4; ++i) s += k (x + i, y - i); return s; }
void h (void) { unsigned char i; for (i = 0; i < 5; ++i) s2 += deep (s2, i); ++ticks; }
unsigned long lm (unsigned long x, unsigned long y) { return x * y / 7 + k ((unsigned) x, 5); }
int main (void)
{
    unsigned r1, r2; unsigned long l1, l2; unsigned i, n = 0;
    r1 = deep (5, 9); l1 = lm (100000UL, 77UL);
    on_irq (h);
    for (i = 0; i < 300; ++i) { r2 = deep (5, 9); l2 = lm (100000UL, 77UL); n += r1 != r2 || l1 != l2; }
    off_irq ();
    return ticks < 4 ? 2 : n != 0;
}
