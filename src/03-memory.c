// ───── Memory: size classes, non-atomic counts, iterative freeing
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define NOPOOL 1
#endif
#endif
#ifndef NOPOOL
#define NOPOOL 0
#endif
/* Memory by the hundred megabytes is paid for in page faults (2016 day 16 built: 0.43 s of its 0.72 in the kernel, for
   582 MB). Where Linux gives 2 MB pages to memory that asks (transparent_hugepage/enabled is "madvise", the usual
   setting), ask: for a block of HUGE_AT or more, and for the small objects' arena once it has passed ARENA_AT (from
   then on it grows by aligned 4 MB pieces). Smaller programs are as they were. PLAN Revision 28. */
#if defined(__linux__)&&!defined(__EMSCRIPTEN__)&&defined(MADV_HUGEPAGE)&&!NOPOOL
#define HUGE_AT ((size_t)4<<20)
#ifndef ARENA_AT
#define ARENA_AT ((size_t)32<<20) /* a small program gains nothing from huge pages and would hold 2 MB more */
#endif
#if defined(__GLIBC__)
#define HUGEMAP 1
#endif
NI static void huge(void*p,size_t n){static uintptr_t pg;if(!pg)pg=(uintptr_t)sysconf(_SC_PAGESIZE)-1; /* whole pages, from the one the block starts in: advice on a part of malloc's mapping would split it in two, and realloc then copies where it moved */
 uintptr_t a=(uintptr_t)p&~pg,e=((uintptr_t)p+n+pg)&~pg;madvise((void*)a,e-a,MADV_HUGEPAGE);}
