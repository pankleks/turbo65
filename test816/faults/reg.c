#define REG16 (*(volatile unsigned *)0xd000)
int main(void){return (unsigned char)REG16;}
