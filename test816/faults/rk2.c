#include <stdio.h>
static unsigned wide[8000u];
struct R { unsigned char k[7]; };
static struct R recs[10];
int main(void) {
    unsigned i;
    for (i = 0; i < 8000u; ++i) wide[i] = i * 3 + 1;
    for (i = 0; i < 10; ++i) recs[i].k[i % 7] = (unsigned char)i;
    for (i = 0; i < 70; ++i) printf("%u", ((unsigned char*)recs)[i]);
    printf("\n");
    return 0;
}
