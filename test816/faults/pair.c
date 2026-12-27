/* crc_16() is no entry of crc() with 16 bits */
#include <stdio.h>
int crc (int a, int b); int crc_16 (int a, int b);
int main (void) { printf ("%d %d\n", crc (1, 2), crc_16 (1, 2)); return 0; }
