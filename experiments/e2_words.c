// E2: word layouts through memory-resident registers, as an interpreter would see them.
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
typedef uint64_t u64;typedef int64_t i64;
static double now(){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
static u64 d2u(double d){u64 u;memcpy(&u,&d,8);return u;}static double u2d(u64 u){double d;memcpy(&d,&u,8);return d;}
#define NI __attribute__((noinline))
// A: self-tagging. low3: 0=int61  2=ptr 6=imm  {1,4,5}=float (rotl 4, +1)
static inline u64 rotl(u64 x,int k){return x<<k|x>>(64-k);}
static inline int aflo(u64 v){return (0x32>>(v&7))&1;}
NI static u64 slow(u64 a,u64 b){(void)a;(void)b;abort();}
static inline double adec(u64 v){return u2d(rotl(v-1,60));}
static inline u64 aenc(double d){u64 v=rotl(d2u(d),4)+1;if(__builtin_expect(!aflo(v),0))slow(0,0);return v;}
static inline u64 aadd(u64 a,u64 b){if(__builtin_expect(!((a|b)&7),1)){i64 r;if(!__builtin_add_overflow((i64)a,(i64)b,&r))return r;}if(aflo(a)&aflo(b))return aenc(adec(a)+adec(b));return slow(a,b);}
static inline u64 amul(u64 a,u64 b){if(!((a|b)&7)){i64 r;if(!__builtin_mul_overflow((i64)a>>3,(i64)b,&r))return r;}if(aflo(a)&aflo(b))return aenc(adec(a)*adec(b));return slow(a,b);}
// B: NaN-box. ints: top16=0xFFFE 48-bit; doubles raw (real NaNs canonicalised)
#define BT 0xFFFE000000000000ull
static inline int bint(u64 v){return (v>>48)==0xFFFE;}static inline int bdbl(u64 v){return v<0xFFF9000000000000ull;}
static inline u64 badd(u64 a,u64 b){if(__builtin_expect(bint(a)&bint(b),1)){i64 r=((i64)(a<<16)>>16)+((i64)(b<<16)>>16);if(r==(i64)((u64)r<<16)>>16)return BT|((u64)r&0xFFFFFFFFFFFFull);}if(bdbl(a)&bdbl(b))return d2u(u2d(a)+u2d(b));return slow(a,b);}
static inline u64 bmul(u64 a,u64 b){if(bint(a)&bint(b)){i64 r;if(!__builtin_mul_overflow((i64)(a<<16)>>16,(i64)(b<<16)>>16,&r)&&r==(i64)((u64)r<<16)>>16)return BT|((u64)r&0xFFFFFFFFFFFFull);}if(bdbl(a)&bdbl(b))return d2u(u2d(a)*u2d(b));return slow(a,b);}
// C: tagged ints, floats always heap boxed w/ refcount (freelist)
typedef struct Bx{u64 rc;double d;struct Bx*nx;}Bx;static Bx*fl;
static u64 cbox(double d){Bx*b=fl;if(b)fl=b->nx;else b=malloc(sizeof*b);b->rc=1;b->d=d;return (u64)b|2;}
#define CB(v) ((Bx*)((v)-2))
static inline void cdrop(u64 v){if((v&7)==2){Bx*b=CB(v);if(!--b->rc){b->nx=fl;fl=b;}}}
static inline u64 cadd(u64 a,u64 b){if(!((a|b)&7)){i64 r;if(!__builtin_add_overflow((i64)a,(i64)b,&r))return r;}return cbox(CB(a)->d+CB(b)->d);}
static inline u64 cmul(u64 a,u64 b){if(!((a|b)&7)){i64 r;if(!__builtin_mul_overflow((i64)a>>3,(i64)b,&r))return r;}return cbox(CB(a)->d*CB(b)->d);}
#define LOOP(name,add,mul,DROP) NI static void name(volatile u64*r,long n){for(long i=0;i<n;i++){u64 t=mul(r[0],r[1]);u64 t2=add(t,r[2]);DROP(t);DROP(r[0]);r[0]=t2;}}
#define ND(x) ((void)0)
LOOP(la,aadd,amul,ND) LOOP(lb,badd,bmul,ND) LOOP(lc,cadd,cmul,cdrop)
#define SUMV(name,add) NI static u64 name(u64*v,long n,u64 z){for(long i=0;i<n;i++)z=add(z,v[i]);return z;}
SUMV(sa,aadd) SUMV(sb,badd) SUMV(sc,cadd)
int main(){long N=100000000;volatile u64 r[3];double a;
#define T(l,x) a=now();x;printf("%-44s %.2f ns\n",l,(now()-a)/N*1e9);
 r[0]=8;r[1]=8;r[2]=8;T("int   x=x*1+1  self-tag int61",la(r,N)) r[0]=BT|1;r[1]=BT|1;r[2]=BT|1;T("int   x=x*1+1  nan-box int48",lb(r,N))
 r[0]=aenc(1);r[1]=aenc(.5);r[2]=aenc(1);T("float x=x*.5+1 self-tag",la(r,N)) r[0]=d2u(1);r[1]=d2u(.5);r[2]=d2u(1);T("float x=x*.5+1 nan-box",lb(r,N))
 r[0]=cbox(1);r[1]=cbox(.5);r[2]=cbox(1);T("float x=x*.5+1 boxed",lc(r,N))
 long K=10000;u64*v=malloc(8*K);volatile u64 sink;
#define S(l,init,f,z) for(long i=0;i<K;i++)v[i]=init;a=now();for(long j=0;j<N/K;j++)sink=f(v,K,z);printf("%-44s %.2f ns\n",l,(now()-a)/N*1e9);
 S("sum int vector self-tag",8*i,sa,0) S("sum int vector nan-box",BT|i,sb,BT) S("sum float vector self-tag",aenc(i+1),sa,aenc(0.0)) S("sum float vector nan-box",d2u(i+1),sb,d2u(0))
 (void)sink;(void)sc;}
