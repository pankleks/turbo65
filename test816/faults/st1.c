#include <stdio.h>
#include <string.h>
struct P2 { unsigned char a, b; };
struct P4 { int x, y; };
struct P3 { unsigned char a, b, c; };
struct Big { int a[5]; long l; char c; };
struct BF { unsigned a:3; unsigned b:5; unsigned c:9; int d:4; unsigned e:1; unsigned long f:20; } bf;
union U { unsigned long l; unsigned w[2]; unsigned char b[4]; struct P4 p; } u;
struct P2 mk2(unsigned char a, unsigned char b) { struct P2 r; r.a = a; r.b = b; return r; }
struct P4 mk4(int x, int y) { struct P4 r; r.x = x; r.y = y; return r; }
struct P4 sw4(struct P4 p) { struct P4 r; r.x = p.y; r.y = p.x; return r; }
struct P2 sw2(struct P2 p) { unsigned char t = p.a; p.a = p.b; p.b = t; return p; }
void mkb(struct Big* p, int k) { struct Big b; int i; for (i = 0; i < 5; ++i) b.a[i] = k * i; b.l = (long)k * 100000L; b.c = (char)k; *p = b; }
int sumb(struct Big* b) { return b->a[0] + b->a[1] + b->a[2] + b->a[3] + b->a[4] + (int)(b->l >> 8) + b->c; }
void mk3(struct P3* p, unsigned char a) { struct P3 r; r.a = a; r.b = a + 1; r.c = a + 2; *p = r; }
int main(void) {
    struct P2 a, b; struct P4 c, d; struct Big e, f; struct P3 g;
    a = mk2(1, 2); c = mk4(-5, 300); b = sw2(a); d = sw4(c); d = sw4(sw4(d)); mkb(&e, 7); f = e; f.a[2] += 1; mk3(&g, 250);
    printf("%d %d %d %d %d %d %d %d %d %d %d\n", b.a, b.b, d.x, d.y, sumb(&e), sumb(&f), g.a, g.b, g.c, mk4(3, 4).y, sw4(mk4(8, 9)).x);
    bf.a = 9; bf.b = 0x3F; bf.c = 0x1FF + 2; bf.d = -3; bf.e = 3; bf.f = 0xFFFFFul + 5;
    printf("%u %u %u %d %u %lu\n", bf.a, bf.b, bf.c, bf.d, bf.e, (unsigned long)bf.f);
    bf.a++; bf.b += 30; bf.c <<= 3; bf.d *= 3; bf.e ^= 1; bf.f = bf.f * 9;
    printf("%u %u %u %d %u %lu %d %d\n", bf.a, bf.b, bf.c, bf.d, bf.e, (unsigned long)bf.f, bf.d < 0, bf.a - 5 < 0);
    u.l = 0x12345678ul; u.b[1] = 0xAB; u.w[1] += 0x1111;
    printf("%lx %x %x %d %d\n", u.l, u.w[0], u.b[3], u.p.x, u.p.y);
    u.p = sw4(u.p); printf("%lx\n", u.l);
    return memcmp(&e, &f, sizeof e) != 0;
}
