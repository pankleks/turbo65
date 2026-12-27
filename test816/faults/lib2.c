/* a function of the library calls one of the program */
#include <stdio.h>
const char* a; const char* b;
unsigned char __fastcall__ _sysrename (const char* oldname, const char* newname) { a = oldname; b = newname; return 0; }
int main (void) {
    int r = rename ("one", "two");
    printf ("%d %s %s\n", r, a, b); return 0; }
