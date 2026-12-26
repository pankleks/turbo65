/* setjmp inside a routine shared by --codesize 50 */
#include <setjmp.h>
jmp_buf jb;
int f(void) { if (setjmp(jb)) return 1; longjmp(jb, 1); return 2; }
int g(void) { if (setjmp(jb)) return 3; longjmp(jb, 1); return 4; }
int main(void) { return f() + g() == 4 ? 0 : 1; }
