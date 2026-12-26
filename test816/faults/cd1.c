/* a counting loop that is entered again without its initialisation */
#include <stdio.h>
unsigned n1, n2, n3;
unsigned f1(unsigned x) {
    unsigned s = 0, v;
    v = 0;
L:  s += x; ++n1;
    ++v;
    if (v < 10) goto L;
    if (s < 100) { x += 50; goto L; }
    return s;
}
unsigned f2(unsigned x) {
    unsigned s = 0, v = 0;
    for (;;) { do { s += x; ++n2; v++; } while (v < 10); if (s > 200) break; x += 60; }
    return s;
}
unsigned f3(unsigned x) {
    unsigned s = 0; unsigned char v = 0, k = 0;
    do { do { s += x; ++n3; v++; } while (v != 8); } while (++k < 3);
    return s;
}
int main(void) { printf("%u %u %u %u %u %u\n", f1(1), f2(2), f3(3), n1, n2, n3); return 0; }
