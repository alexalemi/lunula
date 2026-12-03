// Throwaway: cost of `+` under the candidate readings of rule 3, in compiled code.
#include <stdio.h>
#include <stdint.h>
#include <time.h>
typedef int64_t i64; typedef uint64_t u64;
static double now(){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
typedef struct Ev{i64(*add)(struct Ev*,i64,i64);i64 st;}Ev;
__attribute__((noinline)) static i64 slow(i64 a,i64 b){return a+b;}
__attribute__((noinline)) static i64 evadd(Ev*e,i64 a,i64 b){(void)e;if(!((a|b)&1)){i64 r;if(!__builtin_add_overflow(a,b,&r))return r;}return slow(a,b);}
__attribute__((noinline)) static i64 evst(Ev*e,i64 a,i64 b){(void)a;(void)b;return e->st+=2;}
static inline i64 tadd(i64 a,i64 b){i64 r;if(__builtin_expect((a|b)&1,0)||__builtin_add_overflow(a,b,&r))return slow(a,b);return r;}
#define OB(x) __asm__ volatile(""::"r"(x))
#define HIDE(x) __asm__ volatile("":"+r"(x))
int main(){i64 N=500000000;Ev e={evadd,0};Ev*p=&e;HIDE(p);double a,b;i64 s;
 a=now();s=0;for(i64 i=0;i<N;i++){HIDE(s);s=s+i;}b=now();OB(s);printf("wrapping int64            %.2f ns\n",(b-a)/N*1e9);
 a=now();s=0;for(i64 i=0;i<N;i++){HIDE(s);if(__builtin_add_overflow(s,i,&s))s=slow(s,i);}b=now();OB(s);printf("specialised, overflow chk %.2f ns\n",(b-a)/N*1e9);
 a=now();s=0;for(i64 i=0;i<N;i++){i64 x=i*2;HIDE(x);HIDE(s);s=tadd(s,x);}b=now();OB(s);printf("closed, tag+overflow chk  %.2f ns\n",(b-a)/N*1e9);
 a=now();s=0;for(i64 i=0;i<N;i++){i64 x=i*2;HIDE(x);HIDE(s);s=p->add==evadd?tadd(s,x):p->add(p,s,x);HIDE(p);}b=now();OB(s);printf("open, guarded inline      %.2f ns\n",(b-a)/N*1e9);
 a=now();s=0;for(i64 i=0;i<N;i++){i64 x=i*2;HIDE(x);HIDE(s);s=p->add(p,s,x);HIDE(p);}b=now();OB(s);printf("open, evidence indirect   %.2f ns\n",(b-a)/N*1e9);
 p->add=evst;a=now();for(i64 i=0;i<N;i++){s=p->add(p,0,0);HIDE(p);}b=now();OB(s);printf("tail-resumptive state op  %.2f ns\n",(b-a)/N*1e9);}
