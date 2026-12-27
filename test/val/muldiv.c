/*
  Multiplication, division and remainder of all sizes against sums and
  shifts: numbers of all lengths, the edges, the remainder next to the
  quotient, constants, the conversion to text.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <cc65.h>

typedef unsigned char uc;
typedef unsigned int ui;
typedef unsigned long ul;

static unsigned failures;
static ul seed = 61000000UL;

static const ul edge[] = {
    0, 1, 2, 3, 7, 10, 100, 127, 128, 255, 256, 257, 1000, 32767, 32768UL, 32769UL, 65280UL, 65534UL, 65535UL,
    65536UL, 65537UL, 0xFFFFFFUL, 0x1000000UL, 0x7FFFFFFFUL, 0x80000000UL, 0x80000001UL, 0xFFFF0000UL, 0xFFFFFF80UL, 0xFFFFFFFFUL
};
#define EDGES (sizeof (edge) / sizeof (edge[0]))

static void fail (const char* what, ul a, ul b)
{
    if (++failures < 20) {
        printf ("%s: %lx %lx\n", what, a, b);
    }
}

/* the right results, without the routines of the library */

static ul mul (ul a, ul b)
{
    ul r = 0;
    while (b) {
        if (b & 1) {
            r += a;
        }
        a <<= 1;
        b >>= 1;
    }
    return r;
}

static ul rest;
static ul divide (ul a, ul b)
{
    uc i, high;
    rest = 0;
    for (i = 0; i < 32; ++i) {
        high = (rest & 0x80000000UL) != 0;
        rest <<= 1;
        if (a & 0x80000000UL) {
            rest |= 1;
        }
        a <<= 1;
        if (high || rest >= b) {
            rest -= b;
            a |= 1;
        }
    }
    return a;
}

static ul number (void)
/* a random number of a random length */
{
    static uc n;
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    n = (n + 11) & 31;
    return seed >> n;
}

static void words (ui a, ui b)
{
    int sa = a, sb = b, q, r;
    ui uq, ur;
    ul p = mul (a, b);

    if ((ui) (a * b) != (ui) p) fail ("*", a, b);
    if ((ul) a * b != p) fail ("u16 * u16 = 32", a, b);
    if (sa < 0) p -= (ul) b << 16;
    if (sb < 0) p -= (ul) a << 16;
    if ((long) sa * sb != (long) p) fail ("s16 * s16 = 32", a, b);
    if ((ui) (a * (uc) b) != (ui) mul (a, (uc) b)) fail ("u16 * u8", a, b);
    if (umul16x16r32 (a, b) != mul (a, b)) fail ("umul16x16r32", a, b);
    if (umul16x8r32 (a, (uc) b) != mul (a, (uc) b)) fail ("umul16x8r32", a, b);
    if (umul8x8r16 ((uc) a, (uc) b) != (ui) mul ((uc) a, (uc) b)) fail ("umul8x8r16", a, b);
    if (imul16x16r32 (sa, sb) != (long) p) fail ("imul16x16r32", a, b);
    if (b == 0) return;

    p = divide (a, b);
    if (a / b != (ui) p) fail ("u/", a, b);
    if (a % b != (ui) rest) fail ("u%", a, b);
    uq = a / b;
    ur = a % b;
    if (uq != (ui) p || ur != (ui) rest) fail ("u/%", a, b);

    p = divide (sa < 0 ? -a : a, sb < 0 ? -b : b);
    if ((sa ^ sb) < 0) p = -p;
    if (sa < 0) rest = -rest;
    if ((ui) (sa / sb) != (ui) p) fail ("s/", a, b);
    if ((ui) (sa % sb) != (ui) rest) fail ("s%", a, b);
    q = sa / sb;
    r = sa % sb;
    if ((ui) q != (ui) p || (ui) r != (ui) rest) fail ("s/%", a, b);
}

static void longs (ul a, ul b)
{
    long sa = a, sb = b, sq, sr;
    ul p, q, r;

    if (a * b != mul (a, b)) fail ("l*", a, b);
    if (a * (ui) b != mul (a, (ui) b)) fail ("l * u16", a, b);
    if (b == 0) return;

    p = divide (a, b);
    if (a / b != p) fail ("ul/", a, b);
    if (a % b != rest) fail ("ul%", a, b);
    q = a / b;
    r = a % b;
    if (q != p || r != rest) fail ("ul/%", a, b);
    if (b < 65536UL && p < 65536UL && udiv32by16r16 (a, (ui) b) != (p | rest << 16)) fail ("udiv32by16r16", a, b);

    p = divide (sa < 0 ? -a : a, sb < 0 ? -b : b);
    if ((sa ^ sb) < 0) p = -p;
    if (sa < 0) rest = -rest;
    if (sa / sb != (long) p) fail ("l/", a, b);
    if (sa % sb != (long) rest) fail ("l%", a, b);
    sq = sa / sb;
    sr = sa % sb;
    if (sq != (long) p || sr != (long) rest) fail ("l/%", a, b);
}

