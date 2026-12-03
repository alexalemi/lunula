// Throwaway: 2M update-in-place increments on an int->int map / vector.
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
typedef uint64_t u64; typedef uint32_t u32;
static double now(){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
static inline u64 h(u64 x){x^=x>>32;x*=0x9E3779B97F4A7C15ull;return x^(x>>29);}
// ---- flat open addressing, COW
typedef struct{u32 rc,cap,n;u64 d[];}F; // d: key+1,val pairs
static F*fnew(u32 c){F*f=calloc(1,sizeof(F)+16ull*c);f->rc=1;f->cap=c;return f;}
static inline u32 fslot(F*f,u64 k){u32 m=f->cap-1,i=h(k)&m;while(f->d[2*i]&&f->d[2*i]!=k+1)i=(i+1)&m;return i;}
static inline u64 fget(F*f,u64 k){u32 i=fslot(f,k);return f->d[2*i]?f->d[2*i+1]:0;}
static F*fput(F*f,u64 k,u64 v){
 if(f->rc>1){F*g=malloc(sizeof(F)+16ull*f->cap);memcpy(g,f,sizeof(F)+16ull*f->cap);g->rc=1;f->rc--;f=g;}
 if((f->n+1)*4>f->cap*3){F*g=fnew(f->cap*2);for(u32 i=0;i<f->cap;i++)if(f->d[2*i]){u32 j=fslot(g,f->d[2*i]-1);g->d[2*j]=f->d[2*i];g->d[2*j+1]=f->d[2*i+1];}g->n=f->n;free(f);f=g;}
 u32 i=fslot(f,k);if(!f->d[2*i]){f->d[2*i]=k+1;f->n++;}f->d[2*i+1]=v;return f;}
// ---- CHAMP-like HAMT with refcount; entries 2 words first, then children
typedef struct N{u32 rc,dm,nm;struct N*pad[0];u64 s[];}N;
#define PC __builtin_popcount
static N*nnew(u32 dm,u32 nm){N*n=malloc(sizeof(N)+8*(2*PC(dm)+PC(nm)));n->rc=1;n->dm=dm;n->nm=nm;return n;}
static void nrel(N*n){if(--n->rc)return;int d=2*PC(n->dm),c=PC(n->nm);for(int i=0;i<c;i++)nrel((N*)n->s[d+i]);free(n);}
static u64 nget(N*n,u64 k){u64 hh=h(k);for(;;hh>>=5){u32 b=1u<<(hh&31);if(n->dm&b){int i=2*PC(n->dm&(b-1));return n->s[i]==k?n->s[i+1]:0;}if(!(n->nm&b))return 0;n=(N*)n->s[2*PC(n->dm)+PC(n->nm&(b-1))];}}
static N*npair(u64 k1,u64 v1,u64 h1,u64 k2,u64 v2,u64 h2){u32 a=1u<<(h1&31),b=1u<<(h2&31);
 if(a==b){N*n=nnew(0,a);n->s[0]=(u64)npair(k1,v1,h1>>5,k2,v2,h2>>5);return n;}
 N*n=nnew(a|b,0);int i=a<b?0:2;n->s[i]=k1;n->s[i+1]=v1;n->s[2-i]=k2;n->s[3-i]=v2;return n;}
static N*own(N*n){if(n->rc==1)return n;int d=2*PC(n->dm),c=PC(n->nm);N*m=nnew(n->dm,n->nm);memcpy(m->s,n->s,8*(d+c));for(int i=0;i<c;i++)((N*)n->s[d+i])->rc++;n->rc--;return m;}
static N*nput(N*n,u64 k,u64 v,u64 hh,int sh){u32 b=1u<<(hh&31);int D=2*PC(n->dm),C=PC(n->nm);
 n=own(n);
 if(n->dm&b){int i=2*PC(n->dm&(b-1));if(n->s[i]==k){n->s[i+1]=v;return n;}
  u64 k1=n->s[i],v1=n->s[i+1];N*c=npair(k1,v1,h(k1)>>(sh+5),k,v,hh>>5);
  N*m=nnew(n->dm&~b,n->nm|b);int ci=PC(n->nm&(b-1));
  memcpy(m->s,n->s,8*i);memcpy(m->s+i,n->s+i+2,8*(D-i-2+ci));m->s[D-2+ci]=(u64)c;memcpy(m->s+D-1+ci,n->s+D+ci,8*(C-ci));free(n);return m;}
 if(n->nm&b){int i=D+PC(n->nm&(b-1));n->s[i]=(u64)nput((N*)n->s[i],k,v,hh>>5,sh+5);return n;}
 int i=2*PC(n->dm&(b-1));N*m=nnew(n->dm|b,n->nm);memcpy(m->s,n->s,8*i);m->s[i]=k;m->s[i+1]=v;memcpy(m->s+i+2,n->s+i,8*(D+C-i));free(n);return m;}
// ---- vectors: 32-way trie, rc
typedef struct V{u32 rc;u32 x;u64 s[32];}V;
static V*vown(V*v,int leaf){if(v->rc==1)return v;V*m=malloc(sizeof*m);memcpy(m,v,sizeof*m);m->rc=1;if(!leaf)for(int i=0;i<32;i++)if(v->s[i])((V*)v->s[i])->rc++;v->rc--;return m;}
static V*vset(V*v,u32 i,u64 x,int sh){v=vown(v,!sh);if(!sh)v->s[i&31]=x;else{u64*p=&v->s[(i>>sh)&31];*p=(u64)vset((V*)*p,i,x,sh-5);}return v;}
static u64 vget(V*v,u32 i,int sh){for(;sh;sh-=5)v=(V*)v->s[(i>>sh)&31];return v->s[i&31];}
static V*vmk(int sh){V*v=calloc(1,sizeof*v);v->rc=1;if(sh)for(int i=0;i<32;i++)v->s[i]=(u64)vmk(sh-5);return v;}
static void vrel(V*v,int sh){if(--v->rc)return;if(sh)for(int i=0;i<32;i++)vrel((V*)v->s[i],sh-5);free(v);}
int main(){
 u32 M=2000000;static u32 ks[2000000];
 u32 sizes[]={8,16,32,64,1000,10000,100000,1000000};
 puts("map: ns per (assoc m k (inc (get m k)))");
 puts("      n  flat-uniq  hamt-uniq  hamt-shared(root aliased each step)  flat-shared");
 for(int z=0;z<8;z++){u32 n=sizes[z];u64 r=12345;for(u32 i=0;i<M;i++){r=r*6364136223846793005ull+1442695040888963407ull;ks[i]=(r>>33)%n;}
  F*f=fnew(16);N*t=nnew(0,0);for(u32 k=0;k<n;k++){f=fput(f,k,1);t=nput(t,k,1,h(k),0);}
  double a=now();for(u32 i=0;i<M;i++)f=fput(f,ks[i],fget(f,ks[i])+1);double b=now();
  for(u32 i=0;i<M;i++)t=nput(t,ks[i],nget(t,ks[i])+1,h(ks[i]),0);double c=now();
  N*old=0;for(u32 i=0;i<M;i++){if(old)nrel(old);old=t;t->rc++;t=nput(t,ks[i],nget(t,ks[i])+1,h(ks[i]),0);}double d=now();
  u32 Q=n>=100000?200:n>=1000?5000:200000;F*of=0;for(u32 i=0;i<Q;i++){if(of&&--of->rc==0)free(of);of=f;f->rc++;f=fput(f,ks[i],fget(f,ks[i])+1);}double e=now();
  u64 s1=0,s2=0;for(u32 k=0;k<n;k++){s1+=fget(f,k);s2+=nget(t,k);}
  if(s1!=n+(u64)M+Q||s2!=n+2ull*M){printf("BAD %lu %lu\n",s1,s2);return 1;}
  printf("%7u %9.1f %10.1f %10.1f %36.1f\n",n,(b-a)/M*1e9,(c-b)/M*1e9,(d-c)/M*1e9,(e-d)/Q*1e9);}
 puts("vector: ns per (assoc v i (inc (nth v i)))\n      n  flat-uniq  trie-uniq  trie-shared flat-shared");
 int sh[]={5,10,15};for(int z=0;z<3;z++){u32 n=1u<<(sh[z]+5);u64 r=7;for(u32 i=0;i<M;i++){r=r*6364136223846793005ull+1442695040888963407ull;ks[i]=(r>>33)%n;}
  V*v=vmk(sh[z]);u64*f=calloc(n,8);volatile u32 rc=1;double a=now();for(u32 i=0;i<M;i++){if(rc!=1)abort();f[ks[i]]+=1;}double b=now();
  for(u32 i=0;i<M;i++)v=vset(v,ks[i],vget(v,ks[i],sh[z])+1,sh[z]);double c=now();
  V*o=0;for(u32 i=0;i<M;i++){if(o)vrel(o,sh[z]);o=v;v->rc++;v=vset(v,ks[i],vget(v,ks[i],sh[z])+1,sh[z]);}double d=now();
  u32 Q=n>100000?200:5000;u64*of=0;for(u32 i=0;i<Q;i++){u64*g=malloc(8ull*n);memcpy(g,f,8ull*n);free(of);of=f;f=g;f[ks[i]]++;}double e=now();
  printf("%7u %9.1f %10.1f %10.1f %12.1f\n",n,(b-a)/M*1e9,(c-b)/M*1e9,(d-c)/M*1e9,(e-d)/Q*1e9);}
}
