/* both bytes are read, also if the first one tells the result */
volatile unsigned v = 0x1234; unsigned n;
int main (void) { if (v != 0x1200) ++n; return n != 1; }
