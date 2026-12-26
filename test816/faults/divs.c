/* Products and divisions of all sizes, a / b beside a % b, with values at the borders and random ones */
#include <stdio.h>
#ifdef __CC65__
typedef unsigned char u8; typedef signed char s8; typedef unsigned u16; typedef int s16; typedef unsigned long u32; typedef long s32;
#else
typedef unsigned char u8; typedef signed char s8; typedef unsigned short u16; typedef short s16; typedef unsigned u32; typedef int s32;
#endif
static u32 h = 5381, rnd = 12345;
static void put (u32 v) { h = ((h << 5) | (h >> 27)) ^ v; }
static u32 next (void) { rnd ^= rnd << 13; rnd ^= rnd >> 17; rnd ^= rnd << 5; return rnd; }

static void words (u16 a, u16 b)
{
    s16 x = (s16) a, y = (s16) b;
    u16 q, r; s16 sq, sr;
    put ((u16) (a * b)); put ((u32) a * b); put ((u32) ((s32) x * y)); put ((u32) ((s32) x * (u8) b));
    if (b) {
        q = a / b; r = a % b; put (q); put (r); put ((u16) (q ^ r));
        r = a % b; q = a / b; put ((u16) (r - q));
        if (!(a == 0x8000 && b == 0xFFFF)) {
            sq = x / y; sr = x % y; put ((u32) (s32) sq); put ((u32) (s32) sr); put ((u16) (sq * y + sr));
            put ((u32) (s32) (s16) (x % y)); put ((u32) (s32) (s16) (x / y));
        }
    }
    q = a / 10; r = a % 10; put (q); put (r); put (a / 256); put (a % 1000 + a / 1000);
    sq = x / 7; sr = x % 7; put ((u32) (s32) sq); put ((u32) (s32) sr);
}

static void bytes (u8 a, u8 b)
{
    u8 q, r; s8 x = (s8) a, y = (s8) b;
    put ((u16) (a * b)); put ((u32) (s32) (s16) (x * y)); put ((u8) (a * b));
    if (b) { q = a / b; r = a % b; put (q); put (r); put ((u32) (s32) (s16) (x / y)); put ((u32) (s32) (s16) (x % y)); }
}

static void longs (u32 a, u32 b)
{
    s32 x = (s32) a, y = (s32) b;
    u32 q, r;
    put (a * b); put (a * (u16) b); put ((u32) ((s16) a) * b);
    if (b) {
        q = a / b; r = a % b; put (q); put (r); put (q * b + r - a);
        if (!(a == 0x80000000UL && b == 0xFFFFFFFFUL)) { put ((u32) (x / y)); put ((u32) (x % y)); }
        if ((u16) b) { q = a / (u16) b; r = a % (u16) b; put (q ^ r); put (r); }
        if ((u8) b) { q = a / (u8) b; r = a % (u8) b; put (q); put ((u8) r); }
    }
    q = a / 10; r = a % 10; put (q); put (r); put (a / 10000); put (a % 10000);
}

static const u32 edge[] = { 0, 1, 2, 3, 7, 10, 0x7F, 0x80, 0x81, 0xFE, 0xFF, 0x100, 0x101, 0x1FF, 0x7FFF, 0x8000, 0x8001, 0xFF00, 0xFFFE, 0xFFFF,
    0x10000, 0x10001, 0x1FFFF, 0xFFFFFF, 0x1000000, 0x1000001, 0x7FFFFFFF, 0x80000000, 0x80000001, 0xFFFF0000, 0xFFFFFF00, 0xFFFFFFFE, 0xFFFFFFFF };
#define N (sizeof (edge) / sizeof (edge[0]))
int main (void)
{
    u8 i, j; u16 k; u32 a, b;
    for (i = 0; i < N; ++i) for (j = 0; j < N; ++j) { words ((u16) edge[i], (u16) edge[j]); bytes ((u8) edge[i], (u8) edge[j]); longs (edge[i], edge[j]); }
    printf ("%08lx\n", (unsigned long) h);
    for (k = 0; k < 200; ++k) {
        a = next (); b = next (); b >>= next () & 31; a >>= next () & 15;
        words ((u16) a, (u16) b); bytes ((u8) a, (u8) b); longs (a, b);
        if ((k & 63) == 0) printf ("%08lx\n", (unsigned long) h);
    }
    printf ("%08lx\n", (unsigned long) h);
    return 0;
}
