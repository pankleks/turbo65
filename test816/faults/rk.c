#include <stdio.h>
struct R { unsigned char k[7]; };
static struct R recs[10];
unsigned rk(unsigned i, unsigned char j) { return recs[i].k[j]; }
int main(void) {
    unsigned i;
    for (i = 0; i < 10; ++i) recs[i].k[i % 7] = (unsigned char)i;
    for (i = 0; i < 70; ++i) printf("%u", ((unsigned char*)recs)[i]);
    printf("\n%u %u %u %u\n", rk(9,1), rk(8,1), rk(3,3), rk(6,6));
    return 0;
}
