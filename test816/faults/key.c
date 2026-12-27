/* an assembler function calls a C function with two arguments */
#include <stdio.h>
void run (void);
int got;
void __fastcall__ on_key (int a, int b) { got = a * 10 + b; }
int main (void) { on_key (1, 2); run (); printf ("%d\n", got); return 0; }
