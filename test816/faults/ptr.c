unsigned char a[10]={2,3,4}; volatile int i=-1;
int f(unsigned char *p,int n){return p[n];}
int main(void){return f(a+2,i)!=3;}
