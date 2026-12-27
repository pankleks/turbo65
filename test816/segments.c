/* segments.c - suite.sh: each variable is in the segment that #pragma bss-name gave where it is declared, whatever comes later */
int v_BSS1; static int v_BSS2;
#pragma bss-name(push,"XX")
int v_XX1; static int v_XX2;
int f(void) {
    static int in_xx;
#pragma static-locals(push,on)
    char array[123];
#pragma static-locals(pop)
#pragma bss-name(push,"YY")
    static int in_yy;
    array[in_xx & 7] = in_yy;
    return ++in_xx + ++in_yy + array[in_yy & 7];
}
int v_YY1;
#pragma bss-name(pop)
int v_XX3;
#pragma bss-name(pop)
int v_BSS3; static int v_BSS4;
#pragma bss-name("ZZ")
int v_ZZ1;
int main(void) { return v_BSS1 + v_BSS2 + v_BSS3 + v_BSS4 + v_XX1 + v_XX2 + v_XX3 + v_YY1 + v_ZZ1; }
