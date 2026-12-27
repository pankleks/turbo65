/* The functions of entry.c: those of the first set are only called, so they get their argument in a register of 16 bits; the
** addresses of the others are used
*/
extern int v; extern unsigned char e; extern char r[20];
#define SET(S) \
    void S##f1 (int x) { if (x) v = 105; else v = 7; } \
    void S##f2 (unsigned x) { switch (x) { case 0: case 9: case 12: case 20: v = 1; break; default: v = 2; } } \
    void S##f3 (int x) { if (x < 0) v = 3; else v = x + 4; } \
    void S##f4 (char* x) { if (x) *x = 5; v = !x; } \
    void S##f5 (unsigned char x) { if (x) v = 6; else v = 8; } \
    void S##f6 (signed char x) { v = x < 0 ? 9 : x ? 10 : 11; } \
    void S##f7 (long x) { if (x) v = 12; else v = 13; } \
    void S##f8 (int a, int x) { v = a; if (x) v += 14; e += 3; if (x) v += v + e; } \
    void S##f9 (int x) { if (!x) return; S##f1 (x - 1); } \
    void S##g1 (int x) { if (x == 256) S##f2 (x); else S##f2 (x); if (x) ++v; } \
    int S##g2 (int x) { return x ? x : -1; } \
    void S##g3 (unsigned x) { while (x) { v += x; x >>= 1; } } \
    void S##g4 (unsigned x) { do { v += x + r[x]; } while (x && --x); } \
    void S##g5 (int x) { v = (x & 255) ? 15 : x ? 16 : 17; }
SET (a)
SET (b)
void (*const f[]) (int) = {bf1, bf2, bf3, bf9, bg1, bg5};
