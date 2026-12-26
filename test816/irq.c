#include <6502.h>
#include <stdio.h>
#include <string.h>
static unsigned char stack[256];
volatile unsigned ticks; volatile unsigned long sum;
static unsigned long mix (unsigned long x, unsigned y) { unsigned long z = x * y; return z / 7 + (x << 3) + y; }
static unsigned char tick (void) { ++ticks; sum += mix (ticks, 1234); return IRQ_HANDLED; }
int main (void) {
    unsigned i; unsigned long s = 0, t = 0;
    for (i = 0; i < 2000; ++i) s = mix (s, i) + i * 3;
    printf ("%lu\n", s); s = 0;
    set_irq (tick, stack, sizeof (stack));
    for (i = 0; i < 2000; ++i) s = mix (s, i) + i * 3;
    SEI ();
    for (i = 1; i <= ticks; ++i) t += mix (i, 1234);
    printf ("%lu %s %s\n", s, t == sum ? "ok" : "BAD", ticks > 100 ? "many" : "few");
    return 0;
}
