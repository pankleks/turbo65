unsigned char a[3]={9,8,7}; volatile int i=1,j=-1;
int main(void){return (a+1)[i*3+j*4]!=9;}
