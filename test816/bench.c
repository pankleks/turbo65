/* bench.c - functions as the games have them, for the size and speed of the compiler's code (bench.sh). Each b_ function is called
 * with the same data; the checksum shows that the results are right. */
#include <stdio.h>
#include <string.h>

typedef unsigned char u8;
typedef unsigned u16;
typedef struct { int x, y, z; u8 type, state; int dx, dy; u8 tics; u8 flags; int health; } thing_t;     /* 18 bytes */
typedef struct { u8 op, arg; int val; } cmd_t;

#define THINGS 24
thing_t things[THINGS];
u8 map[256];
int tab[64];
u8 text[80];
u8 lum[64];
u16 seed = 12345;
u8 key, last_key;
int camera_x, camera_y;
long score;
cmd_t prog[] = { {1, 3, 100}, {2, 1, -5}, {3, 0, 7}, {4, 2, 9}, {1, 5, 1000}, {5, 0, 0}, {2, 2, 44}, {6, 1, 3}, {3, 3, 3}, {0, 0, 0} };
int regs[8];

u16 b_rand(void) { seed ^= seed << 7; seed ^= seed >> 9; seed ^= seed << 8; return seed; }

/* things: 16-bit arithmetic with fields of a struct in an array */
void b_move(void) {
    u8 i;
    for (i = 0; i < THINGS; ++i) {
        if (things[i].type == 0) continue;
        things[i].x += things[i].dx;
        things[i].y += things[i].dy;
        if (things[i].x < 0) { things[i].x = 0; things[i].dx = -things[i].dx; }
        else if (things[i].x > 3199) { things[i].x = 3199; things[i].dx = -things[i].dx; }
        if (things[i].tics && --things[i].tics == 0) { things[i].state++; things[i].tics = 8; }
    }
}

/* the same with a pointer */
int b_near(int x, int y) {
    thing_t *t = things;
    int best = 32767, d, dx, dy;
    u8 n = THINGS, found = 255;
    while (n--) {
        if (t->type && t->health > 0) {
            dx = t->x - x; if (dx < 0) dx = -dx;
            dy = t->y - y; if (dy < 0) dy = -dy;
            d = dx > dy ? dx + (dy >> 1) : dy + (dx >> 1);
            if (d < best) { best = d; found = t - things; }
        }
        ++t;
    }
    return best + found;
}

/* a map of bytes */
u8 b_blocked(int x, int y) {
    u8 cx = x >> 6, cy = y >> 6;
    if (cx > 15 || cy > 15) return 1;
    if (map[(u8)(cy << 4) + cx] & 0x80) return 1;
    return map[(u8)(cy << 4 | (cx + 1 & 15))] > 0x60;
}

/* a switch, as in an interpreter of bytecode */
int b_run(void) {
    cmd_t *p = prog;
    int n = 0;
    for (;;) {
        ++n;
        switch (p->op) {
        case 0: return n + regs[1];
        case 1: regs[p->arg] = p->val; break;
        case 2: regs[p->arg] += p->val; break;
        case 3: regs[p->arg] = regs[0] + p->val; break;
        case 4: if (regs[p->arg] > p->val) regs[7]++; break;
        case 5: regs[0] = -regs[0]; break;
        case 6: regs[p->arg] >>= p->val; break;
        default: break;
        }
        ++p;
    }
}

/* bytes: text, tables, 8-bit counters */
u8 b_text(const char *s, u8 col) {
    u8 i = col, c;
    while ((c = *s++) != 0) {
        if (c >= 'a' && c <= 'z') c -= 32;
        else if (c == '\n') break;
        text[i] = c;
        if (++i >= sizeof text) i = 0;
    }
    return i - col;
}

void b_fade(u8 level) {
    u8 i;
    for (i = 0; i < 64; ++i) lum[i] = (lum[i] * (u16)level) >> 4;
}

/* 32 bits */
void b_score(int hits, u8 mult) {
    long add = (long)hits * mult * 10;
    score += add;
    if (score > 999999L) score = 999999L;
}

long b_dist(int x, int y) { return (long)x * x + (long)y * y; }

