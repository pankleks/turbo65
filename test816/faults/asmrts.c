/* inline assembly code that leaves the function: it returns as cc65's functions do, 8 bits */
unsigned n, r;
static unsigned get (void) { ++n; __asm__ ("lda #$34"); __asm__ ("ldx #$12"); __asm__ ("rts"); return 0; }
static void inner (void) { __asm__ ("ldy #3"); __asm__ ("@l: dey"); __asm__ ("bne @l"); ++n; }
static unsigned some (unsigned char c) {
    if (c) { __asm__ ("jmp %v", get); }
    __asm__ ("ldx #0"); __asm__ ("lda #7"); __asm__ ("beq @o"); __asm__ ("jmp incax1"); __asm__ ("@o: rts");
    return 9;
}
int main (void)
{
    unsigned char i;
    for (i = 0; i < 5; ++i) { r += get (); inner (); r += some (i & 1); r += get () * 3; }
    return n != 17 || r != (unsigned) (5 * 0x1234 * 4 + 2 * 0x1234 + 3 * 8);
}
