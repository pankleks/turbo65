/* malloc() in assembly code calls a C function, strdup() of the library calls malloc() */
#include <stdio.h>
#include <string.h>
volatile int g = 1;
int sum;
char pool[40];
int next (void) { static int n; n += 3; g = n & 7; for (;n > 1000;) { n -= 900; g ^= 1; } return n + g; }
void count (void) { int a = next (), b = next (), c = next (); sum += a * b - c + next (); }
int main (void) { int k = g + 1000, l = g + 2000; (void) strdup ("abc"); printf ("%d %d\n", sum, k + l); return 0; }
