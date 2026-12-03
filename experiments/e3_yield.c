// E3: native frames on the C stack that write themselves to heap frames on a yield.
// Resume runs only the top heap frame natively; frames below stay on the heap.
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>
typedef int64_t i64;
static double now(){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
#define NI __attribute__((noinline))
#define UN(x) __builtin_expect(!!(x),0)
typedef struct Fr{struct Fr*up;int pc;i64 a,b;}Fr;
typedef struct{int yielding;i64 val;Fr*top,**tail;Fr*fl;long frames;}VM;static VM vm;
static Fr*fr(int pc,i64 a,i64 b){Fr*f=vm.fl;if(f)vm.fl=f->up;else f=malloc(sizeof*f);f->pc=pc;f->a=a;f->b=b;f->up=0;vm.frames++;return f;}
static void cap(Fr*f){*vm.tail=f;vm.tail=&f->up;}
NI static i64 fib0(i64 n){if(n<2)return n;i64 a=fib0(n-1);return a+fib0(n-2);}
NI static i64 fibc(i64 n){if(n<2)return n;i64 a=fibc(n-1);if(UN(vm.yielding)){cap(fr(0,n,0));return 0;}i64 b=fibc(n-2);if(UN(vm.yielding)){cap(fr(1,a,0));return 0;}return a+b;}
// in-order walk of an implicit tree: walk(d,x)= walk(d-1,2x); yield x; walk(d-1,2x+1)
NI static i64 perf(i64 v){vm.yielding=1;vm.val=v;return 0;}
NI static i64 walk(i64 d,i64 x){if(!d)return 0;walk(d-1,2*x);if(UN(vm.yielding)){cap(fr(0,d,x));return 0;}
 perf(x);if(UN(vm.yielding)){cap(fr(1,d,x));return 0;}return walk(d-1,2*x+1);}
static i64 resume_frame(Fr f){if(f.pc==0){perf(f.a?f.b:0);cap(fr(1,f.a,f.b));return 0;}return walk(f.a-1,2*f.b+1);}
NI static int next(int start,int depth){Fr*k=vm.top;vm.top=0;vm.tail=&vm.top;vm.yielding=0;
 if(start)walk(depth,1);else while(k){Fr f=*k;Fr*o=k;k=k->up;o->up=vm.fl;vm.fl=o;resume_frame(f);if(vm.yielding)break;}
 *vm.tail=k;return vm.yielding;}
static i64 acc;NI static void cbf(i64 x){acc+=x;}
NI static void walkcb(i64 d,i64 x){if(!d)return;walkcb(d-1,2*x);cbf(x);walkcb(d-1,2*x+1);}
int main(){double a=now();i64 x=fib0(40);double b=now();i64 y=fibc(40);double c=now();vm.yielding=0;
 printf("fib(40) plain %.0f ms, checked %.0f ms (%+.1f%%) %d\n",(b-a)*1e3,(c-b)*1e3,((c-b)/(b-a)-1)*100,x==y);
 for(int d=4;d<=22;d+=6){long reps=(1<<24)/((1<<d));long n=0;i64 s=0;vm.frames=0;a=now();for(long r=0;r<reps;r++){for(int go=next(1,d);go;go=next(0,d)){s+=vm.val;n++;}}b=now();
  long fr_=vm.frames;acc=0;for(long r=0;r<reps;r++)walkcb(d,1);c=now();
  printf("tree depth %2d: generator %.1f ns/item (%.2f frames/item), callback %.1f ns/item, %s\n",d,(b-a)/n*1e9,(double)fr_/n,(c-b)/n*1e9,acc==s?"same sum":"MISMATCH");}}
