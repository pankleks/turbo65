/* a byte that is computed with the carry, 7 bits to the left (8-bit CPUs) */
#include <stdio.h>
unsigned long g = 32; signed char c = -100;
int f (void) { signed char v; v = -10; v = v + g; return 128 * v; }
int h (signed char x) { return 128 * (signed char) (x - 3); }
unsigned k (unsigned char x) { return (unsigned char) (x + 200) << 7; }
int main (void) { printf ("%d %d %d %u %u\n", f (), h (c), h (5), k (100), k (7)); return 0; }
