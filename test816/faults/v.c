volatile unsigned char x;
volatile unsigned y;
int main(void){volatile unsigned char z; z=3; z=4; x=1; x=2; x++; y++; (void)x; (void)y; return z==4 && x==3 && y==1 ? 0:1;}
