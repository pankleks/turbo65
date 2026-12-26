unsigned char a[10]={2,3,4}; volatile int i=-1;
int main(void){return (a+2)[i]!=3;}
