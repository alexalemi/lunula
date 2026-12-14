// What compiled code shares with the runtime. LN_RT_SHARED and LN_PR_DECL are expanded both here and into rt_preamble.
#define LN_ABI 812468790u
#define LN_RT_STR_(...) #__VA_ARGS__
#define LN_RT_STR(...) LN_RT_STR_(__VA_ARGS__)
#define LN_PR_DECL(FR) typedef struct Pr{Ins*code;V*k;int nreg,npar,rest,ncap,ncode,nk;V self,name;void*own;int sig;u32 id;void*need0,*dig;V(*nat)(const struct Rt*,V*,FR*,V*,int);}Pr;
#define LN_RT_SHARED(FR,CUR,GL) \
 struct Rt; \
 typedef const struct Rt*(*LnRtFn)(void); \
 struct LnAotE{u64 k[2];V(*f)(const struct Rt*,V*,FR*,V*,int);}; \
 typedef struct Rt{V(*flo)(double);void(*free)(void*);V(*arith_d)(int,V,V,int);bool(*lt_d)(V,V,int);bool(*le_d)(V,V,int);bool(*eq_d)(V,V,int);V(*nthv)(V,V);V(*getv)(V,V,V);i64(*countv)(V);V(*ncall)(void*,V*,int);V(*clos)(void*,V*,int);V(*vec)(V*,int);void(*take)(V*,const void*);bool(*callnat)(V*,int);CUR cur;GL gl;V*stk_end;FR*fr_end;char**cstack;V(*mkstr)(const char*,size_t);V(*mkint)(i64);void(*err)(const char*,...);void(*impure)(const char*);V(*massoc)(V,V,V);V**top;void**topf;i64(*countve)(V);V**bootv;int*gsbad;void*(*vprep)(V,V*,int);bool(*apply)(V*,int);void*(*tail)(V*,V*,int,void*,const void*,int);V(*getw)(V,const V*,int,V);V(*massocw)(V,const V*,int,V);V(*conjw)(V,const V*,int);}Rt; \
 struct LnFn{const char*s;V(*f)(V*,int);int n;}; \
 struct LnC{char dig[33];const struct LnFn*fns;LnRtFn*rt;}; \
 struct LnAot{u32 abi;int n;const struct LnAotE*e;const char*src;size_t nsrc;int nc;const struct LnC*c;const unsigned char*img;size_t nimg;V(*const*imgf)(const struct Rt*,V*,FR*,V*,int);const unsigned char*bix;size_t nbix;};
