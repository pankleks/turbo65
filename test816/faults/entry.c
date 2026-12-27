/* A function gets its last argument in the registers, but the flags are those of what the caller did last */
#include <stdio.h>
unsigned char c = 0, d = 5, e; signed char s = 0; unsigned w = 0; int i = 0; int v; long l; char* p = 0; char r[20];
extern void (*const f[6]) (int);
void af1 (int x);
void af2 (unsigned x);
void af3 (int x);
void af4 (char* x);
void af5 (unsigned char x);
void af6 (signed char x);
void af7 (long x);
void af8 (int a, int x);
void af9 (int x);
void ag1 (int x);
int ag2 (int x);
void ag3 (unsigned x);
void ag4 (unsigned x);
void ag5 (int x);
#define T(X) X; printf ("%d ", v)
int main (void)
{
    unsigned char k;
    T (if (c != 5) af1 (c)); T (if (c != 5) af2 (c)); T (if (c != 200) af3 (c)); T (if (w != 5) af4 ((char*) w)); T (if (p != r) af4 (p));
    T (if (c != 5) af5 (c)); T (if (s != 5) af6 (s)); T (if (w != 5) af7 (w)); T (if (w != 5) af8 (3, w)); T (if (w < 5) af9 (w)); T (if (w > 5) af9 (w); else ag1 (w));
    T (if (w != 256) v = ag2 (w)); T (if (w <= 5) ag3 (w)); T (if (w != 3) ag4 (w)); T (if (i > -5) af1 (i)); T (if (i > -5) af3 (i)); T (if (i != 1) ag5 (i));
    T (if (d == 5) af1 (d)); T (if (d == 5) af2 (d)); T (if (d == 5) af3 (d)); T (if (d == 5) af5 (d)); T (if (d == 5) af6 (d)); T (if (d == 5) af7 (d));
    T (if (d == 5) af8 (1, d)); T (if (d == 5) af9 (d)); T (if (d == 5) ag1 (d)); T (if (d == 5) v = ag2 (d)); T (if (d == 5) ag3 (d)); T (if (d == 5) ag4 (d));
    w = 256; i = -3;
    T (if (w == 256) af1 (w)); T (if (w == 256) af3 (w)); T (if (w == 256) ag1 (w)); T (if (w == 256) ag5 (w)); T (if (w == 256) af8 (1, w)); T (if (i == -3) af3 (i));
    for (k = 0; k < sizeof (f) / sizeof (f[0]); ++k) { T (f[k] (256)); T (f[k] (0)); T (f[k] (-256)); T (if (c != 5) f[k] (c)); T (if (w == 256) f[k] (w)); T (if (i == -3) f[k] (i)); }
    printf ("%d %d\n", r[0], e);
    return 0;
}
