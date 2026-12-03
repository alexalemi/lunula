// E1: adaptive map. Flat (sorted by hash, canonical order) <-> trie, paid for by credits.
// Unique updates earn 1 credit. Copying flat spends n. A shared update without credit thaws
// the object's storage to a trie. n unique updates on a trie refreeze it to flat.
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
typedef uint64_t u64; typedef uint32_t u32;
#define PC __builtin_popcount
static double now(){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
static inline u64 hsh(u64 x){x^=x>>33;x*=0xff51afd7ed558ccdull;x^=x>>33;x*=0xc4ceb9fe1a85ec53ull;return x^x>>33;} // bijective: no ties here
typedef struct{u64 h,k,v;}E;                 // h==0 means empty (hash 0 remapped to 1)
static inline u64 H(u64 k){u64 h=hsh(k);return h?h:1;}
typedef struct N{u32 rc,dm,nm;u64 s[];}N;    // trie consumes top bits first
typedef struct{u32 rc;int log;u64 n;int64_t credit;E*f;N*t;}M;
static long copies,thaws,freezes;
static u64 slots(int lg){return (1ull<<lg)+64+ (1ull<<lg)/8;}
static M*mnew(){M*m=calloc(1,sizeof*m);m->rc=1;m->log=3;m->f=calloc(slots(3),sizeof(E));return m;}
// flat
static inline E*ffind(M*m,u64 h){E*e=m->f+(h>>(64-m->log));while(e->h&&e->h<h)e++;return e;}
static void fappend(E*f,int lg,u64*last,E x){u64 p=x.h>>(64-lg);if(p<*last)p=*last;f[p]=x;*last=p+1;}
static void fgrow(M*m){u64 S=slots(m->log);E*g=calloc(slots(m->log+1),sizeof(E));u64 l=0;for(u64 i=0;i<S;i++)if(m->f[i].h)fappend(g,m->log+1,&l,m->f[i]);free(m->f);m->f=g;m->log++;}
static void fput(M*m,u64 k,u64 v){u64 h=H(k);E*e=ffind(m,h);if(e->h==h){e->v=v;return;}
 if((m->n+1)*3>(2ull<<m->log)){fgrow(m);e=ffind(m,h);}
 E*q=e;while(q->h)q++;memmove(e+1,e,(q-e)*sizeof(E));*e=(E){h,k,v};m->n++;
 if(q>=m->f+slots(m->log)-2)fgrow(m);}
// trie
static N*nnew(u32 dm,u32 nm){N*n=malloc(sizeof(N)+8*(3*PC(dm)+PC(nm)));n->rc=1;n->dm=dm;n->nm=nm;return n;}
static void nrel(N*n){if(--n->rc)return;int d=3*PC(n->dm),c=PC(n->nm);for(int i=0;i<c;i++)nrel((N*)n->s[d+i]);free(n);}
static N*own(N*n){if(n->rc==1)return n;int d=3*PC(n->dm),c=PC(n->nm);N*m=nnew(n->dm,n->nm);memcpy(m->s,n->s,8*(d+c));for(int i=0;i<c;i++)((N*)n->s[d+i])->rc++;n->rc--;return m;}
#define IX(h,sh) ((u32)(((h)<<(sh))>>59))
static E*nfind(N*n,u64 h){for(int sh=0;;sh+=5){u32 b=1u<<IX(h,sh);if(n->dm&b){E*e=(E*)(n->s+3*PC(n->dm&(b-1)));return e->h==h?e:0;}if(!(n->nm&b))return 0;n=(N*)n->s[3*PC(n->dm)+PC(n->nm&(b-1))];}}
static N*npair(E a,E b,int sh){u32 x=IX(a.h,sh),y=IX(b.h,sh);if(x==y){N*n=nnew(0,1u<<x);n->s[0]=(u64)npair(a,b,sh+5);return n;}
 N*n=nnew(1u<<x|1u<<y,0);E*e=(E*)n->s;e[x>y]=a;e[x<y]=b;return n;}
static N*nput(N*n,E x,int sh,int*add){u32 b=1u<<IX(x.h,sh);int D=3*PC(n->dm),C=PC(n->nm);n=own(n);
 if(n->dm&b){int i=3*PC(n->dm&(b-1));E*e=(E*)(n->s+i);if(e->h==x.h){e->v=x.v;return n;}
  *add=1;N*c=npair(*e,x,sh+5);N*m=nnew(n->dm&~b,n->nm|b);int ci=PC(n->nm&(b-1));
  memcpy(m->s,n->s,8*i);memcpy(m->s+i,n->s+i+3,8*(D-i-3+ci));m->s[D-3+ci]=(u64)c;memcpy(m->s+D-2+ci,n->s+D+ci,8*(C-ci));free(n);return m;}
 if(n->nm&b){int i=D+PC(n->nm&(b-1));n->s[i]=(u64)nput((N*)n->s[i],x,sh+5,add);return n;}
 *add=1;int i=3*PC(n->dm&(b-1));N*m=nnew(n->dm|b,n->nm);memcpy(m->s,n->s,8*i);memcpy(m->s+i,&x,24);memcpy(m->s+i+3,n->s+i,8*(D+C-i));free(n);return m;}
static N*build(E*a,u64 n,int sh){u32 dm=0,nm=0;u64 i=0;while(i<n){u64 j=i;u32 x=IX(a[i].h,sh);while(j<n&&IX(a[j].h,sh)==x)j++;if(j-i==1)dm|=1u<<x;else nm|=1u<<x;i=j;}
 N*r=nnew(dm,nm);E*e=(E*)r->s;u64*c=r->s+3*PC(dm);i=0;while(i<n){u64 j=i;u32 x=IX(a[i].h,sh);while(j<n&&IX(a[j].h,sh)==x)j++;if(j-i==1)*e++=a[i];else*c++=(u64)build(a+i,j-i,sh+5);i=j;}return r;}
typedef void(*Fn)(E*,void*);
static void nwalk(N*n,Fn f,void*c){E*e=(E*)n->s;u64*k=n->s+3*PC(n->dm);for(u32 all=n->dm|n->nm;all;all&=all-1){u32 b=all&-all;if(n->dm&b)f(e++,c);else nwalk((N*)*k++,f,c);}}
static void mwalk(M*m,Fn f,void*c){if(m->f){u64 S=slots(m->log);for(u64 i=0;i<S;i++)if(m->f[i].h)f(m->f+i,c);}else nwalk(m->t,f,c);}
static void push(E*e,void*c){E**p=c;*(*p)++=*e;}
static void thaw(M*m){thaws++;E*a=malloc(m->n*sizeof(E)),*p=a;mwalk(m,push,&p);N*t=build(a,m->n,0);free(a);free(m->f);m->f=0;m->t=t;m->credit=0;}
static void freeze(M*m){freezes++;E*a=malloc(m->n*sizeof(E)),*p=a;mwalk(m,push,&p);int lg=3;while(m->n*3>(2ull<<lg))lg++;E*f=calloc(slots(lg),sizeof(E));u64 l=0;for(u64 i=0;i<m->n;i++)fappend(f,lg,&l,a[i]);free(a);nrel(m->t);m->t=0;m->f=f;m->log=lg;m->credit=0;}
static void mrel(M*m){if(--m->rc)return;if(m->f)free(m->f);else nrel(m->t);free(m);}
static int policy=1; // 1 adaptive, 0 one-way thaw
static M*mput(M*m,u64 k,u64 v){
 if(__builtin_expect(m->rc>1,0)){M*g=malloc(sizeof*g);
  if(m->f&&(m->n<=64||(policy&&m->credit>=(int64_t)m->n))){copies++;m->credit-=m->n;*g=*m;g->credit=0;u64 S=slots(m->log)*sizeof(E);g->f=malloc(S);memcpy(g->f,m->f,S);}
  else{if(m->f)thaw(m);*g=*m;g->credit=0;m->t->rc++;}
  g->rc=1;m->rc--;m=g;}
 m->credit++;
 if(m->f)fput(m,k,v);else{int add=0;m->t=nput(m->t,(E){H(k),k,v},0,&add);m->n+=add;if(policy&&m->credit>(int64_t)m->n)freeze(m);}
 return m;}
static u64 mget(M*m,u64 k){u64 h=H(k);if(m->f){E*e=ffind(m,h);return e->h==h?e->v:0;}E*e=nfind(m->t,h);return e?e->v:0;}
static void ord(E*e,void*c){u64*l=c;if(e->h<=*l){puts("ORDER BROKEN");exit(1);}*l=e->h;}
static void sum(E*e,void*c){*(u64*)c+=e->v;}
int main(){u32 Q=2000000;static u32 ks[2000000];u32 sz[]={8,64,1000,10000,100000,1000000};
 for(policy=1;policy>=0;policy--){printf("policy=%s   ns/update\n%8s %8s %12s %12s %12s  copies/thaws/freezes\n",policy?"credits":"one-way thaw","n","unique","alias-each","alias-once","fork-orig");
 for(int z=0;z<6;z++){u32 n=sz[z];u64 r=99;for(u32 i=0;i<Q;i++){r=r*6364136223846793005ull+1442695040888963407ull;ks[i]=(r>>33)%n;}
  M*m=mnew();for(u32 k=0;k<n;k++)m=mput(m,k,1);copies=thaws=freezes=0;
  double a=now();for(u32 i=0;i<Q;i++)m=mput(m,ks[i],mget(m,ks[i])+1);double b=now();
  M*keep=m;m->rc++;for(u32 i=0;i<Q;i++)m=mput(m,ks[i],mget(m,ks[i])+1);double c=now();   // alias once, then unique chain
  M*o=0;for(u32 i=0;i<Q;i++){if(o)mrel(o);o=m;m->rc++;m=mput(m,ks[i],mget(m,ks[i])+1);}double d=now();
  M*base=keep;u32 F=200000;double e0=now();for(u32 i=0;i<F;i++){base->rc++;M*x=mput(base,ks[i],7);mrel(x);}double e=now(); // keep forking one original
  u64 l=0,s=0;mwalk(m,ord,&l);l=0;mwalk(keep,ord,&l);mwalk(m,sum,&s);if(s!=n+3ull*Q){printf("BAD SUM\n");return 1;}s=0;mwalk(keep,sum,&s);if(s!=n+(u64)Q){puts("BAD ALIAS");return 1;}
  printf("%8u %8.1f %12.1f %12.1f %12.1f  %ld/%ld/%ld\n",n,(b-a)/Q*1e9,(d-c)/Q*1e9,(c-b)/Q*1e9,(e-e0)/F*1e9,copies,thaws,freezes);}}
}
