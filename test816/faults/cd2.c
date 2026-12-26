/* the inner loop goes on where it stopped: 8 + 256 + 256 rounds */
unsigned n3;
int main(void) {
    unsigned char v = 0, k = 0;
    do { do { ++n3; v++; } while (v != 8); } while (++k < 3);
    return n3 == 520 ? 0 : 1;
}
