/* addresses of functions in a table of inline assembly code */
#include <stdio.h>
volatile int g = 1; int sum;
int next (void) { static int n; n += 3; g = n & 7; for (;n > 1000;) { n -= 900; g ^= 1; } return n + g; }
void leaf (void) { int a = next (), b = next (), c = next (); sum += a * b - c + next (); }
void two (void) { __asm__ ("jmp @go"); __asm__ ("@tab: .addr %v,%v", next, leaf); __asm__ ("@go: lda @tab+2"); __asm__ ("ldx @tab+3"); __asm__ ("jsr callax"); }
int main (void) { int k = g + 1000, l = g + 2000; __asm__ (".import callax"); two (); printf ("%d %d\n", sum, k + l); return 0; }
