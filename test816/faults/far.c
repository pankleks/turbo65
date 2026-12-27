/* An object of more than 32 KB: two offsets 65536 apart are the same place */
#include <stdio.h>
typedef struct { unsigned char x, y, z; } s3;
static union { unsigned char a[40000u]; s3 b[11500]; } u;
unsigned k5 = 5, k11 = 11000;
unsigned char f1 (void) { unsigned i = 39999u; unsigned char x = u.a[39999u]; u.a[i] = 2; return x; }
unsigned char f2 (unsigned k) { unsigned i = k + 39000u; unsigned char x = u.a[39005u]; u.a[i] = 3; return x; }
unsigned char f3 (unsigned i) { unsigned j = 11000; unsigned char x = u.b[j].x; u.b[i].x = 2; return x; }
int main (void)
{
    u.a[39999u] = 7; u.a[39005u] = 9; printf ("%u ", f1 ()); printf ("%u ", f2 (k5));
    u.b[11000].x = 5; printf ("%u\n", f3 (k11));
    return 0;
}
