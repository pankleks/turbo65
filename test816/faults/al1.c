/* unsigned index arithmetic is modular: 10923u * 6u == 2 */
#include <stdio.h>
unsigned char a[16];
unsigned f(unsigned i, unsigned j) {
    unsigned x = a[i * 6u];
    a[j * 6u + 2] = 7;
    return x + a[i * 6u];
}
unsigned g(unsigned i, unsigned j) {
    a[i * 6u] = 1;
    a[j * 6u + 2] = 9;
    return a[i * 6u];
}
unsigned w[8];
unsigned h(unsigned i, unsigned j) {
    w[i * 3u] = 5; w[j * 3u + 1] = 6; return w[i * 3u];      /* stride 6 bytes: 3*i*2 */
}
int main(void) { unsigned r, s, t; a[2] = 3; r = f(10923u, 0); s = g(10923u, 0); t = h(10923u, 0); printf("%u %u %u\n", r, s, t); return 0; }
