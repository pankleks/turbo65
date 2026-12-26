/* an automatic variable that does not change between setjmp and longjmp keeps its value (C99 7.13.2.1) */
#include <setjmp.h>
jmp_buf jb;
unsigned sink;
void g(unsigned v) { sink += v; }
void jump(unsigned v) { sink ^= v; longjmp(jb, 1); }
unsigned f(unsigned long a) {
    unsigned char c = (unsigned char)a + 1;
    if (setjmp(jb)) return c;
    { unsigned long y = a + 100000ul, z = a ^ 0x55555555ul; g((unsigned)y); g((unsigned)z); y += z; g((unsigned)(y >> 16)); jump((unsigned)y); }
    return 0;
}
int main(void) { return f(0x10203ul) == 4 ? 0 : 1; }
