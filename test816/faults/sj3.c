/* a static variable keeps its value over longjmp (only automatic ones may lose it) */
#include <setjmp.h>
jmp_buf jb;
void jump(void) { longjmp(jb, 1); }
int f(void) {
    static int s;
    s = 1;
    if (setjmp(jb)) return s;
    s = 2;
    jump();
    return 0;
}
int main(void) { return f() == 2 ? 0 : 1; }
