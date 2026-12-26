#include <stdio.h>
#include <stdarg.h>
long sum(unsigned char n, ...) { va_list ap; long s = 0; va_start(ap, n); while (n--) { s += va_arg(ap, int); s += va_arg(ap, long); } va_end(ap); return s; }
unsigned mix(const char* f, ...) { va_list ap, bp; unsigned s = 0; va_start(ap, f); va_copy(bp, ap);
    for (; *f; ++f) { if (*f == 'c') s += (unsigned char)va_arg(ap, int); else if (*f == 'l') s += (unsigned)(va_arg(ap, unsigned long) >> 4); else if (*f == 'p') s += *va_arg(ap, unsigned*); else s ^= va_arg(ap, unsigned); }
    va_end(ap); s += va_arg(bp, unsigned); va_end(bp); return s; }
static int vs(char* b, const char* f, ...) { va_list ap; int r; va_start(ap, f); r = vsprintf(b, f, ap); va_end(ap); return r; }
int main(void) { unsigned q = 77; char buf[40]; signed char sc = -3; unsigned char uc = 200;
    printf("%ld %u ", sum(3, 1, 100000L, -2, -5L, 30000, 2000000000L), mix("ulcpu", 0x1234u, 0xABCDEF01ul, uc, &q, 0x8000u));
    vs(buf, "%d %ld %c %s %x", sc, -123456789L, 'x', "abc", uc); printf("%s\n", buf); return 0; }
