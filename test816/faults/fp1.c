#include <stdio.h>
#include <stdlib.h>
typedef unsigned (*fn)(unsigned, unsigned);
unsigned add(unsigned a, unsigned b) { unsigned t = a + b; return t; }
unsigned mul(unsigned a, unsigned b) { unsigned t = a * b, u = a ^ b; return t + u; }
unsigned ap(fn f, unsigned a, unsigned b);
unsigned rec(unsigned a, unsigned b) { unsigned x = a + 1, y = b + 2; if (a == 0) return b; return ap(rec, a - 1, x + y) + x; }
unsigned ap(fn f, unsigned a, unsigned b) { unsigned l1 = a * 5, l2 = b * 7; unsigned r = f(a, b); return r + l1 + l2; }
fn tab[3] = { add, mul, rec };
struct S { fn f; unsigned k; } st = { mul, 3 };
int cmp(const void* a, const void* b) { int x = *(const int*)a, y = *(const int*)b; return x < y ? -1 : x > y; }
int arr[10] = { 5, -3, 9, 0, 22, -17, 4, 4, 100, -1 };
unsigned sorter(unsigned n) { unsigned a = n + 1, b = n * 2, c = n ^ 0x1234; qsort(arr, 10, sizeof arr[0], cmp); return a + b + c; }
static unsigned cnt;
void bye(void) { unsigned a = cnt + 1, b = cnt * 3; cnt = a + b; printf("bye %u\n", cnt); }
unsigned finish(unsigned n) { unsigned a = n + 3, b = n * 9; exit((a + b) & 0x3F); return a; }
int main(void) {
    unsigned i, s = 0; int key = 22, *p;
    for (i = 0; i < 3; ++i) s += ap(tab[i], i + 2, i + 5);
    s += st.f(st.k, 9);
    printf("%u\n", s);
    s = sorter(77);
    for (i = 0; i < 10; ++i) printf("%d ", arr[i]);
    p = bsearch(&key, arr, 10, sizeof arr[0], cmp);
    printf("\n%u %d\n", s, (int)(p - arr));
    atexit(bye); cnt = 5;
    finish(4);
    return 1;
}
