/* automatic variables that do not change between setjmp and longjmp keep their values */
#include <setjmp.h>
#include <stdio.h>
jmp_buf jb;
unsigned sink;
void g(unsigned v) { sink += v; }
void jump(unsigned v) { sink ^= v; longjmp(jb, 1); }
unsigned f(unsigned a) {
    unsigned x = a * 3, x2 = a + 1000;
    if (setjmp(jb)) return x + x2;
    {
        unsigned y = a + 100, z = a ^ 0x55, w = a * 7, u = a - 9;
        g(y); g(z); g(w); g(u); y += z; w += u; g(y); g(w);
        jump(y + w);
    }
    return 0;
}
unsigned long fl(unsigned long a) {
    unsigned long x = a * 3; unsigned char c = (unsigned char)a + 1;
    if (setjmp(jb)) return x + c;
    { unsigned long y = a + 100000ul, z = a ^ 0x55555555ul; g((unsigned)y); g((unsigned)z); y += z; g((unsigned)(y >> 16)); jump((unsigned)y); }
    return 0;
}
int main(void) { printf("%u %lu\n", f(5), fl(0x10203ul)); return 0; }
