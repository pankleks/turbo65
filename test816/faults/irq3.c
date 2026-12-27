/* two interrupts: on_nmi() runs while on_irq() is active. COP takes the part of the second one here (sim816 has no NMI) */
#include <6502.h>
#include <stdio.h>
static unsigned char st1[256];
extern void nmi_stub (void);
volatile int g = 1, g2;
volatile int s1, s2, n1;
int next (void) { static int n; n += 3; g = n & 7; if (n > 1000) n = 0; __asm__ ("cop $00"); return n + g; }
int other (void) { static int n; n += 5; g2 = n & 7; if (n > 1000) n = 0; return n + g2; }
void on_nmi (void) { int a = other (), b = other (), c = other (); s2 += a * b - c + other (); }
unsigned char on_irq (void) { int a = next (), b = next (), c = next (); s1 = a * b - c + next (); ++n1; SEI (); return IRQ_HANDLED; }
int main (void) {
    *(void (**) (void)) 0xFFE4 = nmi_stub;
    set_irq (on_irq, st1, sizeof st1);
    while (n1 == 0) ;
    printf ("%d\n", s1); return 0; }