LN_RT_SHARED(Frame,void*,void*)
static const char rt_preamble[]=
"#include <stdint.h>\n"
"#include <stdbool.h>\n"
"#include <string.h>\n"
"#include <stddef.h>\n"
"typedef uint64_t V;typedef int64_t i64;typedef uint64_t u64;typedef uint32_t u32;typedef uint8_t u8;\n"
"typedef struct{u8 op,a,b,c;int32_t k;}Ins;typedef struct{u32 rc;u8 type,flag;uint16_t pad;u32 n,cap;}Obj;\n"
"typedef struct Frame{const Ins*ip;V*r;void*p;u32 prev,aux;}Fr;\n"
"struct Cur{const Ins*ip;V*r;Fr*fs;V*K;};\n"
LN_RT_STR(LN_RT_SHARED(Fr,struct Cur*,char**)) "\n"
LN_RT_STR(LN_PR_DECL(Fr)) "\n"
"#define UN(x) __builtin_expect(!!(x),0)\n"
"#define LIKELY(x) __builtin_expect(!!(x),1)\n"
"#if defined(__clang__)&&__clang_major__>=13\n#define LN_TAIL __attribute__((musttail))\n#else\n#define LN_TAIL\n#endif\n"
"#define NIL 6ull\n"
"#define FALSE 14ull\n"
"#define TRUE 22ull\n"
"#define HOLE 30ull\n"
"#define GONE 46ull\n"
"#define BOOL(b) ((b)?TRUE:FALSE)\n"
"#define TAG(v) ((v)&7)\n"
"#define ISINT(v) (TAG(v)==0)\n"
"#define ISPTR(v) (TAG(v)==2)\n"
"#define OB(v) ((Obj*)((v)-2))\n"
"#define ISSF(v) (0x32>>TAG(v)&1)\n"
"#define ISFLO(v) (ISSF(v)||(ISPTR(v)&&OB(v)->type==0))\n"
"#define ISNUM(v) (ISINT(v)||ISFLO(v))\n"
"#define ISVEC(v) (ISPTR(v)&&OB(v)->type==2)\n"
"#define ISFN(v) (ISPTR(v)&&OB(v)->type==4)\n"
"#define ISEXPR(v) (ISPTR(v)&&OB(v)->type==12)\n"
"#define FNP(v) (*(Pr**)(OB(v)+1))\n"
"#define FALSY(v) (((v)&~8ull)==6)\n"
"#define GLOB(k) (*(V*)(*R->gl+(size_t)(k)*GLOBSZ+GLOBV))\n"
"#define BOOTV(k) ((*R->bootv)[k])\n"
"__attribute__((unused)) static inline void inc(V v){if(ISPTR(v))OB(v)->rc++;}\n"
"__attribute__((unused)) static inline void ln_dec(const Rt*R,V v){if(ISPTR(v)&&UN(--OB(v)->rc==0))R->free(OB(v));}\n"
"#define dec(v) ln_dec(R,(v))\n"
"typedef struct{u64 h;V k,v;}LnEnt;typedef struct{Obj o;u64 lg;LnEnt e[];}LnMap;\n"
"__attribute__((unused)) static inline LnEnt*ln_mfi(V m,V k){LnMap*p=(LnMap*)OB(m);u64 h=k^0x9e3779b97f4a7c15ull;h^=h>>33;h*=0xff51afd7ed558ccdull;h^=h>>33;h*=0xc4ceb9fe1a85ec53ull;h^=h>>33;h=h?h:1;LnEnt*e=p->e+(h>>(64-p->lg));for(;e->h&&e->h<=h;e++)if(e->h==h&&e->k==k)return e;return 0;}\n"
"__attribute__((unused,noinline)) static V ln_getv_(const Rt*R,V m,V k,V d){if(LIKELY(ISINT(k)&&ISPTR(m)&&OB(m)->type==3&&((LnMap*)OB(m))->lg)){LnEnt*e=ln_mfi(m,k);V x=e?e->v:d;inc(x);return x;}return R->getv(m,k,d);}\n"
"#define ln_getv(m,k,d) ln_getv_(R,(m),(k),(d))\n"
"__attribute__((unused,noinline)) static V ln_massoc_(const Rt*R,V m,V k,V v){LnEnt*e;if(LIKELY(ISINT(k)&&OB(m)->type==3&&OB(m)->rc==1&&!OB(m)->flag&&!(OB(m)->pad&0x8000)&&((LnMap*)OB(m))->lg&&(e=ln_mfi(m,k)))){V o=e->v;e->v=v;dec(o);return m;}return R->massoc(m,k,v);}\n"
"#define ln_massoc(m,k,v) ln_massoc_(R,(m),(k),(v))\n"
"__attribute__((unused)) static inline double ln_unflo(const Rt*R,V v){if(LIKELY(ISSF(v))){u64 u=(v-1)<<60|(v-1)>>4;double d;memcpy(&d,&u,8);return d;}double d=*(double*)(OB(v)+1);dec(v);return d;}\n"
"#define unflo(v) ln_unflo(R,(v))\n"
"__attribute__((unused)) static inline bool ln_same(const Rt*R,V x,V y){if(x==y)return true;if((x&y&7)==7)return !((x^y)<<29); /* two symbols: the same name, whatever marks a macro expansion gave them */if((0xc9>>TAG(x)&1)&&(0xc9>>TAG(y)&1))return false;if(TAG(x)==0||TAG(x)==3||(TAG(x)==6&&x<HOLE)||TAG(y)==0||TAG(y)==3||(TAG(y)==6&&y<HOLE))return false;if(ISPTR(x)&&ISPTR(y)&&OB(x)->type==1&&OB(y)->type==1)return OB(x)->n==OB(y)->n&&!memcmp(OB(x)+1,OB(y)+1,OB(x)->n);return R->eq_d(x,y,0);}\n"
"#define same(x,y) ln_same(R,(x),(y))\n"
"__attribute__((unused)) static inline void ln_at(const Rt*R,const Ins*ip,V*r,Fr*fs,V*K){*(const Ins*volatile*)&R->cur->ip=ip;*(V*volatile*)&R->cur->r=r;*(Fr*volatile*)&R->cur->fs=fs;*(V*volatile*)&R->cur->K=K;}\n"
"#define at(ip,r,fs,K) ln_at(R,(ip),(r),(fs),(K))\n"
"__attribute__((unused,noinline,cold)) static V ln_leave(const Rt*R,const Ins*ip,V*r,Fr*fs,V*K){at(ip,r,fs,K);return GONE;}\n"
"#define leave(ip,r,fs,K) ln_leave(R,(ip),(r),(fs),(K))\n";
static const char ffi_preamble[]=
"typedef struct{Obj o;char s[];}LnStr;\n"
"LnRtFn ln_rt;\n"
"#define LN_ERR R->err\n"
"__attribute__((unused)) static void ln_arg(const Rt*R,const char*f,int i,const char*w){R->err(\"%s: argument %d should be %s\",f,i,w);}\n"
"__attribute__((unused)) static double ln_num_(const Rt*R,V v,const char*f,int i){if(ISINT(v))return(double)((i64)v>>3);if(!ISFLO(v))ln_arg(R,f,i,\"a number\");if(ISPTR(v))return*(double*)(OB(v)+1);return unflo(v);}\n"
"#define ln_num(v,f,i) ln_num_(R,(v),(f),(i))\n"
"__attribute__((unused)) static i64 ln_int_(const Rt*R,V v,const char*f,int i){if(!ISINT(v))ln_arg(R,f,i,\"an int\");return(i64)v>>3;}\n"
"#define ln_int(v,f,i) ln_int_(R,(v),(f),(i))\n"
"__attribute__((unused)) static const char*ln_str_(const Rt*R,V v,const char*f,int i){if(v==NIL)return 0;if(!(ISPTR(v)&&OB(v)->type==1))ln_arg(R,f,i,\"a string\");return((LnStr*)OB(v))->s;}\n"
"#define ln_str(v,f,i) ln_str_(R,(v),(f),(i))\n"
"__attribute__((unused)) static u32 ln_vec_(const Rt*R,V v,const char*f,int i){if(!ISVEC(v))ln_arg(R,f,i,\"a vector\");for(u32 j=0;j<OB(v)->n;j++)if(!ISNUM(((V*)OB(v))[2+j]))ln_arg(R,f,i,\"a vector of numbers\");return OB(v)->n;}\n"
"#define ln_vec(v,f,i) ln_vec_(R,(v),(f),(i))\n"
"#define LN_INT(T,v,f,i) ({i64 x_=ln_int(v,f,i);T y_=(T)x_;if((i64)y_!=x_||(x_<0&&y_>0))ln_arg(R,f,i,\"an int that fits \" #T);y_;})\n"
"#define LN_IVEC(T,v,f,i) ({u32 n_=ln_vec(v,f,i);for(u32 j_=0;j_<n_;j_++){V e_=((V*)OB(v))[2+j_];if(!ISINT(e_)||(i64)(T)((i64)e_>>3)!=(i64)e_>>3)ln_arg(R,f,i,\"a vector of ints that fit \" #T);}n_;})\n"
"#define LN_LOAD(T,p,n,v,conv) do{p=__builtin_malloc(sizeof(T)*((n)+1));for(u32 j_=0;j_<(n);j_++)p[j_]=(T)conv(((V*)OB(v))[2+j_],\"\",0);}while(0)\n"
"#define LN_OUT(p,n,mk) ({V*t_=__builtin_malloc(8*((n)+1));for(u32 j_=0;j_<(n);j_++)t_[j_]=mk(p[j_]);V r_=R->vec(t_,(int)(n));__builtin_free(t_);r_;})\n"
"__attribute__((unused)) static V ln_mkstr_(const Rt*R,const char*s){return s?R->mkstr(s,strlen(s)):NIL;}\n"
"#define ln_mkstr(s) ln_mkstr_(R,(s))\n"
"__attribute__((unused)) static V ln_mkptr_(const Rt*R,const void*p){return p?R->mkint((i64)(intptr_t)p):NIL;}\n"
"#define ln_mkptr(p) ln_mkptr_(R,(p))\n";
