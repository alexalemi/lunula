// E3b: cheaper ways to signal a yield across a native call.
#include <stdio.h>
#include <stdint.h>
#include <time.h>
typedef int64_t i64;
static double now(){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
#define NI __attribute__((noinline))
#define UN(x) __builtin_expect(!!(x),0)
int yielding; i64 spill[64];int sp;
NI __attribute__((cold)) static void cap(int pc,i64 x){spill[sp++&63]=pc+x;}
typedef struct{i64 v;i64 y;}R2;
NI i64 plain(i64 n){if(n<2)return n;i64 a=plain(n-1);__asm__ volatile("");i64 b=plain(n-2);__asm__ volatile("");return a+b;}
NI i64 opt(i64 n){if(n<2)return n;return opt(n-1)+opt(n-2);}
NI i64 flag(i64 n){if(n<2)return n;i64 a=flag(n-1);if(UN(yielding)){cap(0,n);return 0;}i64 b=flag(n-2);if(UN(yielding)){cap(1,a);return 0;}return a+b;}
#define YV INT64_MIN
NI i64 sent(i64 n){if(n<2)return n;i64 a=sent(n-1);if(UN(a==YV)){cap(0,n);return YV;}i64 b=sent(n-2);if(UN(b==YV)){cap(1,a);return YV;}return a+b;}
NI R2 pair(i64 n){if(n<2)return(R2){n,0};R2 a=pair(n-1);if(UN(a.y)){cap(0,n);return a;}R2 b=pair(n-2);if(UN(b.y)){cap(1,a.v);return b;}return(R2){a.v+b.v,0};}
int main(){volatile i64 n=40;
#define T(f,e) {double best=9;for(int k=0;k<5;k++){double t=now();f(n);t=now()-t;if(t<best)best=t;}printf("%-28s %.0f ms\n",e,best*1e3);}
T(opt,"plain, compiler free")T(plain,"plain, calls kept opaque")T(flag,"memory flag")T(sent,"sentinel value")T(pair,"second return register")}
