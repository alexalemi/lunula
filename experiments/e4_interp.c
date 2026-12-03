// E4: register bytecode, tail-call dispatch. -DRC=0/1 toggles refcount work.
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>
typedef uint64_t u64;typedef int64_t i64;typedef uint32_t u32;typedef u64 V;
static double now(){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
#ifndef RC
#define RC 1
#endif
#define UN(x) __builtin_expect(!!(x),0)
typedef struct O{u32 rc,n;V d[];}O;
#define ISP(v) (((v)&7)==2)
#define P(v) ((O*)((v)-2))
#define I(x) ((V)((i64)(x)<<3))
__attribute__((noinline)) static void freeo(V v){O*o=P(v);if(o->n==2){if(ISP(o->d[0])&&!--P(o->d[0])->rc)freeo(o->d[0]);if(ISP(o->d[1])&&!--P(o->d[1])->rc)freeo(o->d[1]);}free(o);}
#if RC
#define INC(v) do{V q_=(v);if(UN(ISP(q_)))P(q_)->rc++;}while(0)
#define DEC(v) do{V q_=(v);if(UN(ISP(q_))&&!--P(q_)->rc)freeo(q_);}while(0)
#else
#define INC(v) ((void)0)
#define DEC(v) ((void)0)
#endif
// ins: op8 a8 b8 c8 + imm32
typedef struct{unsigned char op,a,b,c;int32_t k;}Ins;
typedef struct{const Ins*ip;V*base;}Call;
enum{LTI,ADD,ADDI,SUBI,CALL,RET,MOV,NTH,JLT,HALT};
#define ARGS const Ins*ip,V*r,Call*cs,V*G
typedef __attribute__((preserve_none)) void(*Op)(ARGS);
extern const Op T[];
#define OP(n) __attribute__((preserve_none)) static void n(ARGS)
#define NEXT do{__attribute__((musttail)) return T[ip->op](ip,r,cs,G);}while(0)
__attribute__((noinline,cold)) static void slow(void){abort();}
// each dst write overwrites a register known empty (last-use moves), so no DEC of dst.
OP(lti){V a=r[ip->a];if(UN(a&7))slow();if((i64)a<(i64)I(ip->k))ip+=1;else ip+=1+ip->b;NEXT;}
OP(add){V a=r[ip->b],b=r[ip->c];i64 x;if(UN((a|b)&7)||UN(__builtin_add_overflow((i64)a,(i64)b,&x)))slow();DEC(a);DEC(b);r[ip->a]=x;ip++;NEXT;}
OP(addi){V a=r[ip->b];i64 x;if(UN(a&7)||UN(__builtin_add_overflow((i64)a,(i64)I(ip->k),&x)))slow();DEC(a);r[ip->a]=x;ip++;NEXT;}
OP(subi){V a=r[ip->b];i64 x;if(UN(a&7)||UN(__builtin_sub_overflow((i64)a,(i64)I(ip->k),&x)))slow();if(ip->c)DEC(a);r[ip->a]=x;ip++;NEXT;}
OP(call){cs->ip=ip+1;cs->base=r;cs++;r+=ip->a;ip=(const Ins*)G[ip->k];NEXT;} // args already moved to r[a..]
OP(ret){V v=r[ip->a];V*d=r;cs--;ip=cs->ip;r=cs->base;*d=v;NEXT;}
OP(mov){V v=r[ip->b];if(ip->c)INC(v);r[ip->a]=v;ip++;NEXT;}
OP(nth){V v=r[ip->b],i=r[ip->c];if(UN(!ISP(v))||UN((i64)i>>3>=(i64)P(v)->n))slow();V x=P(v)->d[(i64)i>>3];INC(x);r[ip->a]=x;ip++;NEXT;}
OP(jlt){V a=r[ip->a],b=r[ip->b];if(UN((a|b)&7))slow();if((i64)a<(i64)b)ip+=ip->k;else ip++;NEXT;}
OP(halt){(void)ip;(void)r;(void)cs;(void)G;return;}
const Op T[]={lti,add,addi,subi,call,ret,mov,nth,jlt,halt};
// heap-value recursion: walk binary tree cells owned/borrowed: (sum t)=(if int t (+ (sum l)(sum r)))
OP(dummy){(void)ip;(void)r;(void)cs;(void)G;}
int main(){(void)dummy;
 static V R[100000];static Call C[10000];V G[2];
 static const Ins halt_={HALT,0,0,0,0};
 Ins fib[]={{LTI,0,1,0,2},{RET,0,0,0,0},{SUBI,1,0,0,1},{CALL,1,0,0,0},{SUBI,2,0,1,2},{CALL,2,0,0,0},{ADD,0,1,2,0},{RET,0,0,0,0}};
 G[0]=(V)fib;double best=9;
 for(int k=0;k<7;k++){C[0].ip=&halt_;C[0].base=R;R[0]=I(32);double t=now();T[fib[0].op](fib,R,C+1,G);t=now()-t;if(t<best)best=t;}
 printf("RC=%d fib(32)=%ld  %.1f ms\n",RC,(long)((i64)R[0]>>3),best*1e3);
 // vector sum: s += nth v i; with and without heap elements kept alive
 O*v=malloc(sizeof(O)+8000);v->rc=1;v->n=1000;for(int i=0;i<1000;i++)v->d[i]=I(i);
 Ins sum[]={{NTH,4,0,1,0},{ADD,2,2,4,0},{ADDI,1,1,0,1},{JLT,1,3,0,-3},{HALT,0,0,0,0}};best=9;
 for(int k=0;k<5;k++){double t=now();for(int j=0;j<20000;j++){R[0]=(V)v+2;R[1]=I(0);R[2]=I(0);R[3]=I(1000);T[sum[0].op](sum,R,C,G);}t=now()-t;if(t<best)best=t;}
 printf("RC=%d int-vector sum %.2f ns/elem\n",RC,best/2e7*1e9);
 // heap elements: nth (inc), drop. Use MOV to consume: fetch element then fetch its field 0, dec.
 for(int i=0;i<1000;i++){O*c=malloc(sizeof(O)+16);c->rc=1;c->n=2;c->d[0]=I(i);c->d[1]=I(0);v->d[i]=(V)c+2;}
 best=9;u64 s=0;for(int k=0;k<5;k++){double t=now();for(int j=0;j<20000;j++){for(int i=0;i<1000;i++){V e=v->d[i];INC(e);s+=P(e)->d[0];__asm__ volatile("":"+r"(s)::"memory");DEC(e);}}t=now()-t;if(t<best)best=t;}
 printf("RC=%d heap field read (no dispatch, worst case) %.2f ns/elem\n",RC,best/2e7*1e9);}
