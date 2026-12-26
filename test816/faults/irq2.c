/* the same with a handler that is stored in a variable that no C file has: here a vector */
void __fastcall__ on_irq (void (*fn) (void)); void off_irq (void);
unsigned ticks, s2;
void idle (void) {}
unsigned k (unsigned x, unsigned y) { unsigned a = x ^ 0x55, b = y + 3; return a * b + (a >> 2); }
void h (void) { unsigned a = k (s2, 1), b = k (s2, 2), c = k (a, b); s2 += a + b + c; ++ticks; }
int main (void)
{
    unsigned r1, r2, i, n = 0;
    r1 = k (k (5, 9), k (7, 8));
    *(void (**) (void)) 0x0200 = 0;
    (void) idle;
    on_irq (h);
    for (i = 0; i < 5000; ++i) { r2 = k (k (5, 9), k (7, 8)); n += r1 != r2; }
    off_irq ();
    return ticks < 4 ? 2 : n != 0;
}