/* shifts and masks of words */
u16 b_pack(u8 r, u8 g, u8 b) { return (u16)(r >> 3) << 11 | (u16)(g >> 2) << 5 | b >> 3; }

int b_scale(int v, int num, int den) { return (int)((long)v * num / den); }

/* sorting: comparisons, swaps, two indices */
void b_sort(u8 n) {
    u8 i, j; int t;
    for (i = 1; i < n; ++i) {
        t = tab[i];
        for (j = i; j > 0 && tab[j - 1] > t; --j) tab[j] = tab[j - 1];
        tab[j] = t;
    }
}

/* calls with several arguments */
int clamp(int v, int lo, int hi) { if (v < lo) return lo; if (v > hi) return hi; return v; }
static u8 hit_box(int x, int y, int bx, int by, u8 w, u8 h) {
    return x >= bx && x < bx + w && y >= by && y < by + h;
}
u8 b_hits(void) {
    u8 i, n = 0;
    for (i = 0; i < THINGS; ++i)
        if (things[i].type && hit_box(things[i].x, things[i].y, camera_x, camera_y, 160, 100)) { ++n; things[i].flags |= 1; }
        else things[i].flags &= ~1;
    return n;
}
void b_camera(int px, int py, int dx, int dy) {
    camera_x += (clamp(px + dx * 8 - 160, 0, 2880) - camera_x) >> 3;
    camera_y += (clamp(py + dy * 8 - 100, 0, 3000) - camera_y) >> 3;
}

/* keys: tests of single bits, bytes */
u8 b_keys(u8 now) {
    u8 pressed = now & ~key, r = 0;
    last_key = key; key = now;
    if (pressed & 1) r |= 0x10;
    if (pressed & 2) r |= 0x20;
    if ((now & 0x0C) == 0x0C) r ^= 0xFF;
    if (now & 0x80 && !(last_key & 0x80)) ++r;
    return r;
}

/* words copied and filled */
void b_copy(int *d, const int *s, u16 n) { while (n) { *d++ = *s++; --n; } }

int b_fib(int n) { return n < 2 ? n : b_fib(n - 1) + b_fib(n - 2); }

static unsigned long sum;
static void add(unsigned long v) { sum = (sum << 5 ^ sum >> 27) + v; }

int main(void) {
    u8 i, k;
    int buf[32];
    for (i = 0; i < THINGS; ++i) {
        things[i].x = b_rand() % 3200; things[i].y = b_rand() % 3200; things[i].type = i % 5; things[i].dx = (int)(b_rand() & 63) - 32;
        things[i].dy = (int)(b_rand() & 63) - 32; things[i].tics = i & 7; things[i].health = i * 3 - 6;
    }
    for (i = 0; i < 64; ++i) { tab[i] = b_rand(); lum[i] = i * 4; }
    i = 0; do map[i] = b_rand(); while (++i);
    for (k = 0; k < 30; ++k) {
        b_move();
        add(b_near(k * 100, 1500));
        add(b_blocked(k * 37, k * 31));
        add(b_run());
        add(b_text("Hello, World of games 123", k));
        b_fade(15);
        b_score(k * 41, k);
        add(b_dist(k * 77 - 1000, 555));
        add(b_pack(k * 8, 255 - k, k * 3));
        add(b_scale(k * 100 - 700, 320, 7 + k));
        b_camera(things[k & 7].x, things[k & 7].y, k - 12, 9 - k);
        add(b_hits());
        add(b_keys(k * 37));
        b_copy(buf, tab + k, 32);
        add(buf[5]);
    }
    b_sort(64);
    add(b_fib(12));
    for (i = 0; i < THINGS; ++i) { add(things[i].x); add(things[i].y); add(things[i].state); add(things[i].flags); }
    for (i = 0; i < 64; ++i) { add(tab[i]); add(lum[i]); }
    for (i = 0; i < 80; ++i) add(text[i]);
    for (i = 0; i < 8; ++i) add(regs[i]);
    add(score); add(camera_x); add(camera_y);
    printf("%08lx\n", sum);
    return 0;
}