static ui both (uc a)
/* the two results one after the other */
{
    uc q = a / 10, r = a % 10;
    return (ui) q * 256 + r;
}

static void bytes (uc a)
{
    uc b = 0, q = 0, r = 0;
    ui p = 0;
    do {
        if ((ui) (a * b) != p) fail ("u8 * u8", a, b);
        p += a;
        if (a) {
            if (b / a != q || b % a != r) fail ("u8 / u8", b, a);
            if (++r == a) {
                r = 0;
                ++q;
            }
        }
    } while (++b);
}

static void constants (ul l)
{
    ui u = (ui) l;
    int i = u;
    uc c = (uc) u;
    ul q;

    q = divide (u, 10);
    if (u / 10 != (ui) q || u % 10 != (ui) rest) fail ("u16 / 10", u, 10);
    q = divide (c, 10);
    if (c / 10 != (uc) q || c % 10 != (uc) rest) fail ("u8 / 10", c, 10);
    if (both (c) != ((ui) q * 256 | (ui) rest)) fail ("u8 / 10, % 10", c, 10);
    q = divide (c, 7);
    if (c / 7 != (uc) q || c % 7 != (uc) rest) fail ("u8 / 7", c, 7);
    q = divide (u & 1023, 100);
    if ((u & 1023) / 100 != (ui) q) fail ("u10 / 100", u & 1023, 100);
    q = divide (l, 10);
    if (l / 10 != q || l % 10 != rest) fail ("u32 / 10", l, 10);
    q = divide (i < 0 ? -u : u, 8);
    if (i / 8 != (i < 0 ? -(int) q : (int) q) || i % 8 != (i < 0 ? -(int) rest : (int) rest)) fail ("s16 / 8", u, 8);
    if (i % 2 != (i < 0 ? -(i & 1) : (i & 1))) fail ("s16 % 2", u, 2);
    if ((ui) (u * 100) != (ui) mul (u, 100)) fail ("* 100", u, 100);
    if ((ui) (i * -7) != (ui) -mul (u, 7)) fail ("* -7", u, 7);
    if (l * 1000 != mul (l, 1000)) fail ("l * 1000", l, 1000);
}

static void text (ul l)
{
    static char a[40], b[40];
    static char* p;
    ul v;
    uc base = (uc) (l % 15) + 2;

    p = b + sizeof (b) - 1;
    v = l;
    do {
        v = divide (v, base);
        *--p = "0123456789abcdef"[(uc) rest];
    } while (v);
    ultoa (l, a, base);
    if (stricmp (a, p) != 0) fail ("ultoa", l, base);
    if (l < 65536UL) {
        utoa ((ui) l, a, base);
        if (stricmp (a, p) != 0) fail ("utoa", l, base);
    }
    ltoa ((long) l, a, 10);
    if (atol (a) != (long) l) fail ("ltoa", l, 10);
    itoa ((int) l, a, 10);
    if (atoi (a) != (int) l) fail ("itoa", l, 10);
}

int main (void)
{
    static volatile ui zero;
    static volatile ul sum;
    uc i, j;
    ul a;

    /* no result, but an end */
    sum = 1000 / zero + 1000 % zero + (uc) 100 / (uc) zero + (ui) (-1000 / (int) zero);
    sum += 100000UL / (ul) zero + 100000UL % (ul) zero;

    for (i = 0; i < 250; i += 31) {
        bytes (i);
    }
    bytes (255);
    for (i = 0; i < EDGES; ++i) {
        for (j = 0; j < EDGES; ++j) {
            if (i < 19 && j < 19) {
                words ((ui) edge[i], (ui) edge[j]);
            }
            if ((uc) (i ^ j) & 1) {
                longs (edge[i], edge[j]);
            }
            /* the largest quotients of 16 bits: remainders of 17 bits on the way */
            if (i < 19 && j < 19 && edge[j]) {
                longs (mul (edge[i], edge[j]) + edge[j] - 1, edge[j]);
            }
        }
        constants (edge[i]);
        text (edge[i]);
    }
    for (i = 0; i < 200; ++i) {
        a = number ();
        longs (a, number ());
        words ((ui) a, (ui) number ());
        words ((ui) (a >> 16), (ui) number ());
        constants (a);
        text (a);
    }
    printf ("failures: %u\n", failures);
    return failures != 0;
}
