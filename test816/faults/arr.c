struct A {unsigned char a,b,c;}; struct A a[5]={{1,2,3},{4,5,6}}; volatile int i=-1;
int main(void){return (a+1)[i].b!=2;}