#define HUGE(p,n) do{if(UN((n)>=HUGE_AT))huge(p,n);}while(0)
#define HUGESZ(n) (UN((n)>=HUGE_AT)?(((n)+32+((size_t)2<<20)-1)&~(((size_t)2<<20)-1))-32:(n)) /* malloc maps a block this big by itself, 16 bytes more than asked: a whole number of 2 MB, which the kernel then places on a 2 MB boundary */
#else
#define HUGE_AT ((size_t)-1)
#define HUGE(p,n) ((void)0)
#define HUGESZ(n) (n)
#endif
NI static void*bumpmore(size_t b){size_t n=1<<18;void*p=0;
#ifdef HUGEMAP
#ifndef LN_LIB /* malloc is the embedding program's to tune */
 if(!vm->bumptot){mallopt(M_MMAP_THRESHOLD,(int)HUGE_AT);mallopt(M_TRIM_THRESHOLD,32<<20);} /* a block of HUGE_AT or more is always a mapping of its own (malloc's own threshold moves, up to 32 MB), and smaller ones are kept for the next use, not given back at once */
#endif
 if(vm->bumptot>=ARENA_AT){size_t A=(size_t)2<<20;char*m=mmap(0,HUGE_AT+A,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
  if(m!=MAP_FAILED){char*q=(char*)(((uintptr_t)m+A-1)&~(uintptr_t)(A-1));if(q>m)munmap(m,(size_t)(q-m));if(q<m+A)munmap(q+HUGE_AT,(size_t)(m+A-q));madvise(q,HUGE_AT,MADV_HUGEPAGE);p=q;n=HUGE_AT;}}
#endif
 bool mapped=p!=0;if(!p)p=malloc(n);if(!p)err("out of memory");if(vm->nchunk==vm->cchunk){vm->cchunk=vm->cchunk?vm->cchunk*2:16;vm->chunk=realloc(vm->chunk,vm->cchunk*sizeof*vm->chunk);}vm->chunk[vm->nchunk++]=(char*)p+mapped;
 vm->bumptot+=n;vm->bump=p;vm->bump_end=vm->bump+n;vm->bump+=b;return p;}
typedef struct Bh Bh;
NI static void*bigalloc(size_t sz){sz=HUGESZ(sz+sizeof(Bh));Bh*h=malloc(sz);if(!h)err("out of memory");HUGE(h,sz);if(vm->bigfr){h->i=vm->bigfr-1;vm->bigfr=(uintptr_t)vm->big[h->i]>>1;}else{if(UN(vm->nbig==vm->cbig)){vm->cbig=vm->cbig?vm->cbig*2:256;vm->big=realloc(vm->big,vm->cbig*sizeof*vm->big);}h->i=vm->nbig++;}vm->big[h->i]=h;return h+1;} /* out of line: alloc is copied into its callers, and must stay small */
NI static void bigfree(void*p){Bh*h=(Bh*)p-1;vm->big[h->i]=(Bh*)(vm->bigfr<<1|1);vm->bigfr=h->i+1;free(h);}
static void*alloc(size_t sz){vm->n_live++;if(NOPOOL)return bigalloc(sz);size_t c=(sz+15)/16;
 if(c<NCLS){void*p=vm->cls[c];if(p){vm->cls[c]=*(void**)p;return p;}
  size_t b=c*16;if(UN((size_t)(vm->bump_end-vm->bump)<b))return bumpmore(b);p=vm->bump;vm->bump+=b;return p;}
 return bigalloc(sz);}
static void dealloc(void*p,size_t sz){vm->n_live--;if(NOPOOL){bigfree(p);return;}size_t c=(sz+15)/16;if(c<NCLS){*(void**)p=vm->cls[c];vm->cls[c]=p;}else bigfree(p);}
NI static void*bigregrow(void*p,size_t n){n=HUGESZ(n+sizeof(Bh));Bh*h=realloc((Bh*)p-1,n);if(!h)err("out of memory");HUGE(h,n);vm->big[h->i]=h;return h+1;}
static void*regrow(void*p,size_t o,size_t n){if(NOPOOL)return bigregrow(p,n);if((o+15)/16==(n+15)/16&&(o+15)/16<NCLS)return p; /* a block past the classes was malloc'd at its exact size */if((o+15)/16>=NCLS&&(n+15)/16>=NCLS)return bigregrow(p,n);
 void*q=alloc(n);memcpy(q,p,o<n?o:n);dealloc(p,o);return q;}
static Obj*mk(size_t sz,int type,u32 n,u32 cap){Obj*o=alloc(sz);*o=(Obj){1,(u8)type,0,0,n,cap};return o;}
static u64 mslots(u64 lg,u32 cap){return lg?(1ull<<lg)+32+(1ull<<lg)/8:cap;}
static size_t osize(Obj*o);
#define PC(x) ((u32)__builtin_popcount(x))
// sig: what a plain call must pass
struct Proto{struct Ins*code;V*k;int nreg,npar,rest,ncap,ncode,nk;V self;V name;struct Set*own;int sig;u32 id;u8*need0;u8*dig;V(*nat)(const Rt*,V*,struct Frame*,V*,int);int*lines;const char*src,*src_e;struct Inl*inl;int ninl;struct Gsite*gs;int ngs;u64 fk[2];}; /* fk: its key among compiled functions (fkey), 0 0 until asked; inl: the functions whose bodies were copied in (an instruction's line has one's number above bit LNB), see ctxnew; */ /* lines: the source line of each instruction (0: unknown), in src */static const u8*digest(Proto*p);static const u64*fkey(Proto*p);static void pkeep(Proto*p){if(vm->npkept==vm->cpkept){vm->cpkept=vm->cpkept?2*vm->cpkept:256;vm->pkept=realloc(vm->pkept,sizeof*vm->pkept*vm->cpkept);}vm->pkept[vm->npkept++]=p;} /* protos live for good: kept here, where a leak checker sees them and ln_close frees them */
#define SAME(p,q) ((p)==(q)||!memcmp(digest(p),digest(q),32))
static size_t osize(Obj*o){switch(o->type){case T_FLO:return sizeof(Flo);case T_BIG:return sizeof(Obj)+4ull*o->cap;case T_STR:return sizeof(Str)+o->cap;case T_VEC:return sizeof(Vec)+8ull*o->cap;
 case T_MAP:return sizeof(Map)+sizeof(Ent)*mslots(((Map*)o)->lg,o->cap);case T_FN:return sizeof(Fn)+8ull*o->n;case T_OP:return sizeof(Ques);case T_CACHE:case T_TAGD:return sizeof(Cache);case T_EXPR:return sizeof(Expr);case T_CONT:return sizeof(Cont)+8ull*o->n+sizeof(Frame)*o->cap;case T_OVEC:case T_OMAP:return sizeof(Ov);case T_NODE:return sizeof(Nd)+8ull*(3*PC(o->n)+PC(o->cap));default:return sizeof(Native);}}
static inline void inc(V v){if(ISPTR(v))OBJ(v)->rc++;}
/* Most big vectors hold no pointers (ints, keywords, nil): a block of items is tested with one pass the C compiler
   turns into wide compares, and only a block that holds a pointer is walked item by item. */
static inline bool anyptr(const V*d,size_t n){u64 m=0;for(size_t i=0;i<n;i++)m|=(u64)((d[i]&7)==2);return m!=0;}
static inline void incs(const V*d,size_t n){size_t i=0;for(;i+64<=n;i+=64)if(anyptr(d+i,64))for(size_t j=0;j<64;j++)inc(d[i+j]);for(;i<n;i++)inc(d[i]);} /* the last few, or a short vector: item by item */
NI static void freeobj(Obj*o);static void sdrop(Obj*o);NI static void hdrop_(Obj*o);static inline void hdrop(Obj*o){if(UN(o->pad&0x8000))hdrop_(o);}
static void trc_keep(V v);static inline void dec(V v){if(ISPTR(v)&&UN(--OBJ(v)->rc==0))freeobj(OBJ(v));}
static void trc_keep(V v){if(ISPTR(v))OBJ(v)->rc++;if(ISPTR(vm->trc_of))dec(vm->trc_of);vm->trc_of=v;} /* kept alive, so its address means this error */
static void freeobj(Obj*o){
 if(o->type==T_VEC){Vec*v=(Vec*)o;u32 n=o->n; /* a vector's items are dropped here; only those nothing else holds wait in dead */
  u32 i=0;while(i<n){u32 e=n;if(n-i>=64){if(!anyptr(v->d+i,64)){i+=64;continue;}e=i+64;} /* a block of 64 with no pointer in it is passed over; the last few items, or a short vector, are walked */
   for(;i<e;i++){V x=v->d[i];if(ISPTR(x)&&--OBJ(x)->rc==0){if(UN(vm->ndead==vm->cdead)){vm->cdead=vm->cdead?vm->cdead*2:256;vm->dead=realloc(vm->dead,vm->cdead*sizeof*vm->dead);}vm->dead[vm->ndead++]=OBJ(x);}}}
  hdrop(o);dealloc(o,sizeof(Vec)+8ull*o->cap);if(!vm->ndead||vm->draining)return;}
 else{if(vm->ndead==vm->cdead){vm->cdead=vm->cdead?vm->cdead*2:256;vm->dead=realloc(vm->dead,vm->cdead*sizeof*vm->dead);}
  vm->dead[vm->ndead++]=o;if(vm->draining)return;}
 vm->draining=true;
 while(vm->ndead){o=vm->dead[--vm->ndead];
  switch(o->type){case T_VEC:for(u32 i=0;i<o->n;i++)dec(((Vec*)o)->d[i]);break;
   case T_FN:for(u32 i=0;i<o->n;i++)dec(((Fn*)o)->cap[i]);break;
   case T_CONT:for(u32 i=0;i<o->n;i++)dec(((Cont*)o)->d[i]);break;
 case T_CACHE:case T_TAGD:dec(((Cache*)o)->f);dec(((Cache*)o)->v);break;case T_EXPR:dec(((Expr*)o)->form);break;
   case T_OVEC:case T_OMAP:dec(((Ov*)o)->base);dec(((Ov*)o)->root);dec(((Ov*)o)->tail);break;
   case T_NODE:{Nd*d=(Nd*)o;u32 D=3*PC(o->n),C=PC(o->cap);for(u32 i=0;i<D;i+=3){dec(d->s[i+1]);dec(d->s[i+2]);}for(u32 i=0;i<C;i++)dec(d->s[D+i]);break;}
   case T_MAP:{Map*m=(Map*)o;u64 S=mslots(m->lg,m->lg?0:o->n);for(u64 i=0;i<S;i++)if(m->e[i].h){dec(m->e[i].k);dec(m->e[i].v);}}}
  if(o->type==T_STR&&o->flag==2)sdrop(o);hdrop(o);dealloc(o,osize(o));}
 vm->draining=false;}

// floats
static inline u64 rotl(u64 x,int k){return x<<k|x>>(64-k);}
static inline bool ISSF(V v){return (0x32>>TAG(v))&1;}
static inline bool ISFLO(V v){return ISSF(v)||IS(v,T_FLO);}
#define BG(v) ((Big*)OBJ(v))
static u64 bhash(V v);static int bcmp_(V x,V y);static double num(V v);static V bparse(const char*s,size_t len,int base);
static inline bool ISBIG(V v){return IS(v,T_BIG);}static inline bool ISINTY(V v){return ISINT(v)||IS(v,T_BIG);}static inline bool ISNUM(V v){return ISINT(v)||ISFLO(v)||IS(v,T_BIG);}
static V flo(double d){u64 u;memcpy(&u,&d,8);V v=rotl(u,4)+1;if(ISSF(v))return v;Flo*f=(Flo*)mk(sizeof(Flo),T_FLO,0,0);f->d=d;return PTR(f);}
static double fval(V v){if(ISSF(v)){u64 u=rotl(v-1,60);double d;memcpy(&d,&u,8);return d;}return ((Flo*)OBJ(v))->d;}
static V bfrom64(i64 x);static inline bool ISBIG(V v);
static V mkint(i64 x){if(UN(x>INTMAX61||x<INTMIN61))return bfrom64(x);return INT(x);}

