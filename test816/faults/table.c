/* C functions in a table of an assembler file */
#include <stdio.h>
extern void (*const table[3])(void);
volatile int g = 1;
int sum;
int next (void) { static int n; n += 3; g = n & 7; for (;n > 1000;) { n -= 900; g ^= 1; } return n + g; }
void leaf (void) { int a = next (), b = next (), c = next (); sum += a * b - c + next (); }
void outer (void) { int x = g + 100, y = g + 200, z = g + 300; table[1] (); table[1] (); sum += x + y + z; }
int main (void) { int k = g + 1000, l = g + 2000; table[0] (); printf ("%d %d\n", sum, k + l); return 0; }
