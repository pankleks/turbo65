/* Members of a returned struct: what lies above a char or a bit-field does not belong to it */
#include <stdio.h>
typedef struct { unsigned char a, b; int c; } T4;
typedef struct { signed char a, b; } T2;
typedef struct { signed char a, b, c; } T3;
typedef struct { unsigned char a; } T1;
typedef struct { signed char a; signed int b : 3; unsigned c : 5; signed int d : 9; signed int e : 7; } B4;
typedef struct { unsigned char a : 8; unsigned char b : 8; } B2;
typedef struct { signed long a : 20; unsigned long b : 12; } L4;
typedef struct { T2 x, y; } N4;
typedef struct { int n; char* p; } I2;
I2 i = {0, "a"};
T4 g = {0x91, 0xA2, 0x8344}; T2 h = {-3, 0x66}; T1 m = {200}; B4 n = {-100, -3, 21, -200, -33}; B2 o = {250, 129}; L4 p = {-70000, 3000}; N4 q = {{1, -2}, {-3, 4}};
T4 r4 (void) { return g; }
T2 r2 (void) { return h; }
T1 r1 (void) { return m; }
B4 rb (void) { return n; }
I2 ri (void) { return i; }
B2 rc (void) { return o; }
L4 rl (void) { return p; }
N4 rn (void) { return q; }
int main (void) {
    printf ("%d %d %d %d\n", r4 ().a, r4 ().b + 1, r4 ().c, r4 ().a > 200);
    printf ("%d %d %d %d\n", r2 ().a, r2 ().b, r2 ().a < 0, r2 ().a * 2);
    printf ("%d %d %d %d\n", 5, -6, -7, r1 ().a);
    printf ("%d %d %d %d %d\n", rb ().a, rb ().b, rb ().c, rb ().d, rb ().e);
    printf ("%u %u %ld %lu\n", rc ().a, rc ().b, (long) rl ().a, (unsigned long) rl ().b);
    printf ("%d %d %d %d\n", rn ().x.a, rn ().x.b, rn ().y.a, rn ().y.b);
    { int z = rb ().c == 21, w = rb ().b < 0 ? 5 : 6; if (rb ().b) z += 2; if (rb ().d > 0) z += 4; if (rc ().a) z += 8; if (!rl ().b) z += 16; printf ("%d %d %d %d\n", z, w, rb ().c + rb ().e, -rb ().d * 2); }
    printf ("%ld %ld %d %d\n", (long) r4 ().c, r4 ().c + 1L, ri ().n ? 1 : 2, !ri ().p);
    return 0;
}
