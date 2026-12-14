// Lunula V0. See PLAN.md and spec/. Sections: values, memory, equality/hash, collections,
// reader, printer, compiler (analyse -> liveness -> code), VM, natives, prelude, main.
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <strings.h>
#include <stdarg.h>
#include <setjmp.h>
#include <math.h>
#include <time.h>
#include <errno.h>
#include <stddef.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#if defined(__linux__)
#include <sys/mman.h>
#endif
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
#if defined(__GLIBC__)
#include <malloc.h>
#endif
#include "lunula.h"
#if __has_include("std.h")
#include "std.h"   // lib/std/*.lun, compiled in: (import "std/NAME")
#else
static const struct{const char*name;const char*src;unsigned long n;}stdlibs[]={{0,0,0}};
#endif
typedef uint64_t u64; typedef int64_t i64; typedef uint32_t u32; typedef uint8_t u8; typedef u64 V;
#define UN(x) __builtin_expect(!!(x),0)
#define LIKELY(x) __builtin_expect(!!(x),1)
#define NI __attribute__((noinline))
#if defined(__clang__) && __clang_major__>=19 && !defined(LN_SWITCH)
#define THREADED 1
#else
#define THREADED 0
#endif

// ───── Values: low 3 bits. 0 int61 · 1,4,5 float (self-tagged) · 2 pointer · 3 keyword · 6 nil/bool · 7 symbol
#define NIL 6ull
#define FALSE 14ull
#define TRUE 22ull
#define HOLE 30ull
#define TOMB 38ull
#define GONE 46ull                            // compiled code has handed over to the interpreter: see cur
#define LBL(i) ((V)(i)<<3|6)                // the label of a boxed variable's place; i > 15
#define TAG(v) ((v)&7)
#define ISINT(v) (TAG(v)==0)
#define ISPTR(v) (TAG(v)==2)
#define ISKW(v) (TAG(v)==3)
#define ISSYM(v) (TAG(v)==7)
#define INT(x) ((V)((u64)(i64)(x)<<3))
#define IVAL(v) ((i64)(v)>>3)
#define BOOL(b) ((b)?TRUE:FALSE)
#define FALSY(v) (((v)&~8ull)==6)
#define OBJ(v) ((Obj*)((v)-2))
#define PTR(o) ((V)(o)+2)
#define INTMAX61 ((i64)((1ull<<60)-1))
#define INTMIN61 (-INTMAX61-1)
enum{T_FLO,T_STR,T_VEC,T_MAP,T_FN,T_NATIVE,T_OP,T_CONT,T_OVEC,T_OMAP,T_NODE,T_CACHE,T_EXPR,T_TAGD,T_BIG};
typedef struct{u32 rc;u8 type,flag;uint16_t pad;u32 n,cap;}Obj;      // 16 bytes
typedef struct{Obj o;double d;}Flo;typedef struct{Obj o;u32 d[];}Big; /* an integer past 61 bits: see Integers past 61 bits */
typedef struct{Obj o;char s[];}Str;
typedef struct{Obj o;V d[];}Vec;                                     // flag 1: list (code)
typedef struct{u64 h;V k,v;}Ent;
typedef struct{Obj o;u64 lg;Ent e[];}Map;                            // lg 0: packed, sorted by hash
typedef struct Proto Proto;
typedef struct{Obj o;Proto*p;V cap[];}Fn;
typedef V(*Nat)(V*a,int n);

typedef struct{Obj o;Nat f;const char*name;int lo,hi,fl;}Native;       // fl 1 takes overlays, 2 only reads, 4 has an effect
typedef struct{Obj o;V sym;int np;Nat host;ln_host uhost;void*ud;}Ques;                      // an op; o.n is its global slot. host answers when no handler does
typedef struct Frame{const struct Ins*ip;V*r;Proto*p;u32 prev,aux;}Frame;typedef struct{Obj o;V f,v;}Cache;  // Cache: what memoize keeps (v: a map from arguments to values)
#define CACHE(v) ((Cache*)OBJ(v))
typedef struct{Obj o;V form;}Expr;                                    // code standing for a value not known yet
   // return address, or (r odd) a marker; prev is the marker below + 1
typedef struct{Obj o;u64 mt;V d[];}Cont;                              // the rest: o.n registers, then o.cap frames, positions relative
#define CFR(c) ((Frame*)((c)->d+(c)->o.n))
typedef struct{Obj o;V base,root;i64 credit;u32 off,t0,pmax;V tail;}Ov; /* off: a vector view from base[off] (rest, drop); root is NIL then. tail: a flat vector of what was added at the end, items t0 and up (t0 a multiple of 32); pmax: one past the last page the tree got */                      // overlay: shared flat base under a small tree of changes
typedef struct{Obj o;V s[];}Nd;                                       // o.n data bits, o.cap child bits; s = (hash,key,val)* child*
#define OV(v) ((Ov*)OBJ(v))
#define MARKED(f) ((uintptr_t)(f)->r&1)
#define ISV(v) (IS(v,T_VEC)||IS(v,T_OVEC))
#define ISM(v) (IS(v,T_MAP)||IS(v,T_OMAP))
#define ISSET(v) ((IS(v,T_MAP)&&OBJ(v)->flag==1)||(IS(v,T_OMAP)&&OBJ(OV(v)->base)->flag==1)) // a set: a map, flag 1, each element its own value
#define SHARE_AT 64
#define STR(v) ((Str*)OBJ(v))
#define VEC(v) ((Vec*)OBJ(v))
#define MAP(v) ((Map*)OBJ(v))
#define FN(v) ((Fn*)OBJ(v))
#define IS(v,t) (ISPTR(v)&&OBJ(v)->type==(t))
#define IMMORTAL 0x40000000u
// ───── The VM: all that one interpreter holds (PLAN Revision 32). A value, a name's number and a compiled function belong
// to the VM that made them and mean nothing in another. vm is the VM this thread is running: the embedding API sets it
// on the way in and puts back what was there (lunula.h); everything else reads it. A VM is used by one thread at a time.
#include "lunula_rt.h"
#define NCLS 33
typedef struct{char*s;size_t n,c;}Buf;typedef V(*NatF)(const Rt*,V*,Frame*,V*,int);typedef struct{Obj*s;u32 nch,ni;u32*ix;}SC;typedef struct{bool probe,collect;int n;V need[64];V uses;}ImpSt;
struct Cur{const struct Ins*ip;V*r;Frame*fs;V*K;};
struct LnVM{
 /* memory: the free list of each size class, the arena they are cut from, objects waiting to be freed, the immortals; counters the tests read */
 void*cls[NCLS];char*bump,*bump_end;size_t bumptot;i64 n_live,n_copies,n_shares;Obj**dead;size_t ndead,cdead;bool draining;V*keep;u32 nkeep,ckeep;
 struct Bh{size_t i,pad;}**big;size_t nbig,cbig,bigfr;char**chunk;u32 nchunk,cchunk;void**kmem;u32 nkmem,ckmem; /* big: every block that is malloc's own (a Bh in front of each: its place here; a place given up holds the next such, doubled and odd, bigfr the first plus one: a free touches no other block); chunk: the pieces of the arena (low bit: mapped); kmem: what else is kept for good (source text, templates). ln_close frees by these */
 /* names: a keyword or a symbol is its number here; hynext: the next mark of a macro expansion */
 struct Nm*names;u32 nnames,cnames;u32*ntab;u32 ntabcap;u64 hynext;
 /* globals (code names a slot by number); bootv: what the prelude gave each; epoch counts changes of globals: a cache filled before the last one is empty;
    docs: symbol -> docstring */
 struct Glob*gl;u32 ngl,cgl;int*symglob;u32 csymglob;V*bootv;u32 nboot,epoch;V docs;
 /* the host: its questions, the names it gives; io_vis: code here is inside the host (a program's top level, the REPL, -e), so a name in earmuffs
    no one binds is the host's (hostget); cur_env: what %eval-with gives first; imported: path -> what it defined; ldir: where import looks */
 Ques*hostq[64];int nhostq;V hostnames,cur_env,cmd_args,imported;bool io_vis,serving;char ldir[1024];
 /* stacks. cur: where the VM was when it last left the fast path; cstack: where the C stack began (DEEP); fr_ip, fr_K: where a native that called
    back was called from; tcs: the last tail call made at each depth, from where and into what; rt_top, rt_topf: compiled code's end of registers
    and frame as it calls a native */
 V*stk,*stk_end;Frame*frs,*fr_end;struct Cur cur;u32 mtop;i64 labels;Frame*run_base;char*cstack;const struct Ins**fr_ip;V**fr_K;struct Tc{const struct Ins*ip;V*to;}*tcs;V*rt_top;void*rt_topf;V g_result;int in_macro;
 /* handlers, runs, forces. sp_*: the question being asked and who answers; tk: the place a value was moved out of for the native about to run,
    put back if it raises; hids: each handle a fresh id in its frame's aux; xq, xn: arguments apply has spread past the registers its code describes;
    op_question: run's internal op; qlow: since the innermost force began, the lowest handler (marker index + 1) a question was answered by, 0 the host;
    qst: the forces under way, each a fresh id; arinat: the natives behind MOD..SHR; ipg, aalt: slots of %ip-each, range, repeat, %range0, %repeat1 */
 int sp_n,sp_h,sp_j;V sp_f;V*tk,*tka;u32 hids;V*xq;int xn;int op_question;u32 qlow;struct Qe{u32 base,saved;u64 id;}*qst;int nqst,qcap;u64 qids;Native*arinat[8];V arx[2];int ipg,aalt[4];
 /* errors: where to jump, the value on its way, the last one caught and its text, where it was raised (trc: function and line of each frame);
    seq_reading: set while a native reads a sequence, the hint for a question its items ask; erring: making an error's value, DEEP does not raise
    again from inside it; pend: an abandoned computation unwinding through a host function */
 jmp_buf*err_jb;char err_msg[512],err_full[2048];V err_val,err_last;i64 err_floor;bool err_abort,eloc_set;const char*eloc_s,*eloc_e,*eloc_name;int eloc_line;
 V trc_of;struct{Proto*p;int line,n;}trc[12];int ntrc,trc_more,erring;const char*seq_reading;V pend;i64 pend_floor,last_floor;bool pend_set;
 /* scratch of equality and hash (labels met), and caches by address: a string's character offsets, the map entry last read, hashes of big values,
    one-character strings, methods found; budget, depth_: reaches; qkeys, sortbuf: sort; rnd: *rand* */
 int nlbl,lbl_moved;bool fncmp;u32 lbl_a[256],lbl_b[256];SC scache[64];Map*lastm;Ent*laste;struct{V v;u64 h;u8 in;}hcache[256];V onech[128],tykw[15];struct Gc{V op,k[4],f;int n;}gcache[1024];
 int budget,depth_;V*qkeys,*sortbuf;bool rnd_on;u64 rnd_st;
 /* reader. rd_pct, rd_rest: inside #(), the highest % argument seen plus 1; rd_nolines: read-string, read-forms read data, whose lines are not the
    program's; jt: the (test ...) forms lunula test judges */
 int rd_pct;bool rd_rest;int rd_nolines;struct Jt*jt;int njt,cjt;const char*jsrc;bool judging;
 /* symbols the compiler and the VM know; s_question..s_seq_ are tags no reader can write */
 V s_fn,s_let,s_if,s_do,s_def,s_quote,s_loop,s_recur,s_amp,s_qq,s_uq,s_uqs,s_defmacro,s_update,s_hm,s_set,s_handle,s_try,s_catch,s_finally,s_defop,s_apply,s_question,s_inplace,s_ipdone,s_seq_,gsy[4],k_keys,k_strs;
 /* compiler. booting: the prelude is being read; natmode, defsonly, natboot: lunula build and native; nocopy: LN_NOINLINE; arena: the nodes of
    the form being compiled; an_line, esrc, eline, eoff, edepth: where in the source;
    imp*: the *names* functions take (imp_def); mx: macro
    expansions kept by form; pusym: names the prelude uses; hmt: hash-map forms; gs0: where the last
    gargs began the moves of plain locals, no jump lands past it; lp_pending: a loop whose body is (if test ...), recur can test at the bottom and
    jump straight into the body; gsp: the protos with guarded copies, gsbad: whether any copy anywhere is off now (compiled code looks at this first);
    nl: protos made in this compilation, waiting for code; allp: every function compiled, to find the one an ip is in; pkept, htabs: protos and
    handler tables, kept for good; rngt: the template of a fused (range n); chk*: lunula check */
 bool booting,lazyboot,natmode,defsonly,natboot,lax;int nocopy,disflag;struct Arena*arena;int an_line;const char*esrc,*esrc_e;int eline,eoff,edepth;V hyundef;
 ImpSt imp;int imp_busy;V imp_skip;bool no_imp;int imp_changed[512],nimp_changed;V imp_defskip,imp_wrapping;struct{V f,e;}*mx;u32 nmx,cmx;i64 gsn;u8*pusym;u32 cpusym;
 struct{const char*s,*e;char*name;}srcs[64];int nsrcs;struct Hp*hmt;u32 hmn,hmc;struct Fc*curf;int prt,gs0;struct Lp*lp_pending;Proto**gsp;u32 ngsp,cgsp;int gsbad;
 struct Nl{Proto**a;int n,c;}nl0,*nl;Proto**allp;u32 nallp,callp;Proto**pkept;u32 npkept,cpkept;int**htabs;u32 nhtabs,chtabs;u32 proto_id;struct Tm*rngt;Buf digbuf;int digson;
 const char*chkf;Buf chkb;struct Cc{int g,n,line;V v;}*chkc;int nchkc;V chkn;bool chkall;
 /* natives. gen_*: generic functions, op -> [[kinds f] ...], kind -> parent kind, [from to] -> f; outcap, outstack: where *print* goes when the
    nREPL, the notebook or with-out-str collect it; pegop: a peg operator by its symbol's number; preg: protos by id, for freeze; tzpend: a thaw cut short */
 /* watch: what code has done since (%watch true), for the notebook: names it defined or tried to (symbols), files it read or imported (strings; [alias]), host questions and :kinds (keywords); 0: not watching */
 V watch;bool gen_on;V gen_m,gen_par,gen_pro;Buf*outcap,*outstack[16];int nout;u8 pegop[4096];Proto**preg;u32 pregc,pregn;struct Tz*tzpend;
 /* compiled code: what it reaches the runtime through, the modules loaded, and lunula build's lists (the C a defc made, the files imported) */
 /* the image (see The image): its bytes, where the entries begin, the C of its functions, where each name is and its symbol once asked for, each global's entry + 1;
    imgent: its code has ENTER; imgchk: LN_IMGCHECK; nimgf, ntxtf: built-ins taken from it and compiled from text; nimgl: functions read; nimgok: entries checked */
 /* the index of the prelude (bixmake): bix, its forms; brec, bx: lunula %image is recording one as the prelude is read */
 /* fcur: the built-in whose text is being compiled, + 1; fdep: (it, a built-in its compile named) pairs; gsin, hyin: names and marks made by the loads inside the load going on (The image: what a load leaves besides the function) */
 int fcur;u32*fdep;u32 nfdep,cfdep;i64 gsin,hyin;
 const u8*bix;bool brec,bixon;struct Bx{u32 off,line,k;}*bx;u32 nbx;Buf bxb;
 const u8*img,*imgbody;NatF const*imgf;const u8**imgnm;V*imgsym;u32*imgat;u32 nimgat;bool imgent;int imgchk,imgst;u32 nimgf,ntxtf,nimgl,nimgok;
 Rt rt;const struct LnAot*aots[64];int naots,natn,nathit,natstat; /* natn, nathit: functions compiled while compiled code was loaded, and those that found theirs (LN_NATSTAT, natstat) */const bool*efastset;V cmods[64];int ncmods;char*cpend;struct{char*p,*s;size_t n;}recimp[64];int nrecimp;
};
#if defined(LN_LIB)||defined(__EMSCRIPTEN__)
#define VMTLS /* the embedding program's flags decide: in a shared object, -ftls-model=initial-exec saves a call at each use */
#else
#define VMTLS __attribute__((tls_model("local-exec"))) /* lunula and the programs it builds are executables: vm is one load from %fs */
#endif
static _Thread_local LnVM*vm VMTLS;
static LnVM*vmnew(void){LnVM*m=calloc(1,sizeof*m);if(!m)return 0;m->hynext=2;m->hostnames=m->cur_env=m->cmd_args=m->err_val=m->err_last=NIL;m->ldir[0]='.';m->op_question=m->prt=m->ipg=m->disflag=-1;m->aalt[0]=-2;m->qlow=UINT32_MAX;m->nl=&m->nl0;return m;}
static void*vkeep(void*p){if(vm->nkmem==vm->ckmem){vm->ckmem=vm->ckmem?vm->ckmem*2:64;vm->kmem=realloc(vm->kmem,vm->ckmem*sizeof*vm->kmem);}return vm->kmem[vm->nkmem++]=p;} /* p is the VM's for good */

#define NOFLOOR INT64_MAX
static void trace_take(void);static void trace_again(void);static void trc_keep(V v);NI static void throwx(V v,i64 floor,bool abort_){vm->eloc_set=false;if(v==vm->trc_of&&ISPTR(v))trace_again();else trace_take();trc_keep(v); /* the same error raised again (a run passing it on) keeps where it began */vm->err_val=v;vm->err_floor=floor;vm->err_abort=abort_;if(vm->err_jb)longjmp(*vm->err_jb,1);fprintf(stderr,"fatal: %s\n",vm->err_msg);exit(1);}
static V errmap(const char*f,const char*msg);
NI static void err(const char*f,...){vm->nlbl=vm->lbl_moved=0;vm->fncmp=false;char t[512];va_list a;va_start(a,f);vsnprintf(t,sizeof t,f,a);va_end(a);memcpy(vm->err_msg,t,sizeof t);vm->erring=1;V e=errmap(f,t);vm->erring=0;throwx(e,NOFLOOR,false);}

#ifndef LN_DEEP
#define LN_DEEP 6000000
#endif
#define DEEP() do{if(UN(vm->cstack-(char*)__builtin_frame_address(0)>LN_DEEP)&&!vm->erring)err("value or form nested too deeply");}while(0)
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

// ───── Interning
typedef struct Nm{char*s;u32 n;u64 h;}Nm; /* h: hbytes of the name, which the hash of a keyword or symbol starts from */
static u64 hbytes(const char*s,size_t n){u64 h=0xcbf29ce484222325ull;for(size_t i=0;i<n;i++)h=(h^(u8)s[i])*0x100000001b3ull;return h;}
static u64 mix(u64 x){x^=x>>33;x*=0xff51afd7ed558ccdull;x^=x>>33;x*=0xc4ceb9fe1a85ec53ull;return x^x>>33;}
static u32 intern(const char*s,size_t n){
 if(vm->nnames*2>=vm->ntabcap){vm->ntabcap=vm->ntabcap?vm->ntabcap*2:1024;free(vm->ntab);vm->ntab=calloc(vm->ntabcap,4);for(u32 i=0;i<vm->nnames;i++){u32 p=mix(vm->names[i].h)&(vm->ntabcap-1);while(vm->ntab[p])p=(p+1)&(vm->ntabcap-1);vm->ntab[p]=i+1;}}
 u64 hb=hbytes(s,n);u32 p=mix(hb)&(vm->ntabcap-1);for(;vm->ntab[p];p=(p+1)&(vm->ntabcap-1)){Nm*m=&vm->names[vm->ntab[p]-1];if(m->n==n&&!memcmp(m->s,s,n))return vm->ntab[p]-1;}
 if(vm->nnames==vm->cnames){vm->cnames=vm->cnames?vm->cnames*2:512;vm->names=realloc(vm->names,vm->cnames*sizeof*vm->names);}
 char*c=malloc(n+1);memcpy(c,s,n);c[n]=0;vm->names[vm->nnames]=(Nm){c,(u32)n,hb};vm->ntab[p]=vm->nnames+1;return vm->nnames++;}
#define SYM(s) ((V)((u64)intern(s,strlen(s))<<3|7))
/* Hygiene (spec/hygiene.md): a symbol's word holds, above its number, the mark of the macro expansion that wrote it (0: the
   program's text), and bit 63 while it is an argument of a macro that is running. = and hash do not see marks; only
   the lookup of a local does. */
#define HSH 35
#define HB(v) ((v)&((1ull<<HSH)-1))
#define HCOL(v) ((v)>>HSH<<HSH)
#define HM (1ull<<63)
#define HGLOB (1ull<<HSH)           /* written by C for a global: no local has this mark */
#define HCALL (0x7ffffffull<<HSH)   /* (caller 'x): becomes the mark of the macro call */
static const char*nm(V v){return vm->names[(u32)(v>>3)].s;}

// ───── Equality, order, hash. Nothing here depends on addresses, so map order is reproducible.
static int veq(V a,V b);static V flat(V v);static bool isseq(V v);static V seqall(V v);
// Functions are equal when they are the same code holding equal values, and paused programs when every frame is:
// the live variables decide. Labels of places inside a paused program stand for their position in it.
static bool ISLBL(V v){return TAG(v)==6&&v>127;}
static bool isrun(const Frame*t);static bool wither(const Frame*x);static bool isunm(const Frame*x);static u64 frpos(const Frame*x);static bool samepos(const Frame*x,const Frame*y);static bool spent(const Frame*x);
// Slot i holds the closure of a frame that will not read it again.
#define SPENT(c,g,fi,i) ({while(fi<(c)->o.cap&&(MARKED(g+fi)||(u32)((uintptr_t)g[fi].r>>3)<i))fi++;fi<(c)->o.cap&&(u32)((uintptr_t)g[fi].r>>3)==i&&spent(g+fi);})
static u64 mix(u64 x);
static u64 vhash_(V v);
// ints first: they are most keys
static inline u64 vhash(V v){if(ISINT(v)){u64 h=mix(v^0x9e3779b97f4a7c15ull);return h?h:1;}return vhash_(v);}
NI static u64 vhash_(V v){u64 h;DEEP();if(ISKW(v)){h=mix(vm->names[v>>3].h^0x1234567);return h?h:1;}
 if(IS(v,T_VEC)&&OBJ(v)->n<64){h=0x1357;for(u32 i=0;i<OBJ(v)->n;i++)h=mix(h*31+vhash(VEC(v)->d[i]));return h?h:1;} /* a small vector, most often a key of a few ints: the same value as below */
 v=flat(v);if(UN(IS(v,T_TAGD))&&isseq(v)){V x=seqall(v);h=vhash_(x);dec(x);return h;} /* a sequence hashes as its items, as it compares */
 if(ISLBL(v)){for(int i=vm->nlbl;i--;)if(vm->lbl_a[i]==(u32)(v>>3))return mix((u64)i+0x1ab1e);return mix(v);}
 if(ISINT(v))h=mix(v^0x9e3779b97f4a7c15ull);
 else if(ISFLO(v)){double d=fval(v);if(d==0)d=0;if(d!=d)h=mix(77);else{u64 u;memcpy(&u,&d,8);h=mix(u^0xf10a7);}}
 else if(ISKW(v))h=mix(vm->names[v>>3].h^0x1234567);else if(ISSYM(v))h=mix(vm->names[(u32)(v>>3)].h^0x7654321);
 else if(!ISPTR(v))h=mix(v+991);
 else{
 /* a big collection's hash is kept weakly (Obj.pad bit 0x8000, cleared on free or in-place write): memoize and maps keyed
    by a big value hash it once, without adding a reference count or breaking (owned v) */
 u32 hs=0;bool big=OBJ(v)->n>=64&&!vm->nlbl&&(OBJ(v)->type==T_VEC||OBJ(v)->type==T_MAP||OBJ(v)->type==T_STR);
 if(big){hs=(u32)(mix((u64)v)&255);if(vm->hcache[hs].v==v)return vm->hcache[hs].h;}
 switch(OBJ(v)->type){case T_STR:h=mix(hbytes(STR(v)->s,OBJ(v)->n)^0x57);break;case T_BIG:h=bhash(v);break;
  case T_VEC:h=0x1357;for(u32 i=0;i<OBJ(v)->n;i++)h=mix(h*31+vhash(VEC(v)->d[i]));break;
  case T_MAP:{Map*m=MAP(v);u64 S=mslots(m->lg,m->o.n);h=m->o.flag?0x5e7:0xabc;for(u64 i=0;i<S;i++)if(m->e[i].h)h+=mix(m->e[i].h*3+vhash(m->e[i].v));h=mix(h);break;}
  case T_FN:memcpy(&h,digest(FN(v)->p),8);for(u32 i=0;i<OBJ(v)->n;i++)h=mix(h*31+vhash(FN(v)->cap[i]));break;
  case T_OP:h=mix(hbytes(nm(((Ques*)OBJ(v))->sym),vm->names[((Ques*)OBJ(v))->sym>>3].n)^0x0b);break;
  case T_NATIVE:h=mix(hbytes(((Native*)OBJ(v))->name,strlen(((Native*)OBJ(v))->name))^0xa);break;
  case T_CACHE:h=mix(vhash(CACHE(v)->f)+9);break;case T_TAGD:h=mix(vhash(CACHE(v)->f)*31+vhash(CACHE(v)->v)+3);break;case T_EXPR:h=mix(vhash(((Expr*)OBJ(v))->form)+5);break;
  case T_CONT:{Cont*c=(Cont*)OBJ(v);Frame*g=CFR(c);int sv=vm->nlbl;h=mix(c->o.n*977+c->o.cap);for(u32 i=0;i<c->o.cap;i++){h=mix(h*31+frpos(g+i));if((wither(g+i)||isrun(g+i))&&vm->nlbl<256)vm->lbl_a[vm->nlbl++]=g[i].aux;}
   for(u32 i=0,fi=0;i<c->o.n;i++)if(!SPENT(c,g,fi,i))h=mix(h*31+vhash(c->d[i]));vm->nlbl=sv;break;}
  default:h=1;}
 if(big){h=h?h:1;V o=vm->hcache[hs].v;if(o)OBJ(o)->pad&=~0x8000u;OBJ(v)->pad|=0x8000u;vm->hcache[hs].v=v;vm->hcache[hs].h=h;vm->hcache[hs].in=0;return h;}}
 return h?h:1;}
NI static void hdrop_(Obj*o){o->pad&=~0x8000u;u32 hs=(u32)(mix((u64)PTR(o))&255);if(vm->hcache[hs].v==PTR(o))vm->hcache[hs].v=0;}
static Ent*mfind(Map*m,u64 h,V k);
static int vcmp(V a,V b);
static int seqeq(V a,V b);
static int veq_(V a,V b);
#define IDEQ(v) (TAG(v)==0||TAG(v)==3||(TAG(v)==6&&(v)<HOLE)) /* int, keyword, nil, false, true: equal only to itself */
static inline int veq(V a,V b){if(a==b){if(!vm->lbl_moved&&!vm->nlbl)return 1;}else if(IDEQ(a)||IDEQ(b))return 0;return veq_(a,b);}
NI static int veq_(V a,V b){if(ISLBL(a)||ISLBL(b)){for(int i=vm->nlbl;i--;)if(vm->lbl_a[i]==(u32)(a>>3)||vm->lbl_b[i]==(u32)(b>>3))return vm->lbl_a[i]==(u32)(a>>3)&&vm->lbl_b[i]==(u32)(b>>3)&&ISLBL(a)&&ISLBL(b);return a==b;}
 if(ISSYM(a)&&ISSYM(b))return HB(a)==HB(b);
 if(a==b&&!(vm->lbl_moved&&ISPTR(a)))return 1;DEEP();
 if(ISPTR(a)&&ISPTR(b)&&OBJ(a)->type==OBJ(b)->type&&OBJ(a)->type<=T_VEC&&OBJ(a)->type){u32 n=OBJ(a)->n;if(n!=OBJ(b)->n)return 0; /* two strings or two flat vectors, most often keys */
  if(OBJ(a)->type==T_STR)return !memcmp(STR(a)->s,STR(b)->s,n);for(u32 i=0;i<n;i++)if(!veq(VEC(a)->d[i],VEC(b)->d[i]))return 0;return 1;}
 a=flat(a);b=flat(b);
 if(ISFLO(a)&&ISFLO(b)){double x=fval(a),y=fval(b);return x==y||(x!=x&&y!=y);}
 if(UN((ISPTR(a)&&OBJ(a)->type==T_TAGD)||(ISPTR(b)&&OBJ(b)->type==T_TAGD))&&(isseq(a)||isseq(b)))return seqeq(a,b);
 if(!ISPTR(a)||!ISPTR(b)||OBJ(a)->type!=OBJ(b)->type||OBJ(a)->n!=OBJ(b)->n)return 0;
 switch(OBJ(a)->type){case T_STR:return !memcmp(STR(a)->s,STR(b)->s,OBJ(a)->n);
  case T_VEC:for(u32 i=0;i<OBJ(a)->n;i++)if(!veq(VEC(a)->d[i],VEC(b)->d[i]))return 0;return 1;
  case T_MAP:{if(OBJ(a)->flag!=OBJ(b)->flag)return 0;Map*m=MAP(a);u64 S=mslots(m->lg,m->o.n);for(u64 i=0;i<S;i++)if(m->e[i].h){Ent*e=mfind(MAP(b),m->e[i].h,m->e[i].k);if(!e||!veq(e->v,m->e[i].v))return 0;}return 1;}
  case T_FN:if(!SAME(FN(a)->p,FN(b)->p))return 0;for(u32 i=0;i<OBJ(a)->n;i++)if(!veq(FN(a)->cap[i],FN(b)->cap[i]))return 0;return 1;
  case T_TAGD:return CACHE(a)->f==CACHE(b)->f&&veq(CACHE(a)->v,CACHE(b)->v);case T_BIG:return OBJ(a)->flag==OBJ(b)->flag&&!memcmp(BG(a)->d,BG(b)->d,4ull*OBJ(a)->n);
  case T_CACHE:return veq(CACHE(a)->f,CACHE(b)->f);case T_EXPR:return veq(((Expr*)OBJ(a))->form,((Expr*)OBJ(b))->form);case T_NATIVE:case T_OP:return a==b;
  case T_CONT:{Cont*c=(Cont*)OBJ(a),*d=(Cont*)OBJ(b);if(c->o.cap!=d->o.cap||c->mt!=d->mt)return 0;Frame*g=CFR(c),*h=CFR(d);int sv=vm->nlbl,sm=vm->lbl_moved;
   for(u32 i=0;i<c->o.cap;i++){if(g[i].r!=h[i].r||!samepos(g+i,h+i)||(MARKED(g+i)&&g[i].prev!=h[i].prev)||(isunm(g+i)&&g[i].aux!=h[i].aux))return 0;}
   for(u32 i=0;i<c->o.cap;i++)if((wither(g+i)||isrun(g+i))&&vm->nlbl<256){vm->lbl_a[vm->nlbl]=g[i].aux;vm->lbl_b[vm->nlbl++]=h[i].aux;vm->lbl_moved+=g[i].aux!=h[i].aux;}
   int r=1;for(u32 i=0,fi=0;i<c->o.n&&r;i++)if(!SPENT(c,g,fi,i))r=veq(c->d[i],d->d[i]);vm->nlbl=sv;vm->lbl_moved=sm;return r;}}
 return 0;}
static int rank(V v){return v==NIL?0:(v==TRUE||v==FALSE)?1:ISNUM(v)?2:ISKW(v)?3:ISSYM(v)?4:!ISPTR(v)?9:OBJ(v)->type==T_STR?5:OBJ(v)->type==T_VEC?6:OBJ(v)->type==T_MAP?7:8;}
static u64 vnth(V m,u64*i){Map*p=MAP(m);while(!p->e[*i].h)(*i)++;return (*i)++;}
static int vcmp(V a,V b){DEEP();a=flat(a);b=flat(b);if(UN((IS(a,T_TAGD)&&isseq(a))||(IS(b,T_TAGD)&&isseq(b)))){V x=seqall(a),y=seqall(b);int c=vcmp(x,y);dec(x);dec(y);return c;}int r=rank(a),s=rank(b);if(r!=s)return r<s?-1:1;if(IS(a,T_TAGD)&&IS(b,T_TAGD)){int c=strcmp(nm(CACHE(a)->f),nm(CACHE(b)->f));return c?c:vcmp(CACHE(a)->v,CACHE(b)->v);}
 switch(r){case 2:if(ISINT(a)&&ISINT(b))return (i64)a<(i64)b?-1:a!=b;if(ISINTY(a)&&ISINTY(b))return bcmp_(a,b);{double x=num(a),y=num(b);if(x<y)return -1;if(x>y)return 1;return ISINTY(a)-ISINTY(b);}
  case 3:case 4:return strcmp(nm(a),nm(b));case 0:case 1:return a<b?-1:a>b;
  case 5:{u32 x=OBJ(a)->n,y=OBJ(b)->n;int c=memcmp(STR(a)->s,STR(b)->s,x<y?x:y);return c?c:x<y?-1:x>y;}
  case 6:{u32 x=OBJ(a)->n,y=OBJ(b)->n;for(u32 i=0;i<x&&i<y;i++){int c=vcmp(VEC(a)->d[i],VEC(b)->d[i]);if(c)return c;}return x<y?-1:x>y;}
  case 7:{u32 x=OBJ(a)->n,y=OBJ(b)->n;if(x!=y)return x<y?-1:1;u64 i=0,j=0;for(u32 q=0;q<x;q++){Ent*e=&MAP(a)->e[vnth(a,&i)],*f=&MAP(b)->e[vnth(b,&j)];int c=vcmp(e->k,f->k);if(!c)c=vcmp(e->v,f->v);if(c)return c;}return 0;}}
 if(vm->fncmp)return 0;err("cannot compare functions");return 0;}

// ───── Collections. Every writer takes its container owned and returns it owned.
static V mkstr(const char*s,size_t n){Str*x=(Str*)mk(sizeof(Str)+n+1,T_STR,(u32)n,(u32)n+1);memcpy(x->s,s,n);x->s[n]=0;return PTR(x);}

/* Strings count, index and slice by character (UTF-8; a byte that starts no character counts as one, as (vec s) splits).
   A string's flag caches whether it is all ASCII (1: bytes are characters) or not (2). For one that is not, scache keeps
   its character count and the byte where every 64th character starts, dropped when the string is freed. */
static inline u32 clen(const u8*t,u32 i,u32 n){u8 c=t[i];u32 k=c<0x80?1:c>=0xF0?4:c>=0xE0?3:c>=0xC0?2:1;return i+k>n?n-i:k;}
static inline SC*scslot(Obj*o){return &vm->scache[(mix((u64)o)>>7)&63];}
static bool sascii(V v){Obj*o=OBJ(v);if(LIKELY(o->flag==1))return true;if(o->flag==2)return false;const u8*t=(const u8*)STR(v)->s;u32 n=o->n,i=0;
 for(;i+8<=n;i+=8){u64 w;memcpy(&w,t+i,8);if(w&0x8080808080808080ull)break;}for(;i<n;i++)if(t[i]&0x80)break;o->flag=i>=n?1:2;return o->flag==1;}
static SC*sc(V v){Obj*o=OBJ(v);SC*c=scslot(o);if(c->s==o)return c;free(c->ix);c->s=o;const u8*t=(const u8*)STR(v)->s;u32 n=o->n,k=0;
 c->ix=malloc(4ull*(n/64+2));c->ni=0;for(u32 i=0;i<n;i+=clen(t,i,n)){if(!(k&63))c->ix[c->ni++]=i;k++;}c->nch=k;return c;}
static void sdrop(Obj*o){SC*c=scslot(o);if(c->s==o){c->s=0;free(c->ix);c->ix=0;}}
static i64 scount(V v){return sascii(v)?OBJ(v)->n:sc(v)->nch;}
static u32 sbyte(V v,i64 i){ /* the byte where character i starts, for 0 <= i <= the count */
 if(sascii(v))return (u32)i;SC*c=sc(v);if(i>=c->nch)return OBJ(v)->n;u32 b=c->ix[i>>6];const u8*t=(const u8*)STR(v)->s;for(i64 k=i&63;k--;)b+=clen(t,b,OBJ(v)->n);return b;}
static i64 schar(V v,u32 b){ /* the character that byte b is in (or the count, at the end) */
 if(sascii(v))return b;SC*c=sc(v);u32 lo=0,hi=c->ni;while(hi-lo>1){u32 m=(lo+hi)/2;if(c->ix[m]<=b)lo=m;else hi=m;}u32 p=c->ix[lo];i64 k=(i64)lo<<6;
 const u8*t=(const u8*)STR(v)->s;while(p<OBJ(v)->n){u32 q=p+clen(t,p,OBJ(v)->n);if(q>b)break;p=q;k++;}return k;}
static i64 cpat(const u8*u,u32 n){ /* the code point of the character u starts (n bytes left) */ i64 c=u[0];int k=c>=0xf0?3:c>=0xe0?2:c>=0xc0?1:0;if(k&&(u32)k<n){c&=0x3f>>k;for(int i=1;i<=k;i++)c=c<<6|(u[i]&0x3f);}return c;}
/* a character is a one-character string; the ASCII ones are made once and kept (not counted as live: nothing frees them) */
static inline V ch1(u8 c){if(UN(!vm->onech[c])){vm->onech[c]=mkstr((char*)&c,1);vm->n_live--;}OBJ(vm->onech[c])->rc++;return vm->onech[c];} /* an ASCII character as a string: one a VM, made at its first use */
static V schr(V v,i64 i){u32 b=sbyte(v,i);u8 c=(u8)STR(v)->s[b];if(c<128)return ch1(c);return mkstr(STR(v)->s+b,clen((const u8*)STR(v)->s,b,OBJ(v)->n));}
static Vec*mkvec(u32 n){return (Vec*)mk(sizeof(Vec)+8ull*n,T_VEC,n,n);}
static Vec*vown(V v,u32 extra){Vec*a=VEC(v);u32 n=a->o.n;
 if(a->o.rc==1){hdrop(&a->o);if(n+extra>a->o.cap){u32 c=a->o.cap*2<n+extra?n+extra:a->o.cap*2;if(c<4)c=4;a=regrow(a,osize(&a->o),sizeof(Vec)+8ull*c);a->o.cap=c;}return a;}
 vm->n_copies++;Vec*b=(Vec*)mk(sizeof(Vec)+8ull*(n+extra),T_VEC,n,n+extra);b->o.flag=a->o.flag;memcpy(b->d,a->d,8ull*n);incs(b->d,n);dec(v);return b;}
static V vpush(V v,V x){Vec*a=vown(v,1);a->d[a->o.n++]=x;return PTR(a);}
NI static Ent*tie(Ent*e,Ent*end,u64 h,V k){vm->fncmp=true;while(e!=end&&e->h==h&&vcmp(e->k,k)<0)e++;vm->fncmp=false;return e;} // a key that is a function may not be comparable: hash ties keep their order
static Ent*mhome(Map*m,u64 h,V k){Ent*e=m->lg?m->e+(h>>(64-m->lg)):m->e,*end=m->lg?0:m->e+m->o.n;
 while(e!=end&&e->h&&e->h<h)e++;if(UN(e!=end&&e->h==h&&e->k!=k))e=tie(e,end,h,k);return e;}
static Ent*mfind(Map*m,u64 h,V k){Ent*e=m->lg?m->e+(h>>(64-m->lg)):m->e;
 if(!m->lg){for(u32 i=0;i<m->o.n;i++,e++)if(e->h==h&&veq(e->k,k))return e;return 0;}
 for(;e->h&&e->h<=h;e++)if(e->h==h&&veq(e->k,k))return e;return 0;}
static Map*mknew(u64 lg,u32 cap){u64 S=mslots(lg,cap);Map*m=(Map*)mk(sizeof(Map)+S*sizeof(Ent),T_MAP,0,cap);m->lg=lg;if(lg)memset(m->e,0,S*sizeof(Ent));return m;}
static Map*mrehash(Map*m,u64 lg,u32 cap,bool consume){u64 S=mslots(m->lg,m->o.n),last=0;
 for(;lg;lg++){last=0;u64 i=0;for(;i<S;i++)if(m->e[i].h){u64 p=m->e[i].h>>(64-lg);if(p<last)p=last;last=p+1;}if(last<mslots(lg,0)-2)break;} // clustered hashes need a bigger table
 Map*q=mknew(lg,cap);last=0;
 for(u64 i=0;i<S;i++)if(m->e[i].h){u64 p=lg?m->e[i].h>>(64-lg):last;if(p<last)p=last;q->e[p]=m->e[i];last=p+1;if(!consume){inc(m->e[i].k);inc(m->e[i].v);}}
 q->o.n=m->o.n;q->o.flag=m->o.flag;if(consume){hdrop(&m->o);dealloc(m,osize(&m->o));}return q;}
static Map*mown(V v){Map*m=MAP(v);if(m->o.rc==1){hdrop(&m->o);return m;}vm->n_copies++;Map*q=mrehash(m,m->lg,m->o.cap,false);dec(v);return q;}
static Map*mdel(Map*m,V k);
/* The entry the last get found in a hashed or packed map, kept by address only: a put into the map at that address next
   looks there first, and when the entry is one of the map's and holds the key, no hash and no search are needed. */
static Map*mput(Map*m,V k,V v){hdrop(&m->o);Ent*e=vm->laste;      // m unique; k, v owned
 if(vm->lastm==m&&e<m->e+mslots(m->lg,m->o.n)&&e->h&&!vm->nlbl&&!vm->lbl_moved&&veq(e->k,k)){dec(k);V o=e->v;e->v=v;dec(o);return m;}
 u64 h=vhash(k);e=mfind(m,h,k);
 if(e){dec(k);V o=e->v;e->v=v;dec(o);return m;}
 if(!m->lg){if(m->o.n==m->o.cap){if(m->o.n<16)m=mrehash(m,0,m->o.cap?m->o.cap*2:4,true);else m=mrehash(m,5,0,true);}}
 else if((u64)(m->o.n+1)*3>(2ull<<m->lg))m=mrehash(m,m->lg+1,0,true);
 for(;;){e=mhome(m,h,k);if(!m->lg){Ent*end=m->e+m->o.n;memmove(e+1,e,(char*)end-(char*)e);break;}
  Ent*q=e;while(q->h)q++;if(q>=m->e+mslots(m->lg,0)-2){m=mrehash(m,m->lg+1,0,true);continue;}memmove(e+1,e,(char*)q-(char*)e);break;}
 *e=(Ent){h,k,v};m->o.n++;return m;}
static Map*mdel(Map*m,V k){u64 h=vhash(k);Ent*e=mfind(m,h,k);if(!e)return m;hdrop(&m->o);V a=e->k,b=e->v;
 if(!m->lg)memmove(e,e+1,(char*)(m->e+m->o.n)-(char*)(e+1));
 else{Ent*q=e+1;while(q->h&&(u64)(q-m->e)!=q->h>>(64-m->lg))q++;memmove(e,e+1,(char*)q-(char*)(e+1));q[-1]=(Ent){0,0,0};}
 m->o.n--;dec(a);dec(b);
 if(m->lg>5&&(u64)m->o.n*8<(1ull<<m->lg))m=mrehash(m,m->lg-1,0,true);return m;}

// ───── Overlays. A big flat value written while shared becomes a flat base plus a persistent tree of
// changes, so no write to a shared value costs O(n). Sole ownership of the base folds the changes
// back in; n writes to one overlay (n/16 to a vector) also pay for a fresh flat copy.
#define IX(h,sh) ((u32)(((h)<<(sh))>>59))
static V ndnew(u32 dm,u32 nm){return PTR(mk(sizeof(Nd)+8ull*(3*PC(dm)+PC(nm)),T_NODE,dm,nm));}
#define ND_(v) ((Nd*)OBJ(v))
static V ndown(V v){Nd*n=ND_(v);if(n->o.rc==1)return v;V w=ndnew(n->o.n,n->o.cap);u32 D=3*PC(n->o.n),C=PC(n->o.cap);memcpy(ND_(w)->s,n->s,8ull*(D+C));for(u32 i=0;i<D;i+=3){inc(n->s[i+1]);inc(n->s[i+2]);}for(u32 i=0;i<C;i++)inc(n->s[D+i]);dec(v);return w;}
static V*ndfind(V v,u64 h){if(v==NIL)return 0;for(int sh=0;;sh+=5){Nd*n=ND_(v);u32 b=1u<<IX(h,sh);if(n->o.n&b){V*e=n->s+3*PC(n->o.n&(b-1));return e[0]==h?e:0;}if(!(n->o.cap&b))return 0;v=n->s[3*PC(n->o.n)+PC(n->o.cap&(b-1))];}}
static V ndpair(const V*a,u64 h,V k,int sh,V**out){u32 x=IX(a[0],sh),y=IX(h,sh);if(x==y){V w=ndnew(0,1u<<x);ND_(w)->s[0]=ndpair(a,h,k,sh+5,out);return w;}
 V w=ndnew(1u<<x|1u<<y,0);V*s=ND_(w)->s;int i=x<y?0:3;s[i]=a[0];s[i+1]=a[1];s[i+2]=a[2];s[3-i]=h;s[4-i]=k;s[5-i]=HOLE;*out=s+3-i;return w;}
// Find or add the entry for h; the caller has already excluded a different key with the same hash. Takes k only when adding.
static V ndput(V v,u64 h,V k,int sh,V**out,bool*added){if(v==NIL)v=ndnew(0,0);v=ndown(v);Nd*n=ND_(v);u32 dm=n->o.n,nm=n->o.cap,b=1u<<IX(h,sh),D=3*PC(dm),C=PC(nm);
 if(dm&b){u32 i=3*PC(dm&(b-1));V*e=n->s+i;if(e[0]==h){*out=e;return v;}
  *added=true;V c=ndpair(e,h,k,sh+5,out);V w=ndnew(dm&~b,nm|b);V*t=ND_(w)->s;u32 ci=PC(nm&(b-1));memcpy(t,n->s,8ull*i);memcpy(t+i,n->s+i+3,8ull*(D-i-3+ci));t[D-3+ci]=c;memcpy(t+D-2+ci,n->s+D+ci,8ull*(C-ci));dealloc(n,osize(&n->o));return w;}
 if(nm&b){u32 i=D+PC(nm&(b-1));n->s[i]=ndput(n->s[i],h,k,sh+5,out,added);return v;}
 *added=true;u32 i=3*PC(dm&(b-1));V w=ndnew(dm|b,nm);V*t=ND_(w)->s;memcpy(t,n->s,8ull*i);t[i]=h;t[i+1]=k;t[i+2]=HOLE;memcpy(t+i+3,n->s+i,8ull*(D+C-i));*out=t+i;dealloc(n,osize(&n->o));return w;}
typedef void(*Walk)(V*e,void*c);
static void ndwalk(V v,Walk f,void*c){if(v==NIL)return;Nd*n=ND_(v);u32 D=3*PC(n->o.n),C=PC(n->o.cap);for(u32 i=0;i<D;i+=3)f(n->s+i,c);for(u32 i=0;i<C;i++)ndwalk(n->s[D+i],f,c);}
static V ovnew(V v){vm->n_shares++;Ov*o=(Ov*)mk(sizeof(Ov),IS(v,T_VEC)?T_OVEC:T_OMAP,OBJ(v)->n,OBJ(v)->flag);o->base=v;o->root=NIL;o->credit=0;o->off=0;o->t0=o->pmax=0;o->tail=NIL;return PTR(o);}
static void pgput(V*e,void*c){Vec*v=c;Vec*pg=VEC(e[2]);u64 b=(u64)IVAL(e[1])*32;for(u32 j=0;j<32&&b+j<v->o.n;j++){V x=pg->d[j];inc(x);dec(v->d[b+j]);v->d[b+j]=x;}}
static void mpput(V*e,void*c){Map**m=c;if(e[2]==TOMB)*m=mdel(*m,e[1]);else{inc(e[1]);inc(e[2]);*m=mput(*m,e[1],e[2]);}}
static V ovapply(Ov*o,bool consume){ // the overlay's contents as a unique flat value; consume reuses a base nobody else holds
 if(o->o.type==T_OMAP){Map*m,*b=MAP(o->base);u64 lg=5;while((u64)(o->o.n+1)*3>(2ull<<lg))lg++; /* sized for all of it at once: put in hash order, a growing table clusters */
  if(o->o.n<16)lg=b->lg;if(consume){hdrop(&b->o);m=lg>b->lg?mrehash(b,lg,0,true):b;}else{vm->n_copies++;m=mrehash(b,lg>b->lg?lg:b->lg,lg>b->lg?0:b->o.cap,false);}ndwalk(o->root,mpput,&m);return PTR(m);}
 u32 n=o->o.n;Vec*v;
 u32 off=o->off;if(consume)hdrop(OBJ(o->base));if(consume&&off){v=VEC(o->base);for(u32 i=0;i<off;i++)dec(v->d[i]);memmove(v->d,v->d+off,8ull*(v->o.n-off));v->o.n-=off;o->off=0;off=0;}
 if(consume){v=VEC(o->base);if(v->o.n<n){v=regrow(v,osize(&v->o),sizeof(Vec)+8ull*n);v->o.cap=n;}else for(u32 i=n;i<v->o.n;i++)dec(v->d[i]);for(u32 i=v->o.n;i<n;i++)v->d[i]=NIL;v->o.n=n;}
 else{vm->n_copies++;Vec*b=VEC(o->base);v=mkvec(n);v->o.flag=(u8)o->o.cap;u32 h=off<b->o.n?b->o.n-off:0;if(h>n)h=n;memcpy(v->d,b->d+off,8ull*h);incs(v->d,h);for(u32 i=h;i<n;i++)v->d[i]=NIL;}
 if(o->tail!=NIL){Vec*t=VEC(o->tail);u32 m=n>o->t0?n-o->t0:0;if(m>t->o.n)m=t->o.n;bool mine=t->o.rc==1; /* ours alone: its items move */
  for(u32 i=0;i<m;i++){V x=t->d[i];if(!mine)inc(x);dec(v->d[o->t0+i]);v->d[o->t0+i]=x;}if(mine){for(u32 i=m;i<t->o.n;i++)dec(t->d[i]);t->o.n=0;}}
 ndwalk(o->root,pgput,v);return PTR(v);}
static V flat(V v){ // borrowed view with flat storage; changes only the representation
 if(!ISPTR(v)||OBJ(v)->type<T_OVEC||OBJ(v)->type>T_OMAP)return v;Ov*o=OV(v);
 if(o->root!=NIL||OBJ(o->base)->n!=o->o.n||o->off||o->tail!=NIL){V x=ovapply(o,false);dec(o->base);dec(o->root);dec(o->tail);o->base=x;o->root=NIL;o->credit=0;o->off=0;o->t0=o->pmax=0;o->tail=NIL;}return o->base;}
static V flatown(V v){V x=flat(v);if(x!=v){inc(x);dec(v);}return x;}
// Make *pv safe to write: a unique flat value, or a uniquely held overlay over a shared base.
static bool writable(V*pv){V v=*pv;Obj*x=OBJ(v); // true when flat
 if(x->type==T_VEC||x->type==T_MAP){if(x->rc==1){hdrop(x);return true;}if(x->n<=SHARE_AT){*pv=x->type==T_VEC?PTR(vown(v,0)):PTR(mown(v));return true;}*pv=v=ovnew(v);}
 Ov*o=OV(v);if(o->o.rc>1){Ov*q=(Ov*)mk(sizeof(Ov),o->o.type,o->o.n,o->o.cap);q->base=o->base;q->root=o->root;q->credit=0;q->off=o->off;q->t0=o->t0;q->pmax=o->pmax;q->tail=o->tail;inc(o->base);inc(o->root);inc(o->tail);dec(v);o=q;*pv=v=PTR(q);}
 bool sole=OBJ(o->base)->rc==1;if(!sole&&!o->off&&++o->credit<=(i64)(o->o.type==T_OVEC?o->o.n>>4:o->o.n))return false; /* a vector's pages hold a copy's worth after n/32 scattered writes, and a write here costs some 60 times a copied item */ /* a view is made flat at its first change */
 V f=ovapply(o,sole);if(sole)o->base=NIL;dec(v);*pv=f;return true;}
static u64 pgh(u64 p){return mix(p+1);}
#define OVOPEN(o) ((o)->pmax<=(o)->t0>>5) /* the tree has no page at or past the tail's start: the tail alone holds those items */
static V*vslot(V*pv,u32 i){ // writable slot for index i < capacity of the value; overlay slots past the end may hold stale values
 if(writable(pv))return &VEC(*pv)->d[i];Ov*o=OV(*pv);V*e;bool add=false;u64 p=i>>5;Vec*t=o->tail!=NIL?VEC(o->tail):0;
 if(t&&i>=o->t0&&OVOPEN(o)&&t->o.rc==1&&i-o->t0<t->o.n)return &t->d[i-o->t0];
 o->root=ndput(o->root,pgh(p),INT(p),0,&e,&add);if(p>=o->pmax)o->pmax=(u32)p+1;
 if(add){Vec*b=VEC(o->base),*pg=mkvec(32);for(u32 j=0;j<32;j++){u64 k=p*32+j;V x=t&&k>=o->t0&&k-o->t0<t->o.n?t->d[k-o->t0]:k<b->o.n?b->d[k]:NIL;inc(x);pg->d[j]=x;}e[2]=PTR(pg);}
 else if(OBJ(e[2])->rc>1){Vec*a=VEC(e[2]),*pg=mkvec(32);for(u32 j=0;j<32;j++){inc(a->d[j]);pg->d[j]=a->d[j];}dec(e[2]);e[2]=PTR(pg);}
 return &VEC(e[2])->d[i&31];}
static V vat(V v,u32 i){if(IS(v,T_VEC))return VEC(v)->d[i];Ov*o=OV(v);if(o->tail!=NIL&&i>=o->t0&&OVOPEN(o))return VEC(o->tail)->d[i-o->t0];V*e=ndfind(o->root,pgh(i>>5));return e?VEC(e[2])->d[i&31]:o->tail!=NIL&&i>=o->t0&&i-o->t0<OBJ(o->tail)->n?VEC(o->tail)->d[i-o->t0]:VEC(o->base)->d[i+o->off];} // borrowed
static V vset(V v,u32 i,V x){V*s=vslot(&v,i);V o=*s;*s=x;dec(o);return v;}
/* Adding at the end of an overlay goes to its tail, a flat vector, once the count is a multiple of 32 and the tree has
   no page there. The credit is counted as for a write through the tree (writable twice), so the flat copy comes when it did. */
#define OVTAIL(o,n) ((o)->tail!=NIL&&OBJ((o)->tail)->rc==1&&OVOPEN(o)&&(n)==(o)->t0+OBJ((o)->tail)->n)
static V vadd(V v,V x){if(IS(v,T_VEC)&&(OBJ(v)->rc==1||OBJ(v)->n<=SHARE_AT))return vpush(v,x);
 if(IS(v,T_OVEC)&&OBJ(v)->rc==1){Ov*o=OV(v);u32 n=o->o.n;if(OVTAIL(o,n)&&OBJ(o->base)->rc>1&&o->credit+2<=(i64)(n>>4)){o->credit+=2;o->tail=vpush(o->tail,x);o->o.n=n+1;return v;}}
 if(writable(&v))return vpush(v,x);u32 n=OBJ(v)->n;
 {Ov*o=OV(v);if(o->tail==NIL&&!(n&31)&&o->pmax<=n>>5){o->tail=PTR(mk(sizeof(Vec)+8ull*32,T_VEC,0,32));o->t0=n;}
  if(OVTAIL(o,n)){if(writable(&v))return vpush(v,x);o->tail=vpush(o->tail,x);o->o.n=n+1;return v;}}
 V*s=vslot(&v,n); // credit can flatten here
 if(IS(v,T_VEC))return vpush(v,x);V o=*s;*s=x;dec(o);OBJ(v)->n=n+1;return v;}
static V mget(V m,u64 h,V k){ // borrowed; TOMB when absent
 if(IS(m,T_MAP)){Ent*e=mfind(MAP(m),h,k);return e?e->v:TOMB;}Ov*o=OV(m);V*e=ndfind(o->root,h);if(e&&veq(e[1],k))return e[2];Ent*b=mfind(MAP(o->base),h,k);return b?b->v:TOMB;}
// Slot for key k (owned) in a writable map; *had tells whether it was present. A fresh slot holds NIL or the base's value.
static V*mslot(V*pm,u64 h,V k,bool*had){bool f=writable(pm);
 if(!f){Ov*o=OV(*pm);V*e=ndfind(o->root,h);if(e&&!veq(e[1],k)){V x=ovapply(o,false);dec(*pm);*pm=x;f=true;}}        // two keys, one hash: rare, go flat
 if(f){Ent*e=mfind(MAP(*pm),h,k);*had=e!=0;if(e){dec(k);return &e->v;}inc(k);*pm=PTR(mput(MAP(*pm),k,NIL));e=mfind(MAP(*pm),h,k);dec(k);return &e->v;}
 V cu=mget(*pm,h,k);*had=cu!=TOMB;inc(cu);Ov*o=OV(*pm);V*e;bool add=false;o->root=ndput(o->root,h,k,0,&e,&add);if(!add){dec(k);dec(e[2]);}e[2]=*had?cu:NIL;if(!*had)o->o.n++;return e+2;}
static V mset(V m,V k,V v){if(IS(m,T_MAP)&&OBJ(m)->rc==1)return PTR(mput(MAP(m),k,v));bool had;V*s=mslot(&m,vhash(k),k,&had);V o=*s;*s=v;dec(o);return m;}
static V mrem(V m,V k){u64 h=vhash(k);if(mget(m,h,k)==TOMB)return m;if(IS(m,T_MAP)&&OBJ(m)->rc==1)return PTR(mdel(MAP(m),k));
 bool had;inc(k);V*s=mslot(&m,h,k,&had);if(IS(m,T_MAP))return PTR(mdel(MAP(m),k));V o=*s;*s=TOMB;dec(o);OBJ(m)->n--;return m;}

// ───── Printer
static void bigstr(Buf*b,V v);
static void bput(Buf*b,const char*s,size_t n){if(b->n+n+1>b->c){b->c=(b->n+n+1)*2;b->s=realloc(b->s,b->c);}memcpy(b->s+b->n,s,n);b->n+=n;b->s[b->n]=0;}
static void bs(Buf*b,const char*s){bput(b,s,strlen(s));}
static int itoa_(i64 x,char*t){char u[24];int n=0;u64 y=x<0?-(u64)x:(u64)x;do{u[n++]=(char)('0'+y%10);y/=10;}while(y);int k=0;if(x<0)t[k++]='-';while(n)t[k++]=u[--n];t[k]=0;return k;}
static bool isseq(V v);static V seqp(V s);static V seqpeek(V s);static V seqnext(V s);static V seqvec(V s,i64 n,const char*who);
static void pr(Buf*b,V v,bool q){char t[64];DEEP();v=flat(v);
 if(ISINT(v)){bput(b,t,(size_t)itoa_(IVAL(v),t));}
 else if(ISBIG(v))bigstr(b,v);
 else if(ISFLO(v)){double d=fval(v);if(isnan(d))bs(b,"##NaN");else if(isinf(d))bs(b,d>0?"##Inf":"##-Inf");else{int p=1;for(;p<18;p++){snprintf(t,64,"%.*g",p,d);if(strtod(t,0)==d)break;}if(fabs(d)<1e16&&fabs(d)>=1e-4&&strchr(t,'e'))snprintf(t,64,"%.1f",d);if(!strpbrk(t,".e"))strcat(t,".0");bs(b,t);}}
 else if(ISKW(v)){bs(b,":");bs(b,nm(v));}else if(ISSYM(v))bs(b,nm(v));
 else if(v==NIL)bs(b,"nil");else if(v==TRUE)bs(b,"true");else if(v==FALSE)bs(b,"false");else if(v==HOLE)bs(b,"#hole");
 else switch(OBJ(v)->type){
  case T_STR:if(!q){bput(b,STR(v)->s,OBJ(v)->n);break;}bs(b,"\"");for(u32 i=0;i<OBJ(v)->n;i++){char c=STR(v)->s[i];if(c=='"')bs(b,"\\\"");else if(c=='\\')bs(b,"\\\\");else if(c=='\n')bs(b,"\\n");else if(c=='\t')bs(b,"\\t");else if(c=='\r')bs(b,"\\r");else if((unsigned char)c<32||c==127){char t[8];snprintf(t,8,"\\x%02x",(unsigned char)c);bs(b,t);}else bput(b,&c,1);}bs(b,"\"");break;
  case T_VEC:{bool l=OBJ(v)->flag;bs(b,l?"(":"[");for(u32 i=0;i<OBJ(v)->n;i++){if(i)bs(b," ");pr(b,VEC(v)->d[i],true);}bs(b,l?")":"]");break;}
  case T_MAP:{Map*m=MAP(v);u64 S=mslots(m->lg,m->o.n);bool f=true;if(m->o.flag==1){bs(b,"#{");for(u64 i=0;i<S;i++)if(m->e[i].h){if(!f)bs(b," ");f=false;pr(b,m->e[i].k,true);}bs(b,"}");break;}bs(b,"{");for(u64 i=0;i<S;i++)if(m->e[i].h){if(!f)bs(b,", ");f=false;pr(b,m->e[i].k,true);bs(b," ");pr(b,m->e[i].v,true);}bs(b,"}");break;}
  case T_FN:bs(b,"#fn");if(FN(v)->p->name!=NIL){bs(b,"[");bs(b,nm(FN(v)->p->name));bs(b,"]");}break;
  case T_OP:bs(b,"#op[");bs(b,nm(((Ques*)OBJ(v))->sym));bs(b,"]");break;case T_CONT:bs(b,"#rest");break;case T_TAGD:if(isseq(v)){bs(b,"(");inc(v);V c=v;int k=0;for(;;){if(isseq(c)){if(k++)bs(b," ");if(k>100){bs(b,"...");break;}pr(b,vat(seqp(c),0),q);V nx=seqpeek(c);if(nx==HOLE&&k<10)nx=seqnext(c);if(nx==HOLE){bs(b," ...");break;}dec(c);c=nx;}else{if(c!=NIL&&ISV(c))for(u32 i=0;i<OBJ(c)->n;i++){if(k++)bs(b," ");pr(b,vat(c,i),q);}break;}}dec(c);bs(b,")");break;}bs(b,"#");pr(b,CACHE(v)->f,true);bs(b," ");pr(b,CACHE(v)->v,true);break;case T_CACHE:bs(b,"#memo");break;case T_EXPR:bs(b,"#later ");pr(b,((Expr*)OBJ(v))->form,true);break;
  default:bs(b,"#fn[");bs(b,((Native*)OBJ(v))->name);bs(b,"]");}}

// ───── Errors are values: {:error kind :message text}
static V kw(const char*s){return (V)((u64)intern(s,strlen(s))<<3|3);}
static V errmap(const char*f,const char*msg){static const char*t[][2]={{"interrupted","interrupt"},{"no method for","type"},{"defmethod: define","syntax"},{"defmethod: a method of the built-in","type"},{"no arity takes","arity"},{"names do not change","syntax"},{"recur: not","syntax"},{"loop needs","syntax"},{"assign its caller","syntax"},{"cannot start with &","syntax"},{"has no finally","syntax"},{"assign the caller","syntax"},{"prelude's own","syntax"},{"bytes","invalid"},{"cannot resume","invalid"},{"you pinned","invalid"},{"stack overflow","depth"},{"too deeply","depth"},{"undefined","undefined"},{"arguments","arity"},{"out of range","range"},{"out of bounds","range"},{"empty vector","range"},{"division by zero","divide"},{"no handler","unhandled"},{"is shared","shared"},{"is empty","empty"},{"is gone","gone"},{"cannot open","io"},{"cannot read","io"},{"cannot write","io"},{"cannot pause","pause"},{"not a ref","type"},{"line %d","syntax"},{"not ","type"},{"takes a","type"},{"cannot order","type"},{"expected integers","type"}};
 const char*k="invalid";for(u32 i=0;i<sizeof t/sizeof*t;i++)if(strstr(f,t[i][0])){k=t[i][1];break;}
 Map*m=mknew(0,4);m=mput(m,kw("error"),kw(k));m=mput(m,kw("message"),mkstr(msg,strlen(msg)));return PTR(m);}
static void errtext(void){V v=vm->err_val;vm->err_val=NIL;inc(v);dec(vm->err_last);vm->err_last=v;if(IS(v,T_MAP)){Map*m=MAP(v);V e=mget(v,vhash(kw("error")),kw("error")),t=mget(v,vhash(kw("message")),kw("message"));(void)m;(void)e;if(t!=TOMB&&IS(t,T_STR)){snprintf(vm->err_msg,sizeof vm->err_msg,"%s",STR(t)->s);dec(v);return;}}
 Buf b={0};bput(&b,"",0);pr(&b,v,false);snprintf(vm->err_msg,sizeof vm->err_msg,"%s",b.s);free(b.s);dec(v);}

// ───── Reader
typedef struct{const char*p,*e;int line;}Rd;
static void ws(Rd*r){while(r->p<r->e){char c=*r->p;if(c=='\n')r->line++;if(c==' '||c=='\t'||c=='\n'||c=='\r'||c==',')r->p++;else if(c==';'||(UN(c=='#')&&r->line==1&&r->e-r->p>2&&r->p[1]=='!'&&(r->p[2]=='/'||r->p[2]==' '))){while(r->p<r->e&&*r->p!='\n')r->p++;}else break;}} /* #!/usr/bin/env lunula on the first line is a comment */
static V rd(Rd*r);
static V list(int n,...){Vec*v=mkvec(n);v->o.flag=1;va_list a;va_start(a,n);for(int i=0;i<n;i++)v->d[i]=va_arg(a,V);va_end(a);return PTR(v);}
// lunula test: where each (test ...) is in the source, so its expected value can be written back
typedef struct Jt{const char*src;size_t a,z,ea,ez;int has,line;char*got,*is;bool ok,ran;}Jt;
static V rdseq(Rd*r,char close){V v=PTR(mkvec(0));const char*st=r->p-1;int line=r->line;OBJ(v)->pad=(uint16_t)(!vm->booting&&!vm->rd_nolines&&line<32767?line:0); /* the prelude's code has no lines: inlined into yours, it would show its own */const char*es[3]={0},*ee[3]={0};
 for(;;){ws(r);if(r->p>=r->e){dec(v);err("line %d: unexpected end, expected %c",r->line,close);}if(*r->p==close){r->p++;break;}u32 i=OBJ(v)->n;if(i<3)es[i]=r->p;V x=rd(r);if(i<3)ee[i]=r->p;v=vpush(v,x);}
 if(vm->judging&&close==')'&&vm->jsrc&&r->p<=r->e&&st>=vm->jsrc&&OBJ(v)->n>=2&&OBJ(v)->n<=3&&VEC(v)->d[0]==SYM("test")){
  if(vm->njt==vm->cjt){vm->cjt=vm->cjt?vm->cjt*2:64;vm->jt=realloc(vm->jt,sizeof(Jt)*vm->cjt);}Jt*t=&vm->jt[vm->njt];*t=(Jt){vm->jsrc,(size_t)(st-vm->jsrc),(size_t)(r->p-vm->jsrc),0,0,OBJ(v)->n==3,line,0,0,false,false};
  if(t->has){t->ea=(size_t)(es[2]-vm->jsrc);t->ez=(size_t)(ee[2]-vm->jsrc);}
  V w=PTR(mkvec(0));w=vpush(w,SYM("%test-at")|HGLOB);w=vpush(w,INT(vm->njt));for(u32 i=1;i<OBJ(v)->n;i++){inc(VEC(v)->d[i]);w=vpush(w,VEC(v)->d[i]);}dec(v);v=w;vm->njt++;}
 return v;}
static int delim(char c){return !c||strchr(" \t\r\n,()[]{}\";`~",c)!=0;} /* a ' inside a name is part of it: x' */
static V rd(Rd*r){DEEP();ws(r);if(r->p>=r->e)err("line %d: unexpected end of input",r->line);char c=*r->p++;
 switch(c){case'(':{V v=rdseq(r,')');OBJ(v)->flag=1;return v;}case'[':return rdseq(r,']');
  case'{':{V v=rdseq(r,'}');Vec*a=VEC(v);if(a->o.n&1)err("line %d: map needs an even number of forms",r->line);
   V l=list(1,SYM("hash-map")|HGLOB);for(u32 i=0;i<a->o.n;i++){inc(a->d[i]);l=vpush(l,a->d[i]);}dec(v);OBJ(l)->flag=2;return l;}   // flag 2: map literal form
  case'#':if(r->p<r->e&&*r->p=='('){if(vm->rd_pct)err("line %d: #() cannot contain another #()",r->line);r->p++;vm->rd_pct=1;vm->rd_rest=false;int np=vm->rd_pct;V b=rdseq(r,')');OBJ(b)->flag=1;np=vm->rd_pct-1;bool rs=vm->rd_rest;vm->rd_pct=0;
    V ps=PTR(mkvec(0));for(int i=1;i<=np;i++){char t[8];snprintf(t,8,"%%%d",i);ps=vpush(ps,SYM(t));}if(rs)ps=vpush(vpush(ps,SYM("&")),SYM("%&"));return list(3,SYM("fn"),ps,b);}
   if(r->p<r->e&&*r->p=='{'){r->p++;V v=rdseq(r,'}');V l=list(1,SYM("hash-set")|HGLOB);for(u32 i=0;i<OBJ(v)->n;i++){inc(VEC(v)->d[i]);l=vpush(l,VEC(v)->d[i]);}dec(v);OBJ(l)->flag=4;return l;}   // flag 4: set literal form
   if(r->p<r->e&&*r->p=='"'){const char*s=++r->p;while(r->p<r->e&&*r->p!='"'){if(*r->p=='\n')r->line++;r->p++;}if(r->p>=r->e)err("line %d: unterminated string",r->line);r->p++;return mkstr(s,(size_t)(r->p-1-s));}  // no escapes
   if(r->p<r->e&&((*r->p|32)>='a'&&(*r->p|32)<='z')){const char*s=r->p;while(r->p<r->e&&!delim(*r->p))r->p++;size_t tn=(size_t)(r->p-s);
    if((tn==1&&(*s=='t'||*s=='f'))||(tn==4&&!memcmp(s,"true",4))||(tn==5&&!memcmp(s,"false",5)))err("line %d: #%.*s is not a boolean here: write %s",r->line,(int)tn,s,*s=='t'?"true":"false");V t=(V)((u64)intern(s,(size_t)(r->p-s))<<3|7);V l=list(3,SYM("tagged")|HGLOB,list(2,SYM("quote"),t),rd(r));OBJ(l)->flag=3;return l;}break;
  case')':case']':case'}':err("line %d: unexpected %c",r->line,c);
  case'\'':return list(2,SYM("quote"),rd(r));case'`':return list(2,SYM("quasiquote")|HGLOB,rd(r));
  case'@':return list(2,(SYM("deref")|HGLOB),rd(r));
  case'~':if(r->p<r->e&&*r->p=='@'){r->p++;return list(2,SYM("unquote-splicing"),rd(r));}return list(2,SYM("unquote"),rd(r));
  case'"':{Buf b={0};bput(&b,"",0);while(r->p<r->e&&*r->p!='"'){char x=*r->p++;if(x=='\n')r->line++;if(x=='\\'&&r->p<r->e){x=*r->p++;
    if(x=='u'||x=='x'){int nd=x=='u'?4:2;u32 cp=0;for(int i=0;i<nd;i++){char h=r->p<r->e?*r->p:0;int d=h>='0'&&h<='9'?h-'0':h>='a'&&h<='f'?h-'a'+10:h>='A'&&h<='F'?h-'A'+10:-1;if(d<0){free(b.s);err("line %d: \\%c needs %d hex digits",r->line,x,nd);}cp=cp*16+(u32)d;r->p++;}
     if(x=='x'){char c=(char)cp;bput(&b,&c,1);continue;}
     if(cp>=0xD800&&cp<0xDC00&&r->e-r->p>=6&&r->p[0]=='\\'&&r->p[1]=='u'){u32 lo=0;bool ok=true;for(int i=2;i<6;i++){char h=r->p[i];int d=h>='0'&&h<='9'?h-'0':h>='a'&&h<='f'?h-'a'+10:h>='A'&&h<='F'?h-'A'+10:-1;if(d<0)ok=false;else lo=lo*16+(u32)d;}if(ok&&lo>=0xDC00&&lo<0xE000){cp=0x10000+((cp-0xD800)<<10)+(lo-0xDC00);r->p+=6;}}
     char t[4];int k;if(cp<0x80){t[0]=(char)cp;k=1;}else if(cp<0x800){t[0]=(char)(0xC0|cp>>6);t[1]=(char)(0x80|(cp&63));k=2;}else if(cp<0x10000){t[0]=(char)(0xE0|cp>>12);t[1]=(char)(0x80|(cp>>6&63));t[2]=(char)(0x80|(cp&63));k=3;}else{t[0]=(char)(0xF0|cp>>18);t[1]=(char)(0x80|(cp>>12&63));t[2]=(char)(0x80|(cp>>6&63));t[3]=(char)(0x80|(cp&63));k=4;}bput(&b,t,(size_t)k);continue;}
    x=x=='n'?'\n':x=='t'?'\t':x=='r'?'\r':x=='0'?'\0':x=='e'?'\033':x=='f'?'\f':x=='b'?'\b':x;}bput(&b,&x,1);}if(r->p>=r->e){free(b.s);err("line %d: unterminated string",r->line);}r->p++;V v=mkstr(b.s,b.n);free(b.s);return v;}}
 const char*s=r->p-1;while(r->p<r->e&&!delim(*r->p))r->p++;size_t n=r->p-s;
 if(c==':'&&n>1)return (V)((u64)intern(s+1,n-1)<<3|3);
 if((c>='0'&&c<='9')||((c=='-'||c=='+')&&n>1&&s[1]>='0'&&s[1]<='9')){bool sgn=c=='-'||c=='+';bool hex=n-sgn>2&&s[sgn]=='0'&&(s[sgn+1]=='x'||s[sgn+1]=='X');
  if(n>63){V b=bparse(s,n,hex?16:10);if(b!=HOLE)return b;err("line %d: number too long",r->line);}char t[64];memcpy(t,s,n);t[n]=0;char*e;
  if(hex||!strpbrk(t,".eE")){errno=0;long long x=strtoll(t,&e,hex?16:10);if(!*e){if(errno){V b=bparse(t,n,hex?16:10);if(b==HOLE)err("line %d: %s is too large for an integer",r->line,t);return b;}return mkint(x);}if(hex)err("line %d: bad number %s",r->line,t);}double d=strtod(t,&e);if(!*e)return flo(d);err("line %d: bad number %s",r->line,t);}
 if(n==3&&!memcmp(s,"nil",3))return NIL;if(n==4&&!memcmp(s,"true",4))return TRUE;if(n==5&&!memcmp(s,"false",5))return FALSE;
 if(n==5&&!memcmp(s,"##Inf",5))return flo(INFINITY);if(n==6&&!memcmp(s,"##-Inf",6))return flo(-INFINITY);if(n==5&&!memcmp(s,"##NaN",5))return flo(NAN);
 if(vm->rd_pct&&c=='%'&&n<=2){if(n==2&&s[1]=='&'){vm->rd_rest=true;return SYM("%&");}int i=n==1?1:s[1]>='1'&&s[1]<='9'?s[1]-'0':0;if(i){if(i+1>vm->rd_pct)vm->rd_pct=i+1;char t[8];snprintf(t,8,"%%%d",i);return SYM(t);}}
 if(n==1&&*s=='.')err("line %d: there are no dotted pairs: a list is a vector, [a b], and (into [x] v) puts x in front",r->line);
 return (V)((u64)intern(s,n)<<3|7);}

// ───── Globals
// std: the prelude's own definition; src: its source, when calls to it are copied in place
static bool prelude_uses(V s);typedef struct Glob{V sym,v;bool macro,closed,inlined,std,declared;V src,lazy;V imp,form,uses;Proto*srcp;struct Tm*tm;bool lz,txt;u32 gsd,hyd;}Glob; /* lz: a function of the prelude kept for later; txt, gsd, hyd: it was compiled from its text, and that compile itself made so many names (gsn) and marks (hynext) */ /* srcp: what the fn its def gave it was compiled to; tm: that fn's body for the pass to copy (tcall), while the name holds it */ /* imp: the *names* a function is passed for you (0: none); form: its def, to compile again when a callee's change; uses: [name imp] of the globals it named *//* lazy: a prelude defn not compiled yet */
static void force(int g);
NI static void fdep(int g){if(g+1==vm->fcur)return;if(vm->nfdep+2>vm->cfdep){vm->cfdep=vm->cfdep?vm->cfdep*2:1024;vm->fdep=realloc(vm->fdep,4ull*vm->cfdep);}vm->fdep[vm->nfdep++]=(u32)vm->fcur-1;vm->fdep[vm->nfdep++]=(u32)g;}
static int gfind(V s){u32 i=s>>3;int g=i<vm->csymglob?vm->symglob[i]-1:-1;if(g>=0){if(UN(vm->fcur)&&vm->gl[g].lz)fdep(g);if(UN(vm->gl[g].lazy!=NIL))force(g);}return g;}
static int gfindq(V s){u32 i=HB(s)>>3;return i<vm->csymglob?vm->symglob[i]-1:-1;} /* without loading it */
NI static void watched(V x);static int gslot(V s){s=HB(s);int g=gfind(s);if(g>=0)return g;u32 i=s>>3;
 if(i>=vm->csymglob){u32 c=i*2+256;vm->symglob=realloc(vm->symglob,c*sizeof(int));memset(vm->symglob+vm->csymglob,0,(c-vm->csymglob)*sizeof(int));vm->csymglob=c;}
 if(vm->ngl==vm->cgl){vm->cgl=vm->cgl?vm->cgl*2:256;vm->gl=realloc(vm->gl,vm->cgl*sizeof*vm->gl);}vm->gl[vm->ngl]=(Glob){.sym=s,.v=HOLE,.src=NIL,.lazy=NIL};vm->symglob[i]=vm->ngl+1;return vm->ngl++;}

// ───── Compiler: analysis
// a b c registers/flags, k immediate. X macros keep opcode, name and table in step.
#define OPS(X) X(LOADK)X(LOADV)X(MOV)X(COPY)X(DROP)X(CAP)X(GET_G)X(DEF_G)X(JMP)X(JF)X(ADD)X(SUB)X(MUL)X(ADDI)X(MOD)X(QUOT)X(REM)X(BAND)X(BOR)X(BXOR)X(SHL)X(SHR)X(MULI)X(MODI)X(QUOTI)X(REMI)X(BANDI)X(BORI)X(BXORI)X(SHLI)X(SHRI)X(LT)X(LE)X(EQ)X(JNLT)X(JNLE)X(JNEQ)X(JNLTI)X(JNLEI)X(JNGTI)X(JNGEI)X(JNVEC)X(JNEQI)X(NTH)X(NTHI)X(GET)X(GETI)X(COUNT)X(CALL)X(CALLG)X(TCALL)X(TCALLG)X(RET)X(CLOS)X(MKVEC)X(NATIVE)X(TAKE)X(APPLY)X(PUSHT)X(PUSHH)X(ASK)X(POPH)X(UNM)X(WITH)X(CELL)X(CPUT)X(RCELL)X(RPUT)X(QSET)X(QGET)X(ENTER)X(HALT)
typedef struct Ins{u8 op,a,b,c;int32_t k;}Ins;
enum{
#define X(n) OP_##n,
OPS(X)
#undef X
NOPS};
/* mod quot rem and the bit operations: operands as ADD's (k says which it owns), or as ADDI's with the right one in k (c: owns b). Anything but two small ints is the native's. */
#define ARI3 case OP_MOD:case OP_QUOT:case OP_REM:case OP_BAND:case OP_BOR:case OP_BXOR:case OP_SHL:case OP_SHR
#define ARI3I case OP_MODI:case OP_QUOTI:case OP_REMI:case OP_BANDI:case OP_BORI:case OP_BXORI:case OP_SHLI:case OP_SHRI
static bool retarget(int op){switch(op){case OP_LOADK:case OP_LOADV:case OP_MOV:case OP_COPY:case OP_ADD:case OP_SUB:case OP_MUL:case OP_ADDI:ARI3:ARI3I:case OP_LT:case OP_LE:case OP_EQ:case OP_NTH:case OP_NTHI:case OP_GET:case OP_GETI:case OP_COUNT:case OP_NATIVE:case OP_MKVEC:case OP_CLOS:case OP_GET_G:return true;}return false;}
static bool touches(Ins q,int T){ // conservative: may the instruction read or write register T?
 switch(q.op){case OP_PUSHT:case OP_PUSHH:case OP_POPH:case OP_UNM:case OP_WITH:return true;case OP_ENTER:return false;
  case OP_CALL:case OP_CALLG:case OP_TCALL:case OP_TCALLG:case OP_APPLY:case OP_ASK:if(T>=q.a)return true;break;
  case OP_NATIVE:case OP_MKVEC:case OP_CLOS:if(T>=q.b&&T<=q.b+q.c)return true;break;case OP_QSET:case OP_QGET:if((q.k&255)==T)return true;break;}
 return q.a==T||q.b==T||q.c==T;}
/* QSET: a shortcut in front of the moves and the NATIVE of (assoc v i x) or (conj v x). When v is a flat vector (or, for
   assoc, a flat map) only this code holds, it does what they do in place and jumps past them; otherwise the moves and
   the call run as usual. b: v's register (taken), c: i's; k: x's register | 256 x is taken | 512 conj | the distance to
   the instruction after the NATIVE << 10 | 16384 x is the small immediate k>>16 instead (its LOADV is skipped too).
   QGET is the same in front of (get m i) and (get m i d), for a flat map or vector and an int i: c is i's register, k
   d's as above (512: there is a d) | 32768 m is taken. Each is wholly fixed by the instructions it skips and the
   native they call: qset() works it out from them, for the compiler and to check thawed code. */
/* JNVEC: is register a a vector of c items (b&2: c or more) and (b&8) is its first item the keyword in the next word's k?
   Jumps by k when not, else goes on past that word. b&1: a is taken. What match and vector? compile to as tests. */
#define QSKIP(k) ((int)((k)>>10&15))
static bool kwword(const Ins*code,int i){return i>0&&code[i].op==OP_HALT&&((code[i-1].op==OP_JNVEC&&(code[i-1].b&8))||(code[i-1].op==OP_JNEQI&&(code[i-1].b&2)));} /* a word that holds a keyword: named, not numbered, where code is kept or compared */
static bool qset(const Ins*code,int n,int i,const V*kt,int nk,Ins*out){int op=code[i].op,s=QSKIP((u32)code[i].k);if(s<2||i+s>n)return false;const Ins*nt=code+i+s-1;bool cl=nt->op==OP_CALL; /* a QGET in front of (f i): f may be a vector or a map */
 if(cl?op!=OP_QGET||nt->c!=1:nt->op!=OP_NATIVE||nt->k<0||nt->k>=nk||!IS(kt[nt->k],T_NATIVE))return false;
 int id=cl?0:((Native*)OBJ(kt[nt->k]))->fl>>8,nb=cl?nt->a:nt->b,na=cl?2:nt->c,src[3],own[3];u32 imm=0;bool im=false;
 if(op==OP_QSET?!((id==1&&na==3)||(id==2&&na==2)):!((id==6&&(na==2||na==3))||(id==7&&na==2)||cl))return false;for(int j=0;j<na;j++){src[j]=nb+j;own[j]=1;}int j0=i+1;bool last=op==OP_QSET||na==3;
 if(last&&code[j0].op==OP_LOADV&&code[j0].a==nb+na-1){u32 x=(u32)code[j0].k;if(x>=65536||ISPTR((V)x))return false;imm=x;im=true;j0++;}
 for(int j=j0;j<i+s-1;j++){const Ins*q=code+j;if((q->op!=OP_MOV&&q->op!=OP_COPY)||q->a<nb||q->a>=nb+na||src[q->a-nb]!=q->a||(im&&q->a==nb+na-1)||q->b>=nb)return false;src[q->a-nb]=q->b;own[q->a-nb]=q->op==OP_MOV;}
 if(op==OP_QSET&&(!own[0]||(!im&&src[na-1]==src[0])))return false;
 u32 k=(unsigned)s<<10;if(last)k|=im?(256u|16384u|imm<<16):((unsigned)src[na-1]|(unsigned)own[na-1]<<8);
 if(op==OP_QSET){if(na==2)k|=512;}else{if(na==3)k|=512;if(own[0])k|=32768;if(id==7)k|=65536;} /* 65536: %nth0, a vector only */
 *out=(Ins){(u8)op,(u8)src[0],(u8)src[0],(u8)(op==OP_QSET&&na==2?0:src[1]),(int32_t)k};return true;}
enum{N_CONST,N_LOCAL,N_CAP,N_GLOBAL,N_IF,N_LET,N_DO,N_LOOP,N_RECUR,N_FN,N_CALL,N_PRIM,N_NAT,N_VEC,N_DEF,N_UPDATE,N_APPLY,N_TRY,N_HANDLE,N_GUARD};
enum{P_ADD,P_SUB,P_MUL,P_LT,P_LE,P_GT,P_GE,P_EQ,P_NTH,P_GET,P_COUNT,P_ECOUNT,P_MOD,P_QUOT,P_REM,P_BAND,P_BOR,P_BXOR,P_SHL,P_SHR};
static bool wither(const Frame*x){return MARKED(x)&&x->ip->op==OP_WITH;}static bool isunm(const Frame*x){return MARKED(x)&&x->ip->op==OP_UNM;}
static bool samepos(const Frame*x,const Frame*y){if(x->p==y->p)return x->ip==y->ip;Proto*p=(Proto*)(uintptr_t)((V*)x->p)[-1],*q=(Proto*)(uintptr_t)((V*)y->p)[-1];return x->ip-p->code==y->ip-q->code&&SAME(p,q);}
static u64 frpos(const Frame*x){Proto*p=(Proto*)(uintptr_t)((V*)x->p)[-1];u64 h;memcpy(&h,digest(p),8);return h+(u64)(x->ip-p->code);}
typedef struct Set{u64 w[4];}Set;
static bool has(Set*s,int i){return s->w[i>>6]>>(i&63)&1;}static void add(Set*s,int i){s->w[i>>6]|=1ull<<(i&63);}static void del(Set*s,int i){s->w[i>>6]&=~(1ull<<(i&63));}
typedef struct Node{u8 k,op,fl;bool last,dropv;int id,n,argc,line;V v;struct Node**a;Set d0,d1;Proto*p;struct Node*loop;struct Fc*fc;struct Node*body;int*ids;int npar,rest;}Node;
/* fl, what the pass reads. On any node: NF_PRE written in the prelude's text (a copy made for it needs no guard), NF_COLD in the
   call behind a guard (nothing is copied into it). On an N_FN: NF_SIMPLE no name, no rest, no recur, so its body can stand for a call;
   NF_GC given to a copy of a function of the program, so its body run in place is a piece of code of its own in a trace; NF_SUB put where
   a parameter or a capture was. On an N_CALL: op is how deep in copies it stands. NF_PIPE: an argument that is itself a call of a copied
   built-in, which goes where the parameter is read when that is once and first. On an N_LET over an N_FN the pass may copy, the fn's
   id is the size of its form and its argc what is left to copy of it (anlet). */
enum{NF_PRE=1,NF_COLD=2,NF_GC=4,NF_SIMPLE=8,NF_PIPE=32,NF_SUB=64,NF_SYN=128};
/* A copied body keeps its own place in a trace. Each copy made into a function gets a number there (1 and up; 0 is the
   function's own code): whose code it is (p: the function copied, or a stand-in with no name for a fn literal run in
   place), where it was called from (at: a line with the caller's number above bit LNB) and whether that call was in
   tail position. An instruction's line carries the number of the code it belongs to, so trace_add can say what frames
   the calls would have left. */
#define LNB 20
#define LNM ((1<<LNB)-1)
struct Inl{Proto*p;int at;u8 tail;}; /* tail: 2 until gen meets the copy and knows */
/* A copy of a global function's body sits in the code with the call it stands for after it, and costs nothing while the
   global holds what was copied: the copy starts at pc, the call at fb, and when one of the globals g[] changes (DEF_G:
   gs_def) the instruction at pc is replaced by a jump to fb, and put back should the global hold that function again.
   What a global must hold: the function that is constant k[i], or for k[i]<0 the built-in it had when the prelude was
   loaded (bootv). So the code as compiled is what orig says; whatever reads code to analyse, hash, freeze or compile
   it takes the patches off first (gs_apply(p,true)), and knows that pc also leads to fb (gsfb). The call lies past the
   function's last instruction when it can (fb to fe, ending in a jump back), so the copy does not jump over it. */
#define GSN 12
typedef struct Gsite{int pc,fb,fe,n;int g[GSN];int k[GSN];Ins orig;}Gsite;struct Gn{int n;int g[GSN];V v[GSN];};
typedef struct Arena{struct Arena*next;}Arena;
// an error unwinding out of eval drops the analysis arenas it had made
static Arena*afree(Arena*to){while(vm->arena&&vm->arena!=to){Arena*a=vm->arena;vm->arena=a->next;free(a);}return to;}
static void*anew(size_t n){Arena*a=calloc(1,sizeof(Arena)+n);a->next=vm->arena;vm->arena=a;return a+1;}
typedef struct Sc{V sym;int id;struct Sc*up;}Sc;
typedef struct Fc{struct Fc*up;Sc*sc;int nid,est;V self;Node**caps;V*capsym;int ncap,ccap;Node*loop;Ins*code;int n,c;V*k;int nk,ck;int top,max;int reg[256];bool thru,inrest;Node*selfloop,*inll[32];V selfps;bool wantself,inlb[32];V inln[32],inlpend,inlform;struct Sc*inlat[32];int ninl;bool selfref,multi;int line,*lines;struct Inl*oinl;int noinl,gbud;struct Gsite*gs;int ngs;struct Pend{Node*n;int gi,dst,top,line,join;}*pend;int npend;const char*src0,*src0e;}Fc; // est: the locals the pass will add for the copies of built-ins analysed so far; gbud: the sizes of the functions of the program copied in
static bool pristine(int g);static Node*guard(struct Gn*G,Node*b,Node*fb);
static const char*ctxsrc(Fc*f,const char**e){int o=vm->an_line>>LNB;if(o>0&&o<=f->noinl){*e=f->oinl[o-1].p->src_e;return f->oinl[o-1].p->src;}*e=f->src0?f->src0e:vm->esrc_e;return f->src0?f->src0:vm->esrc;}
/* a new piece of copied code in f, called from site: the body of p, or (p 0) of a fn literal written in the code analysed now. 0: no room */
static int inlcap(int n){int c=4;while(c<n)c*=2;return c;} /* room in a list of n copies: the VM keeps each list it made (vkeep), a proto only points at one */
static int ctxnew(Fc*f,Proto*p,int site){if(f->noinl>=1000)return 0;if(!p){p=calloc(1,sizeof*p);p->name=NIL;p->self=NIL;p->src=ctxsrc(f,&p->src_e);}
 if(f->noinl==inlcap(f->noinl)||!f->oinl){struct Inl*o=vkeep(malloc(sizeof*o*(size_t)inlcap(f->noinl+1)));if(f->noinl)memcpy(o,f->oinl,sizeof*o*(size_t)f->noinl);f->oinl=o;} /* the old list stays: a copy of this Fc may still read it */
 f->oinl[f->noinl]=(struct Inl){p,site,2};return ++f->noinl;}
/* a fn's own code starts at 0, in the source of the code it is written in */
static int fcenter(Fc*f,Fc*g){g->src0=ctxsrc(f,&g->src0e);int ol=vm->an_line;vm->an_line&=LNM;return ol;}
static Node*node(int k,int n){Node*x=anew(sizeof*x);x->k=k;x->n=n;x->fl=vm->booting?NF_PRE:0;x->a=n?anew(n*sizeof(Node*)):0;return x;}
static void hbind(V s);static V hexpand(V fn,V*a,u32 n,u64 hc,const char*name);
static int newid(Fc*f,V s){hbind(s);if(f->nid>=255)err("function has too many locals");Sc*c=anew(sizeof*c);*c=(Sc){s,f->nid,f->sc};f->sc=c;return f->nid++;}
static Node*konst(V v){Node*x=node(N_CONST,0);x->v=v;return x;}
static Node*an(Fc*f,V x,bool tail);
/* ───── Implicit arguments: a name like *seed* is an argument passed for you. A function's are the *names* it uses
   free, and those of the functions it names; a call passes them from where it is written; (let [*seed* 42] ...) binds
   one. Worked out when code is compiled: each is one more parameter, in front, sorted by name. */
static bool isear(V s){if(!ISSYM(s))return false;const char*c=nm(s);size_t n=strlen(c);return n>2&&c[0]=='*'&&c[n-1]=='*'&&c[1]!='*';}
static void imp_need(V s){int i=0;while(i<vm->imp.n&&strcmp(nm(vm->imp.need[i]),nm(s))<0)i++;if(i<vm->imp.n&&vm->imp.need[i]==s)return;if(vm->imp.n==64)err("more than 64 *names* in one function");memmove(vm->imp.need+i+1,vm->imp.need+i,sizeof(V)*(vm->imp.n-i));vm->imp.need[i]=s;vm->imp.n++;}
static u32 impn(int g){V v=vm->gl[g].imp;return v&&v!=NIL?OBJ(v)->n:0;}
static void imp_use(int g){if(!vm->imp.collect)return;V k=vm->gl[g].sym;for(u32 i=0;i<OBJ(vm->imp.uses)->n;i+=2)if(VEC(vm->imp.uses)->d[i]==k)return;V a=vm->gl[g].imp?vm->gl[g].imp:NIL;inc(a);vm->imp.uses=vpush(vpush(vm->imp.uses,k),a);}
static V hostget(V k);static V e_get(V m,V k);
static bool mentions(V x,V s);static bool mentionsb(V x,V s);
static bool shadowed(Fc*f,V s){for(Sc*c=f->sc;c;c=c->up){if(!c->sym)return false;if(c->sym==s)return true;}return false;}
static Node*lookup(Fc*f,V s){
 Sc*bar=0;for(Sc*c=f->sc;c;c=c->up){if(!c->sym){bar=c;break;}if(c->sym==s){Node*x=node(N_LOCAL,0);x->id=c->id;x->v=s;return x;}}
 for(int j=f->ninl-1;j>=0;j--)if(f->inln[j]==s){Sc*b=f->inlat[j];while(b&&b->sym)b=b->up;if(b!=bar)continue; /* a loop's name outside the copied body this is in: not this name */f->inlb[j]=true;return konst(NIL);}
 if(bar)return 0;
 if(f->self==s){f->selfref=true;Node*x=node(N_CAP,0);x->id=-1;return x;}
 if(!f->up)return 0;
 for(int i=0;i<f->ncap;i++)if(f->capsym[i]==s){Node*x=node(N_CAP,0);x->id=i;x->v=s;return x;}
 Node*o=lookup(f->up,s);if(!o)return 0;
 if(f->ncap==f->ccap){int c=f->ccap?f->ccap*2:8;Node**nc=anew(c*sizeof*nc);V*ns=anew(c*sizeof*ns);if(f->ncap){memcpy(nc,f->caps,f->ncap*sizeof*nc);memcpy(ns,f->capsym,f->ncap*sizeof*ns);}f->caps=nc;f->capsym=ns;f->ccap=c;}
 f->caps[f->ncap]=o;f->capsym[f->ncap]=s;Node*x=node(N_CAP,0);x->v=s;x->id=f->ncap++;return x;}
static V data(V x);static Node*lift(Fc*f,V x,bool tail);static V call(V f,V*a,int n);static Node*an(Fc*f,V x,bool tail);static V flat(V v);static Proto*compile_fn(Fc*f,Node*body,int npar,int rest,V name,int*pid);static bool top(Fc*f){while(f->up&&f->thru)f=f->up;return !f->up;}
static Node*strip(Node*n){Node*r=n;if(n->k==N_LET)n->a[1]=strip(n->a[1]);else if(n->k==N_DO&&n->op==7)r=strip(n->a[0]);else if(n->k==N_DO&&n->n)n->a[n->n-1]=strip(n->a[n->n-1]);return r;} // the value is not wanted
static Node*body(Fc*f,V x,u32 from,bool tail){u32 n=OBJ(x)->n;if(from>=n)return konst(NIL);if(n-from==1)return an(f,VEC(x)->d[from],tail);
 Node*d=node(N_DO,n-from);for(u32 i=from;i<n;i++){Node*q=an(f,VEC(x)->d[i],tail&&i+1==n);d->a[i-from]=i+1<n?strip(q):q;}return d;}
static struct{const char*s;int op,ar;}prims[]={{"+",P_ADD,2},{"-",P_SUB,2},{"*",P_MUL,2},{"<",P_LT,2},{"<=",P_LE,2},{">",P_GT,2},{">=",P_GE,2},{"=",P_EQ,2},{"nth",P_NTH,2},{"get",P_GET,2},{"count",P_COUNT,1},{"%count-e",P_ECOUNT,1},{"mod",P_MOD,2},{"quot",P_QUOT,2},{"rem",P_REM,2},{"bit-and",P_BAND,2},{"bit-or",P_BOR,2},{"bit-xor",P_BXOR,2},{"bit-shift-left",P_SHL,2},{"bit-shift-right",P_SHR,2},{0,0,0}};
static V immortal(V v){if(ISPTR(v)&&OBJ(v)->rc<IMMORTAL){OBJ(v)->rc+=IMMORTAL;if(vm->nkeep==vm->ckeep){vm->ckeep=vm->ckeep?vm->ckeep*2:256;vm->keep=realloc(vm->keep,vm->ckeep*8);}vm->keep[vm->nkeep++]=v;}return v;}
static V qqf(V x){ // `x as a form: what quasiquote expands to
 if(ISSYM(x)||!ISPTR(x)||OBJ(x)->type!=T_VEC){inc(x);return list(2,vm->s_quote,x);}
 Vec*v=VEC(x);if(v->o.n==2&&HB(v->d[0])==vm->s_uq){inc(v->d[1]);return v->d[1];}
 V c=list(2,SYM(v->o.flag?"%concat-list":"concat"),list(2,vm->s_quote,PTR(mkvec(0))));
 if(v->o.flag==2||v->o.flag==4){inc(v->d[0]);V e=list(1,v->d[0]);OBJ(e)->flag=v->o.flag;dec(VEC(c)->d[1]);VEC(c)->d[1]=e;} /* {...} or #{...} in a template stays one: %concat-list is given the empty literal first */
 for(u32 i=0;i<v->o.n;i++){V y=v->d[i];if(IS(y,T_VEC)&&OBJ(y)->n==2&&HB(VEC(y)->d[0])==vm->s_uqs){inc(VEC(y)->d[1]);c=vpush(c,VEC(y)->d[1]);}else{Vec*w=mkvec(1);w->d[0]=qqf(y);c=vpush(c,PTR(w));}}
 return c;}
// Append name/value pairs for a pattern to out (owned vector). Patterns: name, [a b & r], {:key pattern}.
static V destruct(V pat,V src,V out){ // src: owned form
 if(ISSYM(pat)){out=vpush(out,pat);return vpush(out,src);}
 pat=flat(pat);if(!IS(pat,T_VEC))err("bad binding pattern");char t[32];snprintf(t,32,"p__%lld",(long long)vm->gsn++);V s=SYM(t);out=vpush(out,s);out=vpush(out,src);Vec*p=VEC(pat);
 if(p->o.flag==2){V K=kw("keys"),St=kw("strs"),Or=kw("or"),As=kw("as");V dflt=NIL; // {:key pattern}, and Clojure's {:keys [a b] :strs [c] :or {a 1} :as m}
  for(u32 i=1;i+1<p->o.n;i+=2)if(p->d[i]==Or){dflt=flat(p->d[i+1]);if(!IS(dflt,T_VEC)||OBJ(dflt)->flag!=2)err(":or takes a map of names to defaults");}
  for(u32 i=1;i+1<p->o.n;i+=2){V k=p->d[i],q=p->d[i+1];
   if(k==Or)continue;
   if(k==As){if(!ISSYM(q))err(":as takes a name");out=vpush(out,q);out=vpush(out,s);continue;}
   if(k==K||k==St){q=flat(q);if(!IS(q,T_VEC)||OBJ(q)->flag)err("%s takes a vector of names",k==K?":keys":":strs");
    for(u32 j=0;j<OBJ(q)->n;j++){V nmv=VEC(q)->d[j];if(!ISSYM(nmv))err("%s takes a vector of names",k==K?":keys":":strs");V key=k==K?kw(nm(nmv)):mkstr(nm(nmv),strlen(nm(nmv)));V d=NIL;bool hd=false;
     if(dflt!=NIL)for(u32 m=1;m+1<OBJ(dflt)->n;m+=2)if(VEC(dflt)->d[m]==nmv){d=VEC(dflt)->d[m+1];hd=true;}
     V g=hd?(inc(d),list(4,(SYM("get")|HGLOB),s,key,d)):list(3,(SYM("get")|HGLOB),s,key);out=vpush(out,nmv);out=vpush(out,g);}continue;}
   inc(k);V d=NIL;bool hd=false;if(dflt!=NIL&&ISSYM(q))for(u32 m=1;m+1<OBJ(dflt)->n;m+=2)if(VEC(dflt)->d[m]==q){d=VEC(dflt)->d[m+1];hd=true;}
   out=destruct(q,hd?(inc(d),list(4,(SYM("get")|HGLOB),s,k,d)):list(3,(SYM("get")|HGLOB),s,k),out);}return out;}
 if(p->o.flag)err("bad binding pattern");
 for(u32 i=0;i<p->o.n;i++){if(p->d[i]==kw("as")){if(i+2!=p->o.n||!ISSYM(p->d[i+1]))err(":as must be followed by one name, last");out=vpush(out,p->d[i+1]);out=vpush(out,s);return out;}
  if(p->d[i]==vm->s_amp){if(i+4==p->o.n&&p->d[i+2]==kw("as")&&ISSYM(p->d[i+3])){out=vpush(out,p->d[i+1]);out=vpush(out,list(3,SYM("%from")|HGLOB,s,INT(i)));out=vpush(out,p->d[i+3]);out=vpush(out,s);return out;}if(i+2!=p->o.n)err("& must be followed by one name");out=vpush(out,p->d[i+1]);return vpush(out,list(3,SYM("%from")|HGLOB,s,INT(i)));}out=destruct(p->d[i],list(3,(SYM("get")|HGLOB),s,INT(i)),out);}
 return out;}
static bool patterned(Vec*b,u32 step){for(u32 i=0;i<b->o.n;i+=step)if(!ISSYM(b->d[i]))return true;return false;}
// (head params body...) with patterns in params -> plain names plus a let around the body. Returns an owned body form list.
static V bodylet(V x,u32 from,V binds){V l=list(2,vm->s_let,binds);for(u32 i=from;i<OBJ(x)->n;i++){inc(VEC(x)->d[i]);l=vpush(l,VEC(x)->d[i]);}return l;}
static bool isfnf(V e){return IS(e,T_VEC)&&OBJ(e)->flag==1&&OBJ(e)->n>1&&VEC(e)->d[0]==vm->s_fn;}
static V impv(int g){return vm->gl[g].imp?vm->gl[g].imp:NIL;}
static V imp_params(V ps,V N){V y=PTR(mkvec(0));for(u32 i=0;i<OBJ(N)->n;i++)y=vpush(y,VEC(N)->d[i]);for(u32 i=0;i<OBJ(ps)->n;i++){inc(VEC(ps)->d[i]);y=vpush(y,VEC(ps)->d[i]);}return y;}
/* (fn name? [ps] body) or (fn name? ([ps] body) ...) with the *names* N in front of each parameter list; a name that is
   the def's own is dropped, so a call to it goes through the global and is passed them */
static V imp_prepend(V e,V N,V dname){Vec*v=VEC(e);u32 i=1;V y=list(1,vm->s_fn);
 if(i<v->o.n&&ISSYM(v->d[i])){if(v->d[i]!=dname){inc(v->d[i]);y=vpush(y,v->d[i]);}i++;}
 bool single=i<v->o.n&&IS(v->d[i],T_VEC)&&OBJ(v->d[i])->flag==0;
 for(bool first=true;i<v->o.n;i++,first=false){V a=v->d[i];
  if(single&&first){y=vpush(y,imp_params(a,N));continue;}
  if(!single&&IS(a,T_VEC)&&OBJ(a)->flag==1&&OBJ(a)->n&&IS(VEC(a)->d[0],T_VEC)&&OBJ(VEC(a)->d[0])->flag==0){V l=list(1,imp_params(VEC(a)->d[0],N));for(u32 j=1;j<OBJ(a)->n;j++){inc(VEC(a)->d[j]);l=vpush(l,VEC(a)->d[j]);}y=vpush(y,l);continue;}
  inc(a);y=vpush(y,a);}
 return y;}
static void imp_mark(int g){for(int i=0;i<vm->nimp_changed;i++)if(vm->imp_changed[i]==g)return;if(vm->nimp_changed<512)vm->imp_changed[vm->nimp_changed++]=g;}
/* (def name (fn ...)): find the *names* it needs (analysing it until they settle: it may call itself), then compile it
   with them as its first parameters */
/* While a def's *names* are worked out its body is analysed more than once, and a caller is compiled again when what
   it calls changes: each macro is expanded once, and its expansion kept here by the form it came from (both are
   kept for good), so a macro with effects (deftest, is) runs once, and a def compiled again is the same code. */
static u32 mx_h(V x){u64 h=(u64)x*0x9E3779B97F4A7C15ull;return (u32)(h>>32);}
static V mx_find(V x){if(!vm->cmx)return 0;for(u32 i=mx_h(x)&(vm->cmx-1);vm->mx[i].f;i=(i+1)&(vm->cmx-1))if(vm->mx[i].f==x)return vm->mx[i].e;return 0;}
static void mx_add(V x,V e){if(2*(vm->nmx+1)>vm->cmx){u32 oc=vm->cmx;void*om=vm->mx;vm->cmx=vm->cmx?vm->cmx*2:1024;vm->mx=calloc(vm->cmx,sizeof*vm->mx);if(!vm->mx)abort();vm->nmx=0;
  for(u32 i=0;i<oc;i++)if(((typeof(vm->mx))om)[i].f)mx_add(((typeof(vm->mx))om)[i].f,((typeof(vm->mx))om)[i].e);free(om);}
 if(!mx_find(x)){u32 i=mx_h(x)&(vm->cmx-1);while(vm->mx[i].f)i=(i+1)&(vm->cmx-1);inc(x);vm->mx[i].f=immortal(x);vm->mx[i].e=e;vm->nmx++;}}
/* Clojure's earmuffed vars: here they would be implicit arguments that nothing gives, so say what to write instead */
static const char*earhint(V x){static const char*t[][2]={{"*return*","escape gives it: (escape (fn [*return*] ... (*return* v) ...))"},{"*yield*","yields gives it: (yields (fn [*yield*] (*yield* 1) (*yield* 2)))"},{"*choose*","all-results and first-result give it: (all-results (fn [*choose*] (*choose* [1 2])))"},{"*command-line-args*","use *args*, which the host gives"},{"*eprint*","(*eprintln* x ...), which the host gives"},{"*out*","printing is (*print* x) and (*println* x), which the host gives; (with-out-str ...) keeps it"},
 {"*err*","use (*eprintln* ...) or (*eprint* s)"},{"*in*","use (*read-line*) or (*read-stdin*)"},{"*ns*","there are no namespaces; import gives a prefix"},{"*print-length*","pr-str prints all of a value"},
 {"*file*","(%here) is this file's directory"},{0,0}};for(int i=0;t[i][0];i++)if(!strcmp(nm(x),t[i][0]))return t[i][1];return 0;}
static Node*imp_def(Fc*f,V x,bool tail){Vec*v=VEC(x);V name=v->d[1],e=v->d[2];int g=gslot(name);V old=impv(g);vm->gl[g].declared=true;if(UN(vm->watch!=0))watched(vm->gl[g].sym);if(vm->gl[g].closed)err("%s is closed and cannot be redefined",nm(name));if(!vm->booting&&(vm->gl[g].std||vm->gl[g].lazy!=NIL)&&*nm(vm->gl[g].sym)!='%'&&prelude_uses(vm->gl[g].sym))err("%s is built in and cannot be redefined: choose another name (the built-in functions that call it would change too)",nm(name));
 ImpSt sv=vm->imp;vm->imp_busy++;jmp_buf jb,*oj=vm->err_jb;if(setjmp(jb)){vm->err_jb=oj;vm->imp=sv;vm->imp_busy--;vm->gl[g].imp=old==NIL?0:old;longjmp(*vm->err_jb,1);}vm->err_jb=&jb;
 vm->gl[g].imp=0;V N=NIL;
 for(int it=0;;it++){Fc fs=*f;vm->imp=(ImpSt){0};vm->imp.probe=true;an(f,e,false);*f=fs;
  V nv=PTR(mkvec(vm->imp.n));for(int i=0;i<vm->imp.n;i++)VEC(nv)->d[i]=vm->imp.need[i];OBJ(nv)->n=vm->imp.n;
  V cu=impv(g);if(vm->imp.n==0&&cu==NIL){dec(nv);break;}if(cu!=NIL&&veq(nv,cu)){dec(nv);N=cu;break;}
  if(it>=16)err("the *names* %s needs do not settle",nm(name));vm->gl[g].imp=immortal(nv);}
 V y=list(3,vm->s_def,name,N==NIL?(inc(e),e):imp_prepend(e,N,name));immortal(y);
 vm->imp=(ImpSt){0};vm->imp.collect=true;vm->imp.uses=PTR(mkvec(0));V od=vm->imp_defskip;vm->imp_defskip=y;Node*r=an(f,y,tail);vm->imp_defskip=od;
 vm->gl[g].uses=immortal(vm->imp.uses);if(!vm->gl[g].form){inc(x);vm->gl[g].form=immortal(x);}else if(vm->gl[g].form!=x){inc(x);vm->gl[g].form=immortal(x);}
 if(!veq(old,impv(g)))imp_mark(g);
 vm->err_jb=oj;vm->imp=sv;vm->imp_busy--;return r;}
static Node*fnform(Fc*f,V x,u32 i,V name,bool thru){Vec*v=VEC(x);if(i<v->o.n&&ISSYM(v->d[i]))name=v->d[i++];
 if(i<v->o.n&&IS(v->d[i],T_VEC)&&OBJ(v->d[i])->flag==1){ /* ([params] body...) ...: one fn that picks the arity by count (%fn-arities) */
  V cs=PTR(mkvec(0));for(u32 j=i;j<v->o.n;j++){inc(v->d[j]);cs=vpush(cs,v->d[j]);}V args[2];args[0]=name;args[1]=cs;
  int g=gfind(SYM("%fn-arities"));V e=hexpand(vm->gl[g].v,args,2,0,"%fn-arities");dec(cs);if(!IS(e,T_VEC)||OBJ(e)->flag!=1)err("fn: bad arities");return fnform(f,e,1,name,thru);}
 if(i>=v->o.n||!IS(v->d[i],T_VEC))err("fn needs a parameter vector");Vec*ps=VEC(v->d[i]);
 bool pat=false;for(u32 j=0;j<ps->o.n;j++)if(!ISSYM(ps->d[j]))pat=true;
 if(pat){V np=PTR(mkvec(0)),bs_=PTR(mkvec(0));for(u32 j=0;j<ps->o.n;j++){V q=ps->d[j];if(ISSYM(q)){inc(q);np=vpush(np,q);continue;}char t[32];snprintf(t,32,"a__%lld",(long long)vm->gsn++);V s=SYM(t);np=vpush(np,s);bs_=destruct(q,s,bs_);}
  V y=list(3,vm->s_fn,np,bodylet(x,i+1,bs_));Node*r=fnform(f,y,1,name,thru);immortal(y);return r;}
 Fc*g=anew(sizeof*g);g->up=f;g->self=name;g->thru=thru;g->multi=ps->o.n&&HB(ps->d[0])==SYM("%argc");int np=0,rest=0;int*ids=anew(256*sizeof(int));
 for(u32 j=0;j<ps->o.n;j++){V s=ps->d[j];if(!ISSYM(s))err("parameter must be a symbol");if(s!=vm->s_amp&&nm(s)[0]=='&')err("%s: a parameter cannot start with &. Optional arguments are [x & [y]], the rest are [x & more]",nm(s));if(s==vm->s_amp){if(j+2!=ps->o.n)err("& must be followed by one name");rest=1;continue;}if(*nm(s)!='_')for(u32 k=0;k<j;k++)if(ps->d[k]==s)err("%s is a parameter twice: each parameter needs its own name",nm(s));ids[np++]=newid(g,s);if(np>200)err("too many parameters");}
 /* a named fn that calls itself: its body is a loop over its parameters, and a self call in tail position jumps */
 g->selfps=v->d[i];bool sl=false;if(!rest&&!g->multi)for(u32 j=i+1;j<OBJ(x)->n;j++)if((name!=NIL&&np>0&&mentions(VEC(x)->d[j],name))||mentionsb(VEC(x)->d[j],SYM("recur")))sl=true; /* recur in it: the same loop */
 int oal=fcenter(f,g);Node*b;if(sl){V lb=PTR(mkvec(0));for(int j=0;j<np;j++){V q=ps->d[j];lb=vpush(vpush(lb,q),q);}V y=list(2,vm->s_loop,lb);for(u32 j=i+1;j<OBJ(x)->n;j++){inc(VEC(x)->d[j]);y=vpush(y,VEC(x)->d[j]);}g->wantself=true;b=an(g,y,true);g->wantself=false;immortal(y);}
 else b=body(g,x,i+1,true);vm->an_line=oal;Node*r=node(N_FN,g->ncap);for(int j=0;j<g->ncap;j++)r->a[j]=g->caps[j];r->fc=g;r->body=b;r->npar=np;r->rest=rest;r->v=name;r->ids=ids;if(name==NIL&&!rest&&!sl&&!g->multi&&i+1<OBJ(x)->n)r->fl|=NF_SIMPLE;return r;}
static Proto*code(Node*n){if(!n->p)n->p=compile_fn(n->fc,n->body,n->npar,n->rest,n->v,n->ids);return n->p;}
static Node*fold(Fc*f,int op,Vec*v){Node*l=an(f,v->d[1],false);for(u32 i=2;i<v->o.n;i++){Node*p=node(N_PRIM,2);p->op=op;p->a[0]=l;p->a[1]=an(f,v->d[i],false);l=p;}return l;}
/* (loop [a ea b eb] body) as (let [a ea b eb] (%loop [a a b b] body)): each init sees the names before it. Kept out of
   an(), whose frame every level of nesting pays for */
NI static V loopform(Vec*v,u32 n){if(n<2||!IS(v->d[1],T_VEC)||OBJ(v->d[1])->n&1)err("loop needs a vector of pairs, as let does");Vec*b=VEC(v->d[1]);u32 m=b->o.n/2;
 V lb=PTR(mkvec(0)),ib=PTR(mkvec(0));for(u32 i=0;i<m;i++){V q=b->d[2*i],e=b->d[2*i+1];inc(q);inc(e);if(ISSYM(q)){lb=vpush(vpush(lb,q),e);ib=vpush(vpush(ib,q),q);}
  else{char t[32];snprintf(t,32,"l__%lld",(long long)vm->gsn++);V g=SYM(t);inc(q);lb=vpush(vpush(vpush(vpush(lb,g),e),q),g);ib=vpush(vpush(ib,q),g);}}
 V y=list(2,vm->s_loop,ib);for(u32 j=2;j<n;j++){inc(v->d[j]);y=vpush(y,v->d[j]);}y=list(3,vm->s_let,lb,y);immortal(y);return y;}
/* (recur a b) in a fn that takes implicit *names* first: they are passed on as they are */
NI static V recurimp(Fc*f,Vec*v,u32 n){if(f->loop!=f->selfloop||!f->selfps||!IS(f->selfps,T_VEC))return 0;Vec*ps=VEC(f->selfps);u32 h=0;while(h<ps->o.n&&isear(ps->d[h]))h++;
 if(!h||(int)(n-1+h)!=f->loop->n-1)return 0;V y=list(1,vm->s_recur);for(u32 j=0;j<h;j++)y=vpush(y,ps->d[j]);for(u32 j=1;j<n;j++){inc(v->d[j]);y=vpush(y,v->d[j]);}immortal(y);return y;}
static bool mentionsb(V x,V s){x=flat(x);if(ISSYM(x)&&HB(x)==s)return true;if(IS(x,T_VEC))for(u32 i=0;i<OBJ(x)->n;i++)if(mentionsb(VEC(x)->d[i],s))return true;return false;} /* the name s with any mark */
static bool mentions(V x,V s){x=flat(x);if(x==s)return true;if(IS(x,T_VEC))for(u32 i=0;i<OBJ(x)->n;i++)if(mentions(VEC(x)->d[i],s))return true;return false;}
enum{C_PLAIN,C_REST,C_ABORT};
static Node*anhandle(Fc*f,V x){Vec*v=VEC(x);u32 n=v->o.n;if(n<3)err("%handle takes an expression and clauses");int nc=n-2;if(nc>100)err("%handle has too many clauses");Node*r=node(N_HANDLE,nc+1);int*tb=malloc((nc+1)*sizeof(int));{if(vm->nhtabs==vm->chtabs){vm->chtabs=vm->chtabs?2*vm->chtabs:64;vm->htabs=realloc(vm->htabs,sizeof*vm->htabs*vm->chtabs);}vm->htabs[vm->nhtabs++]=tb;} /* kept for good, as protos are; an analysis that is dropped would lose it */tb[0]=nc;r->p=(Proto*)tb;
 int kinds[100];bool rest=false;
 for(int i=0;i<nc;i++){V c=v->d[i+2];if(!IS(c,T_VEC)||OBJ(c)->flag!=1||OBJ(c)->n<3||!ISSYM(VEC(c)->d[0])||!IS(VEC(c)->d[1],T_VEC))err("a handle clause is (op [params] answer) or (op [params] k body)");Vec*q=VEC(c);
  kinds[i]=C_PLAIN;if(q->o.n>3&&ISSYM(q->d[2])){kinds[i]=C_ABORT;for(u32 j=3;j<q->o.n;j++)if(mentions(q->d[j],q->d[2]))kinds[i]=C_REST,rest=true;}}
 f->inrest=rest;r->a[nc]=an(f,v->d[1],false);f->inrest=false;
 for(int i=0;i<nc;i++){V c=v->d[i+2];Vec*q=VEC(c);int g=gfind(q->d[0]);if(g<0||!IS(vm->gl[g].v,T_OP))err("%s is not an op",nm(q->d[0]));
  u32 np=OBJ(q->d[1])->n;if((int)np!=((Ques*)OBJ(vm->gl[g].v))->np)err("%s takes %d arguments, its clause names %u",nm(q->d[0]),((Ques*)OBJ(vm->gl[g].v))->np,np);
  int kind=kinds[i];u32 from=kind==C_PLAIN?2:3;
  V ps=q->d[1];inc(ps);if(kind==C_REST)ps=vpush(ps,q->d[2]);V fm=list(2,vm->s_fn,ps);for(u32 j=from;j<q->o.n;j++){inc(q->d[j]);fm=vpush(fm,q->d[j]);}
  r->a[i]=fnform(f,fm,1,NIL,true);immortal(fm);tb[i+1]=g|kind<<24;}
 return r;}
static Node*antry(Fc*f,V x){Vec*v=VEC(x);u32 n=v->o.n,e=1;V h=NIL;char t[32];
 for(;e<n;e++){V c=v->d[e];if(IS(c,T_VEC)&&OBJ(c)->flag==1&&OBJ(c)->n&&(h=HB(VEC(c)->d[0]))==vm->s_catch)break;}
 u32 ce=n;for(u32 i=e;i<ce;i++){V c=v->d[i];if(!IS(c,T_VEC)||OBJ(c)->flag!=1||OBJ(c)->n<2||HB(VEC(c)->d[0])!=vm->s_catch)err("try takes body forms, then (catch pattern body)");}
 Node*r=node(N_TRY,2);r->op=0;
 V in=list(1,vm->s_do|HGLOB);for(u32 i=1;i<e;i++){inc(v->d[i]);in=vpush(in,v->d[i]);}r->a[0]=an(f,in,false);dec(in);
 snprintf(t,32,"e__%lld",(long long)vm->gsn++);V es=SYM(t);V c=list(2,SYM("%catch")|HGLOB,es);for(u32 i=e;i<ce;i++){inc(v->d[i]);c=vpush(c,v->d[i]);}
 r->id=newid(f,es);r->a[1]=an(f,c,false);dec(c);return r;}
static void shift(Node*n,int by){if(!n)return;switch(n->k){case N_CAP:if(n->id>=0){n->k=N_LOCAL;break;}break;case N_LOCAL:case N_LET:case N_LOOP:case N_TRY:n->id+=by;break;}for(int i=0;i<n->n;i++)shift(n->a[i],by);}
// handle and try run as their own function, taking the locals they mention as arguments, so last uses still move.
// (%handle body (raise [pattern] answer...) (op ...)...): raise clauses catch the errors of body only; other clauses
// handle ops around that. try is a macro for this.
static V hraise(V x){Vec*v=VEC(x);u32 n=v->o.n;if(n<2)err("%handle takes an expression and clauses");V s_raise=SYM("raise");bool any=false;
 for(u32 i=2;i<n;i++){V c=v->d[i];if(IS(c,T_VEC)&&OBJ(c)->flag==1&&OBJ(c)->n&&HB(VEC(c)->d[0])==s_raise)any=true;}
 if(!any){if(n==2){inc(v->d[1]);return v->d[1];}return 0;}
 V t=list(1,vm->s_try);inc(v->d[1]);t=vpush(t,v->d[1]);V rest=list(1,vm->s_handle);
 for(u32 i=2;i<n;i++){V c=v->d[i];Vec*q=VEC(c);if(IS(c,T_VEC)&&OBJ(c)->flag==1&&OBJ(c)->n&&HB(q->d[0])==s_raise){
   if(q->o.n<3||!IS(q->d[1],T_VEC)||OBJ(q->d[1])->n!=1)err("a raise clause is (raise [pattern] answer): it catches, and cannot resume");
   if(q->o.n>3&&ISSYM(q->d[2])){bool m=false;for(u32 j=3;j<q->o.n;j++)m|=mentions(q->d[j],q->d[2]);if(m)err("catch: (catch pattern body...) takes one pattern, and the name after it is part of the body, which nothing binds. Write (catch e ...), or (catch {:error :kind} ...) to choose by kind");}
   V cc=list(2,vm->s_catch,VEC(q->d[1])->d[0]);inc(VEC(q->d[1])->d[0]);for(u32 j=2;j<q->o.n;j++){inc(q->d[j]);cc=vpush(cc,q->d[j]);}t=vpush(t,cc);}
  else{inc(c);rest=vpush(rest,c);}}
 if(OBJ(rest)->n==1){dec(rest);return t;}{V r2=list(2,vm->s_handle,t);for(u32 i=1;i<OBJ(rest)->n;i++){inc(VEC(rest)->d[i]);r2=vpush(r2,VEC(rest)->d[i]);}dec(rest);return r2;}}
static Node*lift(Fc*f,V x,bool tail){(void)tail;Fc*g=anew(sizeof*g);g->up=f;g->thru=true;int oal=fcenter(f,g);Node*b=HB(VEC(x)->d[0])==vm->s_try?antry(g,x):anhandle(g,x);vm->an_line=oal;shift(b,g->ncap);int nc=g->ncap,*ids=anew(256*sizeof(int));if(nc>100||g->nid+nc>250)err("try or handle uses too many locals");for(int i=0;i<nc;i++)ids[i]=i;
 g->nid+=nc;Node*l=node(N_FN,0);l->fc=g;l->body=b;l->npar=nc;l->v=VEC(x)->d[0];l->ids=ids;Node*c=node(N_CALL,nc+1);c->argc=nc+1;c->a[0]=l;for(int i=0;i<nc;i++)c->a[i+1]=g->caps[i];g->ncap=0;return c;}
// Copying library functions into their callers. A parameter bound to a function literal (or a global's name) is
// replaced by it, so (map (fn [x] ...) v) becomes one loop; stages that can do no more than raise a built-in
// error are fused, which is why the spec leaves open which of several failing stages reports.
static int ordr(Node*n); /* nocopy: LN_NOINLINE (1: no function of the program is copied into its callers; 2: nothing is copied at all, so every call is a call and a fn that let binds is a closure) */
/* lunula check (spec/check.md): the file is compiled as lunula build compiles one (defsonly), an undefined name is said and compiled as a global, each call of a global by name is kept (n: its arguments; -1 a def of g, -2 one that did not run) and judged when the file has been read */
static void hint(Buf*b);
#define CHK (vm->chkf&&vm->defsonly) /* not in a library the file imports, nor in a built-in compiled at its first use */
#define CHKLINE ((vm->an_line&LNM)&&!(vm->an_line>>LNB)?(vm->an_line&LNM):vm->eline)
NI static void chk_say(int line,const char*f,...){char t[1100];va_list a;va_start(a,f);vsnprintf(t,sizeof vm->err_msg,f,a);va_end(a);memcpy(vm->err_msg,t,sizeof vm->err_msg); /* f may print err_msg itself */snprintf(t,sizeof t,"%s:%d: %s",vm->chkf,line+vm->eoff,vm->err_msg);Buf b={0};bs(&b,t);hint(&b);bs(&b,"\n");if(!vm->chkb.s||!strstr(vm->chkb.s,b.s)){bs(&vm->chkb,b.s);fputs(b.s,stdout);}free(b.s);} /* once: a body is analysed more than once */
NI static void chk_call(int g,int n){if(!(vm->nchkc&(vm->nchkc+1)))vm->chkc=realloc(vm->chkc,sizeof*vm->chkc*(2*vm->nchkc+2));inc(vm->gl[g].v);vm->chkc[vm->nchkc++]=(struct Cc){g,n,CHKLINE,vm->gl[g].v};} /* held: its address is compared at the end */
static const char*inl[]={"reduce","map","filter","remove","into","vec","keep","mapcat","%mapcat1","sum","some","every?","inc","dec","zero?","pos?","neg?","even?","odd?",0};
static bool isfn(V x){if(!IS(x,T_VEC)||OBJ(x)->flag!=1||OBJ(x)->n<3||VEC(x)->d[0]!=vm->s_fn||!IS(VEC(x)->d[1],T_VEC)||OBJ(VEC(x)->d[1])->flag)return false;Vec*p=VEC(VEC(x)->d[1]);for(u32 i=0;i<p->o.n;i++)if(p->d[i]==vm->s_amp)return false;for(u32 i=2;i<OBJ(x)->n;i++)if(mentionsb(VEC(x)->d[i],SYM("recur")))return false; /* its recur needs its own loop */return true;}
static int nrefs(Node*n,int id){int c=n->k==N_LOCAL&&n->id==id;for(int i=0;i<n->n;i++)c+=nrefs(n->a[i],id);return c;}
static Node*chain(Node**in,int*ids,int n,Node*bd){
 for(int p=2;p>=0;p--)for(int i=n-1;i>=0;i--)if(in[i]&&ordr(in[i])==p&&(p<2||nrefs(bd,ids[i]))){Node*l=node(N_LET,2);l->id=ids[i];l->a[0]=in[i];l->a[1]=bd;bd=l;}return bd;}
/* A copy of a global's body goes behind a guard on it; none for the prelude's own code, in the prelude or copied (booting, NF_PRE):
   a built-in that a built-in names cannot be redefined. The call behind a guard runs only once a global has changed: nothing is
   copied into it (NF_COLD), or the calls behind the copies in it would double at every level. */
/* The names the prelude's forms use, other than the name a form defines: a built-in among them cannot be redefined (def refuses,
   by prelude_uses, which also counts the std library), so a copy of it needs no guard. Marked as the prelude is read (pumark). */
static void pumark_(V x,V own){if(ISSYM(x)){if(x==own)return;u32 i=(u32)(x>>3);if(i>=vm->cpusym){u32 c=vm->cpusym?vm->cpusym*2:4096;while(c<=i)c*=2;vm->pusym=realloc(vm->pusym,c);memset(vm->pusym+vm->cpusym,0,c-vm->cpusym);vm->cpusym=c;}vm->pusym[i]=1;}else if(IS(x,T_VEC))for(u32 i=0;i<OBJ(x)->n;i++)pumark_(VEC(x)->d[i],own);}
static void pumark(V x){pumark_(x,IS(x,T_VEC)&&OBJ(x)->n>=2?VEC(x)->d[1]:0);}
static bool fixedg(int g){u32 i=(u32)(vm->gl[g].sym>>3);return (vm->gl[g].std||vm->gl[g].lazy!=NIL)&&*nm(vm->gl[g].sym)!='%'&&i<vm->cpusym&&vm->pusym[i];}
static bool pristine(int g);
static int fsize(V x){x=flat(x);int n=1;if(IS(x,T_VEC))for(u32 i=0;i<OBJ(x)->n;i++)n+=fsize(VEC(x)->d[i]);return n;}
static Node*guard(struct Gn*G,Node*b,Node*fb){Node*gd=node(N_GUARD,0);gd->ids=(int*)G;Node*r=node(N_IF,3);r->a[0]=gd;r->a[1]=b;r->a[2]=fb;return r;}
/* a fn form small and plain enough that calls of its name get its body: no rest, no recur, no pattern or *name* among its parameters, no use of its own name */
NI static bool gcopyable(V x,V name){if(!isfn(x)||fsize(x)>80)return false;Vec*p=VEC(VEC(x)->d[1]);for(u32 i=0;i<p->o.n;i++)if(ISSYM(p->d[i])?p->d[i]==name||isear(p->d[i]):!ISPTR(p->d[i])||mentions(p->d[i],name))return false; /* a pattern is a let of gets around the body by the time it is analysed */for(u32 i=2;i<OBJ(x)->n;i++)if(mentions(VEC(x)->d[i],name))return false;return true;}
/* ───── The pass (spec/ir.md): every copy of a function into its caller is made here, of nodes, between analysis and live().
   A template (Tm) is a function's body as analysed, kept when its def is analysed: of the built-ins of inl[], and of the small plain
   functions of a program (gcopyable). A call of it by name gets a copy (ncopy), with fresh locals, behind a guard when the name can
   be defined again. An argument that is a fn literal, a global's name or a fn that let binds is not bound: where the parameter is
   called its body is the call (fcall) or the call is by name (gname), anywhere else it is a copy of the node. The rest are let-bound
   in the order a call evaluates them (chain). A fn that let binds (anlet marks it) is copied the same way where its local is called. */
typedef struct Tm{Node*body;int*ids;int npar,rest,nid,sz,full;bool any;bool once[8];}Tm; /* sz: of a function of the program, the size of its form (0: a built-in); full: the locals of its code as compiled, copies and all; any: copied whatever its arguments are; once: the parameter is read once, before anything else is done */
/* by: added to local ids. caps: what stands for N_CAP i (a fn literal's body, copied where the literal was bound). line: the line every node
   gets (a built-in's template has none of its own); else own: the number the copied code has in f (ctxnew), for the lines that carry none.
   dep: an N_CALL is that much deeper in copies. perm: kept for good (a template): 1 a built-in, 2 a function of the program, whose fn literals
   are kept with it (in: inside one). cold: for the call behind a guard: a copy met is left out for the call behind it, and nothing will be copied in. */
typedef struct Cp{Fc*f;Node**caps;int by,own,line,dep,perm;bool in,cold,bad;}Cp;
static void*cnew(Cp*c,size_t n){return c->perm?vkeep(calloc(1,n)):anew(n);}
static int cpline(Cp*c,int l){return c->line?c->line:l>>LNB?l:c->own<<LNB|(l&LNM);}
static Node*ncopy(Cp*c,Node*n){if(!n)return 0;if(c->cold&&n->k==N_IF&&n->a[0]->k==N_GUARD)return ncopy(c,n->a[2]);if(n->k==N_CAP&&n->id>=0&&c->caps){Cp d={.f=c->f};Node*x=ncopy(&d,c->caps[n->id]);if(x->k==N_FN||x->k==N_GLOBAL)x->fl|=NF_SUB;return x;}
 Node*x=cnew(c,sizeof*x);*x=*n;x->last=x->dropv=false;x->line=cpline(c,n->line);x->a=n->n?cnew(c,(size_t)n->n*sizeof(Node*)):0;
 switch(n->k){case N_LOCAL:case N_LET:case N_TRY:x->id+=c->by;break;case N_LOOP:x->id+=c->by;x->p=0;n->loop=x;break;case N_RECUR:x->loop=n->loop->loop;break;
  case N_CALL:x->op=(u8)(x->op+c->dep);break;
  case N_CAP:case N_HANDLE:if(c->perm&&!c->in)c->bad=true;break;case N_DEF:c->bad|=c->perm;break;
  case N_GUARD:if(c->perm){x->ids=cnew(c,sizeof(struct Gn));memcpy(x->ids,n->ids,sizeof(struct Gn));}break;
  case N_FN:if(c->perm==1){c->bad=true;break;}if(n->p)break; /* compiled already: the same code */
   {Fc*g=cnew(c,sizeof*g);*g=*n->fc;g->up=c->perm?0:c->f;g->sc=0;g->gbud=x->line>>LNB?c->f->gbud:0;x->fc=g;Cp d={.f=g,.perm=c->perm,.in=true,.cold=c->cold};x->body=ncopy(&d,n->body);c->bad|=d.bad;
    if(c->perm){x->ids=cnew(c,sizeof(int)*(size_t)(n->npar+1));memcpy(x->ids,n->ids,sizeof(int)*(size_t)n->npar);}}break;}
 if(c->perm==1)x->fl=(u8)((x->fl|NF_PRE)&~NF_COLD);if(c->cold)x->fl|=NF_COLD;
 for(int i=0;i<n->n;i++)x->a[i]=ncopy(c,n->a[i]);return x;}
static bool lead(Node*n,int id){for(;;){int i=0;switch(n->k){case N_LOCAL:return n->id==id;case N_LET:case N_IF:case N_DO:break;case N_CALL:if(n->a[0]->k==N_GLOBAL)i=1; /* fallthrough */
   case N_PRIM:case N_NAT:case N_VEC:while(i<n->n&&n->a[i]->k==N_CONST)i++;break;default:return false;}if(i>=n->n)return false;n=n->a[i];}}
NI static Tm*tmsave(Node*q,const char*name,int sz){Cp c={.perm=sz?2:1};int np=q->npar-q->rest;if(np>8||(sz&&q->rest))return 0;Node*b=ncopy(&c,q->body);if(c.bad)return 0;Tm*t=vkeep(calloc(1,sizeof*t));t->body=b;t->npar=np;t->rest=q->rest;t->nid=q->fc->nid;t->sz=sz;
 t->ids=vkeep(malloc(sizeof(int)*(size_t)(q->npar+1)));memcpy(t->ids,q->ids,sizeof(int)*(size_t)q->npar);t->any=sz||np==1||!strcmp(name,"into");for(int i=0;i<np;i++)t->once[i]=!sz&&nrefs(b,t->ids[i])==1&&lead(b,t->ids[i]);return t;}
/* sub: what a parameter of a copied function is, by local id (mv: the argument itself, for the one place that reads it; else a node to copy
   there: a fn literal, a global, the local of a fn that let binds). lfn: the fn literal a let bound to a local. */
typedef struct Ps{Fc*f;Node**sub,**lfn;Set mv;struct Tm*tm;bool force;int lp;}Ps; /* tm, force: for the next tcall only: the template to copy in place of the global's, and its last argument goes where the parameter is read */
static Node*pass(Ps*s,Node*n);
static Node*nd(int k,int n,int line){Node*x=node(k,n);x->line=line;if(k==N_CALL)x->argc=n;return x;}
static Node*ndi(int k,int id,int line){Node*x=nd(k,0,line);x->id=id;return x;}
static void psenv(Ps*s){if(!s->sub){s->sub=anew(512*sizeof(Node*));s->lfn=s->sub+256;}}
/* an argument bound to the local id: another name for a fn that let binds, when it is one */
static Node*barg(Ps*s,int id,Node*a){a=pass(s,a);if(a->k==N_LOCAL&&s->lfn&&s->lfn[a->id])s->lfn[id]=s->lfn[a->id];return a;}
static Node*subval(Ps*s,Node*r,bool cold){Cp d={.f=s->f,.cold=cold};Node*x=ncopy(&d,r);if(x->k==N_FN)x->fl|=NF_SUB;return x;}
static Node*known(Ps*s,Node*a){return a->k==N_LOCAL&&s->sub&&s->sub[a->id]&&!has(&s->mv,a->id)?s->sub[a->id]:a;}
/* a call by name of a closed global, its arguments analysed: the primitive or the native, as an_ chooses them; 0 for a count they do not take (the call then raises when run) */
NI static Node*closed(int g,Node**a,int n){if(!vm->gl[g].closed)return 0;const char*h=nm(vm->gl[g].sym);
 for(int i=0;prims[i].s;i++)if(!strcmp(prims[i].s,h)){int op=prims[i].op;
  if(op==P_ADD||op==P_MUL||op==P_SUB){if(!n)return op==P_SUB?0:konst(INT(op==P_MUL));if(n==1&&op!=P_SUB)return a[0];Node*l=n==1?konst(INT(0)):a[0];for(int j=n>1;j<n;j++){Node*p=node(N_PRIM,2);p->op=(u8)op;p->a[0]=l;p->a[1]=a[j];l=p;}return l;}
  if(n==prims[i].ar){Node*p=node(N_PRIM,n);p->op=(u8)op;memcpy(p->a,a,sizeof*a*(size_t)n);return p;}break;}
 if(IS(vm->gl[g].v,T_NATIVE)){Native*nt=(Native*)OBJ(vm->gl[g].v);if(n<nt->lo||(nt->hi>=0&&n>nt->hi))return 0;Node*r=node(N_NAT,n);r->v=vm->gl[g].v;if(n)memcpy(r->a,a,sizeof*a*(size_t)n);return r;}return 0;}
static int catn(Node*v);
/* the functions of the program in whose copies line l stands: how many, or -1 when g is one of them */
static int nest(Fc*f,int l,int g){int k=0;for(int o=l>>LNB;o>0&&o<=f->noinl;o=f->oinl[o-1].at>>LNB){Proto*p=f->oinl[o-1].p;if(p==vm->gl[g].srcp)return -1;k+=p->name!=NIL;}return k;}
/* (g args), g a global with a template (h: the node that names it): a copy of its body, or 0. A function of the program (pg) is copied
   where the call is worth it (in a loop, a fn or another copy) and there is room: its arguments are bound outside the guard, so the
   call behind it takes the same values, and the copy is a piece of code of its own in a trace. */
NI static Node*tcall(Ps*s,Node*h,Node*c){int g=h->id;Glob*G=&vm->gl[g];Tm*t=s->tm?s->tm:G->tm;Fc*f=s->f;int n=c->n-1;bool own=s->tm,fp=s->force;s->tm=0;s->force=false;if(!t||n!=t->npar||c->op>12||f->nid+t->nid>250)return 0;
 if(n==2&&!own&&!strcmp(nm(vm->gl[g].sym),"%mapcat1")){Node*a=known(s,c->a[1]);if(vm->booting||a->k!=N_FN||!a->body||catn(a->body)<0)return 0;} /* mapcat's loop is copied only where it will put items one by one, and not into the built-ins (it doubled the C of the one that expands match): elsewhere the call is as good and smaller */
 bool pg=t->sz,gd=!own&&!(h->fl&NF_PRE)&&!fixedg(g),fa=t->any;Node*r[8],*ca[8];
 if(pg?!gd||vm->nocopy||!G->srcp||G->v!=G->srcp->self||impn(g)||!(f->up||s->lp||c->op)||c->op>8||f->nid+t->full>150||f->noinl>900||f->gbud+t->sz>400||(unsigned)nest(f,c->line,g)>=3:gd&&!pristine(g))return 0;
 for(int i=0;i<n;i++){Node*a=known(s,c->a[i+1]);int u=nrefs(t->body,t->ids[i]);r[i]=(a->k==N_FN&&(a->fl&NF_SIMPLE))||(!pg&&a->k==N_GLOBAL&&!vm->gl[a->id].macro&&!impn(a->id))||(a->k==N_LOCAL&&s->lfn&&s->lfn[a->id])?a:0;if((own&&i)||(pg&&(u<1||u>2)))r[i]=0; /* the range loop's count is read once, whatever it is */
  if(r[i]&&a->k==N_FN&&f->nid+t->nid+u*(a->fc->nid+a->fc->est)>250){if(a->fl&NF_SYN)return 0;r[i]=0;} /* no room for its body at every call, with what the pass will copy inside it (est): one closure, made before the loop, in which those copies have a function's room */
  if(r[i])fa=true;}
 if(!fa)return 0;psenv(s);if(gd&&!pg)for(int i=0;i<n;i++)ca[i]=pass(s,subval(s,r[i]?r[i]:c->a[i+1],true)); /* the arguments again, for the call behind the guard: nothing is copied in them */
 int by=f->nid,cx=0;f->nid+=t->nid;Node**in=anew((size_t)(n+1)*sizeof*in);int*ids=anew((size_t)(n+1)*sizeof*ids);if(pg){f->gbud+=t->sz;cx=ctxnew(f,G->srcp,c->line);}
 for(int i=0;i<n;i++){int id=ids[i]=t->ids[i]+by;Node*a=c->a[i+1];in[i]=0;if(r[i]){s->sub[id]=r[i];if(pg){if(r[i]->k==N_FN)r[i]->fl|=NF_GC;ca[i]=pass(s,subval(s,r[i]->k==N_LOCAL?s->lfn[r[i]->id]:r[i],true));}}else if(!pg&&i==n-1&&(fp||((a->fl&NF_PIPE)&&t->once[i]))){s->sub[id]=a;add(&s->mv,id);}else{in[i]=barg(s,id,a);if(pg)ca[i]=ndi(N_LOCAL,id,c->line);}} /* a function of the program: the call behind the guard takes the locals, and the literals written again */
 Cp cp={.f=f,.by=by,.line=pg?0:c->line,.own=cx,.dep=c->op+1};Node*b=ncopy(&cp,t->body);
 if(t->rest){Node*l=node(N_LET,2);l->id=t->ids[n]+by;l->a[0]=node(N_VEC,0);l->a[1]=b;l->line=l->a[0]->line=c->line;b=l;} /* the rest, empty */
 b=pass(s,b);if(!gd)return chain(in,ids,n,b);
 struct Gn*N=anew(sizeof*N);N->n=1;N->g[0]=g;N->v[0]=pg?G->v:0;Node*fb=node(N_CALL,n+1);fb->argc=n+1;fb->fl|=NF_COLD;fb->line=c->line;fb->a[0]=subval(s,h,true);for(int i=0;i<n;i++)fb->a[i+1]=ca[i];
 b=pg?chain(in,ids,n,guard(N,b,fb)):guard(N,chain(in,ids,n,b),fb);b->line=c->line;return b;} /* a built-in's copy is all of the call, its arguments included */
/* (F args), F a fn literal (lf: one that let binds, within what its let allows): its body, the captures as they were where it was written */
NI static Node*fcall(Ps*s,Node*F,Node*c,bool lf){Fc*f=s->f,*g=F->fc;int n=c->n-1;if(F->p||n!=F->npar||F->rest||f->nid+g->nid>250)return 0;
 if(lf){if(c->op>6||F->argc<F->id)return 0;F->argc-=F->id;}else if(c->op>=40)return 0;
 Cp cp={.f=f,.caps=F->a,.by=f->nid,.own=F->line>>LNB,.dep=c->op+1};
 if(!lf&&(F->fl&NF_GC)&&c->op<=4){int oal=vm->an_line;vm->an_line=F->line;int x=ctxnew(f,0,c->line);vm->an_line=oal;if(x)cp.own=x;}
 f->nid+=g->nid;Node**in=anew((size_t)(n+1)*sizeof*in);int*ids=anew((size_t)(n+1)*sizeof*ids);for(int i=0;i<n;i++)in[i]=barg(s,ids[i]=F->ids[i]+cp.by,c->a[i+1]);
 return chain(in,ids,n,pass(s,ncopy(&cp,F->body)));}
/* a call whose head is a parameter known to be the global h names: what an_ makes of a call by that name */
NI static Node*gname(Ps*s,Node*h,Node*c){Node*r=tcall(s,h,c);if(r)return r;r=closed(h->id,c->a+1,c->n-1);return r?pass(s,r):0;}
/* Can calling h do more than give a value or raise? h: a function where the pass stands, or in the body of a fn whose captures are caps (0: no fn) */
static bool quiet(Ps*s,Node**caps,Node*n,int d);
static bool quietf(Ps*s,Node**caps,Node*h,int d){if(d>20)return false;if(h->k==N_CAP){if(!caps||h->id<0)return false;h=caps[h->id];}else if(caps&&h->k!=N_GLOBAL)return false; /* a local of that fn: not known here */
 h=known(s,h);if(h->k==N_LOCAL&&s->lfn&&s->lfn[h->id])h=s->lfn[h->id];if(h->k==N_FN)return !h->rest&&quiet(s,h->a,h->body,d+1);if(h->k!=N_GLOBAL)return false;
 int g=h->id;if(vm->gl[g].closed)return IS(vm->gl[g].v,T_NATIVE)&&!(((Native*)OBJ(vm->gl[g].v))->fl&4);if(!vm->gl[g].std||vm->gl[g].macro)return false;
 static const char*ok[]={"not=","inc","dec","odd?","even?","zero?","pos?","neg?","first","second","last","nil?","empty?","identity","abs",0};for(int j=0;ok[j];j++)if(!strcmp(ok[j],nm(vm->gl[g].sym)))return true;return false;}
static bool quiet(Ps*s,Node**caps,Node*n,int d){int i=0;switch(n->k){case N_CONST:case N_LOCAL:case N_CAP:case N_GLOBAL:return true;case N_IF:if(n->a[0]->k==N_GUARD)return false;break;
  case N_LET:case N_DO:case N_PRIM:case N_VEC:break;case N_NAT:if(((Native*)OBJ(n->v))->fl&4)return false;break;
  case N_CALL:if(n->a[0]->k==N_CONST?!ISKW(n->a[0]->v):!quietf(s,caps,n->a[0],d))return false;i=1;break;default:return false;}
 for(;i<n->n;i++)if(!quiet(s,caps,n->a[i],d))return false;return true;}
/* the loop (reduce f i (range n)) is, as a template; no global holds it */
NI static Tm*rngtm(void){if(vm->rngt)return vm->rngt;const char*src="(fn [f init n] (%loop [i 0 acc init] (if (< i n) (%recur (+ i 1) (f acc i)) acc)))";Rd r={src,src+strlen(src),0};V x=rd(&r);
 Fc*f=anew(sizeof*f);memset(f,0,sizeof*f);bool ob=vm->booting;int oal=vm->an_line;vm->booting=true;vm->an_line=0;Node*q=fnform(f,x,1,NIL,false);vm->booting=ob;vm->an_line=oal;vm->rngt=tmsave(q,"",0);immortal(x);return vm->rngt;}
static bool isnat(Node*n,const char*z,int k);
static bool isemptylit(Node*n){return (n->k==N_VEC&&!n->n)||(n->k==N_CONST&&IS(n->v,T_VEC)&&!OBJ(n->v)->n);}
/* Can a (reduce G [] xs) produced by eager (for ...) be fused into an outer (reduce F init ...)?
   G's accumulator acc may only appear as a tail return, as the first arg of (conj acc expr), or as init of a nested such reduce. */
static bool forchk(Ps*s,Node**caps,Node*n,int acc,int d){if(d>8)return false;
 if(n->k==N_LOCAL)return n->id==acc;
 if(n->k==N_LET)return !nrefs(n->a[0],acc)&&quiet(s,caps,n->a[0],0)&&forchk(s,caps,n->a[1],acc,d);
 if(n->k==N_IF&&n->n==3&&n->a[0]->k!=N_GUARD)return !nrefs(n->a[0],acc)&&quiet(s,caps,n->a[0],0)&&forchk(s,caps,n->a[1],acc,d)&&forchk(s,caps,n->a[2],acc,d);
 if(isnat(n,"conj",2))return n->a[0]->k==N_LOCAL&&n->a[0]->id==acc&&!nrefs(n->a[1],acc)&&quiet(s,caps,n->a[1],0);
 if(n->k==N_CALL&&n->n==4&&!(n->fl&NF_COLD)&&n->a[0]->k==N_GLOBAL&&vm->gl[n->a[0]->id].std&&!strcmp(nm(vm->gl[n->a[0]->id].sym),"reduce")&&n->a[2]->k==N_LOCAL&&n->a[2]->id==acc&&!nrefs(n->a[3],acc)&&quiet(s,caps,n->a[3],0)){
  Node*g=n->a[1];if(g->k!=N_FN||g->p||g->rest||g->npar!=2||!(g->fl&NF_SIMPLE))return false;
  for(int i=0;i<g->n;i++)if(nrefs(g->a[i],acc))return false;
  return forchk(s,0,g->body,g->ids[0],d+1);}
 return false;}
static Node*forfn(Node*G,Node*F,int ln);
static Node*forrew(Node*n,int acc,int fcap,int ln){
 if(n->k==N_LOCAL)return n;
 if(n->k==N_LET){Node*l=ndi(N_LET,n->id,n->line);l->n=2;l->a=anew(2*sizeof(Node*));l->a[0]=n->a[0];l->a[1]=forrew(n->a[1],acc,fcap,ln);return l;}
 if(n->k==N_IF){Node*y=nd(N_IF,3,n->line);y->a[0]=n->a[0];y->a[1]=forrew(n->a[1],acc,fcap,ln);y->a[2]=forrew(n->a[2],acc,fcap,ln);return y;}
 if(isnat(n,"conj",2)){Node*c=nd(N_CALL,3,n->line);c->a[0]=ndi(N_CAP,fcap,ln);c->a[1]=n->a[0];c->a[2]=n->a[1];return c;}
 Node*c=nd(N_CALL,4,n->line);c->op=n->op;c->a[0]=n->a[0];c->a[1]=forfn(n->a[1],ndi(N_CAP,fcap,ln),ln);c->a[2]=n->a[2];c->a[3]=n->a[3];return c;}
static Node*forfn(Node*G,Node*F,int ln){Node*L=nd(N_FN,G->n+1,ln);for(int i=0;i<G->n;i++)L->a[i]=G->a[i];L->a[G->n]=F;
 L->fc=anew(sizeof(Fc));*L->fc=*G->fc;L->npar=2;L->ids=G->ids;L->fl=(u8)(G->fl|NF_SIMPLE|NF_SUB|NF_SYN);L->body=forrew(G->body,G->ids[0],G->n,ln);return L;}
/* (reduce f i c) where c is (map g c2), (filter p c2), (remove p c2), those nested, or at the end (range n): one loop over the innermost collection, no vector
   in between. The stages become one fn the pass makes, (fn [z y] (f z (g y))) with f and g as its captures, given to reduce's own template, which copies it
   where it calls f. Stages run item by item then, so only when none of the functions can do more than raise (quiet). */
NI static Node*fuse(Ps*s,Node*h,Node*c){if(c->n!=4||!vm->gl[h->id].std||strcmp(nm(vm->gl[h->id].sym),"reduce"))return 0;int ln=c->line,ns=0,k[8],pid=-1;Node*F=known(s,c->a[1]),*st[8],*C=c->a[3],*P=0;bool cd=c->fl&NF_COLD;if(cd&&F->k!=N_FN)return 0;
 if(!((F->k==N_FN&&(F->fl&NF_SIMPLE))||(F->k==N_GLOBAL&&!vm->gl[F->id].macro&&!impn(F->id))||(F->k==N_LOCAL&&s->lfn&&s->lfn[F->id])))return 0;bool pf=quietf(s,0,F,0),rng=false,forf=false;
 for(;;){if(cd)break;if(C->k==N_LOCAL&&s->sub&&s->sub[C->id]&&has(&s->mv,C->id)){if(P)break;pid=C->id;P=C=s->sub[pid];} /* an argument put where a copied function reads it: looked through, once */
  if(C->k!=N_CALL||C->a[0]->k!=N_GLOBAL||(C->fl&NF_COLD)||!vm->gl[C->a[0]->id].std)break;const char*z=nm(vm->gl[C->a[0]->id].sym);if(C->n==2&&!strcmp(z,"range")){rng=true;break;}
  int kk=!strcmp(z,"map")?1:!strcmp(z,"filter")?2:!strcmp(z,"remove")?3:0;if(!kk||C->n!=3||ns==8||!pf||!vm->gl[C->a[0]->id].tm)break;Node*g=known(s,C->a[1]);
  if(!((g->k==N_FN&&(g->fl&NF_SIMPLE))||(g->k==N_GLOBAL&&!vm->gl[g->id].macro&&!impn(g->id))||(g->k==N_LOCAL&&s->lfn&&s->lfn[g->id]))||!quietf(s,0,g,0))break;k[ns]=kk;st[ns++]=g;C=C->a[2];}
 if(!cd&&!rng&&pf&&vm->nocopy<2&&vm->gl[h->id].tm&&pristine(h->id)&&C->k==N_CALL&&C->n==4&&!(C->fl&NF_COLD)&&C->a[0]->k==N_GLOBAL&&C->a[0]->id==h->id&&isemptylit(C->a[2])){
  Node*G=known(s,C->a[1]);if(G->k==N_FN&&!G->p&&!G->rest&&G->npar==2&&(G->fl&NF_SIMPLE)&&forchk(s,G->a,G->body,G->ids[0],0))forf=true;}
 if(!ns&&!rng&&!forf){s->force=true;return tcall(s,h,c);} /* the collection goes where reduce reads it, first of all: no local for it */
 if(ns){int in[8],out[8],cu=1,nid=2;for(int j=ns-1;j>=0;j--){in[j]=cu;if(k[j]==1)cu=nid++;out[j]=cu;} /* locals of the fn: 0 the sum so far, 1 the item, then what each map gives */
  Node*b=nd(N_CALL,3,ln);b->op=c->op;b->a[0]=ndi(N_CAP,0,ln);b->a[1]=ndi(N_LOCAL,0,ln);b->a[2]=ndi(N_LOCAL,out[0],ln);
  for(int j=0;j<ns;j++){Node*q=nd(N_CALL,2,ln);q->op=c->op;q->a[0]=ndi(N_CAP,j+1,ln);q->a[1]=ndi(N_LOCAL,in[j],ln);
   if(k[j]==1){Node*l=ndi(N_LET,out[j],ln);l->n=2;l->a=anew(2*sizeof(Node*));l->a[0]=q;l->a[1]=b;b=l;}else{Node*y=nd(N_IF,3,ln);y->a[0]=q;y->a[k[j]==2?1:2]=b;y->a[k[j]==2?2:1]=ndi(N_LOCAL,0,ln);b=y;}}
  Node*L=nd(N_FN,ns+1,ln);L->a[0]=F;for(int j=0;j<ns;j++)L->a[j+1]=st[j];L->fc=anew(sizeof(Fc));memset(L->fc,0,sizeof(Fc));L->fc->nid=nid;L->body=b;L->npar=2;L->ids=anew(2*sizeof(int));L->ids[0]=0;L->ids[1]=1;L->fl|=NF_SIMPLE|NF_SUB|NF_SYN;F=L;}
 if(forf){Node*G=known(s,C->a[1]);F=forfn(G,F,ln);C=C->a[3];if(C->k==N_CALL&&C->n==2&&!(C->fl&NF_COLD)&&C->a[0]->k==N_GLOBAL&&vm->gl[C->a[0]->id].std&&!strcmp(nm(vm->gl[C->a[0]->id].sym),"range"))rng=true;}
 Node*x=nd(N_CALL,4,ln);x->op=c->op;x->a[0]=c->a[0];x->a[1]=F;x->a[2]=c->a[2];x->a[3]=rng?C->a[1]:C;
 if(P){s->sub[pid]=0;del(&s->mv,pid);}if(rng)s->tm=rngtm();s->force=!rng;Node*r=tcall(s,h,x);if(!r&&P){s->sub[pid]=P;add(&s->mv,pid);}return r;}
NI static Node*incall(Ps*s,Node*n){Node*h=known(s,n->a[0]),*r=0;bool sub=h!=n->a[0]||(h->fl&NF_SUB);
 if(h->k==N_GLOBAL){if(!(r=fuse(s,h,n)))r=sub?gname(s,h,n):tcall(s,h,n);}
 else if(h->k==N_FN&&(h->fl&NF_SIMPLE)&&sub)r=fcall(s,h,n,false);
 else if(h->k==N_LOCAL&&s->lfn&&s->lfn[h->id])r=fcall(s,s->lfn[h->id],n,s->lfn[h->id]->id);
 if(r&&!r->line)r->line=n->line;return r;} /* what stands for the call has its line: gen reads there whether the call was in tail position */
/* Items given, not a vector of them (PLAN Revision 31): mapcat's loop binds what the function gave and puts its items
   after the ones so far. When that value is a vector written out, behind lets and ifs, the items are put there one by
   one and no vector is made: (mapcat (fn [r] [(count r) (first r)]) c). catn counts the names it needs, -1: not that. */
static bool isnat(Node*n,const char*z,int k){return n->k==N_NAT&&n->n==k&&!strcmp(((Native*)OBJ(n->v))->name,z);}
static int catn(Node*v){if(v->k==N_VEC)return v->n<=8?v->n:-1;if(v->k==N_LET)return catn(v->a[1]);if(v->k==N_IF&&v->n==3&&v->a[0]->k!=N_GUARD){int a=catn(v->a[1]),b=catn(v->a[2]);return a<0||b<0?-1:a+b;}return -1;}
static Node*catv(Fc*f,Node*v,int acc,V cj){if(v->k==N_LET){v->a[1]=catv(f,v->a[1],acc,cj);return v;}if(v->k==N_IF){v->a[1]=catv(f,v->a[1],acc,cj);v->a[2]=catv(f,v->a[2],acc,cj);return v;}
 Node*r=nd(N_LOCAL,0,v->line);r->id=acc;int id=f->nid;for(int i=0;i<v->n;i++){Node*c=nd(N_NAT,2,v->line),*x=v->a[i];c->v=cj;c->a[0]=r;if(x->k!=N_LOCAL&&x->k!=N_CONST){x=nd(N_LOCAL,0,v->line);x->id=id+i;}c->a[1]=x;r=c;}
 for(int i=v->n-1;i>=0;i--)if(v->a[i]->k!=N_LOCAL&&v->a[i]->k!=N_CONST){Node*l=nd(N_LET,2,v->line);l->id=id+i;l->a[0]=v->a[i];l->a[1]=r;r=l;}f->nid+=v->n;return r;}
static Node*catlet(Fc*f,Node*n){Node*b=n->a[1],*t,*i;int c,g;if(b->k!=N_IF||b->n!=3||!isnat(t=b->a[0],"vector?",1)||t->a[0]->k!=N_LOCAL||t->a[0]->id!=n->id||!isnat(i=b->a[1],"%into",2)||i->a[0]->k!=N_LOCAL||i->a[0]->id==n->id||i->a[1]->k!=N_LOCAL||i->a[1]->id!=n->id)return n;
 if((c=catn(n->a[0]))<0||f->nid+c>240||(g=gfind(SYM("conj")))<0||!IS(vm->gl[g].v,T_NATIVE)||strcmp(((Native*)OBJ(vm->gl[g].v))->name,"conj"))return n;return catv(f,n->a[0],i->a[0]->id,vm->gl[g].v);}
static Node*pass(Ps*s,Node*n){switch(n->k){
  case N_LOCAL:{Node*r=s->sub?s->sub[n->id]:0;if(!r)return n;if(has(&s->mv,n->id)){s->sub[n->id]=0;del(&s->mv,n->id);return pass(s,r);}return pass(s,subval(s,r,false));}
  case N_CONST:case N_CAP:case N_GLOBAL:case N_GUARD:return n;
  case N_LET:{Node*a=n->a[0]=pass(s,n->a[0]),*F=a->k==N_FN?(a->id||(a->fl&NF_SUB&&a->fl&NF_SIMPLE)?a:0):a->k==N_LOCAL&&s->lfn?s->lfn[a->id]:0;if(F){psenv(s);s->lfn[n->id]=F;} /* a fn the let binds, or another name for one */
   n->a[1]=pass(s,n->a[1]);return F&&!nrefs(n->a[1],n->id)?n->a[1]:catlet(s->f,n);} /* every use became the fn's body: no closure is made, as when analysis copied them all */
  case N_IF:if(n->a[0]->k==N_GUARD){n->a[1]=pass(s,n->a[1]);return n;}break;
  case N_LOOP:s->lp++;for(int i=0;i<n->n;i++)n->a[i]=pass(s,n->a[i]);s->lp--;return n;
  case N_CALL:{Node*r=!(n->fl&NF_COLD)?incall(s,n):n->a[0]->k==N_GLOBAL?fuse(s,n->a[0],n):0;if(r)return r;}break;} /* behind a guard, reduce with a fn literal is still a loop: it needs no guard of its own, and a closure there made built 2015d18 4.5% slower */
 for(int i=0;i<n->n;i++)n->a[i]=pass(s,n->a[i]);return n;}
static V mktag(V t,V v){Cache*c=(Cache*)mk(sizeof(Cache),T_TAGD,0,0);c->f=t;c->v=v;return PTR(c);}
static bool islit(V x){if(!IS(x,T_VEC))return false;if(OBJ(x)->flag>1)return true;for(u32 i=0;i<OBJ(x)->n;i++)if(islit(VEC(x)->d[i]))return true;return false;}
static V data(V x){DEEP();if(!islit(x)){inc(x);return x;}Vec*v=VEC(x);if(v->o.flag==2){V m=PTR(mknew(0,4));for(u32 i=1;i+1<v->o.n;i+=2)m=mset(m,data(v->d[i]),data(v->d[i+1]));return m;}
 if(v->o.flag==3){V t=VEC(v->d[1])->d[1];return mktag(t,data(v->d[2]));}
 if(v->o.flag==4){V m=PTR(mknew(0,4));OBJ(m)->flag=1;for(u32 i=1;i<v->o.n;i++){V k=data(v->d[i]);inc(k);m=mset(m,k,k);}return m;}Vec*w=mkvec(v->o.n);w->o.flag=v->o.flag;for(u32 i=0;i<v->o.n;i++)w->d[i]=data(v->d[i]);return PTR(w);}
static Node*an_(Fc*f,V x,bool tail);
/* the files imported: their text (kept, since code compiled from it points into it), to name them in errors; and where
   an error was found while compiling one (the error is shown after the import has put the program's text back) */
static const char*srcname(const char*s){for(int i=0;i<vm->nsrcs;i++)if(vm->srcs[i].s==s)return vm->srcs[i].name;return 0;}
static Node*an(Fc*f,V x,bool tail){int ol=vm->an_line;if(ISPTR(x)&&IS(x,T_VEC)&&OBJ(x)->flag==1&&(OBJ(x)->pad&0x7fff))vm->an_line=(vm->an_line&~LNM)|(OBJ(x)->pad&0x7fff);Node*n=an_(f,x,tail);if(n&&!n->line)n->line=vm->an_line;vm->an_line=ol;return n;}
/* (update m k inc), (update m k dec): the item is taken out, added to, and put back, with no call; behind a guard on the name, which must hold the built-in */
NI static Node*anupdate(Fc*f,V x){Vec*v=VEC(x);int n=(int)OBJ(x)->n,g=-1;Node*r=node(N_UPDATE,n-1);V s=v->d[n>3?3:0];
 if(n==4&&vm->nocopy<2&&ISSYM(s)&&!isear(s)){const char*z=nm(s);int by=!strcmp(z,"inc")?1:!strcmp(z,"dec")?2:0;if(by&&(g=gfind(s))>=0&&vm->gl[g].src!=NIL&&(vm->booting||pristine(g))&&!lookup(f,s)){r->op=(u8)by;r->n=2;}else g=-1;}
 for(int i=0;i<r->n;i++)r->a[i]=an(f,v->d[i+1],false);if(g<0||vm->booting||fixedg(g))return r;
 struct Gn*G=anew(sizeof*G);G->n=1;G->g[0]=g;G->v[0]=0;Node*fb=node(N_UPDATE,3);Cp d={.f=f,.cold=true};fb->a[0]=ncopy(&d,r->a[0]);fb->a[1]=ncopy(&d,r->a[1]);fb->a[2]=node(N_GLOBAL,0);fb->a[2]->id=g;return guard(G,r,fb);} /* behind the guard the plain update, on copies of the two arguments */
/* let. A fn literal it binds within these limits is one the pass copies into its calls (fcall: id its size, argc what its copies may still add) */
NI static Node*anlet(Fc*f,V x,bool tail){Vec*b=VEC(VEC(x)->d[1]);u32 m=b->o.n/2;Sc*save=f->sc;Node**ns=anew((m+1)*sizeof*ns),*bd;bool plainly=f->nid>100;
 for(u32 i=0;i<m;i++){V q=b->d[2*i],e=b->d[2*i+1];if(!ISSYM(q))err("let binds symbols");Node*l=ns[i]=node(N_LET,2),*a=l->a[0]=an(f,e,false);l->id=newid(f,q);
  if(a->k==N_FN){a->id=0;if((a->fl&NF_SIMPLE)&&!plainly&&!isear(q)&&isfn(e)&&(a->id=fsize(e))<=80)a->argc=240;else a->id=0;}}
 bd=body(f,x,2,tail);f->sc=save;for(u32 i=m;i--;){ns[i]->a[1]=bd;bd=ns[i];}return bd;}
/* Hygiene. hmark: a macro's arguments, every symbol with bit 63. hunmark: its expansion; a symbol that still has the
   bit came from the arguments and gets back what it was, any other was written by the macro and takes the mark k of
   this expansion. Not marked: names in earmuffs (they are passed by name), and the words the compiler reads as
   syntax. hstrip: a quoted form has no marks. */
static void hbind(V s){if(!ISSYM(s))return;s=HB(s);if(s==vm->s_quote||s==vm->s_if||s==vm->s_let||s==vm->s_fn||s==vm->s_def||s==vm->s_defmacro)err("%s is a special form: it cannot be the name of a local",nm(s));}
static bool hyex(V s){const char*c=nm(s);if(isear(s)||(*c=='_'&&!c[1]))return true;s=HB(s);return s==vm->s_amp||s==vm->s_quote||s==vm->s_if||s==vm->s_let||s==vm->s_fn||s==vm->s_def||s==vm->s_defmacro||s==vm->s_catch;}
/* hmt: each marked copy and the form it copies, while one macro runs: a part of the arguments found in the expansion is
   put back as the form it was (the same object, so what is kept by a form's address, mx and cx, still finds it). */
typedef struct Hp{V c,o;}Hp;
static void hmput(V c,V o){if(2*(vm->hmn+1)>vm->hmc){u32 oc=vm->hmc;Hp*om=vm->hmt;vm->hmc=oc?oc*2:64;vm->hmt=calloc(vm->hmc,sizeof*vm->hmt);if(!vm->hmt)abort();vm->hmn=0;for(u32 i=0;i<oc;i++)if(om[i].c)hmput(om[i].c,om[i].o);free(om);}
 u32 i=mx_h(c)&(vm->hmc-1);while(vm->hmt[i].c)i=(i+1)&(vm->hmc-1);vm->hmt[i]=(Hp){c,o};vm->hmn++;}
static V hmget(V c){if(!vm->hmc)return 0;for(u32 i=mx_h(c)&(vm->hmc-1);vm->hmt[i].c;i=(i+1)&(vm->hmc-1))if(vm->hmt[i].c==c)return vm->hmt[i].o;return 0;}
static V hmark(V x){DEEP();if(ISSYM(x))return x|HM;if(!IS(x,T_VEC)&&!IS(x,T_OVEC)){inc(x);return x;}V x0=x;x=flat(x);Vec*v=VEC(x),*w=mkvec(v->o.n);w->o.flag=v->o.flag;w->o.pad=v->o.pad&0x7fff;for(u32 i=0;i<v->o.n;i++)w->d[i]=hmark(v->d[i]);hmput(PTR(w),x0);return PTR(w);}
static V hunmark(V x,u64 k,u64 hc,const char*pre,size_t pl){DEEP();
 if(ISSYM(x)){if(x&HM)return x&~HM;if(HCOL(x)==HCALL)return HB(x)|hc;if(hyex(x))return HB(x);
  if(pl){const char*c=nm(x);size_t n=strlen(c);char t[600];if(pl+n<sizeof t){memcpy(t,pre,pl);memcpy(t+pl,c,n);u64 hb=hbytes(t,pl+n);if(vm->ntabcap)for(u32 q=mix(hb)&(vm->ntabcap-1);vm->ntab[q];q=(q+1)&(vm->ntabcap-1)){Nm*m=&vm->names[vm->ntab[q]-1];if(m->n==pl+n&&!memcmp(m->s,t,pl+n)){V y=(V)((u64)(vm->ntab[q]-1)<<3|7);u32 i=(u32)(y>>3);if(i<vm->csymglob&&vm->symglob[i])x=y;break;}}}} /* a macro of a library: a name it wrote is the library's when the library has it */
  return HB(x)|k;}
 if(!IS(x,T_VEC)&&!IS(x,T_OVEC)){inc(x);return x;}{V o=hmget(x);if(o){inc(o);return o;}}x=flat(x);Vec*v=VEC(x),*w=mkvec(v->o.n);w->o.flag=v->o.flag;w->o.pad=v->o.pad&0x7fff;for(u32 i=0;i<v->o.n;i++)w->d[i]=hunmark(v->d[i],k,hc,pre,pl);return PTR(w);}
/* What a macro's function fn makes of the forms a[0..n): they are marked, the result is read (hunmark), and it is kept
   for good. hc: the mark of the call's head; name: the macro's, for a library's prefix. */
NI static V hexpand(V fn,V*a,u32 n,u64 hc,const char*name){V args[256];Hp*st=vm->hmt;u32 sn=vm->hmn,sc=vm->hmc;vm->hmt=0;vm->hmn=vm->hmc=0;if(vm->hynext>=HCALL>>HSH)err("too many macro expansions in one program (2^27)");
 for(u32 i=0;i<n;i++){args[i]=hmark(a[i]);inc(args[i]);} /* held until the expansion is read: a copy the macro alone held could be changed in place, or its address given to a form the macro makes */
 vm->in_macro++;V e=call(fn,args,(int)n);vm->in_macro--;const char*sl=strrchr(name,'/');V e2=hunmark(e,vm->hynext++<<HSH,hc,name,sl&&sl>name?(size_t)(sl-name+1):0);dec(e);
 for(u32 i=0;i<n;i++)dec(args[i]);free(vm->hmt);vm->hmt=st;vm->hmn=sn;vm->hmc=sc;return immortal(e2);}
static bool hmarked(V x){if(ISSYM(x))return x!=HB(x);if(!IS(x,T_VEC))return false;for(u32 i=0;i<OBJ(x)->n;i++)if(hmarked(VEC(x)->d[i]))return true;return false;}
static V hstrip(V x){DEEP();if(ISSYM(x))return HB(x);if(!IS(x,T_VEC)||!hmarked(x)){inc(x);return x;}Vec*v=VEC(x),*w=mkvec(v->o.n);w->o.flag=v->o.flag;w->o.pad=v->o.pad;for(u32 i=0;i<v->o.n;i++)w->d[i]=hstrip(v->d[i]);return PTR(w);}
static Node*an_(Fc*f,V x,bool tail){DEEP();x=flat(x);
 if(ISSYM(x)){Node*l=lookup(f,x);if(l)return l;V x0=x;x=HB(x);
  if(UN(isear(x))){if(vm->imp.probe){imp_need(x);return konst(NIL);}if(vm->io_vis){V h=hostget(x);if(h!=NIL)return konst(h);}
   {const char*h=earhint(x);if(h)err("%s is not given here: Lunula has no global %s; %s",nm(x),nm(x),h);}
   {V h=hostget(x);bool hh=h!=NIL;dec(h);char w[400]="";if(vm->imp_wrapping)snprintf(w,sizeof w,". %s is named as a value here, so it is given the %s in scope here; to have whoever calls it give it, take %s as a parameter, (fn [%s ...] ...), and pass it",nm(vm->imp_wrapping),nm(x),nm(x),nm(x));vm->imp_wrapping=0;
    err("%s is not given here. It is an argument passed for you: bind it, as in (let [%s ...] ...)%s%s",nm(x),nm(x),hh?". The host gives it to a program's top level and main, but not to a library's top level: a library's functions take it from their callers":"",w);}}
  int g=gfind(x);
  if(g>=0&&impn(g)&&!vm->gl[g].macro){ /* named as a value: a function that has been given its *names* here */
   V ia=SYM("%imp-args"),fv=SYM("%imp-fn");V y=list(2,SYM("apply")|HGLOB,fv);Vec*iv=VEC(vm->gl[g].imp);for(u32 i=0;i<iv->o.n;i++)y=vpush(y,iv->d[i]);y=vpush(y,ia);
   V ps=PTR(mkvec(0));ps=vpush(vpush(ps,vm->s_amp),ia);V bs=PTR(mkvec(0));bs=vpush(vpush(bs,fv),list(2,SYM("%gref"),x)); /* the function as it is now: (def f (memoize f)) keeps the old f */
   V ow=vm->imp_wrapping;vm->imp_wrapping=x;Node*wr=an(f,immortal(list(3,vm->s_let,bs,list(3,vm->s_fn,ps,y))),false);vm->imp_wrapping=ow;return wr;}
  if(g>=0)imp_use(g);if(CHK&&!vm->lax&&(g<0||(vm->gl[g].v==HOLE&&!vm->gl[g].declared))){vm->hyundef=x0;chk_say(CHKLINE,"undefined: %s",nm(x));}if(g<0&&(vm->defsonly||vm->lax))g=gslot(x);if(g<0||(vm->gl[g].v==HOLE&&!vm->gl[g].declared&&!vm->defsonly&&!vm->lax)){vm->hyundef=x0;err("undefined: %s",nm(x));}Node*n=node(N_GLOBAL,0);n->id=g;return n;}
 if(!IS(x,T_VEC)){inc(x);return konst(immortal(x));}
 Vec*v=VEC(x);u32 n=v->o.n;
 if(!v->o.flag){Node*r=node(N_VEC,n);for(u32 i=0;i<n;i++)r->a[i]=an(f,v->d[i],false);return r;}
 if(!n){inc(x);return konst(immortal(x));}
 V h=v->d[0];bool hg=false;if(ISSYM(h)&&h!=HB(h)&&!lookup(f,h)){h=HB(h);hg=true;} /* written by a macro and not a local of its own: the global, special form or macro */
 /* ((fn name [params] body) args), where name is only called in tail position: a loop, no closure. Tried, and undone
    if the body uses the name any other way */
 if(IS(h,T_VEC)&&OBJ(h)->flag==1&&OBJ(h)->n>=4&&VEC(h)->d[0]==vm->s_fn&&ISSYM(VEC(h)->d[1])&&IS(VEC(h)->d[2],T_VEC)&&OBJ(VEC(h)->d[2])->n==n-1&&!lookup(f,vm->s_fn)){
  Vec*fv=VEC(h),*ps=VEC(fv->d[2]);bool ok=true;for(u32 j=0;j<ps->o.n;j++)if(!ISSYM(ps->d[j])||ps->d[j]==vm->s_amp||HB(ps->d[j])==SYM("%argc"))ok=false;
  if(ok){V lb=PTR(mkvec(0));for(u32 j=0;j<ps->o.n;j++){inc(ps->d[j]);inc(v->d[j+1]);lb=vpush(vpush(lb,ps->d[j]),v->d[j+1]);}V y=list(2,vm->s_loop,lb);for(u32 j=3;j<fv->o.n;j++){inc(fv->d[j]);y=vpush(y,fv->d[j]);}immortal(y);
   if(f->ninl<32){int lv=f->ninl,nid=f->nid;V sp=f->inlpend,sf=f->inlform;f->inlpend=fv->d[1];f->inlform=y;Node*r=an(f,y,tail);f->inlpend=sp;f->inlform=sf;bool bad=f->ninl>lv&&f->inlb[lv];f->ninl=lv;if(!bad)return r;f->nid=nid;}}}
 if(tail&&f->ninl&&h==f->inln[f->ninl-1]&&f->loop==f->inll[f->ninl-1]&&(int)n-1==f->loop->n-1&&!shadowed(f,h)){Node*r=node(N_RECUR,n-1);r->loop=f->loop;Node*ol=f->loop;f->loop=0;for(u32 i=1;i<n;i++)r->a[i-1]=an(f,v->d[i],false);f->loop=ol;return r;}
 if(tail&&f->selfloop&&h==f->self&&f->loop==f->selfloop&&(int)n-1==f->loop->n-1&&!shadowed(f,h)){Node*r=node(N_RECUR,n-1);r->loop=f->loop;Node*ol=f->loop;f->loop=0;for(u32 i=1;i<n;i++)r->a[i-1]=an(f,v->d[i],false);f->loop=ol;return r;}
 if(ISSYM(h)&&x!=vm->imp_skip&&(hg||!lookup(f,h))&&!isear(h)){
  if(h==SYM("%lax")){if(n!=2)err("%%lax takes a form");bool ol=vm->lax;vm->lax=true;Node*r=an(f,v->d[1],tail);vm->lax=ol;return r;} /* what a test expects: a name that is not defined is an error when it runs, as it may be a value as printed */
  if(h==SYM("%gref")){if(n!=2||!ISSYM(v->d[1]))err("%%gref takes a name");int g=gfind(v->d[1]);if(g<0)err("undefined: %s",nm(v->d[1]));imp_use(g);Node*r=node(N_GLOBAL,0);r->id=g;return r;}
  int g=gfind(h);if(g>=0){imp_use(g);if(impn(g)&&!vm->gl[g].macro){ /* a call: pass the callee its *names*, from here */
   V y=list(1,list(2,SYM("%gref"),h));Vec*iv=VEC(vm->gl[g].imp);for(u32 i=0;i<iv->o.n;i++)y=vpush(y,iv->d[i]);for(u32 i=1;i<n;i++){inc(v->d[i]);y=vpush(y,v->d[i]);}
   immortal(y);V os=vm->imp_skip;vm->imp_skip=y;Node*r=an(f,y,tail);vm->imp_skip=os;return r;}}}
 if(ISSYM(h)&&(hg||!lookup(f,h))){
  if(h==vm->s_quote){if(n!=2)err("quote takes one form");V q_=hstrip(v->d[1]);Node*r_=konst(immortal(data(q_)));dec(q_);return r_;}
  if(h==vm->s_if){if(n<3||n>4)err("if takes 2 or 3 forms");Node*r=node(N_IF,3);r->a[0]=an(f,v->d[1],false);r->a[1]=an(f,v->d[2],tail);r->a[2]=n>3?an(f,v->d[3],tail):konst(NIL);return r;}
  if(h==vm->s_fn)return fnform(f,x,1,NIL,false);
  if(h==vm->s_def&&n==3&&isear(v->d[1]))err("%s names an argument passed for you, not a global: bind it with (let [%s ...] ...)",nm(v->d[1]),nm(v->d[1]));
  if(h==vm->s_def&&x!=vm->imp_defskip&&!vm->no_imp&&!vm->imp.probe&&n==3&&ISSYM(v->d[1])&&!f->up&&!f->sc&&!isfnf(v->d[2])){int g=gfind(v->d[1]);
   if(g>=0&&impn(g)&&mentions(v->d[2],v->d[1])){ /* (def f (memoize f)) where f takes *names*: the new f takes the same ones, so the
     calls already compiled (f's own, inside it) still fit; it is the value made here, with the names in scope here */
    char t[160];snprintf(t,sizeof t,"%s%%self",nm(v->d[1]));V w=SYM(t),a=SYM("%self-args");inc(v->d[2]);V body=list(1,vm->s_do|HGLOB);Vec*iv=VEC(vm->gl[g].imp);
    for(u32 i=0;i<iv->o.n;i++){inc(iv->d[i]);body=vpush(body,iv->d[i]);}body=vpush(body,list(3,SYM("apply")|HGLOB,w,a));
    V ps=PTR(mkvec(0));ps=vpush(vpush(ps,vm->s_amp),a);V y=list(3,vm->s_do|HGLOB,list(3,vm->s_def,w,v->d[2]),list(3,vm->s_def,v->d[1],list(3,vm->s_fn,ps,body)));return an(f,immortal(y),tail);}}
  if(h==vm->s_def&&x!=vm->imp_defskip&&!vm->no_imp&&!vm->imp.probe&&n==3&&ISSYM(v->d[1])&&!f->up&&!f->sc&&isfnf(v->d[2]))return imp_def(f,x,tail);
  if(h==vm->s_def){for(Fc*u=f;u;u=u->up)if(u->inrest)err("def does not belong in a handle whose clause resumes k");if(!top(f))err("def belongs at top level; let makes local names");if(n!=3||!ISSYM(v->d[1]))err("def takes a name and a value");int g=gslot(v->d[1]);vm->gl[g].declared=true;if(UN(vm->watch!=0))watched(vm->gl[g].sym);if(CHK)chk_call(g,-1);if(vm->gl[g].closed)err("%s is closed and cannot be redefined",nm(v->d[1]));if(!vm->booting&&(vm->gl[g].std||vm->gl[g].lazy!=NIL)&&*nm(vm->gl[g].sym)!='%'&&prelude_uses(vm->gl[g].sym))err("%s is built in and cannot be redefined: choose another name (the built-in functions that call it would change too)",nm(v->d[1]));bool unimp=x!=vm->imp_defskip&&impn(g); /* no longer a fn that takes *names*: its callers are compiled again (after the value, which may name the old one) */vm->gl[g].std=vm->booting;vm->gl[g].src=NIL;vm->gl[g].tm=0;Node*r=node(N_DEF,1);r->id=g;
   vm->gl[g].srcp=0;bool gc_=!vm->booting&&!vm->nocopy&&!vm->no_imp&&!f->up&&!f->sc&&gcopyable(v->d[2],v->d[1]);
   if(vm->booting)for(int i=0;inl[i];i++)if(!strcmp(inl[i],nm(v->d[1]))&&IS(v->d[2],T_VEC)&&OBJ(v->d[2])->flag==1&&OBJ(v->d[2])->n==3&&VEC(v->d[2])->d[0]==vm->s_fn&&IS(VEC(v->d[2])->d[1],T_VEC)){ /* a variadic one too: inlined when called with only its fixed arguments */inc(v->d[2]);vm->gl[g].src=immortal(v->d[2]);}
   V e=v->d[2];if(IS(e,T_VEC)&&OBJ(e)->flag==1&&OBJ(e)->n&&VEC(e)->d[0]==vm->s_fn&&!f->up&&!f->sc){Node*q=fnform(f,e,1,NIL,false);q->v=v->d[1];r->a[0]=q;if(vm->gl[g].src!=NIL?vm->nocopy<2:gc_)vm->gl[g].tm=tmsave(q,nm(v->d[1]),gc_?fsize(e):0);}else r->a[0]=an(f,e,false);if(unimp){vm->gl[g].imp=0;imp_mark(g);}return r;}
  if(h==vm->s_defmacro){if(n<4||!ISSYM(v->d[1]))err("defmacro takes name, params, body");u32 i0=2;if(IS(v->d[2],T_STR)&&n>4){i0=3;if(!vm->docs)vm->docs=immortal(PTR(mknew(0,4)));OBJ(vm->docs)->rc-=IMMORTAL;inc(v->d[2]);vm->docs=mset(vm->docs,v->d[1],v->d[2]);OBJ(vm->docs)->rc+=IMMORTAL;} /* a docstring */
  V l=list(3,vm->s_def,v->d[1],NIL);V fnf=list(1,vm->s_fn);for(u32 i=i0;i<n;i++){inc(v->d[i]);fnf=vpush(fnf,v->d[i]);}VEC(l)->d[2]=fnf;bool onm=vm->no_imp;vm->no_imp=true;Node*r=an(f,l,false);vm->no_imp=onm;r->op=1;r->v=0;int g=gfind(v->d[1]);vm->gl[g].src=NIL;dec(l);return r;}
  if(h==vm->s_let||h==vm->s_loop){if(n<2||!IS(v->d[1],T_VEC)||OBJ(v->d[1])->n&1)err("%s needs a vector of pairs",nm(h));if(h==vm->s_let&&!OBJ(v->d[1])->n)return body(f,x,2,tail);Vec*b=VEC(v->d[1]);u32 m=b->o.n/2;Sc*save=f->sc;
   if(patterned(b,2)){V nb=PTR(mkvec(0)),bs_=PTR(mkvec(0));for(u32 i=0;i<m;i++){V q=b->d[2*i],e=b->d[2*i+1];inc(e);if(h==vm->s_let){nb=destruct(q,e,nb);continue;}if(ISSYM(q)){nb=vpush(nb,q);nb=vpush(nb,e);}else{char t[32];snprintf(t,32,"l__%lld",(long long)vm->gsn++);V s=SYM(t);nb=vpush(nb,s);nb=vpush(nb,e);bs_=destruct(q,s,bs_);}}
    V y=h==vm->s_let?bodylet(x,2,nb):list(3,vm->s_loop,nb,bodylet(x,2,bs_));if(h==vm->s_let)dec(bs_);Node*r=an(f,y,tail);dec(y);return r;}
    if(h==vm->s_let)return anlet(f,x,tail);
   Node*l=node(N_LOOP,m+1);l->id=f->nid;Node**in=l->a;
   // loop inits see only earlier loop names; ids are consecutive, so reserve them after analysing inits
   V*tmpn=anew((m+1)*8);for(u32 i=0;i<m;i++){if(!ISSYM(b->d[2*i]))err("loop binds symbols");tmpn[i]=b->d[2*i];in[i]=an(f,b->d[2*i+1],false);}
   l->id=f->nid;for(u32 i=0;i<m;i++)newid(f,tmpn[i]);if(f->wantself){f->wantself=false;f->selfloop=l;}if(f->inlpend&&f->inlform==x){f->inln[f->ninl]=f->inlpend;f->inlat[f->ninl]=f->sc;f->inll[f->ninl]=l;f->inlb[f->ninl++]=false;f->inlpend=0;f->inlform=0;}Node*ol=f->loop;f->loop=l;l->a[m]=body(f,x,2,true);l->op=tail;f->loop=ol;f->sc=save;return l;}
  if(h==vm->s_recur||h==SYM("recur")){if(!f->loop)err("recur: not inside a loop, or a fn with fixed parameters");if(!tail)err("recur: not in tail position; it must be the last thing its loop or fn does");if((int)n-1!=f->loop->n-1){V y=recurimp(f,v,n);if(y)return an(f,y,tail);err("recur: expected %d args, got %d",f->loop->n-1,n-1);}Node*r=node(N_RECUR,n-1);r->loop=f->loop;Node*ol=f->loop;f->loop=0;for(u32 i=1;i<n;i++)r->a[i-1]=an(f,v->d[i],false);f->loop=ol;return r;}
  if(h==SYM("loop"))return an(f,loopform(v,n),tail);
  if(h==vm->s_set||h==SYM("set!"))err("set!: names do not change in Lunula. Bind a new name with let, rebind loop names with recur, or keep state with (hold v (fn [*n*] body)) and swap!");
  if(h==vm->s_handle){V y=hraise(x);if(y){Node*r=an(f,y,tail);dec(y);return r;}return lift(f,x,false);}
  if(h==vm->s_try)return lift(f,x,false);
  if(h==vm->s_defop){if(n!=3||!ISSYM(v->d[1])||!IS(v->d[2],T_VEC)||OBJ(v->d[2])->flag)err("%defop takes a name and a parameter vector");int g=gslot(v->d[1]);if(vm->gl[g].closed)err("%s cannot be redefined",nm(v->d[1]));Ques*o=(Ques*)mk(sizeof(Ques),T_OP,g,0);o->sym=v->d[1];o->np=OBJ(v->d[2])->n;o->host=0;o->uhost=0;Node*r=node(N_DEF,1);r->id=g;r->a[0]=konst(immortal(PTR(o)));return r;}
  if(n==2&&ISSYM(h)&&!strcmp(nm(h),"memoize")){int g=gfind(h);V a=flat(v->d[1]);if(g>=0&&(vm->gl[g].std||vm->gl[g].lazy!=NIL)&&IS(a,T_VEC)&&OBJ(a)->flag==1&&OBJ(a)->n>=4&&VEC(a)->d[0]==vm->s_fn&&ISSYM(VEC(a)->d[1])&&IS(VEC(a)->d[2],T_VEC)&&!OBJ(VEC(a)->d[2])->flag){
   /* (memoize (fn self [x] ... (self y))): the self calls go through the cache. (%memo-self (fn [%me x] (let [self %me] ...))), where %memo-self passes the memoized function itself */
   Vec*q=VEC(a);V me=SYM("%memo-me");V ps=PTR(mkvec(0));ps=vpush(ps,me);Vec*op=VEC(q->d[2]);for(u32 i=0;i<op->o.n;i++){inc(op->d[i]);ps=vpush(ps,op->d[i]);}
   V bv=PTR(mkvec(0));bv=vpush(bv,q->d[1]);bv=vpush(bv,me);V lt=list(2,vm->s_let,bv);for(u32 i=3;i<q->o.n;i++){inc(q->d[i]);lt=vpush(lt,q->d[i]);}
   V y=immortal(list(2,SYM("%memo-self")|HGLOB,list(3,vm->s_fn,ps,lt)));return an(f,y,tail);}}
  if(h==vm->s_apply){if(n<3)err("apply takes a function and arguments");Node*r=node(N_APPLY,n-1);for(u32 i=1;i<n;i++)r->a[i-1]=an(f,v->d[i],false);return r;}
  if(h==vm->s_update){if(n<4)err("update takes a collection, key, function");return anupdate(f,x);}
  int g=gfind(h);
  if(g>=0&&vm->gl[g].macro){if(n>256)err("macro has too many arguments");V e=vm->imp_busy?mx_find(x):0;if(!e){e=hexpand(vm->gl[g].v,v->d+1,n-1,HCOL(v->d[0]),nm(vm->gl[g].sym));if(vm->imp_busy)mx_add(x,e);}if(vm->defsonly&&!strcmp(nm(vm->gl[g].sym),"defc")&&vm->ncmods<64)vm->cmods[vm->ncmods++]=e;return an(f,e,tail);}
  if(g>=0&&vm->gl[g].closed){
   for(int i=0;prims[i].s;i++)if(!strcmp(prims[i].s,nm(h))){int op=prims[i].op;
    if(op==P_ADD||op==P_MUL||op==P_SUB){if(n==1&&op!=P_SUB)return konst(INT(op==P_MUL));if(n==2&&op==P_SUB){Node*p=node(N_PRIM,2);p->op=P_SUB;p->a[0]=konst(INT(0));p->a[1]=an(f,v->d[1],false);return p;}if(n>=3)return fold(f,op,v);if(n==2)return an(f,v->d[1],false);err("- needs arguments");}
    if((int)n-1==prims[i].ar){Node*p=node(N_PRIM,n-1);p->op=op;for(u32 j=1;j<n;j++)p->a[j-1]=an(f,v->d[j],false);return p;}break;}
   if(IS(vm->gl[g].v,T_NATIVE)){Native*nt=(Native*)OBJ(vm->gl[g].v);if((int)n-1<nt->lo||(nt->hi>=0&&(int)n-1>nt->hi))err("%s: wrong number of arguments (%d)",nt->name,n-1);Node*r=node(N_NAT,n-1);r->v=vm->gl[g].v;for(u32 j=1;j<n;j++)r->a[j-1]=an(f,v->d[j],false);return r;}}
 }
 
 Node*c=node(N_CALL,n);c->argc=n;
 for(u32 i=0;i<n;i++)c->a[i]=an(f,v->d[i],false);if(CHK&&c->a[0]->k==N_GLOBAL)chk_call(c->a[0]->id,(int)n-1-(x==vm->imp_skip?(int)impn(c->a[0]->id):0)); /* the *names* passed for you are not counted */
 if(n>1&&c->a[0]->k==N_GLOBAL&&vm->gl[c->a[0]->id].tm&&!vm->gl[c->a[0]->id].tm->sz){Tm*t=vm->gl[c->a[0]->id].tm;int e=0;bool fa=t->any;for(u32 i=1;i<n;i++){Node*a=c->a[i];if(a->k==N_FN&&a->fc&&(a->fl&NF_SIMPLE)){fa=true;e+=a->fc->nid+a->fc->est;}else if(a->k==N_GLOBAL)fa=true;}if(fa&&(int)n-1==t->npar)f->est+=t->nid+e; /* est: the locals the pass will add here, which the copies made during analysis must leave room for */
  Node*a=c->a[n-1];if(a->k==N_CALL&&a->a[0]->k==N_GLOBAL){int g=a->a[0]->id;if(vm->gl[g].src!=NIL||(vm->gl[g].std&&!strcmp(nm(vm->gl[g].sym),"range")))a->fl|=NF_PIPE;}}
 return c;}

// ───── Compiler: liveness, run backwards. s is live-after on entry, live-before on exit.
// Locals used directly as operands are read after compound operands are evaluated.
static void refs(Node*n,Set*s,int below){if(!n)return;if(n->k==N_LOCAL&&n->id<below)add(s,n->id);for(int i=0;i<n->n;i++)refs(n->a[i],s,below);}
static void live(Node*n,Set*s);
static bool plain(Node*n){return n->k==N_LOCAL;}
/* prt: a local a writer among the siblings updates; (v k) of it reads (v is a collection, or the writer raises) */
static bool wrnat(Node*n){if(n->k!=N_NAT)return false;int f=((Native*)OBJ(n->v))->fl;return !(f&4)&&!(f&2);}
static int wroot(Node*n){if(n->k==N_LOCAL)return n->id;if(wrnat(n)&&n->n)return wroot(n->a[0]);return -1;}
static int sroot(Node**a,int n){for(int i=0;i<n;i++)if(wrnat(a[i])){int r=wroot(a[i]);if(r>=0)return r;}return -1;}
static bool pure(Node*n,bool*w){switch(n->k){case N_LOCAL:case N_CONST:case N_CAP:return true;case N_NAT:{int f=((Native*)OBJ(n->v))->fl;if(f&4)return false;if(!(f&2)){*w=true;int o=vm->prt,r=wroot(n);if(r>=0)vm->prt=r;bool ok=true;for(int i=0;i<n->n&&ok;i++)ok=pure(n->a[i],w);vm->prt=o;return ok;}break;}
  case N_CALL:if(vm->prt>=0&&n->n>=2&&n->n<=3&&n->a[0]->k==N_LOCAL&&n->a[0]->id==vm->prt){for(int i=1;i<n->n;i++)if(!pure(n->a[i],w))return false;return true;}return false;
  case N_PRIM:case N_VEC:case N_IF:break;default:return false;}
 for(int i=0;i<n->n;i++)if(!pure(n->a[i],w))return false;return true;}
static int ordr(Node*n);static int ordrs(Node**a,int n,int i){int o=vm->prt;vm->prt=sroot(a,n);int r=ordr(a[i]);vm->prt=o;return r;}
static int ordr(Node*n){bool w=false;return n->k==N_LOCAL?2:pure(n,&w)&&w?1:0;}   // 0 first, 1 pure writers, 2 plain locals
static void livea(Node**a,int n,Set*s){for(int p=2;p>=0;p--)for(int i=n-1;i>=0;i--)if(ordrs(a,n,i)==p)live(a[i],s);}
static void live(Node*n,Set*s){switch(n->k){
 case N_LOCAL:n->last=!has(s,n->id);add(s,n->id);break;
 case N_IF:{Set t=*s,e=*s;live(n->a[1],&t);live(n->a[2],&e);for(int i=0;i<4;i++){u64 u=t.w[i]|e.w[i];n->d0.w[i]=u&~t.w[i];n->d1.w[i]=u&~e.w[i];s->w[i]=u;}live(n->a[0],s);break;}
 case N_LET:live(n->a[1],s);n->dropv=!has(s,n->id);del(s,n->id);live(n->a[0],s);break;
 case N_LOOP:{int m=n->n-1;Set out=*s;
  n->d1=*s;refs(n->a[m],&n->d1,n->id);for(;;){*s=out;live(n->a[m],s);Set h=*s;for(int i=0;i<m;i++)del(&h,n->id+i);if(!memcmp(&h,&n->d1,sizeof h))break;n->d1=h;} // to a fixed point
  n->d0=(Set){{0}};for(int i=0;i<m;i++){if(!has(s,n->id+i))add(&n->d0,n->id+i);del(s,n->id+i);}
  for(int i=m-1;i>=0;i--)live(n->a[i],s);break;}
 case N_RECUR:*s=n->loop->d1;livea(n->a,n->n,s);break;
 case N_CALL:{int m=n->argc;
  livea(n->a,m,s);break;}
 case N_HANDLE:for(int i=n->n-1;i>=0;i--)live(n->a[i],s);break;
 case N_TRY:{Set c=n->op?(Set){{0}}:*s,b=*s;live(n->a[1],&c);n->dropv=!n->op&&!has(&c,n->id);del(&c,n->id);if(n->op)live(n->a[2],&b);n->d1=c;for(int i=0;i<4;i++){n->d0.w[i]=c.w[i]&~b.w[i];s->w[i]=b.w[i]|c.w[i];}live(n->a[0],s);break;}
 case N_DO:for(int i=n->n-1;i>=0;i--)live(n->a[i],s);break;
 default:livea(n->a,n->n,s);}}

// ───── Compiler: code
static int emit(Fc*f,int op,int a,int b,int c,i64 k){if(f->n==f->c){f->c=f->c?f->c*2:64;f->code=realloc(f->code,f->c*sizeof(Ins));f->lines=realloc(f->lines,f->c*sizeof(int));}f->lines[f->n]=f->line;f->code[f->n]=(Ins){(u8)op,(u8)a,(u8)b,(u8)c,(int32_t)k};return f->n++;}
static int kadd(Fc*f,V v){for(int i=0;i<f->nk;i++)if(f->k[i]==v)return i;if(f->nk==f->ck){f->ck=f->ck?f->ck*2:16;f->k=realloc(f->k,f->ck*8);}f->k[f->nk]=v;return f->nk++;}
static int push(Fc*f){if(f->top>=250)err("function needs too many registers");int r=f->top++;if(f->top>f->max)f->max=f->top;return r;}
static void gen(Fc*f,Node*n,int dst,bool tail);
static void patch(Fc*f,int at){f->code[at].k=f->n-at;}
static void drops(Fc*f,Set*s){for(int i=0;i<256;i++)if(has(s,i))emit(f,OP_DROP,f->reg[i],0,0,0);}
typedef struct{int r;bool own;}Opd;
static Opd operand1(Fc*f,Node*n){if(plain(n))return (Opd){f->reg[n->id],n->last};int r=push(f);gen(f,n,r,false);return (Opd){r,true};}
static void operands(Fc*f,Node**a,int n,Opd*o){for(int p=0;p<3;p++)for(int i=0;i<n;i++)if(ordrs(a,n,i)==p)o[i]=operand1(f,a[i]);}
static void gargs(Fc*f,Node**a,int n){int b=f->top;for(int i=0;i<n;i++)push(f);int s0=0;for(int p=0;p<3;p++){if(p==2)s0=f->n;for(int i=0;i<n;i++)if(ordrs(a,n,i)==p)gen(f,a[i],b+i,false);}vm->gs0=s0;}
static bool imm32(Node*n){return n->k==N_CONST&&ISINT(n->v)&&IVAL(n->v)>=INT32_MIN&&IVAL(n->v)<=INT32_MAX;}
static bool imm(Node*n){return n->k==N_CONST&&ISINT(n->v)&&IVAL(n->v)>=-(1<<24)&&IVAL(n->v)<(1<<24);}
static bool subset(const Set*a,const Set*b){for(int w=0;w<4;w++)if(a->w[w]&~b->w[w])return false;return true;}
static V f_vis(V*,int),f_vat(V*,int),f_isvec(V*,int),f_vtag(V*,int),f_vtagp(V*,int);
static bool idword(V v){return v==NIL||v==TRUE||v==FALSE||(ISKW(v)&&v<(1ull<<31));} /* equal only to itself, and fits an instruction's k */
static bool hasloop(Node*n){if(!n)return false;if(n->k==N_LOOP)return true;for(int i=0;i<n->n;i++)if(hasloop(n->a[i]))return true;return false;}
/* may the first instruction n compiles to be a loop's head? (asked after live()) */
static int cjump(Fc*f,Node*t){ // emit a jump taken when t is false; returns its index

 if(t->k==N_NAT){Nat fn=((Native*)OBJ(t->v))->f;int kd=fn==f_isvec?0:fn==f_vis?1:fn==f_vat?2:fn==f_vtag?3:fn==f_vtagp?4:-1; /* is it a vector, of so many items, with this keyword first: one instruction */
  if(kd>=0&&(!kd||(t->a[1]->k==N_CONST&&ISINT(t->a[1]->v)&&(u64)IVAL(t->a[1]->v)<256))&&(kd<3||(t->a[2]->k==N_CONST&&ISKW(t->a[2]->v)&&t->a[2]->v<(1ull<<31)))){
   int sv=f->top;Opd o=operand1(f,t->a[0]);int j=emit(f,OP_JNVEC,o.r,o.own|(kd==0||kd==2||kd==4?2:0)|(kd>=3?8:0),kd?(int)IVAL(t->a[1]->v):0,0);emit(f,OP_HALT,0,0,0,kd>=3?(i64)t->a[2]->v:0);f->top=sv;return j;}}
 if(t->k==N_PRIM&&t->op>=P_LT&&t->op<=P_EQ){Node*l=t->a[0],*r=t->a[1];int op=t->op;int sv=f->top;Opd o[2];
  if(op==P_EQ&&l->k==N_CONST&&r->k!=N_CONST&&(idword(l->v)||imm(l))){Node*x=l;l=r;r=x;}
  if(op==P_EQ&&r->k==N_CONST&&idword(r->v)){o[0]=operand1(f,l);int j=emit(f,OP_JNEQI,o[0].r,o[0].own|2,0,0);emit(f,OP_HALT,0,0,0,(int)r->v);f->top=sv;return j;}
  if(imm(r)){static const u8 m[]={OP_JNLTI,OP_JNLEI,OP_JNGTI,OP_JNGEI,OP_JNEQI};o[0]=operand1(f,l);int j=emit(f,m[op-P_LT],o[0].r,o[0].own,0,0);emit(f,OP_HALT,0,0,0,IVAL(r->v));f->top=sv;return j;}
  operands(f,t->a,2,o);int a=0,b=1;if(op==P_GT||op==P_GE){a=1;b=0;}
  int j=emit(f,op==P_EQ?OP_JNEQ:op==P_LT||op==P_GT?OP_JNLT:OP_JNLE,o[a].r,o[b].r,o[a].own|o[b].own<<1,0);f->top=sv;return j;}
 if(plain(t)&&t->last)return emit(f,OP_JF,f->reg[t->id],0,0,0); /* a name's last use: test it where it is */
 int sv=f->top,r=push(f);gen(f,t,r,false);f->top=sv;return emit(f,OP_JF,r,0,0,0);}
static void ret(Fc*f,int r,bool tail){if(tail)emit(f,OP_RET,r,0,0,0);}
typedef struct Lp{int head;int top;bool tail;Node*test,*ifn;int bstart;}Lp;
static bool testok(Node*t){if(t->k!=N_PRIM||t->op<P_LT||t->op>P_EQ)return false;for(int i=0;i<2;i++){Node*x=t->a[i];if(!(x->k==N_CONST||(plain(x)&&!x->last)))return false;}return true;}
static void gen_(Fc*f,Node*n,int dst,bool tail);
static void gen(Fc*f,Node*n,int dst,bool tail){int ol=f->line;if(n->line)f->line=n->line;for(int o=n->line>>LNB;o>0&&o<=f->noinl&&f->oinl[o-1].tail>1;o=f->oinl[o-1].at>>LNB)f->oinl[o-1].tail=tail; /* the first node of a copy, and of those it is the whole of: was the call the last thing done? */gen_(f,n,dst,tail);f->line=ol;}
static void gen_(Fc*f,Node*n,int dst,bool tail){int sv=f->top;switch(n->k){
 case N_CONST:if(!ISPTR(n->v)&&n->v<(1ull<<31))emit(f,OP_LOADV,dst,0,0,(i64)n->v);else emit(f,OP_LOADK,dst,0,0,kadd(f,n->v));break;
 case N_LOCAL:{int r=f->reg[n->id];if(tail&&n->last){ret(f,r,true);return;}if(r!=dst||!n->last)emit(f,n->last?OP_MOV:OP_COPY,dst,r,0,0);break;}
 case N_CAP:emit(f,OP_CAP,dst,0,0,n->id);break;
 case N_GLOBAL:emit(f,OP_GET_G,dst,0,0,n->id);break;
 case N_IF:{Node*t=n->a[0];int js[16],nj=0;Set*ds[16];
  if(t->k==N_GUARD){struct Gn*G=(struct Gn*)t->ids;int gi=f->ngs++;f->gs=realloc(f->gs,sizeof(Gsite)*(size_t)f->ngs);Gsite gs={0};gs.n=G->n;for(int i=0;i<G->n;i++){gs.g[i]=G->g[i];gs.k[i]=G->v[i]?kadd(f,G->v[i]):-1;}gs.pc=f->n;
   if(hasloop(n->a[1]))emit(f,OP_JMP,0,0,0,1); /* the copy's first instruction is what is replaced when the global changes: nothing inside may jump back to it */
   drops(f,&n->d0);gen(f,n->a[1],dst,tail);if(f->n==gs.pc)emit(f,OP_JMP,0,0,0,1);
   /* The call goes after the function's last instruction (compile_fn), so the copy costs no jump: unless the copy leaves by itself,
      or ends in a plain move, which the code that comes next may look back at and take away (N_NAT, N_CALL: QGET, QSET). */
   bool out=tail||n->a[1]->k==N_RECUR;int lo=f->code[f->n-1].op;
   if(!out&&lo!=OP_MOV&&lo!=OP_COPY&&lo!=OP_LOADV&&lo!=OP_LOADK&&lo!=OP_JMP){f->gs[gi]=gs;f->pend=realloc(f->pend,sizeof*f->pend*(size_t)(f->npend+1));f->pend[f->npend++]=(struct Pend){n,gi,dst,f->top,f->line,f->n};return;}
   int e=out?-1:emit(f,OP_JMP,0,0,0,0);gs.fb=gs.fe=f->n;f->gs[gi]=gs;drops(f,&n->d1);gen(f,n->a[2],dst,tail);if(e>=0)patch(f,e);return;} /* (if (if a b false) x y), as (and a b) is: a false jumps straight to y, by way of the drops its own else would make */
  while(nj<16&&t->k==N_IF&&t->a[2]->k==N_CONST&&(t->a[2]->v==FALSE||t->a[2]->v==NIL)&&(!nj||subset(&t->d1,ds[nj-1]))){js[nj]=cjump(f,t->a[0]);ds[nj++]=&t->d1;drops(f,&t->d0);t=t->a[1];}
  int j=cjump(f,t);if(vm->lp_pending&&vm->lp_pending->ifn==n){vm->lp_pending->bstart=f->n;vm->lp_pending=0;}drops(f,&n->d0);gen(f,n->a[1],dst,tail);int e=tail||n->a[1]->k==N_RECUR?-1:emit(f,OP_JMP,0,0,0,0);
  for(int i=0;i<nj;i++){patch(f,js[i]);Set d=*ds[i];if(i+1<nj)for(int w=0;w<4;w++)d.w[w]&=~ds[i+1]->w[w];drops(f,&d);}
  patch(f,j);drops(f,&n->d1);gen(f,n->a[2],dst,tail);if(e>=0)patch(f,e);return;}
 case N_LET:{if(plain(n->a[0])&&n->a[0]->last){int r=f->reg[n->a[0]->id];f->reg[n->id]=r;if(n->dropv)emit(f,OP_DROP,r,0,0,0);gen(f,n->a[1],dst,tail);f->top=sv;return;} /* bound to a name's last use: the same register */
  int r=push(f);f->reg[n->id]=r;gen(f,n->a[0],r,false);if(n->dropv)emit(f,OP_DROP,r,0,0,0);gen(f,n->a[1],dst,tail);f->top=sv;return;}
 case N_DO:for(int i=0;i<n->n;i++){bool l=i+1==n->n;if(l)gen(f,n->a[i],dst,tail);else{int r=push(f);gen(f,n->a[i],r,false);emit(f,OP_DROP,r,0,0,0);f->top=sv;}}return;
 case N_LOOP:{int m=n->n-1;int b=f->top;for(int i=0;i<m;i++)push(f);for(int i=0;i<m;i++){f->reg[n->id+i]=b+i;gen(f,n->a[i],b+i,false);}
  int hd=f->n;if(vm->natmode&&(!vm->booting||vm->natboot))emit(f,OP_ENTER,0,0,0,hd);Lp*l=anew(sizeof*l);*l=(Lp){hd,f->top,tail,0,0,-1};n->p=(Proto*)l;drops(f,&n->d0);
  {Node*bd=n->a[m];if(f->n==hd&&bd->k==N_IF&&testok(bd->a[0])){l->test=bd->a[0];l->ifn=bd;vm->lp_pending=l;}}gen(f,n->a[m],dst,tail);f->top=sv;return;}
 case N_RECUR:{Lp*l=(Lp*)n->loop->p;int lid=n->loop->id,b=f->top;int tmp[256],st0[256],en[256],pe[256];
  for(int p=0;p<3;p++)for(int i=0;i<n->n;i++){Node*a=n->a[i];if(ordrs(n->a,n->n,i)!=p)continue;if(p==2&&plain(a)&&a->id==lid+i&&a->last){tmp[i]=-1;continue;}tmp[i]=push(f);st0[i]=f->n;gen(f,a,tmp[i],false);en[i]=f->n;pe[i]=f->npend;}
  for(int i=0;i<n->n;i++)if(tmp[i]>=0){ // write the loop variable directly when nothing after reads it: no move
   int T=f->reg[lid+i],e=en[i];if(e<=st0[i]||f->code[e-1].a!=tmp[i]||!retarget(f->code[e-1].op))continue;bool ok=true;
   for(int k=st0[i];k<e-1&&ok;k++)if(touches(f->code[k],tmp[i]))ok=false;for(int k=e;k<f->n&&ok;k++)if(touches(f->code[k],T))ok=false;
   if(pe[i]!=f->npend)ok=false; /* a call behind a copy made after this one is not laid out yet, and may read the variable */
   if(ok){f->code[e-1].a=(u8)T;for(int k=0;k<f->npend;k++)if(f->pend[k].join==e&&f->pend[k].dst==tmp[i])f->pend[k].dst=T;tmp[i]=-1;}}
  for(int i=0;i<n->n;i++)if(tmp[i]>=0)emit(f,OP_MOV,f->reg[lid+i],tmp[i],0,0);
  if(l->test&&l->bstart>=0){int t=cjump(f,l->test);Ins*q=&f->code[t];if(q->op>=OP_JNLT&&q->op<=OP_JNEQ)q->c|=4;else q->b|=4;q->k=l->bstart-t;} // test here: true goes straight back into the body
  int j=emit(f,OP_JMP,0,0,0,0);f->code[j].k=l->head-j;f->top=b;return;}
 case N_PRIM:{Opd o[2]={{0,0},{0,0}};int op=n->op;
  if(op==P_GET&&imm(n->a[1])&&IVAL(n->a[1]->v)>=0){o[0]=operand1(f,n->a[0]);emit(f,OP_GETI,dst,o[0].r,o[0].own,(int)IVAL(n->a[1]->v));break;}
  if(op==P_NTH&&imm(n->a[1])&&IVAL(n->a[1]->v)>=0){o[0]=operand1(f,n->a[0]);emit(f,OP_NTHI,dst,o[0].r,o[0].own,(int)IVAL(n->a[1]->v));break;}
  if((op==P_ADD||op==P_SUB)&&imm(n->a[1])){o[0]=operand1(f,n->a[0]);i64 k=IVAL(n->a[1]->v);emit(f,OP_ADDI,dst,o[0].r,o[0].own,op==P_SUB?-k:k);break;}
  if(op==P_ADD&&imm(n->a[0])){o[0]=operand1(f,n->a[1]);emit(f,OP_ADDI,dst,o[0].r,o[0].own,IVAL(n->a[0]->v));break;} /* (+ 1 x) */
  if((op>=P_MOD||op==P_MUL)&&imm32(n->a[1])){o[0]=operand1(f,n->a[0]);emit(f,op==P_MUL?OP_MULI:OP_MODI+(op-P_MOD),dst,o[0].r,o[0].own,(int)IVAL(n->a[1]->v));break;}
  operands(f,n->a,n->n,o);int fl=o[0].own|o[1].own<<1;if(op>=P_MOD){emit(f,OP_MOD+(op-P_MOD),dst,o[0].r,o[1].r,fl);break;}
  switch(op){case P_ADD:emit(f,OP_ADD,dst,o[0].r,o[1].r,fl);break;case P_SUB:emit(f,OP_SUB,dst,o[0].r,o[1].r,fl);break;case P_MUL:emit(f,OP_MUL,dst,o[0].r,o[1].r,fl);break;
   case P_LT:emit(f,OP_LT,dst,o[0].r,o[1].r,fl);break;case P_LE:emit(f,OP_LE,dst,o[0].r,o[1].r,fl);break;
   case P_GT:emit(f,OP_LT,dst,o[1].r,o[0].r,o[1].own|o[0].own<<1);break;case P_GE:emit(f,OP_LE,dst,o[1].r,o[0].r,o[1].own|o[0].own<<1);break;
   case P_EQ:emit(f,OP_EQ,dst,o[0].r,o[1].r,fl);break;case P_NTH:emit(f,OP_NTH,dst,o[0].r,o[1].r,fl);break;case P_GET:emit(f,OP_GET,dst,o[0].r,o[1].r,fl);break;
   case P_COUNT:emit(f,OP_COUNT,dst,o[0].r,0,o[0].own);break;case P_ECOUNT:emit(f,OP_COUNT,dst,o[0].r,1,o[0].own);break;}break;}
 case N_VEC:{int b=f->top;if(n->n>200)err("vector literal too long");gargs(f,n->a,n->n);emit(f,OP_MKVEC,dst,b,n->n,0);break;}
 case N_NAT:{int b=f->top;if(n->n>200)err("too many arguments");int s0,lv0=-1,lv1=-1;{for(int i=0;i<n->n;i++)push(f);for(int p=0;p<3;p++){if(p==2)s0=f->n;for(int i=0;i<n->n;i++)if(ordrs(n->a,n->n,i)==p){if(i==n->n-1)lv0=f->n;gen(f,n->a[i],b+i,false);if(i==n->n-1)lv1=f->n;}}} /* gargs; from s0 on, only the moves of plain locals; the last argument's code is lv0..lv1 */
  int id=((Native*)OBJ(n->v))->fl>>8;
  if((id==1&&n->n==3)||(id==2&&n->n==2)||(id==6&&(n->n==2||n->n==3))||(id==7&&n->n==2)){int j=f->n;while(j>s0&&(f->code[j-1].op==OP_MOV||f->code[j-1].op==OP_COPY)&&f->code[j-1].a>=b&&f->code[j-1].a<b+n->n)j--;
   if((id!=6||n->n==3)&&j==s0&&lv0==j-1&&lv1==j&&f->code[j-1].op==OP_LOADV&&f->code[j-1].a==b+n->n-1&&(u32)f->code[j-1].k<65536&&!ISPTR((V)(u32)f->code[j-1].k))j--; /* a constant x: QSET holds it */
   int m=f->n-j;emit(f,OP_LOADV,0,0,0,0);memmove(f->code+j+1,f->code+j,sizeof(Ins)*(size_t)m);emit(f,OP_NATIVE,dst,b,n->n,kadd(f,n->v));
   f->code[j]=(Ins){(u8)(id>=6?OP_QGET:OP_QSET),0,0,0,(int32_t)((m+2)<<10)};Ins g;if(qset(f->code,f->n,j,f->k,f->nk,&g))f->code[j]=g;else{memmove(f->code+j,f->code+j+1,sizeof(Ins)*(size_t)(m+1));f->n--;}break;}
  emit(f,OP_NATIVE,dst,b,n->n,kadd(f,n->v));break;}
 case N_CALL:{int b=f->top;Node*c=n->a[0];int m=n->argc;if(m>200)err("too many arguments");
  if(dst==b-1&&!tail){b=dst;f->top=dst;}
  bool g=c->k==N_GLOBAL;if(g){push(f);f->top=b;push(f);gargs(f,n->a+1,m-1);}else gargs(f,n->a,m);
  if(!g&&!tail&&m==2){int j=f->n,s0=vm->gs0;while(j>s0&&(f->code[j-1].op==OP_MOV||f->code[j-1].op==OP_COPY)&&f->code[j-1].a>=b&&f->code[j-1].a<b+2)j--; /* (f i): a QGET first, for an f that is a vector or a map */
   int k=f->n-j;emit(f,OP_LOADV,0,0,0,0);memmove(f->code+j+1,f->code+j,sizeof(Ins)*(size_t)k);emit(f,OP_CALL,b,0,1,0);
   f->code[j]=(Ins){OP_QGET,0,0,0,(int32_t)((k+2)<<10)};Ins q;if(qset(f->code,f->n,j,f->k,f->nk,&q))f->code[j]=q;else{memmove(f->code+j,f->code+j+1,sizeof(Ins)*(size_t)(k+1));f->n--;}}else
  emit(f,g?(tail?OP_TCALLG:IS(vm->gl[c->id].v,T_OP)?OP_ASK:OP_CALLG):(tail?OP_TCALL:OP_CALL),b,0,m-1,g?c->id:0);
  if(f->max<b+m+1)f->max=b+m+1;f->top=sv;if(tail)return;if(b!=dst)emit(f,OP_MOV,dst,b,0,0);return;}
 case N_FN:{code(n);if(!n->p->ncap){emit(f,OP_LOADK,dst,0,0,kadd(f,n->p->self));break;}int b=f->top;gargs(f,n->a,n->n);emit(f,OP_CLOS,dst,b,n->n,kadd(f,(V)n->p));break;}
 case N_DEF:{int r=push(f);gen(f,n->a[0],r,false);if(n->a[0]->k==N_FN&&n->a[0]->p&&!n->a[0]->p->ncap){Glob*G=&vm->gl[n->id];G->srcp=n->a[0]->p;if(G->tm)G->tm->full=n->a[0]->fc->nid;} /* calls compiled from here on may copy it, while the name holds this function */emit(f,OP_DEF_G,r,n->op,0,n->id);emit(f,OP_LOADV,dst,0,0,NIL);break;}
 case N_HANDLE:{int nc=n->n-1,b=f->top;for(int i=0;i<nc;i++)push(f);for(int i=0;i<nc;i++)gen(f,n->a[i],b+i,false);int q=push(f);emit(f,OP_PUSHH,b,0,nc,kadd(f,(V)(uintptr_t)n->p));gen(f,n->a[nc],q,false);emit(f,OP_POPH,0,0,0,0);for(int i=0;i<nc;i++)emit(f,OP_DROP,b+i,0,0,0);emit(f,OP_MOV,dst,q,0,0);break;}
 case N_TRY:{int e=push(f);push(f);int q=push(f);f->reg[n->id]=e;Set*H=vkeep(calloc(1,sizeof(Set)));for(int i=0;i<256;i++)if(has(&n->d1,i))add(H,f->reg[i]);
  int at=emit(f,OP_PUSHT,e,0,0,0);emit(f,OP_HALT,0,0,0,kadd(f,(V)(uintptr_t)H));gen(f,n->a[0],q,false);emit(f,OP_POPH,0,0,0,0);drops(f,&n->d0);
  if(tail)emit(f,OP_RET,q,0,0,0);else emit(f,OP_MOV,dst,q,0,0);int j=tail?-1:emit(f,OP_JMP,0,0,0,0);patch(f,at);
  if(n->dropv)emit(f,OP_DROP,e,0,0,0);gen(f,n->a[1],dst,tail);
  if(j>=0)patch(f,j);f->top=sv;return;}
 case N_APPLY:{int b=f->top;gargs(f,n->a,n->n);emit(f,OP_APPLY,b,tail,n->n-1,0);if(tail){f->top=sv;return;}emit(f,OP_MOV,dst,b,0,0);break;} /* b=1: a tail call */
 case N_UPDATE:{ // m k f args... : m and k sit below the call; the child is moved out, f runs, result is put back
  int b=f->top;int m=push(f),k=push(f);int cb=push(f);int nc=push(f);
   if(n->op){for(int p=0;p<3;p++)for(int i=0;i<2;i++)if(ordrs(n->a,2,i)==p)gen(f,n->a[i],i?k:m,false);emit(f,OP_TAKE,nc,m,k,0);emit(f,OP_ADDI,cb,nc,1,n->op==1?1:-1);emit(f,OP_NATIVE,dst,m,3,({int g_=gslot(SYM("assoc"));kadd(f,vm->gl[g_].v);}));break;}
   int x=n->n-3;for(int i=0;i<x;i++)push(f);
  int at[256];at[0]=m;at[1]=k;at[2]=cb;for(int i=0;i<x;i++)at[3+i]=nc+1+i;
  for(int p=0;p<3;p++)for(int i=0;i<n->n;i++)if(ordrs(n->a,n->n,i)==p)gen(f,n->a[i],at[i],false);
  emit(f,OP_TAKE,nc,m,k,0);emit(f,OP_CALL,cb,0,1+x,0);if(f->max<cb+x+4)f->max=cb+x+4;(void)b;
  emit(f,OP_NATIVE,dst,m,3,({int g_=gslot(SYM("assoc"));kadd(f,vm->gl[g_].v);}));break;}
 }
 f->top=sv;ret(f,dst,tail);}
// What code is, apart from where it came from: the SHA-256 of its instructions with names and constants written out.
// Two functions are the same code when these agree; local names, gensyms and addresses are not part of it.
static void sha256(const u8*m,size_t n,u8*out){static const u32 K[64]={0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
 u32 h[8]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};size_t L=(n+9+63)/64*64;u8*b=calloc(L,1);memcpy(b,m,n);b[n]=0x80;for(int i=0;i<8;i++)b[L-1-i]=(u8)((u64)n*8>>(8*i));
#define RR(x,k) ((x)>>(k)|(x)<<(32-(k)))
 for(size_t o=0;o<L;o+=64){u32 w[64];for(int i=0;i<16;i++)w[i]=(u32)b[o+4*i]<<24|(u32)b[o+4*i+1]<<16|(u32)b[o+4*i+2]<<8|b[o+4*i+3];for(int i=16;i<64;i++)w[i]=w[i-16]+(RR(w[i-15],7)^RR(w[i-15],18)^w[i-15]>>3)+w[i-7]+(RR(w[i-2],17)^RR(w[i-2],19)^w[i-2]>>10);
  u32 v[8];memcpy(v,h,32);for(int i=0;i<64;i++){u32 t=v[7]+(RR(v[4],6)^RR(v[4],11)^RR(v[4],25))+((v[4]&v[5])^(~v[4]&v[6]))+K[i]+w[i],u=(RR(v[0],2)^RR(v[0],13)^RR(v[0],22))+((v[0]&v[1])^(v[0]&v[2])^(v[1]&v[2]));memmove(v+1,v,28);v[4]+=t;v[0]=t+u;}for(int i=0;i<8;i++)h[i]+=v[i];}
 for(int i=0;i<32;i++)out[i]=(u8)(h[i/4]>>(24-8*(i%4)));free(b);}
static void bnum(Buf*b,i64 x){char t[24],*e=t+24,*q=e;u64 u=x<0?-(u64)x:(u64)x;do*--q=(char)('0'+u%10);while(u/=10);if(x<0)*--q='-';*--q=' ';bput(b,q,(size_t)(e-q));} /* " %lld" */
/* fk: a function inside is written as its fast key (fkey), not its digest */
static bool vcanon_(Buf*b,V v,Proto*self,bool fk){DEEP();bool ok=true;v=flat(v);if(ISLBL(v)){bs(b,"#label");bnum(b,(i64)(v>>3));bs(b," ");return false;} /* pr has no case for one */if(!ISPTR(v)||IS(v,T_FLO)||IS(v,T_STR)||IS(v,T_BIG)){pr(b,v,true);bs(b," ");return !ISLBL(v);}
 Obj*o=OBJ(v);switch(o->type){case T_VEC:bs(b,"[");bnum(b,o->flag);bs(b," ");for(u32 i=0;i<o->n;i++)ok&=vcanon_(b,VEC(v)->d[i],self,fk);bs(b,"]");return ok;
  case T_MAP:{bs(b,o->flag==1?"#{":"{");u64 j=0;for(u32 i=0;i<o->n;i++){Ent*e=&MAP(v)->e[vnth(v,&j)];ok&=vcanon_(b,e->k,self,fk);ok&=vcanon_(b,e->v,self,fk);}bs(b,"}");return ok;}
  case T_FN:if(FN(v)->p==self&&!o->n){bs(b,"#self ");return true;}bs(b,"#fn");if(fk)bput(b,(const char*)fkey(FN(v)->p),16);else bput(b,(const char*)digest(FN(v)->p),32);for(u32 i=0;i<o->n;i++)ok&=vcanon_(b,FN(v)->cap[i],self,fk);bs(b,";");return ok;
  case T_NATIVE:bs(b,"#nat ");bs(b,((Native*)o)->name);bs(b," ");return true;case T_OP:bs(b,"#op ");bs(b,nm(((Ques*)o)->sym));bs(b," ");return true;
  case T_TAGD:bs(b,"#tag ");vcanon_(b,CACHE(v)->f,self,fk);return vcanon_(b,CACHE(v)->v,self,fk);case T_CACHE:bs(b,"#memo ");return vcanon_(b,CACHE(v)->f,self,fk);case T_EXPR:bs(b,"#later ");return vcanon_(b,((Expr*)o)->form,self,fk);}
 bs(b,"#at");bnum(b,(i64)v);return false;}
static bool vcanon(Buf*b,V v,Proto*self){return vcanon_(b,v,self,false);}
/* A loop's test written again at its end (jump back when it holds, else the JMP to the head): code with ENTER at the
   head has no such copy, and is the same function. Gives how many instructions the copy takes, 0 when i is none. */
static bool pristine(int g){return (u32)g<vm->nboot&&vm->bootv&&vm->gl[g].v==vm->bootv[g];} /* the built-in the prelude gave it (or not loaded yet: both are the hole) */
static bool gs_ok(Proto*p,const Gsite*s){for(int i=0;i<s->n;i++)if(s->k[i]<0?!pristine(s->g[i]):vm->gl[s->g[i]].v!=p->k[s->k[i]])return false;return true;}
static void gs_apply(Proto*p,bool orig){Ins*c=(Ins*)p->code;for(int i=0;i<p->ngs;i++)c[p->gs[i].pc]=p->gs[i].orig;if(orig)return;
 for(int i=p->ngs;i--;){Gsite*s=&p->gs[i];if(!gs_ok(p,s))c[s->pc]=(Ins){OP_JMP,0,0,0,s->fb-s->pc};}} /* last first: of two copies that start at one instruction the outer one is the earlier, and wins */
static void gs_all(bool orig){for(u32 j=0;j<vm->ngsp;j++)gs_apply(vm->gsp[j],orig);}
NI static void gs_def(int g){vm->gsbad=0;for(u32 j=0;j<vm->ngsp;j++){Proto*p=vm->gsp[j];bool hit=false;for(int i=0;i<p->ngs;i++){for(int k=0;k<p->gs[i].n;k++)hit|=p->gs[i].g[k]==g;if(!gs_ok(p,&p->gs[i]))vm->gsbad=1;}if(hit)gs_apply(p,false);}}
static void gs_reg(Proto*p){if(!p->ngs)return;for(int i=0;i<p->ngs;i++){Gsite*s=&p->gs[i];for(int k=0;k<s->n;k++)vm->gl[s->g[k]].inlined=true;}if(vm->ngsp==vm->cgsp){vm->cgsp=vm->cgsp?2*vm->cgsp:64;vm->gsp=realloc(vm->gsp,sizeof*vm->gsp*vm->cgsp);}vm->gsp[vm->ngsp++]=p;gs_apply(p,false);for(int i=0;i<p->ngs;i++)if(!gs_ok(p,&p->gs[i]))vm->gsbad=1;}
static int gsfb(Proto*p,int pc,int from){for(int i=from;i<p->ngs;i++)if(p->gs[i].pc==pc)return i;return -1;}
static int looptest(Proto*p,int i){const Ins*q=p->code+i;if(q->op<OP_JNLT||q->op>OP_JNEQI||q->k>=0)return 0;bool two=q->op>=OP_JNLTI;if(!((two?q->b:q->c)&4))return 0;
 int j=i+1+two;if(j>=p->ncode||p->code[j].op!=OP_JMP||p->code[j].k>=0)return 0;int t=j+p->code[j].k;if(t<0)return 0;if(p->code[t].op==OP_ENTER)t++;const Ins*h=p->code+t;
 if(h->op!=q->op||h->a!=q->a||(two?(h->b|4)!=q->b||h->c!=q->c||h[1].k!=q[1].k:h->b!=q->b||(h->c|4)!=q->c)||i+q->k!=t+1+two)return 0;return 1+two;}
/* A function's content, written out: what digest hashes. fk: the functions it makes or holds are named by their fast keys. */
static Buf canon(Proto*p,bool fk){if(p->ngs)gs_apply(p,true);Buf b={0};bput(&b,"lunula1",7);bnum(&b,p->npar);bnum(&b,p->rest);bnum(&b,p->ncap);bnum(&b,p->sig);
 int*at=malloc(sizeof(int)*(size_t)(p->ncode+1));at[0]=0;for(int i=0;i<p->ncode;i++){int w=looptest(p,i);at[i+1]=at[i]+(p->code[i].op!=OP_ENTER&&!w);if(w==2){at[i+2]=at[i+1];i++;}} // ENTER is not part of it, nor a loop's second test
 for(int i=0;i<p->ncode;i++){const Ins*q=p->code+i;if(q->op==OP_ENTER)continue;{int w=looptest(p,i);if(w){i+=w-1;continue;}}
  for(int gi=0;gi<p->ngs;gi++){const Gsite*g=&p->gs[gi];if(g->fb==i)bs(&b,"F");if(g->pc==i){bs(&b,"G");for(int k=0;k<g->n;k++){bs(&b,nm(vm->gl[g->g[k]].sym));bs(&b," ");if(g->k[k]>=0)vcanon_(&b,p->k[g->k[k]],p,fk);}}} /* the copies: where each starts, of what, and where its call is */
  bnum(&b,q->op);bnum(&b,q->a);bnum(&b,q->b);bnum(&b,q->c);bs(&b,":");switch(q->op){
  case OP_LOADK:case OP_NATIVE:case OP_CELL:case OP_RCELL:case OP_RPUT:vcanon_(&b,p->k[q->k],p,fk);break;case OP_LOADV:vcanon_(&b,(V)(i64)q->k,p,fk);break;
  case OP_CLOS:if(fk)bput(&b,(const char*)fkey((Proto*)(uintptr_t)p->k[q->k]),16);else bput(&b,(const char*)digest((Proto*)(uintptr_t)p->k[q->k]),32);break;case OP_GET_G:case OP_DEF_G:case OP_CALLG:case OP_TCALLG:case OP_ASK:bs(&b,nm(vm->gl[q->k].sym));bs(&b," ");break;
  case OP_PUSHH:{int*t=(int*)(uintptr_t)p->k[q->k];for(int j=0;j<=t[0];j++){if(j){bnum(&b,t[j]>>24);bs(&b,nm(vm->gl[t[j]&0xffffff].sym));}else bnum(&b,t[0]);}break;}
  case OP_HALT:if(i&&q[-1].op==OP_PUSHT){bput(&b,(const char*)(uintptr_t)p->k[q->k],sizeof(Set));break;}if(kwword(p->code,i)){vcanon_(&b,(V)(i64)q->k,p,fk);break;}bnum(&b,q->k);break;case OP_JMP:case OP_JF:case OP_PUSHT:case OP_JNLT:case OP_JNLE:case OP_JNEQ:case OP_JNLTI:case OP_JNLEI:case OP_JNGTI:case OP_JNGEI:case OP_JNVEC:case OP_JNEQI:bnum(&b,at[i+q->k]-at[i]);break;default:bnum(&b,q->k);}}
 free(at);if(p->ngs)gs_apply(p,false);return b;}
static const u8*digest(Proto*p){if(p->dig)return p->dig;Buf b=canon(p,false);u8*d=malloc(32);sha256((const u8*)b.s,b.n,d);free(b.s);return p->dig=d;}
/* The key compiled code is found by (natattach): 128 bits of the same content, by a hash that costs a few cycles a word.
   SHA-256 stays what = and hash, freeze and LN_DIGESTS mean by a function; this one only pairs a function compiled as
   a built program starts with the C its build made, where the SHA-256 of every function was a tenth of the start. */
static void fh128(const u8*s,size_t n,u64*o){u64 a=0x9E3779B97F4A7C15ull^n,b=0xC2B2AE3D27D4EB4Full;for(;n>=8;s+=8,n-=8){u64 w;memcpy(&w,s,8);a=(a^w)*0xff51afd7ed558ccdull;a^=a>>32;b=(b^w)*0xc4ceb9fe1a85ec53ull;b=(b<<27|b>>37)+a;}
 u64 w=0;memcpy(&w,s,n);a=(a^w)*0xff51afd7ed558ccdull;a^=a>>32;b=(b^w)*0xc4ceb9fe1a85ec53ull;b=(b<<27|b>>37)+a;o[0]=mix(a^(b>>31));o[1]=mix(b+a*0x9E3779B97F4A7C15ull)|1;} /* |1: never 0 0, which is "not asked yet" */
static const u64*fkey(Proto*p){if(p->fk[1])return p->fk;Buf b=canon(p,true);u64 k[2];fh128((const u8*)b.s,b.n,k);free(b.s);p->fk[0]=k[0];p->fk[1]=k[1];return p->fk;}
// Will code from here on read the function's own captures?
static u8*need0(Proto*p){if(p->need0)return p->need0;if(p->ngs)gs_apply(p,true);u8*n=calloc(p->ncode+1,1);for(bool ch=true;ch;){ch=false;for(int i=p->ncode-1;i>=0;i--){const Ins*q=p->code+i;u8 x=q->op==OP_CAP;for(int gi=-1;(gi=gsfb(p,i,gi+1))>=0;)x|=n[p->gs[gi].fb];
  bool end=q->op==OP_RET||q->op==OP_TCALL||q->op==OP_TCALLG||(q->op==OP_APPLY&&q->b)||q->op==OP_HALT;if(q->op==OP_JMP)x|=n[i+q->k];else if(!end||(i&&p->code[i-1].op>=OP_JNLTI&&p->code[i-1].op<=OP_JNEQI)){x|=n[i+1];if(q->op==OP_JF||(q->op>=OP_JNLT&&q->op<=OP_JNEQI)||q->op==OP_PUSHT)x|=n[i+q->k];if((q->op>=OP_JNLTI&&q->op<=OP_JNEQI)||q->op==OP_PUSHT)x|=n[i+2];}
  if(x!=n[i]){n[i]=x;ch=true;}}}if(p->ngs)gs_apply(p,false);return p->need0=n;}
static bool spent(const Frame*x){Proto*p=(Proto*)(uintptr_t)((V*)x->p)[-1];return !need0(p)[x->ip-p->code];}
// Which registers hold a reference before each instruction. Derived from the code when first needed; unwinding,
// capture and the LN_VERIFY build use it. Every path to an instruction must agree.
NI static void badown(Proto*p,int i,const char*w){fprintf(stderr,"ownership: %s in %s at %d (op %d)\n",w,p->name==NIL?"fn":nm(p->name),i,p->code[i].op);abort();}
static Set*owned_(Proto*p);static Set*owned(Proto*p){if(p->own)return p->own;if(p->ngs)gs_apply(p,true);Set*r=owned_(p);if(p->ngs)gs_apply(p,false);return r;}
static Set*owned_(Proto*p){Set*S=calloc(p->ncode,sizeof(Set));bool*seen=calloc(p->ncode,1);int*wk=malloc(sizeof(int)*(p->ncode+1)),nw=0;
 for(int i=0;i<=p->npar+p->rest;i++)add(S,i);seen[0]=true;wk[nw++]=0;
 while(nw){int i=wk[--nw];const Ins*q=p->code+i;Set s=S[i];int nx[2]={i+1,-1};int a=q->a,b=q->b,c=q->c;Set h=s;
#define TAKES(x) do{int x_=(x);if(!has(&s,x_))badown(p,i,"use of an empty register");del(&s,x_);}while(0)
#define GIVES(x) do{int x_=(x);if(has(&s,x_))badown(p,i,"overwritten reference");add(&s,x_);}while(0)
  switch(q->op){
  case OP_LOADK:case OP_LOADV:case OP_CAP:case OP_GET_G:case OP_COPY:case OP_CELL:GIVES(a);break;
  case OP_MOV:TAKES(b);GIVES(a);break;case OP_DROP:case OP_DEF_G:TAKES(a);break;
  case OP_JMP:nx[0]=i+q->k;break;case OP_JF:TAKES(a);nx[1]=i+q->k;break;
  case OP_ADD:case OP_SUB:case OP_MUL:ARI3:case OP_LT:case OP_LE:case OP_EQ:case OP_NTH:case OP_GET:if(q->k&1)TAKES(b);if(q->k&2)TAKES(c);GIVES(a);break;
  case OP_ADDI:case OP_MULI:ARI3I:case OP_NTHI:case OP_GETI:if(c)TAKES(b);GIVES(a);break;case OP_COUNT:if(q->k)TAKES(b);GIVES(a);break;
  case OP_JNLT:case OP_JNLE:case OP_JNEQ:if(c&1)TAKES(a);if(c&2)TAKES(b);nx[1]=i+q->k;break;
  case OP_JNLTI:case OP_JNLEI:case OP_JNGTI:case OP_JNGEI:case OP_JNVEC:case OP_JNEQI:if(b&1)TAKES(a);nx[0]=i+2;nx[1]=i+q->k;break;
  case OP_CALL:case OP_APPLY:for(int j=0;j<=c;j++)TAKES(a+j);if(q->op==OP_APPLY&&q->b)nx[0]=-1;else GIVES(a);break;
  case OP_CALLG:case OP_ASK:for(int j=1;j<=c;j++)TAKES(a+j);GIVES(a);break;
  case OP_TCALL:case OP_TCALLG:for(int j=q->op==OP_TCALLG;j<=c;j++)TAKES(a+j);nx[0]=-1;break;
  case OP_RET:TAKES(a);nx[0]=-1;break;case OP_UNM:nx[0]=-1;break;case OP_HALT:nx[0]=-1;break;
  case OP_CLOS:case OP_MKVEC:case OP_NATIVE:for(int j=0;j<c;j++)TAKES(b+j);GIVES(a);break;
  case OP_TAKE:GIVES(a);break;case OP_CPUT:break;case OP_WITH:GIVES(a);break;
  case OP_RCELL:TAKES(b);GIVES(a);break;case OP_RPUT:TAKES(b);break;
  case OP_PUSHT:{Set*H=(Set*)(uintptr_t)p->k[q[1].k];for(int j=0;j<4;j++)h.w[j]=s.w[j]&H->w[j];for(int j=0;j<4;j++)if(H->w[j]&~s.w[j])badown(p,i,"catch needs an empty register");add(&h,0);add(&h,a);if(b)add(&h,a+1);nx[0]=i+2;nx[1]=i+q->k;break;}
  default:break;}
  if((q->op==OP_RET||q->op==OP_TCALL||q->op==OP_TCALLG||(q->op==OP_APPLY&&q->b))){Set z=s;del(&z,0);if(z.w[0]|z.w[1]|z.w[2]|z.w[3])badown(p,i,"reference left at exit");}
  for(int j=0;j<2;j++)if(nx[j]>=0){Set*t=q->op==OP_PUSHT&&j?&h:&s;if(!seen[nx[j]]){seen[nx[j]]=true;S[nx[j]]=*t;wk[nw++]=nx[j];}else if(memcmp(&S[nx[j]],t,sizeof(Set)))badown(p,nx[j],"paths disagree");}
  for(int gi=-1;(gi=gsfb(p,i,gi+1))>=0;){int t=p->gs[gi].fb;if(!seen[t]){seen[t]=true;S[t]=h;wk[nw++]=t;}else if(memcmp(&S[t],&h,sizeof(Set)))badown(p,t,"paths disagree");}} /* a copy's first instruction may be a jump to the call: what it finds is what the call finds */
 free(seen);free(wk);return p->own=S;}
#define nps (vm->nl->a)
#define nnp (vm->nl->n)
#define cnp (vm->nl->c)
static void natadd(Proto*p);
/* LN_DIGESTS: the name and digest of every function compiled, in order, noted as each is made (the constants of a form run at top level do not outlive it) and written when the process ends: on stderr for 1, else appended to the file of that name */
static void digline(Proto*p){const u8*d=digest(p);bs(&vm->digbuf,p->name!=NIL?nm(p->name):"fn");bs(&vm->digbuf," ");for(int j=0;j<32;j++){char h[3]={"0123456789abcdef"[d[j]>>4],"0123456789abcdef"[d[j]&15],0};bs(&vm->digbuf,h);}bs(&vm->digbuf,"\n");}
static void digdump(void){const char*e=getenv("LN_DIGESTS");if(!e||!vm->digbuf.n)return;int fd=strcmp(e,"1")?open(e,O_WRONLY|O_CREAT|O_APPEND,0644):2;if(fd>=0){if(write(fd,vm->digbuf.s,vm->digbuf.n)<0){}if(fd!=2)close(fd);}vm->digbuf.n=0;}

/* A key built once (PLAN Revision 31): a vector of names and constants that is the key of a read in a let's value or an
   if's test, and is written again as a key in what follows, is bound to a local there and both use it:
   (let [s (get m [x y])] ... (assoc m [x y] v)) builds one [x y]. Names never change, so the two are equal. Only places
   that read with the vector or store it count (kpos); where one stores it as an item (conj) or gives it to a function,
   there is now one vector where there were two, and a later update in place of either copies its few items first. */
static bool kvec(Node*v){if(v->k!=N_VEC||!v->n||v->n>8)return false;bool l=false;for(int i=0;i<v->n;i++){Node*x=v->a[i];if(x->k==N_LOCAL)l=true;else if(x->k!=N_CONST||ISPTR(x->v))return false;}return l;}
static bool ksame(Node*a,Node*b){if(b->k!=N_VEC||a->n!=b->n)return false;for(int i=0;i<a->n;i++){Node*x=a->a[i],*y=b->a[i];if(x->k!=y->k||(x->k==N_LOCAL?x->id!=y->id:x->v!=y->v))return false;}return true;}
static int kpos(Node*n){if(n->k==N_UPDATE||(n->k==N_CALL&&n->argc==2&&n->n==2&&n->a[0]->k==N_LOCAL))return 1;if(n->k!=N_NAT||n->n<2)return -1;const char*z=((Native*)OBJ(n->v))->name;return !strcmp(z,"get")||!strcmp(z,"assoc")||!strcmp(z,"dissoc")||!strcmp(z,"contains?")||!strcmp(z,"conj")?1:-1;}
static int kuse(Node*n,Node*v,int id){if(!n)return 0;int c=0,p=kpos(n);for(int i=0;i<n->n;i++)if(i==p&&n->a[i]&&ksame(v,n->a[i])){Node*l=node(N_LOCAL,0);l->id=id;l->line=n->a[i]->line;n->a[i]=l;c++;}else c+=kuse(n->a[i],v,id);return c;}
static Node*share(Fc*f,Node*n){if(!n)return n;DEEP();Node*r=n;
 if((n->k==N_LET||n->k==N_IF)&&f->nid<250&&n->a[0]){Node*h=n->a[0];int p=kpos(h);if(p>=0&&kvec(h->a[p])){Node*v=h->a[p];int id=f->nid,c=0;for(int i=1;i<n->n;i++)c+=kuse(n->a[i],v,id);
   if(c){f->nid++;Node*u=node(N_LOCAL,0);u->id=id;u->line=v->line;h->a[p]=u;r=node(N_LET,2);r->id=id;r->a[0]=v;r->a[1]=n;}}}
 for(int i=0;i<n->n;i++)n->a[i]=share(f,n->a[i]);return r;}
static Proto*compile_fn(Fc*f,Node*b,int npar,int rest,V name,int*ids){
 Fc*sf=vm->curf;vm->curf=f;if(vm->nocopy<2){Ps ps={.f=f};int oal=vm->an_line;b=pass(&ps,b);vm->an_line=oal;b=share(f,b);}
 Set s={{0}};
 live(b,&s);f->top=1;if(vm->natmode&&(!vm->booting||vm->natboot))emit(f,OP_ENTER,0,0,0,0);for(int i=0;i<npar;i++)f->reg[ids[i]]=push(f);
 for(int i=0;i<npar;i++)if(!has(&s,ids[i]))emit(f,OP_DROP,f->reg[ids[i]],0,0,0);
 int d=push(f);gen(f,b,d,true);
 for(int i=0;i<f->npend;i++){struct Pend r=f->pend[i];int ot=f->top,ol=f->line;f->top=r.top;f->line=r.line;f->gs[r.gi].fb=f->n;drops(f,&r.n->d1);gen(f,r.n->a[2],r.dst,false);int j=emit(f,OP_JMP,0,0,0,0);f->code[j].k=r.join-j;f->gs[r.gi].fe=f->n;f->top=ot;f->line=ol;} /* the calls behind the copies (gen, N_GUARD) */
 free(f->pend);f->pend=0;emit(f,OP_HALT,0,0,0,0);vm->curf=sf;
 Proto*p=calloc(1,sizeof*p);*p=(Proto){.code=f->code,.k=f->k,.nreg=f->max+2,.npar=npar-rest,.rest=rest,.ncap=f->ncap,.ncode=f->n,.nk=f->nk,.self=NIL,.name=name,.sig=f->multi?-2:rest?-1:npar,.id=++vm->proto_id,.lines=f->lines,.src=f->src0?f->src0:vm->esrc,.src_e=f->src0?f->src0e:vm->esrc_e,.inl=f->oinl,.ninl=f->noinl};if(vm->nallp==vm->callp){vm->callp=vm->callp?vm->callp*2:256;vm->allp=realloc(vm->allp,sizeof*vm->allp*vm->callp);}vm->allp[vm->nallp++]=p; /* sig -2: arities picked by count, see enter_slow */
 if(!p->ncap){Fn*fn=(Fn*)mk(sizeof(Fn),T_FN,0,0);fn->p=p;p->self=immortal(PTR(fn));
  for(int i=0;i<f->n;i++)if(f->code[i].op==OP_CAP)f->code[i]=(Ins){OP_LOADK,f->code[i].a,0,0,kadd(f,p->self)}; // self with no captures is a constant
  p->code=f->code;}
 pkeep(p);
 V*k=malloc(8ull*(f->nk+2)); /* one spare, so that k+1 points inside it */k[0]=(V)(uintptr_t)p;if(f->nk)memcpy(k+1,f->k,8ull*f->nk);free(f->k);f->k=0;p->k=k+1;p->nk=f->nk; // K[-1] is the proto
 p->gs=f->gs;p->ngs=f->ngs;for(int i=0;i<p->ngs;i++)p->gs[i].orig=p->code[p->gs[i].pc];gs_reg(p);
#ifdef LN_VERIFY
 owned(p);
#endif
 {if(vm->disflag<0)vm->disflag=getenv("LN_DIS")!=0;if(vm->disflag&&!vm->booting){static const char*on[]={
#define X(n) #n,
OPS(X)
#undef X
 };fprintf(stderr,"== %s (nreg %d)\n",p->name==NIL?"fn":nm(p->name),p->nreg);for(int i=0;i<p->ncode;i++){Ins q=p->code[i];fprintf(stderr,"%3d %-7s a%-3d b%-3d c%-3d k%-6d line %d\n",i,on[q.op],q.a,q.b,q.c,q.k,p->lines?p->lines[i]&LNM:0);}}}
 if(vm->natmode&&(!vm->booting||vm->natboot))natadd(p);
 if(vm->digson)digline(p);
 return p;}

// ───── VM
#define MR(f) ((V*)((uintptr_t)(f)->r&~(uintptr_t)1))
#define NSTK (1<<20)
#define NFRM (1<<17)
static V generic(V op,V*a,int n);static V kindkey(V x);static int gencmp(V a,V b);
static Obj*mk(size_t sz,int type,u32 n,u32 cap);static V arith(int op,V a,V b);static double num(V v);
/* Integers past 61 bits. A T_BIG holds the magnitude in 32-bit limbs, least significant first (o.n of them, o.cap
   allocated), and the sign in o.flag. A value that fits 61 bits is never a big: every result goes through bnorm, so =
   and hash need no conversions, and :int is the kind of both. The operations are schoolbook (Knuth's D for division). */
static Big*bnew(u32 n){Big*b=(Big*)mk(sizeof(Big)+4ull*(n?n:1),T_BIG,n,n?n:1);memset(b->d,0,4ull*(n?n:1));return b;}
static V bnorm(Big*b){u32 n=b->o.n;while(n&&!b->d[n-1])n--;b->o.n=n;
 if(n<=2){u64 m=n?(u64)b->d[0]|(n>1?(u64)b->d[1]<<32:0):0;bool neg=b->o.flag&&m;
  if(m<=(u64)INTMAX61||(neg&&m==(u64)INTMAX61+1)){dec(PTR(b));return INT(neg?-(i64)(m-1)-1:(i64)m);}}
 return PTR(b);}
static V bfrom64(i64 x){if(x<=INTMAX61&&x>=INTMIN61)return INT(x);Big*b=bnew(2);u64 m=x<0?(u64)0-(u64)x:(u64)x;b->d[0]=(u32)m;b->d[1]=(u32)(m>>32);b->o.flag=x<0;return PTR(b);}
static V bfrom128(__int128 x){Big*b=bnew(4);unsigned __int128 m=x<0?(unsigned __int128)0-(unsigned __int128)x:(unsigned __int128)x;for(int i=0;i<4;i++){b->d[i]=(u32)m;m>>=32;}b->o.flag=x<0;return bnorm(b);}
/* an integer's magnitude as limbs, without allocating for a small one */
typedef struct{const u32*d;u32 n;bool neg;u32 t[2];}Mag;
static void mag(V v,Mag*m){if(ISINT(v)){i64 x=IVAL(v);u64 u=x<0?(u64)0-(u64)x:(u64)x;m->t[0]=(u32)u;m->t[1]=(u32)(u>>32);m->d=m->t;m->n=u>>32?2:u?1:0;m->neg=x<0;}
 else{m->d=BG(v)->d;m->n=OBJ(v)->n;m->neg=OBJ(v)->flag;}}
static int mcmp(const u32*a,u32 an,const u32*b,u32 bn){if(an!=bn)return an<bn?-1:1;for(u32 i=an;i--;)if(a[i]!=b[i])return a[i]<b[i]?-1:1;return 0;}
static V maddsub(const Mag*x,const Mag*y,bool yneg){ /* x + (yneg? -|y| : |y|), with x's sign */
 if(x->neg==yneg){u32 n=(x->n>y->n?x->n:y->n)+1;Big*r=bnew(n);u64 c=0;for(u32 i=0;i<n;i++){c+=(u64)(i<x->n?x->d[i]:0)+(i<y->n?y->d[i]:0);r->d[i]=(u32)c;c>>=32;}r->o.flag=x->neg;return bnorm(r);}
 int c=mcmp(x->d,x->n,y->d,y->n);if(!c)return INT(0);const Mag*a=c>0?x:y,*b=c>0?y:x;Big*r=bnew(a->n);i64 br=0;
 for(u32 i=0;i<a->n;i++){i64 t=(i64)a->d[i]-(i<b->n?b->d[i]:0)-br;br=t<0;r->d[i]=(u32)(t+(br?(1ll<<32):0));}r->o.flag=c>0?x->neg:yneg;return bnorm(r);}
static V badd(V x,V y,bool sub){Mag a,b;mag(x,&a);mag(y,&b);return maddsub(&a,&b,sub?!b.neg:b.neg);}
static V bmul(V x,V y){Mag a,b;mag(x,&a);mag(y,&b);if(!a.n||!b.n)return INT(0);Big*r=bnew(a.n+b.n);
 for(u32 i=0;i<a.n;i++){u64 c=0;for(u32 j=0;j<b.n;j++){c+=(u64)a.d[i]*b.d[j]+r->d[i+j];r->d[i+j]=(u32)c;c>>=32;}r->d[i+b.n]=(u32)c;}r->o.flag=a.neg!=b.neg;return bnorm(r);}
/* |u| / |v| (m >= n >= 1, v[n-1] != 0): q gets m-n+1 limbs, r gets n (Hacker's Delight, divmnu) */
static void mdiv(const u32*u,u32 m,const u32*v,u32 n,u32*q,u32*r){
 if(n==1){u64 k=0;for(u32 j=m;j--;){u64 c=(k<<32)|u[j];q[j]=(u32)(c/v[0]);k=c%v[0];}r[0]=(u32)k;return;}
 int s=__builtin_clz(v[n-1]);u32*vn=malloc(4ull*n),*un=malloc(4ull*(m+1));
 for(u32 i=n-1;i>0;i--)vn[i]=(v[i]<<s)|(s?(u32)((u64)v[i-1]>>(32-s)):0);vn[0]=v[0]<<s;
 un[m]=s?(u32)((u64)u[m-1]>>(32-s)):0;for(u32 i=m-1;i>0;i--)un[i]=(u[i]<<s)|(s?(u32)((u64)u[i-1]>>(32-s)):0);un[0]=u[0]<<s;
 for(i64 j=(i64)m-n;j>=0;j--){u64 num=((u64)un[j+n]<<32)|un[j+n-1],qh=num/vn[n-1],rh=num%vn[n-1];
  while(qh>=(1ull<<32)||qh*vn[n-2]>((rh<<32)|un[j+n-2])){qh--;rh+=vn[n-1];if(rh>=(1ull<<32))break;}
  i64 k=0,t;for(u32 i=0;i<n;i++){u64 p=qh*vn[i];t=(i64)un[i+j]-k-(i64)(p&0xFFFFFFFFull);un[i+j]=(u32)t;k=(i64)(p>>32)-(t>>32);}
  t=(i64)un[j+n]-k;un[j+n]=(u32)t;q[j]=(u32)qh;
  if(t<0){q[j]--;u64 c=0;for(u32 i=0;i<n;i++){c+=(u64)un[i+j]+vn[i];un[i+j]=(u32)c;c>>=32;}un[j+n]+=(u32)c;}}
 for(u32 i=0;i<n-1;i++)r[i]=(un[i]>>s)|(s?(u32)((u64)un[i+1]<<(32-s)):0);r[n-1]=un[n-1]>>s;free(vn);free(un);}
/* quot and rem of two integers, one at least a big: quot truncates, rem has the dividend's sign */
static void bdivmod(V x,V y,V*q,V*r){Mag a,b;mag(x,&a);mag(y,&b);if(!b.n)err("division by zero");
 if(mcmp(a.d,a.n,b.d,b.n)<0){if(q)*q=INT(0);if(r){inc(x);*r=x;}return;}
 Big*Q=bnew(a.n-b.n+1),*R=bnew(b.n);mdiv(a.d,a.n,b.d,b.n,Q->d,R->d);Q->o.flag=a.neg!=b.neg;R->o.flag=a.neg;
 if(q)*q=bnorm(Q);else dec(PTR(Q));if(r)*r=bnorm(R);else dec(PTR(R));}
static int bcmp_(V x,V y){Mag a,b;mag(x,&a);mag(y,&b);if(a.neg!=b.neg)return a.neg?-1:1;int c=mcmp(a.d,a.n,b.d,b.n);return a.neg?-c:c;}
static double bdouble(V v){Mag a;mag(v,&a);double d=0;for(u32 i=a.n;i--;)d=d*4294967296.0+a.d[i];return a.neg?-d:d;}
static V bfromdouble(double x){ /* x is whole and finite */
 if(fabs(x)<9.0e18)return bfrom64((i64)x);int e;double f=frexp(fabs(x),&e); /* |x| = f 2^e, f in [0.5,1) */
 u64 m=(u64)ldexp(f,53);e-=53;u32 sh=(u32)e,w=sh/32,bs=sh%32;Big*b=bnew(w+3);unsigned __int128 t=(unsigned __int128)m<<bs;
 for(int i=0;i<3;i++){b->d[w+i]=(u32)t;t>>=32;}b->o.flag=x<0;return bnorm(b);}
#define BIGBITS (1ull<<30) /* the most bits a result may have: past it, an error rather than a very long wait */
static V bpow(V b,u64 e){Mag m;mag(b,&m);if(m.n&&e>1&&!(m.n==1&&m.d[0]==1)){u64 bits=32ull*m.n-(u64)__builtin_clz(m.d[m.n-1]);if(bits>1&&e>BIGBITS/(bits-1))err("pow: a result of more than %llu bits",(unsigned long long)BIGBITS);}V r=INT(1);inc(b);while(e){if(e&1){V t=arith(2,r,b);dec(r);r=t;}e>>=1;if(e){V t=arith(2,b,b);dec(b);b=t;}}dec(b);return r;}
/* bit operations on integers of any size, as if in two's complement with the sign bit repeated forever (as Python's) */
static void btwos(V v,u32*t,u32 L){Mag m;mag(v,&m);for(u32 i=0;i<L;i++)t[i]=i<m.n?m.d[i]:0;if(m.neg){u64 c=1;for(u32 i=0;i<L;i++){c+=(u64)(u32)~t[i];t[i]=(u32)c;c>>=32;}}}
static V bbit(int op,V x,V y){Mag a,b;mag(x,&a);mag(y,&b);u32 L=(a.n>b.n?a.n:b.n)+1;u32*p=malloc(4ull*L),*q=malloc(4ull*L);btwos(x,p,L);btwos(y,q,L);Big*r=bnew(L);
 for(u32 i=0;i<L;i++)r->d[i]=op==0?p[i]&q[i]:op==1?p[i]|q[i]:p[i]^q[i];bool neg=r->d[L-1]>>31;if(neg){u64 c=1;for(u32 i=0;i<L;i++){c+=(u64)(u32)~r->d[i];r->d[i]=(u32)c;c>>=32;}}r->o.flag=neg;free(p);free(q);return bnorm(r);}
static V bshr(V x,u64 n){ /* floor(x / 2^n) */
 Mag a;mag(x,&a);V m=x;inc(m);if(a.neg){V t=badd(m,INT(1),false);dec(m);m=t;mag(m,&a);} /* a negative x: -(((-x)-1) >> n) - 1 */
 u32 w=(u32)(n/32>a.n?a.n:n/32),sb=(u32)(n%32);Big*r=bnew(a.n-w+1);for(u32 i=w;i<a.n;i++){u64 t=(u64)a.d[i]>>sb;if(sb&&i+1<a.n)t|=(u64)a.d[i+1]<<(32-sb);r->d[i-w]=(u32)t;}
 if(n/32>=a.n)r->o.n=0;bool neg=OBJ(x)->type==T_BIG?OBJ(x)->flag:IVAL(x)<0;dec(m);V v=bnorm(r);if(neg){V t=arith(1,INT(-1),v);dec(v);v=t;}return v;}
static V bshl(V x,u64 y){Mag a;mag(x,&a);if(!a.n)return INT(0);if(y>=BIGBITS)err("bit-shift-left: a result of more than %llu bits",(unsigned long long)BIGBITS);u32 w=(u32)(y/32),s=(u32)(y%32);Big*r=bnew(a.n+w+1);
 for(u32 i=0;i<a.n;i++){u64 t=(u64)a.d[i]<<s;r->d[i+w]|=(u32)t;r->d[i+w+1]|=(u32)(t>>32);}r->o.flag=a.neg;return bnorm(r);}
static void bigstr(Buf*b,V v){Mag a;mag(v,&a);u32 n=a.n;u32*t=malloc(4ull*(n+1));memcpy(t,a.d,4ull*n);
 u32 cap=n*10+2,k=0;u32*ch=malloc(4ull*cap); /* base-10^9 chunks, least significant first */
 while(n){u64 rm=0;for(u32 j=n;j--;){u64 c=(rm<<32)|t[j];t[j]=(u32)(c/1000000000u);rm=c%1000000000u;}ch[k++]=(u32)rm;while(n&&!t[n-1])n--;}
 char s[16];if(a.neg)bs(b,"-");snprintf(s,16,"%u",k?ch[k-1]:0);bs(b,s);for(u32 i=k-1;i-->0;){snprintf(s,16,"%09u",ch[i]);bs(b,s);}free(t);free(ch);}
/* the integer s spells in base 2..36 (an optional sign, then digits), or HOLE */
static V bparse(const char*s,size_t len,int base){size_t i=0;bool neg=false;if(i<len&&(s[i]=='-'||s[i]=='+')){neg=s[i]=='-';i++;}if(base==16&&i+2<len&&s[i]=='0'&&(s[i+1]=='x'||s[i+1]=='X'))i+=2;if(i>=len)return HOLE;
 u32 cap=(u32)((len-i)*6/32+2),n=0;Big*b=bnew(cap);
 for(;i<len;i++){int c=s[i],d=c>='0'&&c<='9'?c-'0':c>='a'&&c<='z'?c-'a'+10:c>='A'&&c<='Z'?c-'A'+10:99;if(d>=base){dec(PTR(b));return HOLE;}
  u64 cy=(u64)d;for(u32 j=0;j<n;j++){cy+=(u64)b->d[j]*(u64)base;b->d[j]=(u32)cy;cy>>=32;}if(cy)b->d[n++]=(u32)cy;}
 b->o.n=n;b->o.flag=neg;return bnorm(b);}
static u64 bhash(V v){u64 h=0xb16b00b5ull^OBJ(v)->flag;for(u32 i=0;i<OBJ(v)->n;i++)h=mix(h*31+BG(v)->d[i]);return h;}
static V arith(int op,V a,V b){ // borrowed operands
 if(ISINT(a)&&ISINT(b)){i64 x;if(op==0?!__builtin_add_overflow(IVAL(a),IVAL(b),&x):op==1?!__builtin_sub_overflow(IVAL(a),IVAL(b),&x):!__builtin_mul_overflow(IVAL(a),IVAL(b),&x))return mkint(x);return bfrom128((__int128)IVAL(a)*IVAL(b));}
 if(ISINTY(a)&&ISINTY(b))return op==2?bmul(a,b):badd(a,b,op==1); /* past 61 bits: a big */
 if(ISNUM(a)&&ISNUM(b)){double x=num(a),y=num(b);return flo(op==0?x+y:op==1?x-y:x*y);}
 if(vm->gen_on){inc(a);inc(b);V t2[2]={a,b};V r=generic(vm->gsy[op],t2,2);if(r!=HOLE)return r;dec(a);dec(b);}
 if(vm->gen_on&&(IS(a,T_TAGD)||IS(b,T_TAGD)))err("%s: no method for :%s and :%s",op==0?"+":op==1?"-":"*",nm(kindkey(a)),nm(kindkey(b)));
 Buf q={0};pr(&q,ISINT(a)||ISFLO(a)?b:a,true);char t[100];snprintf(t,100,"%s",q.s);free(q.s);err("%s: not a number: %s",op==0?"+":op==1?"-":"*",t);return NIL;}
NI static V arith_d(int op,V a,V b,int fl){V r=arith(op,a,b);if(fl&1)dec(a);if(fl&2)dec(b);return r;}
static V ari_slow(int op,V a,V b,int fl);
static int ncmp(V a,V b){if(ISINT(a)&&ISINT(b))return (i64)a<(i64)b?-1:a!=b;
 if(ISINTY(a)&&ISINTY(b))return bcmp_(a,b);
 if(ISNUM(a)&&ISNUM(b)){double x=num(a),y=num(b);return x<y?-1:x>y?1:x==y?0:2;}
 if(vm->gen_on){int c=gencmp(a,b);if(c!=3)return c;}
 if(vm->gen_on&&(IS(a,T_TAGD)||IS(b,T_TAGD)))err("<: no method for :%s and :%s (> <= >= are made from <)",nm(kindkey(a)),nm(kindkey(b)));
 {Buf x={0},y={0};pr(&x,a,true);pr(&y,b,true);char t[300];snprintf(t,sizeof t,"%.120s and %.120s",x.s,y.s);free(x.s);free(y.s);err("< > <= >= order numbers, not %s: (compare a b) orders any two values",t);}return 0;}
NI static bool lt_d(V a,V b,int fl){int c=ncmp(a,b);if(fl&1)dec(a);if(fl&2)dec(b);return c==-1;}
NI static bool le_d(V a,V b,int fl){int c=ncmp(a,b);if(fl&1)dec(a);if(fl&2)dec(b);return c==-1||c==0;}
NI static bool eq_d(V a,V b,int fl){bool c=veq(a,b);if(fl&1)dec(a);if(fl&2)dec(b);return c;}
#define EQFAST(a,b,fl) ((IDEQ(a)||IDEQ(b))?({bool c_=(a)==(b);if((fl)&1)dec(a);if((fl)&2)dec(b);c_;}):eq_d(a,b,fl))
static V getv(V m,V k,V d){ // borrowed; result owned
 if(IS(m,T_MAP)&&!MAP(m)->lg&&IDEQ(k)){Ent*e=MAP(m)->e;V r=d;for(u32 i=OBJ(m)->n;i--;e++)if(e->k==k){r=e->v;break;}inc(r);return r;} /* a packed map and a key equal only to itself: by key, no hash */
 if(IS(m,T_MAP)){Ent*e=mfind(MAP(m),vhash(k),k);V r=d;if(e){r=e->v;vm->lastm=MAP(m);vm->laste=e;}inc(r);return r;}
 if(ISM(m)){V r=mget(m,vhash(k),k);if(r==TOMB)r=d;inc(r);return r;}
 if(ISV(m)&&ISINT(k)&&IVAL(k)>=0&&IVAL(k)<OBJ(m)->n){V r=vat(m,(u32)IVAL(k));inc(r);return r;}
 if(IS(m,T_STR)){if(ISINT(k)&&IVAL(k)>=0&&IVAL(k)<scount(m))return schr(m,IVAL(k));inc(d);return d;} /* by character, as nth, count and subs are */
 if(m!=NIL&&!ISV(m)){Buf q={0};pr(&q,m,true);char t[120];snprintf(t,sizeof t,"%.100s",q.s);free(q.s);err("get: not a collection: %s",t);}inc(d);return d;}
static V nthv(V v,V i){if(!ISINT(i))err("nth: index must be an integer");if(IS(v,T_STR)){i64 c=scount(v);if(IVAL(i)<0||IVAL(i)>=c)err("nth: index %lld out of range (count %lld)",(long long)IVAL(i),(long long)c);return schr(v,IVAL(i));}
 if(isseq(v)&&IVAL(i)>=0){V x=seqvec(v,IVAL(i)+1,"nth");V r=nthv(x,i);dec(x);return r;}
 if(!ISV(v))err("nth: not a vector");if(IVAL(i)<0||IVAL(i)>=OBJ(v)->n)err("nth: index %lld out of range (count %u)",(long long)IVAL(i),OBJ(v)->n);V r=vat(v,(u32)IVAL(i));inc(r);return r;}
static bool isseq(V v);static i64 countv(V v);static i64 countve(V v){return isseq(v)?1:countv(v);} /* for empty?: a sequence made as it is read has a first item */
NI static i64 countv_(V v){if(IS(v,T_STR))return scount(v);if(isseq(v)){V x=seqvec(v,-1,"count");i64 c=OBJ(x)->n;dec(x);return c;}err("count: not a collection");return 0;}
static inline i64 countv(V v){if(v==NIL)return 0;if(LIKELY(ISV(v)||ISM(v)||(IS(v,T_STR)&&OBJ(v)->flag==1)))return OBJ(v)->n;return countv_(v);}
static void arity(Proto*p,int n){int k=0;if(p->name!=NIL){int g=gfind(p->name);if(g>=0&&IS(vm->gl[g].v,T_FN)&&FN(vm->gl[g].v)->p==p)k=(int)impn(g);} /* the *names* passed for you are not counted */
 err("%s: expected %d%s arguments, got %d",p->name==NIL?"fn":nm(p->name),p->npar-k,p->rest?"+":"",n-k);}
static inline V ncall(Native*t,V*a,int n){if(!(t->fl&1))for(int i=0;i<n;i++)if(UN(ISPTR(a[i])&&OBJ(a[i])->type>=T_OVEC))a[i]=flatown(a[i]);return t->f(a,n);}
#define SPECIAL ((Proto*)1)
/* MOD and its kin given anything but two small ints: the native's answer and the native's errors. A native owns its arguments,
   and when it raises the registers still hold theirs: so an operand the instruction only reads is counted once more, and that
   count is taken back by the unwinding (xq). */
NI static V ari_slow(int op,V a,V b,int fl){V q[2]={a,b};vm->xq=vm->arx;vm->xn=0;if(!(fl&1)&&ISPTR(a)){inc(a);vm->arx[vm->xn++]=a;}if(!(fl&2)&&ISPTR(b)){inc(b);vm->arx[vm->xn++]=b;}V r=vm->arinat[op]->f(q,2);vm->xn=0;return r;}
static bool isrun(const Frame*t){if(t->ip->op!=OP_PUSHH)return false;if(vm->op_question<0&&(vm->op_question=gfind(vm->s_question))<0)return false;int*tb=(int*)(uintptr_t)((V*)t->p)[t->ip->k];for(int j=1;j<=tb[0];j++)if((tb[j]&0xffffff)==vm->op_question)return true;return false;}
static bool findrun(i64 L){for(u32 i=vm->mtop;i;){Frame*t=&vm->frs[i-1];if(isrun(t)&&t->aux==(u32)L){int*tb=(int*)(uintptr_t)((V*)t->p)[t->ip->k];for(int j=1;j<=tb[0];j++)if((tb[j]&0xffffff)==vm->op_question){vm->sp_h=i-1;vm->sp_j=j-1;if((u32)i<vm->qlow)vm->qlow=i;return true;}}i=t->ip->op==OP_UNM?vm->frs[t->aux].prev:t->prev;}return false;}
static V*runslot(Frame*t){int*tb=(int*)(uintptr_t)((V*)t->p)[t->ip->k];for(int j=1;j<=tb[0];j++)if((tb[j]&0xffffff)==vm->op_question)return &MR(t)[t->ip->a+j-1];return 0;}
static bool isip(V x){return IS(x,T_TAGD)&&CACHE(x)->f==vm->s_inplace;}
static V*ipuniq(V*sl);static void ipret(Frame*u);
static const char*qn(Ques*o){return o->sym==vm->s_question?"a run's question":nm(o->sym);}
static bool findop(int id){for(u32 i=vm->mtop;i;){Frame*t=&vm->frs[i-1];if(t->ip->op==OP_PUSHH){int*tb=(int*)(uintptr_t)((V*)t->p)[t->ip->k];for(int j=1;j<=tb[0];j++){int g=tb[j]&0xffffff;if(g==id){vm->sp_h=i-1;vm->sp_j=j-1;if((u32)i<vm->qlow)vm->qlow=i;return true;}}}i=t->ip->op==OP_UNM?vm->frs[t->aux].prev:t->prev;}return false;}
// A plain answer pushes one frame that is both a return address and a marker hiding the handlers above its own.
static Ins unm_code[2]={{OP_CALL,0,0,0,0},{OP_UNM,0,0,0,0}};static Proto unm_proto={.code=unm_code,.nreg=1,.ncode=2,.self=NIL,.name=NIL};static V unm_k[2];
static Ins ipu_code[2]={{OP_CALL,0,0,0,0},{OP_UNM,0,0,0,0}};static Proto ipu_proto={.code=ipu_code,.nreg=1,.ncode=2,.self=NIL,.name=NIL};static V ipu_k[2]; /* the return from a clause answered in place with state */
// What lazy and memoize keep: a value whose computation asked nothing of code outside it (a handler below the frame
// force was called in, or the host). Each force keeps the watermark it found, and a force that ended by an escape
// is found gone by the next one, which takes its watermark back.
static void impure(const char*w){(void)w;vm->qlow=0;}
NI static void watched(V x){if(!vm->watch){dec(x);return;}for(u32 i=0;i<OBJ(vm->watch)->n;i++)if(veq(VEC(vm->watch)->d[i],x)){dec(x);return;}vm->watch=vpush(vm->watch,x);} /* takes x */
static void qdrop(int k){while(vm->nqst>k){vm->nqst--;if(vm->qst[vm->nqst].saved<vm->qlow)vm->qlow=vm->qst[vm->nqst].saved;}}
static void qtrim(void){while(vm->nqst&&vm->qst[vm->nqst-1].base>vm->mtop)qdrop(vm->nqst-1);}
static V*findcell(V l,V name){for(u32 i=vm->mtop;i;i=vm->frs[i-1].prev){Frame*t=&vm->frs[i-1];if(t->ip->op==OP_WITH&&t->aux==(u32)(l>>3)){if(i<vm->qlow)vm->qlow=i;return MR(t)+t->ip->b;}}err("the frame of %s is gone",nm(name));return 0;}
// Enter: callee in r[a] (or slot), args after it. Returns the proto to run, or NULL if handled (result in r[a]).
NI static void perform(V*q,int n,bool tail);
static V f_entries(V*a,int n_);static V mseq(V x,int w);
/* (range) and (repeat x), which never end: on the wrong-arity path of range and repeat, so their usual calls cost nothing more */
static V arity_alt(V f,int n){int*g=vm->aalt;if(g[0]==-2){g[0]=gfind(SYM("range"));g[1]=gfind(SYM("repeat"));g[2]=gfind(SYM("%range0"));g[3]=gfind(SYM("%repeat1"));}
 if(n==0&&g[0]>=0&&g[2]>=0&&vm->gl[g[0]].v==f)return vm->gl[g[2]].v;if(n==1&&g[1]>=0&&g[3]>=0&&vm->gl[g[1]].v==f)return vm->gl[g[3]].v;return HOLE;}
NI static Proto*enter_slow(V*r,int n,V f){
 if(IS(f,T_NATIVE)){Native*t=(Native*)OBJ(f);if(n<t->lo||(t->hi>=0&&n>t->hi))err("%s: wrong number of arguments (%d)",t->name,n);
  r[0]=ncall(t,r+1,n);OBJ(f)->rc--;return 0;}
 if(IS(f,T_OP)){Ques*o=(Ques*)OBJ(f);if(n!=o->np){if(o->host||o->uhost)err("*%s*: expected %d arguments, got %d",qn(o),o->np,n);err("%s: expected %d arguments, got %d",qn(o),o->np,n);}vm->sp_f=f;if(o->sym==vm->s_question?ISLBL(r[1])&&findrun((i64)(r[1]>>3)):findop((int)o->o.n))return SPECIAL;
  vm->qlow=0;if(vm->in_macro)err("no handler for %s: compile time has no host",qn(o));if(UN(vm->watch!=0)&&(o->host||o->uhost))watched(kw(nm(o->sym)));if(o->uhost){V x=o->uhost(vm,o->ud,r+1,n);if(UN(vm->pend_set)){vm->pend_set=false;dec(x);throwx(vm->pend,vm->pend_floor,true);}for(int i=1;i<=n;i++)dec(r[i]);r[0]=x;OBJ(f)->rc--;return 0;}
  if(!o->host){if(o->sym==vm->s_question)err("no handler for this question: the run it belongs to is not around it (it was kept after that run ended)");err("no handler for %s",qn(o));}r[0]=o->host(r+1,n);OBJ(f)->rc--;return 0;}
 if(IS(f,T_CONT)){if(n!=1)err("the rest: expected 1 arguments, got %d",n);vm->sp_f=f;return SPECIAL;}
 if(ISV(f)){if(n!=1)err("vector call: expected 1 arguments, got %d",n);V x=nthv(f,r[1]);dec(f);r[0]=x;return 0;}
 if(ISKW(f)){if(n<1||n>2)err("keyword call takes 1 or 2 arguments");V d=n==2?r[2]:NIL;V x=getv(r[1],f,d);dec(r[1]);dec(d);r[0]=x;return 0;}
 if(ISM(f)){if(n!=1&&n!=2)err("a map or set called takes a key and maybe a default");V x=getv(f,r[1],n==2?r[2]:NIL);dec(r[1]);if(n==2)dec(r[2]);dec(f);r[0]=x;return 0;}
 if(!IS(f,T_FN)){Buf q={0};pr(&q,f,true);char t[128];snprintf(t,128,"%s",q.s);free(q.s);err("not a function: %s",f==HOLE?"undefined global":t);}
 Proto*p=FN(f)->p;
 if(p->sig==-2){int m=p->npar-1;if(!p->rest&&n>m)err("%s: no arity takes %d argument%s",p->name==NIL?"fn":nm(p->name),n,n==1?"":"s"); /* [%argc %a0..%a(m-1) & %rest] */
  V rv;if(p->rest){int e=n>m?n-m:0;Vec*v=mkvec(e);memcpy(v->d,r+1+m,8ull*e);rv=PTR(v);}else rv=NIL;
  int k=n<m?n:m;memmove(r+2,r+1,8ull*k);r[1]=INT(n);for(int i=k;i<m;i++)r[2+i]=NIL;if(p->rest)r[2+m]=rv;return p;}
 if(p->rest?n<p->npar:n!=p->npar){V alt=arity_alt(f,n);if(alt!=HOLE){r[0]=call(alt,r+1,n);OBJ(f)->rc--;return 0;}arity(p,n);}if(!p->rest)return p;
 Vec*v=mkvec(n-p->npar);memcpy(v->d,r+1+p->npar,8ull*(n-p->npar));for(int i=p->npar;i<n;i++)r[1+i]=NIL;r[1+p->npar]=PTR(v);return p;}
/* apply: the last of the n arguments at q[1..n] is a collection, and its items take its place; the new count */
NI static int spread(V*q,int n){V x=q[n]=flatown(q[n]);if(x!=NIL&&!IS(x,T_VEC)){if(isseq(x)){V y=seqvec(x,-1,"apply");dec(x);x=q[n]=y;}else if(IS(x,T_MAP))x=q[n]=mseq(x,2);else if(IS(x,T_STR)){V t[1]={x};x=q[n]=f_entries(t,1);}else err("apply: the last argument is not a collection");}int m=x==NIL?0:(int)OBJ(x)->n;if(UN(q+n+m+1200>vm->stk_end))err("stack overflow");for(int i=0;i<m;i++){V y=VEC(x)->d[i];inc(y);q[n+i]=y;}if(!m)q[n]=NIL;dec(x);vm->xq=q+n+1;vm->xn=m-1;return n+m-1;}
#define CHECK(p,rr) if(UN((rr)+(p)->nreg+600>vm->stk_end||fs+4>vm->fr_end)){SV;err("stack overflow");}
#define SV do{*(const Ins*volatile*)&vm->cur.ip=ip;*(V*volatile*)&vm->cur.r=r;*(Frame*volatile*)&vm->cur.fs=fs;*(V*volatile*)&vm->cur.K=K;}while(0)
#define LD (ip=vm->cur.ip,r=vm->cur.r,fs=vm->cur.fs,K=vm->cur.K)
/* Where an error was raised: the function and line of the code running, then of each caller. call() leaves a frame
   whose caller is a native (map, reduce...); fr_ip/fr_K keep where that native was called from. */
static void trc_put(Proto*p,int ln){if(!ln)return; /* the prelude: no line, not shown */
 if(vm->ntrc&&vm->trc[vm->ntrc-1].p==p&&vm->trc[vm->ntrc-1].line==ln){vm->trc[vm->ntrc-1].n++;return;}if(vm->ntrc<12)vm->trc[vm->ntrc++]=(typeof(vm->trc[0])){p,ln,1};else vm->trc_more++;}
/* The frames an instruction stands for: its function's, or, inside copied bodies, the ones the calls would have left: a call
   pushes one, a call in tail position takes its caller's place and is remembered as the last tail call there (as tcs does).
   top: only the innermost (the caller a tail call replaced). Says whether the function's own frame was replaced. */
static bool trace_add_(V*K,const Ins*ip,int top){ /* top 2: the frame is waiting in a native that called back; the VM does not show what its last tail call replaced there, so neither do the copies */if(!K)return false;Proto*p=(Proto*)(uintptr_t)K[-1];if(!p||!p->lines||ip<p->code||ip>=p->code+p->ncode)return false;int w=p->lines[ip-p->code],o=w>>LNB;
 if(o<=0||o>p->ninl){trc_put(p,w&LNM);return false;}if(top==1){trc_put(p->inl[o-1].p,w&LNM);return false;}
 int ch[64],k=0;for(int x=o;x>0&&x<=p->ninl&&k<64;x=p->inl[x-1].at>>LNB)ch[k++]=x; /* innermost first */
 struct{Proto*p;int line;Proto*tp;int tl;}fr[66];int nf=0;fr[nf++]=(typeof(fr[0])){p,0,0,0};
 for(int i=k;i--;){struct Inl*x=&p->inl[ch[i]-1];Proto*from=i+1<k?p->inl[ch[i+1]-1].p:p;if(x->tail){fr[nf-1].p=x->p;fr[nf-1].tp=from;fr[nf-1].tl=x->at&LNM;}else{fr[nf-1].line=x->at&LNM;fr[nf++]=(typeof(fr[0])){x->p,0,0,0};}}
 fr[nf-1].line=w&LNM;for(int i=nf;i--;){trc_put(fr[i].p,fr[i].line);if(fr[i].tp&&!(top==2&&i==nf-1))trc_put(fr[i].tp,fr[i].tl);}return fr[0].tp!=0;}
static bool trace_add(V*K,const Ins*ip){return trace_add_(K,ip,0);}
static Ins halt_code[2];
static void tc_add(i64 i,V*K,V*r){(void)r;if(!vm->tcs||i<0||vm->tcs[i].to!=K)return;const Ins*ip=vm->tcs[i].ip;for(u32 j=vm->nallp;j--;){Proto*p=vm->allp[j];if(ip>=p->code&&ip<p->code+p->ncode){trace_add_(p->k,ip,1);return;}}} /* a tail call replaced its caller: show the caller too */
static void trace_take(void){vm->ntrc=vm->trc_more=0;if(!vm->cur.K||!vm->cur.fs)return;if(!trace_add(vm->cur.K,vm->cur.ip))tc_add(vm->cur.fs-vm->frs,vm->cur.K,vm->cur.r);int walked=0;
 for(Frame*f=vm->cur.fs-1;f>=vm->frs&&walked<200;f--,walked++){if(f->ip==halt_code+1){i64 i=f-vm->frs;if(vm->fr_K&&vm->fr_K[i])trace_add_(vm->fr_K[i],vm->fr_ip[i],2);continue;}if(!trace_add((V*)f->p,f->ip-1))tc_add(f-vm->frs,(V*)f->p,f->r);}}
/* the same error raised again: a run passing it on, from a caller of where it began, keeps the first trace; raised
   anew from elsewhere (a literal raised twice), it takes the new one */
static void trace_again(void){typeof(vm->trc[0]) o[12];int on=vm->ntrc,om=vm->trc_more;memcpy(o,vm->trc,sizeof o);trace_take();bool sub=vm->ntrc<=on&&!vm->trc_more;
 for(int i=0;sub&&i<vm->ntrc;i++)sub=vm->trc[i].p==o[on-vm->ntrc+i].p&&vm->trc[i].line==o[on-vm->ntrc+i].line;if(sub){memcpy(vm->trc,o,sizeof o);vm->ntrc=on;vm->trc_more=om;}}
static const u8 noresult[256]={[OP_HALT]=1,[OP_JF]=1,[OP_JNLT]=1,[OP_JNLE]=1,[OP_JNEQ]=1,[OP_JNLTI]=1,[OP_JNLEI]=1,[OP_JNGTI]=1,[OP_JNGEI]=1,[OP_JNVEC]=1,[OP_JNEQI]=1}; // what they leave in a is not a result
static inline Set activeset(const Ins*ip,V*K,bool top){Proto*p=(Proto*)(uintptr_t)K[-1];Set s=owned(p)[ip-p->code];if(!top){const Ins*q=ip-1;if(!noresult[q->op])del(&s,q->a);}return s;}
static void dropact(const Ins*ip,V*r,V*K,bool top,Set*keepset){Set s=activeset(ip,K,top);for(int w=0;w<4;w++){u64 m=s.w[w]&~(keepset?keepset->w[w]:0);while(m){int b=__builtin_ctzll(m);m&=m-1;dec(r[w*64+b]);}}}
// Throw frames away until something wants the value. cur is where to go on; false: nothing in this run.
static bool unwind(void){V v=vm->err_val;i64 floor=vm->err_floor;bool ab=vm->err_abort,top=true;const Ins*ip=vm->cur.ip;V*r=vm->cur.r,*K=vm->cur.K;Frame*fs=vm->cur.fs;vm->err_val=NIL;while(vm->xn>0)dec(vm->xq[--vm->xn]);if(vm->tk){*vm->tk=*vm->tka;*vm->tka=NIL;vm->tk=0;}
 for(;;){Frame*t=fs-1;
  if(!MARKED(t)){dropact(ip,r,K,top,0);if(t==vm->run_base){vm->err_val=v;vm->err_floor=floor;return false;}ip=t->ip;r=t->r;K=(V*)t->p;top=false;fs--;continue;}
  i64 i=t-vm->frs;const Ins*q=t->ip;vm->mtop=t->prev;qtrim();
  if(q->op==OP_PUSHT&&!ab&&i<floor){Set*H=(Set*)(uintptr_t)K[q[1].k];Set hh=*H;add(&hh,0);dropact(ip,r,K,top,&hh);r[q->a]=v;vm->cur=(struct Cur){q+q->k,r,t,K};return true;}
  if(q->op==OP_PUSHH&&ab&&i==floor){Vec*x=VEC(v);V cl=r[q->a+IVAL(x->d[0])];inc(cl);Proto*p=FN(cl)->p;dropact(ip,r,K,top,0);int n=x->o.n-1;r[0]=cl;if(!p->ncap){dec(cl);r[0]=0;}for(int j=1;j<=n;j++){r[j]=x->d[j];inc(x->d[j]);}dec(v);vm->cur=(struct Cur){p->code,r,t,p->k};return true;}
  if(q->op==OP_UNM){if(!ab&&t->aux<floor)floor=t->aux;dropact(ip,r,K,top,0);ip=unm_code+1;K=unm_k+1;top=false;}
  fs--;}}
static void need(V*q,Frame*fs){if(q+1200>vm->stk_end||fs+8>vm->fr_end)err("stack overflow");}
// Ask an op that a handler on the stack answers, or call the rest. cur is the call; q the callee's window.
NI static void perform(V*q,int n,bool tail){if(vm->sp_n){n=vm->sp_n;vm->sp_n=0;}V f=vm->sp_f;Frame*fs=vm->cur.fs;V*r=vm->cur.r;need(q+n,fs);
 if(IS(f,T_CONT)){Cont*c=(Cont*)OBJ(f);u32 N=c->o.n,F=c->o.cap;if(q+N+1200>vm->stk_end||fs+F+8>vm->fr_end)err("stack overflow");V v=q[1];
  if(tail){dec(r[0]);q=r;}else{*fs++=(Frame){vm->cur.ip+1,r,(Proto*)vm->cur.K,0,0};}
  u32 H=(u32)(fs-vm->frs);Frame*g=CFR(c);memcpy(q,c->d,8ull*N);
  for(u32 i=0;i<F;i++){Frame x=g[i];x.r=(V*)((char*)q+(intptr_t)x.r);if(MARKED(&x)){x.prev=i?x.prev+H:vm->mtop;if(x.ip->op==OP_UNM)x.aux+=H;}fs[i]=x;}
  vm->mtop=(u32)c->mt+H;fs+=F;if(c->o.rc==1)dealloc(c,osize(&c->o));else{c->o.rc--;for(u32 i=0;i<N;i++)inc(q[i]);}
  if(UN(isip(v))&&F&&isrun(&vm->frs[H])){V*sl=runslot(&vm->frs[H]);V t=CACHE(v)->v;u32 m=OBJ(t)->n-1;Vec*w=mkvec(m);for(u32 i=0;i<m;i++){w->d[i]=VEC(t)->d[i+1];inc(w->d[i]);}V x=VEC(t)->d[0];inc(x);dec(v);v=x;dec(*sl);*sl=mktag(vm->s_inplace,PTR(w));}
  q[N]=v;fs--;vm->cur=(struct Cur){fs->ip,fs->r,fs,(V*)fs->p};
  return;}
 Frame*t=&vm->frs[vm->sp_h];V cl=MR(t)[t->ip->a+vm->sp_j];int kind=((int*)(uintptr_t)((V*)t->p)[t->ip->k])[vm->sp_j+1]>>24;
 bool ipst=false;if(UN(isip(cl))){V*sl=ipuniq(&MR(t)[t->ip->a+vm->sp_j]);Vec*w=VEC(CACHE(*sl)->v);
  if(w->o.n==1){if(vm->ipg<0)vm->ipg=gslot(SYM("%ip-each"));cl=vm->gl[vm->ipg].v;if(!IS(cl,T_FN))err("%%ip-each is missing");dec(q[1]);q[1]=w->d[0];inc(q[1]);}
  else{cl=w->d[0];dec(q[1]);q[1]=w->d[1];w->d[1]=NIL;ipst=true;}kind=C_PLAIN;}
 Proto*p=FN(cl)->p;
 if(p->sig!=n+(kind==C_REST))err("%s: handler clause expected %d arguments, got %d",qn((Ques*)OBJ(f)),p->npar,n);
 if(kind==C_ABORT){V x=PTR(mkvec(n+1));VEC(x)->d[0]=INT(vm->sp_j);for(int i=1;i<=n;i++){VEC(x)->d[i]=q[i];q[i]=NIL;}OBJ(f)->rc--;q[0]=NIL;throwx(x,vm->sp_h,true);}
 if(kind==C_REST&&t<=vm->run_base)err("%s: cannot pause across a call from the host%s",qn((Ques*)OBJ(f)),vm->seq_reading?vm->seq_reading:"");
 OBJ(f)->rc--;
 if(tail){dec(r[0]);memmove(r+1,q+1,8ull*n);q=r;}else{*fs++=(Frame){vm->cur.ip+1,r,(Proto*)vm->cur.K,0,0};}
 if(kind==C_PLAIN){*fs=(Frame){(ipst?ipu_code:unm_code)+1,(V*)((uintptr_t)q|1),(Proto*)((ipst?ipu_k:unm_k)+1),vm->mtop,(u32)vm->sp_h};vm->mtop=(u32)(fs-vm->frs)+1;fs++;
  if(p->ncap){inc(cl);q[0]=cl;}else q[0]=0;vm->cur=(struct Cur){p->code,q,fs,p->k};return;}
 u32 h=(u32)vm->sp_h;V*b=MR(t);u32 N=(u32)(q-b),F=(u32)(fs-t);Cont*c=(Cont*)mk(sizeof(Cont)+8ull*N+sizeof(Frame)*F,T_CONT,N,F);memset(c->d,0,8ull*N);c->mt=vm->mtop-h;Frame*g=CFR(c);
 for(u32 i=0;i<F;i++){Frame x=t[i];if(MARKED(&x)){x.prev=i?x.prev-h:0;if(x.ip->op==OP_UNM)x.aux-=h;}else{Set s=activeset(x.ip,(V*)x.p,false);for(int w=0;w<4;w++){u64 m=s.w[w];while(m){int j=w*64+__builtin_ctzll(m);m&=m-1;c->d[(x.r-b)+j]=x.r[j];}}}x.r=(V*)((char*)x.r-(char*)b);g[i]=x;}
 inc(cl);V tmp[256];memcpy(tmp,q+1,8ull*n);memcpy(b+1,tmp,8ull*n);b[n+1]=PTR(c);b[0]=p->ncap?cl:0;if(!p->ncap)dec(cl);
 vm->mtop=t->prev;qtrim();vm->cur=(struct Cur){p->code,b,t,p->k};}
static V f_conj(V*,int),f_assoc(V*,int);
NI static bool vecis(V v,u32 fl,u32 n,V k){u32 m=OBJ(v)->n;if(!(fl&2?m>=n:m==n))return false;if(!(fl&8))return true;if(!m)return false;V x=getv(v,INT(0),NIL);bool t=x==k;dec(x);return t;} /* JNVEC of a vector that is not flat */
#if THREADED
#define ARGS const Ins*ip,V*r,Frame*fs,V*K
typedef __attribute__((preserve_none)) void(*Op)(ARGS);
#define X(n) __attribute__((preserve_none)) static void op_##n(ARGS);
OPS(X)
#undef X
#if !defined(LN_LIB)&&!defined(LN_AOT)
#define LN_INTR
#else
const
#endif
static Op optab[]={
#define X(n) op_##n,
OPS(X)
#undef X
};
#define NEXT __attribute__((musttail)) return optab[ip->op](ip,r,fs,K)
#define O(n) __attribute__((preserve_none)) static void op_##n(ARGS){(void)K;(void)fs;
#define END }
#define STOP return
#else
#if !defined(LN_LIB)&&!defined(LN_AOT)
#define LN_INTR_SW
static volatile sig_atomic_t intr_flag,intr_n;
#endif
#define NEXT goto dispatch
#define O(n) case OP_##n:{
#define END }
#define STOP return
static void exec(const Ins*ip,V*r,Frame*fs,V*K){dispatch:
#ifdef LN_INTR_SW
 if(UN(intr_flag)){intr_flag=0;SV;err("interrupted");}
#endif
 switch(ip->op){
#endif
#define A r[ip->a]
#define B r[ip->b]
#define C r[ip->c]
O(LOADK){V v=K[ip->k];inc(v);A=v;}ip++;NEXT;END
O(LOADV)A=(V)(i64)ip->k;ip++;NEXT;END
O(MOV)A=B;ip++;NEXT;END
O(COPY){V v=B;inc(v);A=v;}ip++;NEXT;END
O(DROP)dec(A);ip++;NEXT;END
O(CAP){V v=ip->k<0?r[0]:FN(r[0])->cap[ip->k];inc(v);A=v;}ip++;NEXT;END
O(GET_G){V v=vm->gl[ip->k].v;if(UN(v==HOLE)){SV;err("undefined: %s",nm(vm->gl[ip->k].sym));}inc(v);A=v;}ip++;NEXT;END
O(DEF_G){SV;impure("def");if(UN(vm->watch!=0))watched(vm->gl[ip->k].sym);V o=vm->gl[ip->k].v;if(o&&o!=A)vm->epoch++;vm->gl[ip->k].v=A;vm->gl[ip->k].macro=ip->b;if(UN(vm->gl[ip->k].inlined)&&!vm->booting)gs_def(ip->k);dec(o);}ip++;NEXT;END
O(JMP)ip+=ip->k;NEXT;END
O(JF){V v=A;if(FALSY(v))ip+=ip->k;else{dec(v);ip++;}}NEXT;END
O(ADD){V a=B,b=C;i64 x;if(UN(((a|b)&7)||__builtin_add_overflow((i64)a,(i64)b,&x))){SV;A=arith_d(0,a,b,ip->k);}else A=x;}ip++;NEXT;END
O(SUB){V a=B,b=C;i64 x;if(UN(((a|b)&7)||__builtin_sub_overflow((i64)a,(i64)b,&x))){SV;A=arith_d(1,a,b,ip->k);}else A=x;}ip++;NEXT;END
O(MUL){V a=B,b=C;i64 x;if(UN(((a|b)&7)||__builtin_mul_overflow(IVAL(a),(i64)b,&x))){SV;A=arith_d(2,a,b,ip->k);}else A=x;}ip++;NEXT;END
O(ADDI){V a=B;i64 x;if(UN((a&7)||__builtin_add_overflow((i64)a,(i64)INT(ip->k),&x))){SV;A=arith_d(0,a,INT(ip->k),ip->c);}else A=x;}ip++;NEXT;END
O(MULI){V a=B;i64 x;if(UN((a&7)||__builtin_mul_overflow((i64)a,(i64)ip->k,&x))){SV;A=arith_d(2,a,INT(ip->k),ip->c);}else A=x;}ip++;NEXT;END
/* x, y: the operands as they are (a small int is its value times 8, so % & | ^ need no shifts) */
#define ARIOP(N,id,ok,ex) O(N){V a=B,b=C;i64 x=(i64)a,y=(i64)b;(void)x;(void)y;if(LIKELY(!((a|b)&7)&&(ok)))A=(V)(ex);else{SV;A=ari_slow(id,a,b,ip->k);}}ip++;NEXT;END \
 O(N##I){V a=B,b=INT(ip->k);i64 x=(i64)a,y=(i64)b;(void)x;(void)y;if(LIKELY(!(a&7)&&(ok)))A=(V)(ex);else{SV;A=ari_slow(id,a,b,ip->c|2);}}ip++;NEXT;END
ARIOP(MOD,0,y!=0,({i64 q=y>>3,m=(x>>3)%q;(m&&(m^q)<0?m+q:m)*8;})) /* the values themselves are divided, not the tagged words: a division takes longer the longer its operands */
ARIOP(QUOT,1,y!=0&&x!=INT64_MIN,((x>>3)/(y>>3))*8)
ARIOP(REM,2,y!=0,((x>>3)%(y>>3))*8)
ARIOP(BAND,3,true,x&y)
ARIOP(BOR,4,true,x|y)
ARIOP(BXOR,5,true,x^y)
ARIOP(SHL,6,(u64)y<=480&&(i64)((u64)x<<(y>>3))>>(y>>3)==x,(u64)x<<(y>>3))
ARIOP(SHR,7,(u64)y<=480,(x>>(y>>3))&~(i64)7)
O(LT){V a=B,b=C;A=BOOL(UN((a|b)&7)?({SV;lt_d(a,b,ip->k);}):(i64)a<(i64)b);}ip++;NEXT;END
O(LE){V a=B,b=C;A=BOOL(UN((a|b)&7)?({SV;le_d(a,b,ip->k);}):(i64)a<=(i64)b);}ip++;NEXT;END
O(EQ){V a=B,b=C;A=BOOL(UN((a|b)&7)?({SV;EQFAST(a,b,ip->k);}):a==b);}ip++;NEXT;END
O(JNLT){V a=A,b=B;bool t=UN((a|b)&7)?({SV;lt_d(a,b,ip->c&3);}):(i64)a<(i64)b;ip+=t^(ip->c>>2)?1:ip->k;}NEXT;END
O(JNLE){V a=A,b=B;bool t=UN((a|b)&7)?({SV;le_d(a,b,ip->c&3);}):(i64)a<=(i64)b;ip+=t^(ip->c>>2)?1:ip->k;}NEXT;END
O(JNEQ){V a=A,b=B;bool t=UN((a|b)&7)?({SV;EQFAST(a,b,ip->c&3);}):a==b;ip+=t^(ip->c>>2)?1:ip->k;}NEXT;END
#define CMPI(nm_,fast,slow) O(nm_){V a=A,k=INT(ip[1].k);bool t=UN(a&7)?({SV;(slow);}):((i64)a fast (i64)k);ip+=t^(ip->b>>2)?2:ip->k;}NEXT;END
CMPI(JNLTI,<,lt_d(a,k,ip->b&1))
CMPI(JNLEI,<=,le_d(a,k,ip->b&1))
CMPI(JNGTI,>,lt_d(k,a,(ip->b&1)<<1))
CMPI(JNGEI,>=,le_d(k,a,(ip->b&1)<<1))
O(JNVEC){V v=A;u32 n=ip->c,fl=ip->b;bool t=false;if(LIKELY(IS(v,T_VEC))){u32 m=OBJ(v)->n;t=(fl&2?m>=n:m==n)&&(!(fl&8)||(m&&VEC(v)->d[0]==(V)(i64)ip[1].k));}else if(UN(IS(v,T_OVEC))){SV;t=vecis(v,fl,n,(V)(i64)ip[1].k);}if(fl&1)dec(v);ip+=t?2:ip->k;}NEXT;END
O(JNEQI){V a=A;bool t;if(ip->b&2){t=a==(V)(i64)ip[1].k;if(ip->b&1)dec(a);}else{V k=INT(ip[1].k);t=UN(a&7)?({SV;EQFAST(a,k,ip->b&1);}):a==k;}ip+=t^(ip->b>>2&1)?2:ip->k;}NEXT;END /* b: 1 a is owned, 2 k is nil, true, false or a keyword (equal only to itself) rather than an integer, 4 jump when equal */
O(NTH){V v=B,i=C,x;if(IS(v,T_VEC)&&ISINT(i)&&(u64)IVAL(i)<OBJ(v)->n){x=VEC(v)->d[IVAL(i)];inc(x);}else{SV;x=nthv(v,i);}if(ip->k&1)dec(v);if(UN(ip->k&2))dec(i);A=x;}ip++;NEXT;END
O(NTHI){V v=B,x;u32 i=(u32)ip->k;if(LIKELY(IS(v,T_VEC)&&i<OBJ(v)->n)){x=VEC(v)->d[i];inc(x);}else{SV;x=nthv(v,INT(i));}if(ip->c)dec(v);A=x;}ip++;NEXT;END /* nth with a constant index */
O(GET){V m=B,k=C,x;if(LIKELY(IS(m,T_VEC)&&ISINT(k)&&(u64)IVAL(k)<OBJ(m)->n)){x=VEC(m)->d[IVAL(k)];inc(x);}else{SV;x=getv(m,k,NIL);}if(ip->k&1)dec(m);if(ip->k&2)dec(k);A=x;}ip++;NEXT;END
O(GETI){V m=B,x;u32 i=(u32)ip->k;if(LIKELY(IS(m,T_VEC)&&i<OBJ(m)->n)){x=VEC(m)->d[i];inc(x);}else{SV;x=getv(m,INT(i),NIL);}if(ip->c)dec(m);A=x;}ip++;NEXT;END /* get with a constant index */
O(COUNT){SV;V v=B;i64 c=LIKELY(ISV(v)||ISM(v)||(IS(v,T_STR)&&OBJ(v)->flag==1))?(i64)OBJ(v)->n:ip->c?countve(v):countv(v);if(ip->k)dec(v);A=INT(c);}ip++;NEXT;END
/* (v i), (m k) and (:k m) with no call: the value goes to q[0], then DONE */
#define COLLCALL(DONE) if(UN(!IS(f,T_FN))&&n==1){V i_=q[1],x_;\
  if(IS(f,T_VEC)&&ISINT(i_)&&(u64)IVAL(i_)<OBJ(f)->n){x_=VEC(f)->d[IVAL(i_)];inc(x_);dec(f);q[0]=x_;DONE;}\
  if(IS(f,T_MAP)){if(ISPTR(i_)){SV;}Ent*e_=mfind(MAP(f),vhash(i_),i_);x_=e_?e_->v:NIL;inc(x_);dec(f);dec(i_);q[0]=x_;DONE;}\
  if(ISKW(f)&&IS(i_,T_MAP)){Ent*e_=mfind(MAP(i_),vhash(f),f);x_=e_?e_->v:NIL;inc(x_);dec(i_);q[0]=x_;DONE;}}
O(CALL){V*q=r+ip->a;V f=q[0];int n=ip->c;Proto*p;
 COLLCALL(ip++;NEXT);
 if(UN(!IS(f,T_FN)||FN(f)->p->sig!=n)){SV;p=enter_slow(q,n,f);if(!p){ip++;NEXT;}if(UN(p==SPECIAL)){perform(q,n,false);LD;NEXT;}}else p=FN(f)->p;
 CHECK(p,q);if(!p->ncap){OBJ(f)->rc--;q[0]=0;}fs->ip=ip+1;fs->r=r;fs->p=(Proto*)K;fs++;r=q;K=p->k;ip=p->code;}NEXT;END
O(CALLG){V*q=r+ip->a;V f=vm->gl[ip->k].v;int n=ip->c;Proto*p;
 if(UN(!IS(f,T_FN))&&n==1){V i_=q[1],x_; /* a global vector or map called: as COLLCALL, with f the global's own */
  if(IS(f,T_VEC)&&ISINT(i_)&&(u64)IVAL(i_)<OBJ(f)->n){x_=VEC(f)->d[IVAL(i_)];inc(x_);q[0]=x_;ip++;NEXT;}
  if(IS(f,T_MAP)){if(ISPTR(i_)){SV;}Ent*e_=mfind(MAP(f),vhash(i_),i_);x_=e_?e_->v:NIL;inc(x_);dec(i_);q[0]=x_;ip++;NEXT;}}
 if(UN(!IS(f,T_FN)||FN(f)->p->sig!=n)){SV;if(UN(f==HOLE))err("undefined: %s",nm(vm->gl[ip->k].sym));inc(f);q[0]=f;vm->xq=q;vm->xn=1;p=enter_slow(q,n,f);if(!p){vm->xn=0;ip++;NEXT;}if(UN(p==SPECIAL)){perform(q,n,false);vm->xn=0;LD;NEXT;}vm->xn=0;if(!p->ncap)OBJ(f)->rc--;}else{p=FN(f)->p;if(UN(p->ncap))inc(f);}
 CHECK(p,q);q[0]=p->ncap?f:0;fs->ip=ip+1;fs->r=r;fs->p=(Proto*)K;fs++;r=q;K=p->k;ip=p->code;}NEXT;END
O(ASK){V*q=r+ip->a;V f=vm->gl[ip->k].v;int n=ip->c;
 if(UN(n==2&&IS(f,T_OP)&&((Ques*)OBJ(f))->sym==vm->s_question&&ISLBL(q[1])&&findrun((i64)(q[1]>>3)))){Frame*t=&vm->frs[vm->sp_h];V*sl=&MR(t)[t->ip->a+vm->sp_j];/* a question answered in place */
  if(isip(*sl)){Vec*w=VEC(CACHE(*sl)->v);V cl;bool st=w->o.n==2;if(st){ipuniq(sl);w=VEC(CACHE(*sl)->v);cl=w->d[0];q[1]=w->d[1];w->d[1]=NIL;}else{if(vm->ipg<0)vm->ipg=gslot(SYM("%ip-each"));cl=vm->gl[vm->ipg].v;q[1]=w->d[0];inc(q[1]);}
   if(LIKELY(IS(cl,T_FN)&&FN(cl)->p->sig==2)){Proto*p=FN(cl)->p;CHECK(p,q);fs->ip=ip+1;fs->r=r;fs->p=(Proto*)K;fs++;fs->ip=(st?ipu_code:unm_code)+1;fs->r=(V*)((uintptr_t)q|1);fs->p=(Proto*)((st?ipu_k:unm_k)+1);fs->prev=vm->mtop;fs->aux=(u32)vm->sp_h;vm->mtop=(u32)(fs-vm->frs)+1;fs++;
    if(p->ncap){inc(cl);q[0]=cl;}else q[0]=0;r=q;K=p->k;ip=p->code;NEXT;}
   SV;err("answering in place: %%ip-each is missing");}}
 if(LIKELY(IS(f,T_OP)&&((Ques*)OBJ(f))->np==n&&findop((int)OBJ(f)->n))){Frame*t=&vm->frs[vm->sp_h];
  if(((int*)(uintptr_t)((V*)t->p)[t->ip->k])[vm->sp_j+1]>>24==C_PLAIN){V cl=MR(t)[t->ip->a+vm->sp_j];Proto*p=FN(cl)->p;
   if(LIKELY(p->sig==n)){CHECK(p,q);fs->ip=ip+1;fs->r=r;fs->p=(Proto*)K;fs++;fs->ip=unm_code+1;fs->r=(V*)((uintptr_t)q|1);fs->p=(Proto*)(unm_k+1);fs->prev=vm->mtop;fs->aux=(u32)vm->sp_h;vm->mtop=(u32)(fs-vm->frs)+1;fs++;if(p->ncap){OBJ(cl)->rc++;q[0]=cl;}else q[0]=0;r=q;K=p->k;ip=p->code;NEXT;}}}
 SV;if(UN(f==HOLE))err("undefined: %s",nm(vm->gl[ip->k].sym));inc(f);q[0]=f;vm->xq=q;vm->xn=1;Proto*p=IS(f,T_FN)&&FN(f)->p->sig==n?FN(f)->p:enter_slow(q,n,f);if(!p){vm->xn=0;ip++;NEXT;}if(p==SPECIAL){perform(q,n,false);vm->xn=0;LD;NEXT;}vm->xn=0;
 CHECK(p,q);if(!p->ncap)OBJ(f)->rc--;q[0]=p->ncap?f:0;fs->ip=ip+1;fs->r=r;fs->p=(Proto*)K;fs++;r=q;K=p->k;ip=p->code;}NEXT;END
O(TCALL){V*q=r+ip->a;V f=q[0];int n=ip->c;Proto*p;
 COLLCALL({dec(r[0]);V v_=q[0];fs--;r[0]=v_;ip=fs->ip;r=fs->r;K=(V*)fs->p;NEXT;});
 if(UN(!IS(f,T_FN)||FN(f)->p->sig!=n)){SV;p=enter_slow(q,n,f);if(UN(p==SPECIAL)){perform(q,n,true);LD;NEXT;}if(!p){dec(r[0]);V v=q[0];fs--;r[0]=v;ip=fs->ip;r=fs->r;K=(V*)fs->p;NEXT;}n=p->npar+p->rest;}else p=FN(f)->p;
 CHECK(p,r);if(!p->ncap)OBJ(f)->rc--;dec(r[0]);r[0]=p->ncap?f:0;for(int i=1;i<=n;i++)r[i]=q[i];vm->tcs[fs-vm->frs]=(struct Tc){ip,p->k};K=p->k;ip=p->code;}NEXT;END
O(TCALLG){V*q=r+ip->a;V f=vm->gl[ip->k].v;int n=ip->c;Proto*p;
 if(UN(!IS(f,T_FN)||FN(f)->p->sig!=n)){SV;if(UN(f==HOLE))err("undefined: %s",nm(vm->gl[ip->k].sym));inc(f);q[0]=f;vm->xq=q;vm->xn=1;p=enter_slow(q,n,f);if(UN(p==SPECIAL)){perform(q,n,true);vm->xn=0;LD;NEXT;}vm->xn=0;if(!p){dec(r[0]);V v=q[0];fs--;r[0]=v;ip=fs->ip;r=fs->r;K=(V*)fs->p;NEXT;}n=p->npar+p->rest;if(!p->ncap)OBJ(f)->rc--;}else{p=FN(f)->p;if(UN(p->ncap))inc(f);}
 CHECK(p,r);dec(r[0]);r[0]=p->ncap?f:0;for(int i=1;i<=n;i++)r[i]=q[i];vm->tcs[fs-vm->frs]=(struct Tc){ip,p->k};K=p->k;ip=p->code;}NEXT;END
O(RET){V v=A;dec(r[0]);r[0]=v;fs--;ip=fs->ip;V*q=fs->r;K=(V*)fs->p;r=q;}NEXT;END
O(CLOS){Proto*p=(Proto*)K[ip->k];Fn*f=(Fn*)mk(sizeof(Fn)+8ull*ip->c,T_FN,ip->c,0);f->p=p;for(int i=0;i<ip->c;i++)f->cap[i]=r[ip->b+i];A=PTR(f);}ip++;NEXT;END
O(MKVEC){Vec*v=mkvec(ip->c);for(int i=0;i<ip->c;i++)v->d[i]=r[ip->b+i];A=PTR(v);}ip++;NEXT;END
O(QSET){V v=B;u32 k=(u32)ip->k;if(LIKELY(ISPTR(v)&&OBJ(v)->rc==1&&!(OBJ(v)->pad&0x8000))){V x=k&16384?(V)(k>>16):r[k&255];int sk=QSKIP(k);
  if(k&512){if(LIKELY(IS(v,T_VEC)&&OBJ(v)->n<OBJ(v)->cap)){if(!(k&256))inc(x);VEC(v)->d[OBJ(v)->n++]=x;r[ip[sk-1].a]=v;ip+=sk;NEXT;}}
  else{V i=C;if(LIKELY(IS(v,T_VEC)&&ISINT(i)&&(u64)IVAL(i)<OBJ(v)->n)){if(!(k&256))inc(x);V*sl=&VEC(v)->d[IVAL(i)];V o=*sl;*sl=x;dec(o);r[ip[sk-1].a]=v;ip+=sk;NEXT;}
   if(IS(v,T_MAP)&&OBJ(v)->flag!=1&&ISINT(i)){Ent*e=mfind(MAP(v),vhash(i),i);if(LIKELY(e!=0)){if(!(k&256))inc(x);V o=e->v;e->v=x;dec(o);r[ip[sk-1].a]=v;ip+=sk;NEXT;}}}}}
 ip++;NEXT;END
O(QGET){V m=B,i=C;u32 k=(u32)ip->k;if(LIKELY(ISINT(i)&&ISPTR(m))){V x;bool dt=(k&768)==768&&!(k&16384); /* d is in a register and ours */
  if(IS(m,T_MAP)&&!(k&65536)){Ent*e=mfind(MAP(m),vhash(i),i);if(e){x=e->v;inc(x);if(dt)dec(r[k&255]);}else if(k&512){x=k&16384?(V)(k>>16):r[k&255];if(!(k&256))inc(x);}else x=NIL;}
  else if(IS(m,T_VEC)&&(u64)IVAL(i)<OBJ(m)->n){x=VEC(m)->d[IVAL(i)];inc(x);if(dt)dec(r[k&255]);}else goto qslow;
  if(k&32768)dec(m);int sk=QSKIP(k);r[ip[sk-1].a]=x;ip+=sk;NEXT;}}
 qslow:ip++;NEXT;END
O(NATIVE){Native*t=(Native*)OBJ(K[ip->k]);V*q=r+ip->b;
 switch(t->fl>>8){ /* fast paths for hot natives; anything unusual takes the call below */
  case 1:if(ip->c==3){V v=q[0],i=q[1];if(LIKELY(IS(v,T_VEC)&&OBJ(v)->rc==1&&!(OBJ(v)->pad&0x8000)&&ISINT(i)&&(u64)IVAL(i)<OBJ(v)->n)){V*sl=&VEC(v)->d[IVAL(i)];V o=*sl;*sl=q[2];dec(o);A=v;ip++;NEXT;}
   if(IS(v,T_MAP)&&OBJ(v)->rc==1&&!(OBJ(v)->pad&0x8000)&&OBJ(v)->flag!=1&&ISINT(i)){Ent*e=mfind(MAP(v),vhash(i),i);if(LIKELY(e!=0)){V o=e->v;e->v=q[2];dec(o);A=v;ip++;NEXT;}}
}break; /* assoc: the vector or map is ours and has the slot: set it */
  case 2:if(ip->c==2){V v=q[0];if(LIKELY(IS(v,T_VEC)&&OBJ(v)->rc==1&&!(OBJ(v)->pad&0x8000)&&OBJ(v)->n<OBJ(v)->cap)){VEC(v)->d[OBJ(v)->n++]=q[1];A=v;ip++;NEXT;}}break; /* conj: room at the end */
  case 7:{V m=q[0],k=q[1];if(LIKELY(IS(m,T_VEC)&&ISINT(k)&&(u64)IVAL(k)<OBJ(m)->n)){V x=VEC(m)->d[IVAL(k)];inc(x);dec(m);A=x;ip++;NEXT;}}break; /* %nth0 of a vector */
  case 6:if(ip->c>=2){V m=q[0],k=q[1];if(LIKELY(IS(m,T_MAP)&&ISINT(k))){Ent*e=mfind(MAP(m),vhash(k),k);V x;if(e){x=e->v;inc(x);if(ip->c==3)dec(q[2]);}else x=ip->c==3?q[2]:NIL;dec(m);A=x;ip++;NEXT;}}break; /* get from a flat map by an int */
 }
 SV;A=ncall(t,r+ip->b,ip->c);}ip++;NEXT;END
O(TAKE){SV;V m=B,k=C,x=NIL;
 if(ISM(m)){u64 h=vhash(k);if(IS(m,T_MAP)&&OBJ(m)->rc==1){hdrop(OBJ(m));Ent*e=mfind(MAP(m),h,k);if(e){x=e->v;e->v=HOLE;}}
  else if(mget(m,h,k)!=TOMB){bool had;inc(k);V*s=mslot(&m,h,k,&had);B=m;x=*s;*s=HOLE;}}
 else if(ISV(m)){if(ISINT(k)&&IVAL(k)==OBJ(m)->n)m=vpush(flatown(m),NIL); /* at the end: appends, as assoc does */if(!ISINT(k)||IVAL(k)<0||IVAL(k)>=OBJ(m)->n)err("update: index out of range");V*s=vslot(&m,(u32)IVAL(k));B=m;x=*s;*s=HOLE;}
 else if(m!=NIL)err("update: not a collection");A=x;}ip++;NEXT;END
O(CELL){V v=B;if(UN(v==HOLE)){SV;err("%s is empty",nm(K[ip->k]));}if(ip->c){B=HOLE;vm->tk=&B;vm->tka=&A;}else inc(v);A=v;}ip++;NEXT;END
O(CPUT){V o=B;vm->tk=0;inc(A);B=A;dec(o);}ip++;NEXT;END
O(RCELL){SV;V*c=findcell(B,K[ip->k]),v=*c;if(UN(v==HOLE))err("%s is empty",nm(K[ip->k]));if(ip->c){*c=HOLE;vm->tk=c;vm->tka=&A;}else inc(v);A=v;}ip++;NEXT;END
O(RPUT){SV;vm->tk=0;V*c=findcell(B,K[ip->k]),o=*c;inc(A);*c=A;dec(o);}ip++;NEXT;END
#define MARK(x) if(UN(fs+4>vm->fr_end)){SV;err("stack overflow");}*fs=(Frame){ip,(V*)((uintptr_t)r|1),(Proto*)K,vm->mtop,(x)};vm->mtop=(u32)(fs-vm->frs)+1;fs++
O(PUSHT)MARK(0);ip+=2;NEXT;END
O(PUSHH)MARK(++vm->hids?vm->hids:++vm->hids);ip++;NEXT;END
O(WITH){u32 l=(u32)(++vm->labels&0x3fffffff)+16;A=LBL(l);MARK(l);}ip++;NEXT;END
O(POPH)fs--;vm->mtop=fs->prev;ip++;NEXT;END
O(UNM){if(UN(ip==ipu_code+1)){SV;ipret(fs);}vm->mtop=fs->prev;fs--;ip=fs->ip;r=fs->r;K=(V*)fs->p;}NEXT;END
O(APPLY){V*q=r+ip->a;int n=ip->c;SV;n=spread(q,n);V f=q[0];
 if(ip->b){Proto*p;if(UN(!IS(f,T_FN)||FN(f)->p->sig!=n)){SV;p=enter_slow(q,n,f);vm->xn=0;if(UN(p==SPECIAL)){perform(q,n,true);LD;NEXT;}if(!p){dec(r[0]);V v=q[0];fs--;r[0]=v;ip=fs->ip;r=fs->r;K=(V*)fs->p;NEXT;}n=p->npar+p->rest;}else p=FN(f)->p;
  vm->xn=0;CHECK(p,r);if(!p->ncap)OBJ(f)->rc--;dec(r[0]);r[0]=p->ncap?f:0;for(int i=1;i<=n;i++)r[i]=q[i];vm->tcs[fs-vm->frs]=(struct Tc){ip,p->k};K=p->k;ip=p->code;NEXT;} /* a tail apply: as TCALL */
 Proto*p;if(UN(!IS(f,T_FN)||FN(f)->p->sig!=n)){SV;p=enter_slow(q,n,f);if(!p){vm->xn=0;ip++;NEXT;}if(UN(p==SPECIAL)){perform(q,n,false);vm->xn=0;LD;NEXT;}}else p=FN(f)->p;
 CHECK(p,q);vm->xn=0;if(!p->ncap){OBJ(f)->rc--;q[0]=0;}fs->ip=ip+1;fs->r=r;fs->p=(Proto*)K;fs++;r=q;K=p->k;ip=p->code;}NEXT;END
O(ENTER){NatF e=((Proto*)(uintptr_t)K[-1])->nat;if(e){V v=e(&vm->rt,r,fs,K,ip->k);if(v==GONE){LD;NEXT;}r[0]=v;fs--;ip=fs->ip;V*q=fs->r;K=(V*)fs->p;r=q;NEXT;}}ip++;NEXT;END
O(HALT)vm->g_result=r[0];(void)ip;STOP;END
#if !THREADED
default:;}}
#else
static void exec(const Ins*ip,V*r,Frame*fs,V*K){optab[ip->op](ip,r,fs,K);}
#endif
/* ctrl-c at the REPL stops what is running, and costs running code nothing: the signal's handler puts op_INTR in optab in place of the
   jumps and calls by name (every loop has one), and the next of those raises. Nothing of the instruction has run, so the registers are
   what owned() says they are before it. Code in C (a long native, native code) is not stopped: a second ctrl-c ends the process. */
#ifdef LN_INTR
static const u8 intr_ops[]={OP_JMP,OP_JF,OP_JNLT,OP_JNLE,OP_JNEQ,OP_JNLTI,OP_JNLEI,OP_JNGTI,OP_JNGEI,OP_JNVEC,OP_JNEQI,OP_CALLG,OP_TCALL,OP_TCALLG};
static Op intr_was[sizeof intr_ops];static volatile sig_atomic_t intr_set,intr_n;
static void intr_off(void){if(intr_set){for(size_t i=0;i<sizeof intr_ops;i++)optab[intr_ops[i]]=intr_was[i];intr_set=0;}}
__attribute__((preserve_none)) static void op_INTR(ARGS){SV;intr_off();err("interrupted");}
static void intr_sig(int g){if(intr_set||++intr_n>2){signal(g,SIG_DFL);raise(g);return;}for(size_t i=0;i<sizeof intr_ops;i++){intr_was[i]=optab[intr_ops[i]];optab[intr_ops[i]]=op_INTR;}intr_set=1;}
static void intr_on(bool on){if(on){intr_n=0;struct sigaction a={0};a.sa_handler=intr_sig;a.sa_flags=SA_RESTART;sigaction(SIGINT,&a,0);}else{signal(SIGINT,SIG_DFL);intr_off();}}
#elif defined(LN_INTR_SW)
static void intr_sig(int g){if(intr_flag||++intr_n>2){signal(g,SIG_DFL);raise(g);return;}intr_flag=1;}
static void intr_on(bool on){if(on){intr_n=0;intr_flag=0;struct sigaction a={0};a.sa_handler=intr_sig;a.sa_flags=SA_RESTART;sigaction(SIGINT,&a,0);}else{signal(SIGINT,SIG_DFL);intr_flag=0;}}
#else
#define intr_on(x) ((void)0)
#endif
static Ins halt_code[2]={{OP_CALL,0,0,0,0},{OP_HALT,0,0,0,0}};
static V call(V f,V*a,int n){ // consumes args, borrows f; reentrant: runs above whatever is running
 int sxn=vm->xn,im=vm->in_macro;bool nm_=vm->natmode;Fc*sf=vm->curf;Arena*sa=vm->arena;struct Nl*nl_=vm->nl;vm->xn=0; struct Cur saved=vm->cur;Frame*obase=vm->run_base;u32 omt=vm->mtop;V*r=vm->cur.fs?vm->cur.r+520:vm->stk;Frame*fs=vm->cur.fs?vm->cur.fs:vm->frs;if(r+n+1200>vm->stk_end||fs+8>vm->fr_end)err("stack overflow");
 inc(f);r[0]=f;for(int i=0;i<n;i++)r[i+1]=a[i];
 bool ok=IS(f,T_FN)&&FN(f)->p->sig==n;Proto*p=ok?FN(f)->p:enter_slow(r,n,f);if(!p){vm->xn=sxn;return r[0];}
 *fs=(Frame){halt_code+1,r,(Proto*)(unm_k+1),0,0};{i64 fi=fs-vm->frs;vm->fr_ip[fi]=saved.fs?saved.ip:0;vm->fr_K[fi]=saved.fs?saved.K:0;}vm->run_base=fs;jmp_buf jb,*old=vm->err_jb;
 if(p==SPECIAL){vm->cur=(struct Cur){unm_code,r,fs,unm_k+1};perform(r,n,false);fs[0].ip=halt_code+1;}
 else{if(!p->ncap){dec(f);r[0]=0;}vm->cur=(struct Cur){p->code,r,fs+1,p->k};}
 int onq=vm->nqst;if(setjmp(jb)&&(vm->in_macro=im,vm->natmode=nm_,vm->curf=sf,vm->arena=afree(sa),vm->nl=nl_,!unwind())){vm->err_jb=old;vm->cur=saved;vm->run_base=obase;vm->mtop=omt;vm->xn=sxn;qdrop(onq);longjmp(*vm->err_jb,1);}
 vm->err_jb=&jb;exec(vm->cur.ip,vm->cur.r,vm->cur.fs,vm->cur.K);vm->err_jb=old;vm->cur=saved;vm->run_base=obase;vm->mtop=omt;vm->xn=sxn;return vm->g_result;}

// ───── Natives: own their arguments, return an owned value
#define NAT(n) static V n(V*a,int n_)
#define GEN(name) if(UN(vm->gen_on))for(int i_=0;i_<n_;i_++)if(!ISNUM(a[i_])){V r_=genown(SYM(name),a,n_);if(r_!=HOLE)return r_;if(IS(a[i_],T_TAGD))err("%s: no method for :%s%s",name,nm(kindkey(a[i_])),n_>1?" among its arguments":"");break;} /* a method for a value that is not a number */
static V genown(V op,V*a,int n){V b[8];for(int i=0;i<n;i++){inc(a[i]);b[i]=a[i];}V r=generic(op,b,n);for(int i=0;i<n;i++)dec(a[i]);return r;} /* a native's arguments: the registers keep them until it returns, so a method that raises leaves them for the unwinding to drop */
#define ND (void)n_
#define TOVEC(v,who) if(!IS(v,T_VEC))err(who ": not a vector")
// Contract: when a native raises, each a[i] still holds its reference or has been set to nil.
static void kchk(V k){if(!ISPTR(k)||OBJ(k)->type==T_STR||OBJ(k)->type==T_FLO)return;if(OBJ(k)->type==T_VEC&&OBJ(k)->n<=8){u32 i=0,n=OBJ(k)->n;while(i<n&&!ISPTR(VEC(k)->d[i])&&!ISLBL(VEC(k)->d[i]))i++;if(i==n)return;} /* a few immediates: its hash cannot raise */vhash(k);}
NAT(f_conj){V c=a[0];if(c==NIL&&n_==1)return PTR(mkvec(0));if(c==NIL)a[0]=c=PTR(mkvec(0));if(ISSET(c)){for(int i=1;i<n_;i++){V e=a[i];kchk(e);inc(e);c=mset(c,e,e);a[0]=c;a[i]=NIL;}return c;}
 if(ISM(c)){for(int i=1;i<n_;i++){V e=a[i];if(!IS(e,T_VEC)||OBJ(e)->n!=2)err("conj: a map takes [key value] pairs");kchk(VEC(e)->d[0]);inc(VEC(e)->d[0]);inc(VEC(e)->d[1]);c=mset(c,VEC(e)->d[0],VEC(e)->d[1]);a[0]=c;a[i]=NIL;dec(e);}return c;}
 if(!ISV(c))err("conj: not a collection");for(int i=1;i<n_;i++){c=vadd(c,a[i]);a[0]=c;a[i]=NIL;}return c;}
NAT(f_assoc){V c=a[0];if(ISSET(c))err("assoc: a set takes conj, not assoc");if(!(n_&1))err("assoc: needs key value pairs");if(c==NIL)a[0]=c=PTR(mknew(0,4));
 if(ISM(c)){for(int i=1;i<n_;i+=2){kchk(a[i]);V k=a[i],x=a[i+1];a[i]=a[i+1]=NIL;a[0]=c=mset(c,k,x);}return c;}
 if(!ISV(c))err("assoc: not a collection");for(int i=1;i<n_;i+=2){V k=a[i];if(!ISINT(k)||IVAL(k)<0||IVAL(k)>OBJ(c)->n)err("assoc: index out of range");V x=a[i+1];a[i+1]=NIL;a[0]=c=IVAL(k)==OBJ(c)->n?vadd(c,x):vset(c,(u32)IVAL(k),x);}return c;}
NAT(f_dissoc){V c=a[0];if(c==NIL)return c;if(!ISM(c))err("dissoc: not a map");for(int i=1;i<n_;i++){kchk(a[i]);a[0]=c=mrem(c,a[i]);dec(a[i]);a[i]=NIL;}return c;}
NAT(f_hashset){Map*m=mknew(0,n_<4?4:n_<=16?n_:16);m->o.flag=1;for(int i=0;i<n_;i++){kchk(a[i]);inc(a[i]);m=mput(m,a[i],a[i]);a[i]=NIL;}return PTR(m);}
NAT(f_hashmap){if(n_&1)err("hash-map: expected an even number of arguments");for(int i=0;i<n_;i+=2)kchk(a[i]);Map*m=mknew(0,n_/2<4?4:n_/2<=16?n_/2:16);for(int i=0;i<n_;i+=2){V k=a[i],x=a[i+1];a[i]=a[i+1]=NIL;m=mput(m,k,x);a[0]=PTR(m);}if(n_)a[0]=NIL;return PTR(m);}
NAT(f_get){ND;V r=getv(a[0],a[1],n_>2?a[2]:NIL);for(int i=0;i<n_;i++)dec(a[i]);return r;}
NAT(f_nth){if(n_==3&&isseq(a[0])&&ISINT(a[1])&&IVAL(a[1])>=0){V x=seqvec(a[0],IVAL(a[1])+1,"nth");dec(a[0]);a[0]=x;}if(n_==3){V v=a[0];i64 n=ISV(v)?(i64)OBJ(v)->n:IS(v,T_STR)?scount(v):v==NIL?0:-1;if(n>=0&&(!ISINT(a[1])||IVAL(a[1])<0||IVAL(a[1])>=n)){V d=a[2];a[2]=NIL;dec(a[0]);dec(a[1]);return d;}dec(a[2]);a[2]=NIL;}V r=nthv(a[0],a[1]);dec(a[0]);dec(a[1]);return r;}
NAT(f_count){ND;i64 c=countv(a[0]);dec(a[0]);return INT(c);}NAT(f_counte){ND;i64 c=countve(a[0]);dec(a[0]);return INT(c);}
NAT(f_contains){ND;bool b=false;if(ISM(a[0]))b=mget(a[0],vhash(a[1]),a[1])!=TOMB;else if(ISV(a[0]))b=ISINT(a[1])&&IVAL(a[1])>=0&&IVAL(a[1])<OBJ(a[0])->n;else if(a[0]!=NIL)err("contains?: not a collection");dec(a[0]);dec(a[1]);return BOOL(b);}
/* (into v w) for a vector v and a flat vector w: what conj of each item gives, with one growth and no call per item */
NAT(f_intov){ND;V to=a[0],v=a[1];if(IS(v,T_OVEC))a[1]=v=flatown(v);if(!IS(v,T_VEC))err("into: not a collection");u32 m=OBJ(v)->n;if(!m){a[1]=NIL;dec(v);return to;}Vec*s=VEC(v);
 if(IS(to,T_VEC)&&(OBJ(to)->rc==1||OBJ(to)->n<=SHARE_AT)){Vec*t=vown(to,m);a[0]=PTR(t);V*d=t->d+t->o.n;if(s->o.rc==1){hdrop(&s->o);memcpy(d,s->d,8ull*m);s->o.n=0;}else{memcpy(d,s->d,8ull*m);incs(d,m);}t->o.n+=m;a[1]=NIL;dec(v);return PTR(t);}
 for(u32 i=0;i<m;i++){V x=s->d[i];inc(x);to=vadd(to,x);a[0]=to;}a[1]=NIL;dec(v);return to;}
NAT(f_pop){ND;V v=a[0];if(!ISV(v))err("pop: not a vector");u32 n=OBJ(v)->n;if(!n)err("pop: empty vector");if(writable(&v)){Vec*x=VEC(v);dec(x->d[--x->o.n]);return v;}{Ov*o=OV(v);if(OVTAIL(o,n)&&n>o->t0){Vec*t=VEC(o->tail);dec(t->d[--t->o.n]);}}OBJ(v)->n=n-1;return v;}
NAT(f_peek){ND;V v=a[0],x=NIL;if(v!=NIL&&!ISV(v))err("peek: not a vector");if(v!=NIL&&OBJ(v)->n)x=vat(v,OBJ(v)->n-1);inc(x);dec(v);return x;}
static int qcmp(const void*x,const void*y){return vcmp(*(V*)x,*(V*)y);}
static int kcmp(const void*x,const void*y){u32 i=*(const u32*)x,j=*(const u32*)y;int c=vcmp(vm->qkeys[i],vm->qkeys[j]);return c?c:(i>j)-(i<j);}
NAT(f_sortkeys){ND;TOVEC(a[0],"sort-by");TOVEC(a[1],"sort-by");Vec*k=VEC(a[0]),*v=VEC(a[1]);u32 n=v->o.n;if(k->o.n!=n)err("sort-by: keys and items differ in count");
 for(u32 i=1;i<n;i++)vcmp(k->d[i-1],k->d[i]); /* raises on values that cannot be ordered, before sorting */
 u32*ix=malloc(4ull*n+4);for(u32 i=0;i<n;i++)ix[i]=i;vm->qkeys=k->d;qsort(ix,n,4,kcmp);vm->qkeys=0;Vec*o=mkvec(n);for(u32 i=0;i<n;i++){inc(v->d[ix[i]]);o->d[i]=v->d[ix[i]];}o->o.n=n;free(ix);dec(a[0]);dec(a[1]);return PTR(o);} /* (%sort-keys keys items): items in the order of their keys, stable */
/* (%range a b step): the vector range builds when all three are small integers and the step is not 0; nil otherwise (range then counts in bytecode) */
NAT(f_range){ND;V x=a[0],y=a[1],z=a[2];if(!ISINT(x)||!ISINT(y)||!ISINT(z)||!z){dec(x);dec(y);dec(z);return NIL;}i64 i=IVAL(x),b=IVAL(y),st=IVAL(z),c=st>0?(i<b?(b-i+st-1)/st:0):(i>b?(i-b-st-1)/-st:0);if(c>1<<28)return NIL;
 Vec*v=mkvec((u32)c);for(i64 q=0;q<c;q++,i+=st)v->d[q]=INT(i);return PTR(v);}
/* A value = compares without running code or raising: an immediate, a string, a float, a big integer, or a flat vector of up to 8 of those. (A sequence made as it is read is not: comparing reads it.) */
static bool plain1(V x){return ISPTR(x)?OBJ(x)->type==T_STR||OBJ(x)->type==T_FLO||OBJ(x)->type==T_BIG:!ISLBL(x);}
static bool plainv(V x){if(!IS(x,T_VEC))return plain1(x);u32 n=OBJ(x)->n;if(n>8)return false;for(u32 i=0;i<n;i++)if(!plain1(VEC(x)->d[i]))return false;return true;}
NAT(f_plain){ND;bool b=plainv(a[0]);dec(a[0]);return BOOL(b);}NAT(f_same){ND;bool b=a[0]==a[1];dec(a[0]);dec(a[1]);return BOOL(b);}
/* (%runs items keys): the items split where two keys next to each other differ, when every key is plain; nil otherwise (partition-by then compares in bytecode) */
NAT(f_runs){ND;V x=a[0],y=a[1];bool ok=IS(x,T_VEC)&&IS(y,T_VEC)&&OBJ(x)->n==OBJ(y)->n;Vec*v=VEC(x),*k=VEC(y);u32 n=ok?v->o.n:0;for(u32 i=0;i<n&&ok;i++)ok=plainv(k->d[i]);if(!ok){dec(x);dec(y);return NIL;}
 V out=PTR(mkvec(0));for(u32 i=0;i<n;){u32 j=i+1;while(j<n&&veq(k->d[j-1],k->d[j]))j++;Vec*g=mkvec(j-i);for(u32 q=i;q<j;q++){V e=v->d[q];inc(e);g->d[q-i]=e;}out=vpush(out,PTR(g));i=j;}
 dec(x);dec(y);return out;}
static V mseq(V x,int w);
NAT(f_sort){ND;if(isseq(a[0])){V x=seqvec(a[0],-1,"sort");dec(a[0]);a[0]=x;}if(IS(a[0],T_MAP))a[0]=mseq(a[0],2);else if(IS(a[0],T_STR)){V t[1]={a[0]};a[0]=f_entries(t,1);} /* a string: its characters */TOVEC(a[0],"sort");for(u32 i=1;i<OBJ(a[0])->n;i++)vcmp(VEC(a[0])->d[i-1],VEC(a[0])->d[i]);free(vm->sortbuf);Vec*v=vown(a[0],0);a[0]=PTR(v);vm->sortbuf=malloc(8ull*v->o.n+8);memcpy(vm->sortbuf,v->d,8ull*v->o.n);qsort(vm->sortbuf,v->o.n,8,qcmp);memcpy(v->d,vm->sortbuf,8ull*v->o.n);free(vm->sortbuf);vm->sortbuf=0;v->o.flag=0;return PTR(v);}
NAT(f_split){ND;if(!IS(a[0],T_STR)||!IS(a[1],T_STR))err("split: takes two strings");Str*x=STR(a[0]),*d=STR(a[1]);V r=PTR(mkvec(0));
 if(!d->o.n){for(u32 i=0;i<x->o.n;){u32 k=clen((const u8*)x->s,i,x->o.n);r=vpush(r,k==1&&(u8)x->s[i]<128?ch1((u8)x->s[i]):mkstr(x->s+i,k));i+=k;}}else{u32 b=0;for(u32 i=0;i+d->o.n<=x->o.n;)if(!memcmp(x->s+i,d->s,d->o.n)){r=vpush(r,mkstr(x->s+b,i-b));i+=d->o.n;b=i;}else i++;r=vpush(r,mkstr(x->s+b,x->o.n-b));}dec(a[0]);dec(a[1]);return r;}
NAT(f_subs){i64 s=ISINT(a[1])?IVAL(a[1]):-1,e;if(!IS(a[0],T_STR))err("subs: not a string");i64 c=scount(a[0]);e=n_>2?(ISINT(a[2])?IVAL(a[2]):-1):c;if(s<0||e<s||e>c)err("subs: range out of bounds");u32 bs_=sbyte(a[0],s),be=sbyte(a[0],e);V r=mkstr(STR(a[0])->s+bs_,be-bs_);dec(a[0]);return r;}
NAT(f_ord){ND;if(!IS(a[0],T_STR)||!OBJ(a[0])->n)err("ord: takes a non-empty string");u32 at=0;if(n_>1){if(!ISINT(a[1])||IVAL(a[1])<0||IVAL(a[1])>=scount(a[0]))err("ord: index out of range");at=sbyte(a[0],IVAL(a[1]));} /* (ord s i): the code point of character i */i64 c=cpat((const u8*)STR(a[0])->s+at,OBJ(a[0])->n-at);dec(a[0]);return INT(c);}
NAT(f_pint){ND;if(!IS(a[0],T_STR))err("parse-int: takes a string");int base=10;if(n_>1){if(!ISINT(a[1])||IVAL(a[1])<2||IVAL(a[1])>36)err("parse-int: the base is an integer from 2 to 36");base=(int)IVAL(a[1]);}char*e;const char*c=STR(a[0])->s;errno=0;long long x=strtoll(c,&e,base);bool ok=e!=c&&errno==0;if(e!=c&&errno==ERANGE){const char*q=c;while(*q==32||(*q>=9&&*q<=13))q++;const char*z=q;while(*z&&!(*z==32||(*z>=9&&*z<=13)))z++;const char*w=z;while(*w==32||(*w>=9&&*w<=13))w++;V b=*w?HOLE:bparse(q,(size_t)(z-q),base);dec(a[0]);return b==HOLE?NIL:b;}while(ok&&*e&&(*e==32||(*e>=9&&*e<=13)))e++;ok=ok&&!*e;dec(a[0]);return ok?mkint(x):NIL;}
NAT(f_plong){if(!IS(a[0],T_STR)){dec(a[0]);return NIL;}return f_pint(a,n_);} /* nil for what is no string too: no try in a function called once a number read */
static V spit_(V*a,const char*mode,const char*who){if(!IS(a[0],T_STR)||!IS(a[1],T_STR))err("%s: takes a path and a string",who);FILE*f=fopen(STR(a[0])->s,mode);if(!f)err("%s: cannot open %.200s",who,STR(a[0])->s);size_t n=OBJ(a[1])->n,w=fwrite(STR(a[1])->s,1,n,f);if(fclose(f)||w!=n)err("%s: cannot write %.200s",who,STR(a[0])->s);dec(a[0]);dec(a[1]);return NIL;}
NAT(h_append){ND;return spit_(a,"ab","append-file");}
NAT(h_spit){ND;if(!IS(a[0],T_STR)||!IS(a[1],T_STR))err("*spit*: takes a path and a string");FILE*f=fopen(STR(a[0])->s,"wb");if(!f)err("*spit*: cannot open %.200s",STR(a[0])->s);size_t n=OBJ(a[1])->n,w=fwrite(STR(a[1])->s,1,n,f);if(fclose(f)||w!=n)err("*spit*: cannot write %.200s",STR(a[0])->s);dec(a[0]);dec(a[1]);return NIL;}
NAT(h_slurp){ND;if(!IS(a[0],T_STR))err("*slurp*: takes a path");const char*p=STR(a[0])->s;FILE*f=fopen(p,"rb");if(!f)err("*slurp*: cannot open %.200s",p);struct stat st;if(!fstat(fileno(f),&st)&&S_ISDIR(st.st_mode)){fclose(f);err("*slurp*: cannot read %.200s: is a directory",p);}
 Buf b={0};bput(&b,"",0);char x[8192];size_t n;while((n=fread(x,1,sizeof x,f))>0)bput(&b,x,n);bool bad=ferror(f)!=0;fclose(f);if(bad){free(b.s);err("*slurp*: cannot read %.200s",p);}V r=mkstr(b.s,b.n);free(b.s);dec(a[0]);return r;}
NAT(f_min){for(int i=1;i<n_;i++)ncmp(a[i],a[0]);V r=a[0];for(int i=1;i<n_;i++){if(ncmp(a[i],r)==-1){dec(r);r=a[i];}else dec(a[i]);}return r;}
NAT(f_max){for(int i=1;i<n_;i++)ncmp(a[i],a[0]);V r=a[0];for(int i=1;i<n_;i++){if(ncmp(a[i],r)==1){dec(r);r=a[i];}else dec(a[i]);}return r;}
#define BIT(nm_,ex) NAT(nm_){ND;bool bg=false;for(int i=0;i<n_;i++){if(!ISINTY(a[i]))err("expected integers");bg|=ISBIG(a[i]);}if(UN(bg)){V r=a[0];for(int i=1;i<n_;i++){V t=bbit(BITOP_##nm_,r,a[i]);dec(r);dec(a[i]);r=t;}return r;}i64 x=IVAL(a[0]);for(int i=1;i<n_;i++){i64 y=IVAL(a[i]);(void)y;x=(ex);}return mkint(x);}
enum{BITOP_f_band,BITOP_f_bor,BITOP_f_bxor};BIT(f_band,x&y)BIT(f_bor,x|y)BIT(f_bxor,x^y)NAT(f_shr){ND;if(ISBIG(a[0])&&ISINT(a[1])&&IVAL(a[1])>=0){V r=bshr(a[0],(u64)IVAL(a[1]));dec(a[0]);return r;}if(!ISINT(a[0])||!ISINT(a[1])||IVAL(a[1])<0)err("bit-shift-right: takes an integer and a count >= 0");i64 x=IVAL(a[0]),y=IVAL(a[1]);return INT(y>62?(x<0?-1:0):x>>y);}NAT(f_bnot){ND;if(ISBIG(a[0])){V r=arith(1,INT(-1),a[0]);dec(a[0]);return r;}if(!ISINT(a[0]))err("bit-not: takes an integer");return INT(~IVAL(a[0]));}NAT(f_btest){ND;if(!ISINTY(a[0])||!ISINT(a[1])||IVAL(a[1])<0)err("bit-test: takes an integer and a bit number >= 0");if(ISINT(a[0]))return BOOL(IVAL(a[1])>60?IVAL(a[0])<0:(IVAL(a[0])>>IVAL(a[1]))&1);V r=bshr(a[0],(u64)IVAL(a[1]));bool b=ISINT(r)?IVAL(r)&1:BG(r)->d[0]&1;dec(r);dec(a[0]);return BOOL(b);}
NAT(f_shl){ND;if(ISBIG(a[0])&&ISINT(a[1])&&IVAL(a[1])>=0){V r=bshl(a[0],(u64)IVAL(a[1]));dec(a[0]);return r;}if(!ISINT(a[0])||!ISINT(a[1]))err("bit-shift-left: takes integers");i64 x=IVAL(a[0]),y=IVAL(a[1]);if(y<0)err("bit-shift-left: the count is negative");if(x==0)return INT(0);i64 z=(i64)((u64)x<<(y>62?0:y));if(y>62||z>>y!=x||z>INTMAX61||z<INTMIN61)return bshl(a[0],(u64)y);return INT(z);}
NAT(f_shares){(void)a;ND;impure("%shares");return INT(vm->n_shares);}
NAT(f_slice){TOVEC(a[0],"slice");Vec*v=VEC(a[0]);i64 s=ISINT(a[1])?IVAL(a[1]):-1,e=n_>2?(ISINT(a[2])?IVAL(a[2]):-1):v->o.n;if(s<0||e<s||e>v->o.n)err("slice: range out of bounds");
 Vec*w=mkvec((u32)(e-s));w->o.flag=v->o.flag==1;memcpy(w->d,v->d+s,8ull*(e-s));incs(w->d,(size_t)(e-s));dec(a[0]);return PTR(w);}
static bool isseq(V v);static V gen_safe(V f,V*a,int n);static int gfind(V s);
static V cat(V*a,int n_,int flag){for(int i=0;i<n_;i++)if(isseq(a[i])){Vec*w=mkvec(n_);for(int j=0;j<n_;j++)w->d[j]=a[j];w->o.n=n_;V t[1]={PTR(w)};return gen_safe(vm->gl[gfind(SYM("%lconcat"))].v,t,1);}for(int i=0;i<n_;i++)if(a[i]!=NIL)TOVEC(a[i],"concat");V r=PTR(mkvec(0));bool first=true;for(int i=0;i<n_&&!flag;i++)if(a[i]!=NIL){flag=IS(a[i],T_VEC)&&OBJ(a[i])->flag==1;break;} // the first argument decides the kind
 for(int i=0;i<n_;i++){V x=a[i];if(x==NIL)continue;TOVEC(x,"concat");if(first&&!flag&&OBJ(x)->n&&!OBJ(x)->flag){dec(r);r=x;first=false;continue;}first=first&&!OBJ(x)->n;
  Vec*v=VEC(x);Vec*w=vown(r,v->o.n);for(u32 j=0;j<v->o.n;j++){inc(v->d[j]);w->d[w->o.n++]=v->d[j];}r=PTR(w);dec(x);}
 if(flag){Vec*w=vown(r,0);w->o.flag=1;r=PTR(w);}return r;}
NAT(f_concat){return cat(a,n_,0);}NAT(f_concatl){if(n_&&IS(a[0],T_MAP)&&!MAP(a[0])->o.n){int fl=OBJ(a[0])->flag==1?4:2;dec(a[0]);V r=cat(a+1,n_-1,1);if(IS(r,T_VEC)){Vec*w=vown(r,0);w->o.flag=(u8)fl;r=PTR(w);}return r;}return cat(a,n_,1);} /* an empty map or set first: the form of a map or set literal, for a template */
NAT(f_list){Vec*v=mkvec(n_);v->o.flag=1;memcpy(v->d,a,8ull*n_);return PTR(v);}
NAT(f_vector){Vec*v=mkvec(n_);memcpy(v->d,a,8ull*n_);return PTR(v);}
static V mseq(V x,int w){if(x==NIL)return PTR(mkvec(0));if(!IS(x,T_MAP)){Buf q={0};pr(&q,x,true);char t[120];snprintf(t,sizeof t,"%.100s",q.s);free(q.s);err("not a collection: %s",t);}if(OBJ(x)->flag==1&&w==2)w=0;Map*m=MAP(x);Vec*v=mkvec(m->o.n);u64 S=mslots(m->lg,m->o.n);u32 j=0;for(u64 i=0;i<S;i++)if(m->e[i].h){Ent*e=&m->e[i];if(w!=1)inc(e->k);if(w)inc(e->v);if(w==2){Vec*p=mkvec(2);p->d[0]=e->k;p->d[1]=e->v;v->d[j++]=PTR(p);}else v->d[j++]=w?e->v:e->k;}dec(x);return PTR(v);}
NAT(f_nth0){ND;if(!ISINT(a[1]))err("%%nth0: not an index");V c=a[0];if(IS(c,T_MAP))c=mseq(c,2);else if(isseq(c)){if(IVAL(a[1])==0){V x=vat(seqp(c),0);inc(x);dec(c);return x;}c=seqvec(c,IVAL(a[1])<0?0:IVAL(a[1])+1,"nth");dec(a[0]);}else if(c!=NIL&&!ISV(c)&&!IS(c,T_STR)){Buf q={0};pr(&q,c,true);char t[120];snprintf(t,sizeof t,"%.100s",q.s);free(q.s);err("not a collection: %s",t);}
 V x=getv(c,a[1],NIL);dec(c);return x;} /* (first c) and friends: element i of a vector or string, entry i of a map or set in its order */
static V f_entries(V*a,int n_);static bool isseq(V v);static V seqnext(V s);NAT(f_dropv){ND;if(!ISINT(a[1]))err("drop: not a count");V v=a[0];if(v==NIL)return PTR(mkvec(0));
 if(isseq(v)){i64 k=IVAL(a[1]);inc(v);while(k>0&&isseq(v)){V nx=seqnext(v);dec(v);v=nx;k--;}dec(a[0]);if(k<=0||v==NIL)return v==NIL?PTR(mkvec(0)):v;a[0]=v;a[1]=INT(k);}
 if(IS(v,T_MAP))v=mseq(v,2);else if(IS(v,T_STR)){V t[1]={v};v=f_entries(t,1);}else if(!ISV(v)){Buf q={0};pr(&q,v,true);char t[120];snprintf(t,sizeof t,"%.100s",q.s);free(q.s);err("not a collection: %s",t);}
 u32 n=OBJ(v)->n;i64 k=IVAL(a[1]);if(k<=0)return v;if((u64)k>=n){Vec*r=mkvec(0);r->o.flag=IS(v,T_VEC)&&OBJ(v)->flag==1;dec(v);return PTR(r);}u32 m=n-(u32)k;
 if(m<=8||OBJ(v)->flag==1||(IS(v,T_OVEC)&&(OV(v)->root!=NIL||OV(v)->tail!=NIL||OV(v)->o.cap))){Vec*r=mkvec(m);r->o.flag=IS(v,T_VEC)?OBJ(v)->flag:0;for(u32 i=0;i<m;i++){V x=vat(v,(u32)k+i);inc(x);r->d[i]=x;}r->o.n=m;dec(v);return PTR(r);}
 V b;u32 off;if(IS(v,T_VEC)){b=v;off=0;}else{b=OV(v)->base;off=OV(v)->off;inc(b);dec(v);}
 Ov*o=(Ov*)mk(sizeof(Ov),T_OVEC,m,0);o->base=b;o->root=NIL;o->credit=0;o->off=off+(u32)k;o->t0=o->pmax=0;o->tail=NIL;vm->n_shares++;return PTR(o);} /* (drop k v), (rest v): a view sharing v, made flat if it is changed */
/* Sequences that are made as they are read: #seq [x next inf], next a memoized function of no arguments giving the rest
   (another #seq, or a collection that ends it), inf true when it is known never to end. The natives that take a
   collection read one by calling next; reading all of one known never to end raises instead of running for good. */
static bool isseq(V v){if(!vm->s_seq_)vm->s_seq_=SYM(" seq"); /* a tag no reader can write, so no other tagged value is one */return IS(v,T_TAGD)&&CACHE(v)->f==vm->s_seq_;}
static V gen_safe(V f,V*a,int n);
static V seqp(V s){return flat(CACHE(s)->v);}
static bool seqinf(V s){V p=seqp(s);return OBJ(p)->n>2&&vat(p,2)==TRUE;}
static V seqnext(V s){V f=vat(seqp(s),1);const char*o=vm->seq_reading;vm->seq_reading=" (a native was reading a sequence whose items ask for the rest of the program, as escape and all-results do: read it with first, rest, take or doseq, which work its items out where the question can reach)";jmp_buf jb,*old=vm->err_jb;if(setjmp(jb)){vm->err_jb=old;vm->seq_reading=o;longjmp(*vm->err_jb,1);}vm->err_jb=&jb;V r=gen_safe(f,0,0);vm->err_jb=old;vm->seq_reading=o;return r;} /* borrows s: the rest, owned */
static V seqvec(V s,i64 n,const char*who){ /* borrows s: its first n items (all when n<0) as a vector, owned */
 if(n<0&&seqinf(s))err("%s%sthis sequence never ends (it is made from iterate, (range), cycle or repeat), so reading all of it would never finish: take what you need first, as in (take 10 s), (take-while p s) or (first (filter p s))",who?who:"",who?": ":"");
 V out=PTR(mkvec(0));inc(s);V c=s;
 while(n!=0){if(isseq(c)){V h=vat(seqp(c),0);inc(h);out=vpush(out,h);n--;if(!n)break;V nx=seqnext(c);dec(c);c=nx;}
  else{if(c!=NIL){V t[1]={c};c=NIL;V e=f_entries(t,1);u32 m=OBJ(e)->n;for(u32 i=0;i<m&&n!=0;i++,n--){V x=vat(e,i);inc(x);out=vpush(out,x);}dec(e);}break;}}
 dec(c);return out;}
static V seqall(V v){if(isseq(v))return seqvec(v,-1,0);inc(v);return v;} /* borrows: a sequence's items as a vector (raising for one that never ends), else v */
static int seqeq(V a,V b){ /* = with a sequence made as it is read: its items, against another sequence's or a vector's or list's */
 if(a==b)return 1;if((!isseq(a)&&!ISV(a))||(!isseq(b)&&!ISV(b)))return 0;bool ia=isseq(a)&&seqinf(a),ib=isseq(b)&&seqinf(b);if(ia&&ib)return 0;
 V x=ia?seqvec(a,countv(b)+1,0):seqall(a),y=ib?seqvec(b,countv(a)+1,0):seqall(b);int r=veq(x,y);dec(x);dec(y);return r;}
NAT(f_mkseq){ND;isseq(NIL);return mktag(vm->s_seq_,a[0]);}NAT(f_seqp){ND;if(!isseq(a[0]))err("%%seqp: not a sequence");V x=CACHE(a[0])->v;inc(x);dec(a[0]);return x;}
NAT(f_isseq){ND;bool b=isseq(a[0]);dec(a[0]);return BOOL(b);}NAT(f_isseq2){ND;bool b=isseq(a[0])||isseq(a[1]);dec(a[0]);dec(a[1]);return BOOL(b);}
NAT(f_seqany){ND;bool b=isseq(a[0]);if(!b&&ISV(a[1]))for(u32 i=0;i<OBJ(a[1])->n&&!b;i++)b=isseq(vat(a[1],i));dec(a[0]);dec(a[1]);return BOOL(b);}
NAT(f_seqtake){ND;if(!ISINT(a[1]))err("take: not a count");V r=seqvec(a[0],IVAL(a[1])<0?0:IVAL(a[1]),"take");dec(a[0]);return r;}
NAT(f_chunk){ND;V c=a[0];Vec*r=mkvec(2); /* (%chunk c): [items more]: a sequence's first item and the function giving its rest, or a collection's items and nil */
 if(isseq(c)){Vec*h=mkvec(1);V x=vat(seqp(c),0);inc(x);h->d[0]=x;h->o.n=1;r->d[0]=PTR(h);V f=vat(seqp(c),1);inc(f);r->d[1]=f;dec(c);}
 else{V t[1]={c};r->d[0]=c==NIL?PTR(mkvec(0)):f_entries(t,1);r->d[1]=NIL;}
 r->o.n=2;return PTR(r);}
static V seqpeek(V s){ /* borrows s: its rest if it has been made already (owned), else HOLE */
 V f=vat(seqp(s),1);if(!IS(f,T_FN))return HOLE;Fn*fn=FN(f);for(u32 i=0;i<OBJ(f)->n;i++){V c=fn->cap[i];if(IS(c,T_CACHE)){if(OBJ(c)->n!=vm->epoch||!IS(CACHE(c)->v,T_MAP)||OBJ(CACHE(c)->v)->n!=1)return HOLE;V m=CACHE(c)->v;inc(m);V vs=mseq(m,1);V x=vat(vs,0);inc(x);dec(vs);return x;}}return HOLE;}
NAT(f_keys){ND;return mseq(a[0],0);}NAT(f_vals){ND;return mseq(a[0],1);}NAT(f_entries){ND;if(IS(a[0],T_VEC))return a[0];if(isseq(a[0])){V r=seqvec(a[0],-1,0);dec(a[0]);return r;}if(IS(a[0],T_STR)){const unsigned char*t=(const unsigned char*)STR(a[0])->s;u32 n=OBJ(a[0])->n,m=0;Vec*o=mkvec(n);for(u32 i=0;i<n;){u32 k=t[i]<0x80?1:t[i]>=0xF0?4:t[i]>=0xE0?3:t[i]>=0xC0?2:1;if(i+k>n)k=n-i;o->d[m++]=k==1&&t[i]<0x80?ch1(t[i]):mkstr((const char*)t+i,k);i+=k;}o->o.n=m;dec(a[0]);return PTR(o);} /* a string is a sequence of its characters, each a string */return mseq(a[0],2);}
NAT(f_str){if(n_==1){V x=a[0];if(IS(x,T_STR))return x;if(ISINT(x)){char t[24];return mkstr(t,(size_t)itoa_(IVAL(x),t));}if(x==NIL)return mkstr("",0);}
 if(n_&&IS(a[0],T_STR)&&OBJ(a[0])->rc==1){Str*s=STR(a[0]);hdrop(&s->o);if(s->o.flag==2)sdrop(&s->o);s->o.flag=0;for(int i=1;i<n_;i++){Buf b={0};bput(&b,"",0);if(a[i]!=NIL)pr(&b,a[i],false);u32 need=s->o.n+(u32)b.n+1;if(need>s->o.cap){u32 c=need*2;s=regrow(s,osize(&s->o),sizeof(Str)+c);s->o.cap=c;}memcpy(s->s+s->o.n,b.s,b.n+1);s->o.n+=(u32)b.n;free(b.s);dec(a[i]);a[i]=NIL;a[0]=PTR(s);}return PTR(s);}
 Buf b={0};bput(&b,"",0);for(int i=0;i<n_;i++){if(a[i]!=NIL)pr(&b,a[i],false);dec(a[i]);a[i]=NIL;}V v=mkstr(b.s,b.n);free(b.s);return v;}
NAT(f_prstr){ND;Buf b={0};pr(&b,a[0],true);dec(a[0]);V v=mkstr(b.s,b.n);free(b.s);return v;}
NAT(f_line){ND;Buf b={0};Vec*v=VEC(a[0]);for(u32 i=0;i<v->o.n;i++){if(i)bs(&b," ");pr(&b,v->d[i],false);}bs(&b,"\n");V r=mkstr(b.s,b.n);free(b.s);dec(a[0]);return r;}
NAT(h_write){ND;if(!IS(a[0],T_STR))err("*print*: not a string");if(vm->outcap)bput(vm->outcap,STR(a[0])->s,OBJ(a[0])->n);else{fwrite(STR(a[0])->s,1,OBJ(a[0])->n,stdout);if(vm->serving)fflush(stdout);}dec(a[0]);return NIL;}
NAT(h_now){(void)a;ND;struct timespec t;clock_gettime(CLOCK_REALTIME,&t);return INT(t.tv_sec*1000ll+t.tv_nsec/1000000);}
NAT(f_isvec){ND;bool b=ISV(a[0]);dec(a[0]);return BOOL(b);}
NAT(f_vtag){ND;bool b=ISV(a[0])&&ISINT(a[1])&&IVAL(a[1])>=0&&vecis(a[0],8,(u32)IVAL(a[1]),a[2]);dec(a[0]);dec(a[2]);return BOOL(b);} /* match: a vector of n items, the first the keyword k; %vtag+: of n or more */
NAT(f_vtagp){ND;bool b=ISV(a[0])&&ISINT(a[1])&&IVAL(a[1])>=0&&vecis(a[0],10,(u32)IVAL(a[1]),a[2]);dec(a[0]);dec(a[2]);return BOOL(b);}
NAT(f_vis){ND;bool b=ISV(a[0])&&(i64)OBJ(a[0])->n==IVAL(a[1]);dec(a[0]);return BOOL(b);} /* match: a vector of n items */
NAT(f_vat){ND;bool b=ISV(a[0])&&(i64)OBJ(a[0])->n>=IVAL(a[1]);dec(a[0]);return BOOL(b);} /* match: a vector of n or more */NAT(f_isset){ND;bool b=ISSET(a[0]);dec(a[0]);return BOOL(b);}
NAT(f_ismap){ND;bool b=ISM(a[0])&&!ISSET(a[0]);dec(a[0]);return BOOL(b);}
NAT(f_owned){ND;impure("owned");if(ISPTR(a[0])&&OBJ(a[0])->rc!=1)err("owned: the value is shared");return a[0];}
#define ARI(nm_,op,id) NAT(nm_){if(!n_)return INT(id);if(n_==1&&op==1)return arith_d(1,INT(0),a[0],2);V r=a[0];for(int i=1;i<n_;i++){r=arith_d(op,r,a[i],3);a[0]=r;a[i]=NIL;}return r;}
ARI(f_add,0,0)ARI(f_sub,1,0)ARI(f_mul,2,1)
#define CMP(nm_,expr) NAT(nm_){bool ok=true;for(int i=0;i+1<n_;i++){V x=a[i],y=a[i+1];if(!(expr))ok=false;}for(int i=0;i<n_;i++)dec(a[i]);return BOOL(ok);}
CMP(f_lt,ncmp(x,y)==-1)CMP(f_le,ncmp(x,y)==-1||ncmp(x,y)==0)CMP(f_gt,ncmp(x,y)==1)CMP(f_ge,ncmp(x,y)==1||ncmp(x,y)==0)CMP(f_eq,veq(x,y))
static double num(V v){if(ISINT(v))return (double)IVAL(v);if(ISFLO(v))return fval(v);if(ISBIG(v))return bdouble(v);err("not a number");return 0;}
NAT(f_div){ND;if(UN(vm->gen_on)){bool al=true;for(int i=0;i<n_;i++)if(!ISNUM(a[i]))al=false;if(!al){for(int i=0;i<n_;i++)inc(a[i]);V r=n_==1?INT(1):a[0];for(int i=n_==1?0:1;i<n_;i++){V x=a[i];if(ISNUM(r)&&ISNUM(x)){double q=num(r)/num(x);dec(r);dec(x);r=flo(q);continue;}V t[2]={r,x};V q=generic(SYM("/"),t,2);if(q==HOLE)err("/: not a number: %s",ISINT(r)||ISFLO(r)?"the divisor":"the dividend");r=q;}for(int i=0;i<n_;i++)dec(a[i]);return r;}}double x=num(a[0]);if(n_==1)x=1/x;for(int i=1;i<n_;i++)x/=num(a[i]);for(int i=0;i<n_;i++)dec(a[i]);return flo(x);}
static void ints(V*a){if(!ISINTY(a[0])||!ISINTY(a[1]))err("expected integers");if(a[1]==0)err("division by zero");}
NAT(f_quot){ND;GEN("quot")ints(a);if(UN(ISBIG(a[0])||ISBIG(a[1]))){V q;bdivmod(a[0],a[1],&q,0);dec(a[0]);dec(a[1]);return q;}return mkint(IVAL(a[0])/IVAL(a[1]));}NAT(f_rem){ND;GEN("rem")ints(a);if(UN(ISBIG(a[0])||ISBIG(a[1]))){V r;bdivmod(a[0],a[1],0,&r);dec(a[0]);dec(a[1]);return r;}return INT(IVAL(a[0])%IVAL(a[1]));}
static i64 mm128(i64 a,i64 b,i64 m){if(!m)err("mulmod: the modulus is zero");__int128 r=(__int128)a*b%m;if(r&&(r<0)!=(m<0))r+=m;return (i64)r;}
NAT(f_mulmod){ND;for(int i=0;i<3;i++)if(!ISINT(a[i]))err("mulmod: takes integers");return INT(mm128(IVAL(a[0]),IVAL(a[1]),IVAL(a[2])));}
NAT(f_powmod){ND;for(int i=0;i<3;i++)if(!ISINT(a[i]))err("powmod: takes integers");i64 b=IVAL(a[0]),e=IVAL(a[1]),m=IVAL(a[2]);if(e<0)err("powmod: the exponent is negative");i64 r=mm128(1,1,m);b=mm128(b,1,m);for(;e;e>>=1){if(e&1)r=mm128(r,b,m);b=mm128(b,b,m);}return INT(r);}
NAT(f_mod){ND;GEN("mod")if((ISFLO(a[0])&&(ISINT(a[1])||ISFLO(a[1])))||(ISINT(a[0])&&ISFLO(a[1]))){double x=num(a[0]),y=num(a[1]);dec(a[0]);dec(a[1]);if(y==0)err("division by zero");double m=fmod(x,y);return flo(m!=0&&(m<0)!=(y<0)?m+y:m);} /* floats: the sign of the divisor, as for ints */ints(a);if(UN(ISBIG(a[0])||ISBIG(a[1]))){V r;bdivmod(a[0],a[1],0,&r);if(r!=INT(0)&&(ncmp(r,INT(0))<0)!=(ncmp(a[1],INT(0))<0)){V t=arith(0,r,a[1]);dec(r);r=t;}dec(a[0]);dec(a[1]);return r;}i64 y=IVAL(a[1]),m=IVAL(a[0])%y;return INT(m&&(m<0)!=(y<0)?m+y:m);}
NAT(f_sqrt){ND;GEN("sqrt")double x=num(a[0]);dec(a[0]);return flo(sqrt(x));}
// math: floor ceil round int answer integers (raising past the 61-bit range); the rest floats
static V toint(double x,const char*who){if(x!=x||isinf(x))err("%s: %g is not a number an integer can be",who,x);return bfromdouble(x);}
NAT(f_floor){ND;if(ISINTY(a[0]))return a[0];GEN("floor")double x=num(a[0]);dec(a[0]);return toint(floor(x),"floor");}NAT(f_ceil){ND;if(ISINTY(a[0]))return a[0];GEN("ceil")double x=num(a[0]);dec(a[0]);return toint(ceil(x),"ceil");}
NAT(f_round){ND;if(ISINTY(a[0]))return a[0];GEN("round")double x=num(a[0]);dec(a[0]);return toint(round(x),"round");}NAT(f_int){ND;if(ISINTY(a[0]))return a[0];GEN("int")if(IS(a[0],T_STR))err("int: takes a number; a string of digits is read with (parse-int s)");double x=num(a[0]);dec(a[0]);return toint(trunc(x),"int");}
NAT(f_double){ND;GEN("double")double x=num(a[0]);dec(a[0]);return flo(x);}NAT(f_pow){ND;GEN("pow")if(ISINTY(a[0])&&ISINT(a[1])&&IVAL(a[1])>=0){V r=bpow(a[0],(u64)IVAL(a[1]));dec(a[0]);return r;}double x=num(a[0]),y=num(a[1]);dec(a[0]);dec(a[1]);return flo(pow(x,y));}
#define M1(n,f) NAT(n){ND;GEN(#f)double x=num(a[0]);dec(a[0]);return flo(f(x));}
M1(f_exp,exp)M1(f_log,log)M1(f_sin,sin)M1(f_cos,cos)M1(f_tan,tan)M1(f_atan1,atan)M1(f_asin,asin)M1(f_acos,acos)M1(f_sinh,sinh)M1(f_cosh,cosh)M1(f_tanh,tanh)
NAT(f_atan2){ND;GEN("atan")double y=num(a[0]),x=num(a[1]);dec(a[0]);dec(a[1]);return flo(atan2(y,x));}
NAT(f_atan){return n_==2?f_atan2(a,2):f_atan1(a,1);} /* (atan y x) is atan2 */
NAT(f_not){ND;bool b=FALSY(a[0]);dec(a[0]);return BOOL(b);}
NAT(f_cmp){ND;int c=vcmp(a[0],a[1]);dec(a[0]);dec(a[1]);return INT(c<0?-1:c>0);}
NAT(f_hash){ND;u64 h=vhash(a[0]);dec(a[0]);return INT((i64)h>>4);}
NAT(f_capture){ND;if(!ISSYM(a[0]))err("capture: takes a symbol");return HB(a[0])|HCALL;}
NAT(f_gensym){(void)a;ND;impure("gensym");char t[32];snprintf(t,32,"g__%lld",(long long)vm->gsn++);return SYM(t);}
NAT(f_symbol){ND;if(!IS(a[0],T_STR))err("symbol: takes a string");V r=(V)((u64)intern(STR(a[0])->s,OBJ(a[0])->n)<<3|7);dec(a[0]);return r;}
NAT(f_keyword){ND;if(!IS(a[0],T_STR))err("keyword: takes a string");V r=(V)((u64)intern(STR(a[0])->s,OBJ(a[0])->n)<<3|3);dec(a[0]);return r;}
NAT(f_name){ND;if(!ISKW(a[0])&&!ISSYM(a[0]))err("name: takes a keyword or symbol");return mkstr(nm(a[0]),vm->names[(u32)(a[0]>>3)].n);}
NAT(f_exprform){ND;V v=a[0];if(!IS(v,T_EXPR))return v;V x=((Expr*)OBJ(v))->form;inc(x);dec(v);return x;}
// Caches: the one hidden write in the heap. Only values computed without asking anything outside go in, so filling one cannot be seen.
static V newcache(V f,V v){Cache*c=(Cache*)mk(sizeof(Cache),T_CACHE,0,0);c->o.n=vm->epoch;c->f=f;c->v=v;return PTR(c);}
NAT(f_memo){ND;return newcache(a[0],PTR(mknew(0,4)));}
NAT(f_cfn){ND;V c=a[0],x=CACHE(c)->f;inc(x);dec(c);return x;}
NAT(f_chas){ND;V c=a[0];if(!IS(c,T_CACHE))err("%%chas: not a memo");if(OBJ(c)->n!=vm->epoch){V old=CACHE(c)->v;CACHE(c)->v=PTR(mknew(0,4));OBJ(c)->n=vm->epoch;dec(old);}bool b=mget(CACHE(c)->v,vhash(a[1]),a[1])!=TOMB;dec(a[0]);dec(a[1]);return BOOL(b);}
NAT(f_cget){ND;V c=a[0],x=mget(CACHE(c)->v,vhash(a[1]),a[1]);if(x==TOMB)x=NIL;inc(x);dec(a[0]);dec(a[1]);return x;}
NAT(f_crefs){ND;i64 c=OBJ(a[0])->rc;dec(a[0]);return INT(c);}
static bool reaches_(V v,Obj*t);static bool inert(V v);
/* inert: a vector or map holding only data (no fn, cache, run or form at any depth) can reach no memo table. Kept beside
   a big one's cached hash, so a memoized function with a big argument walks it once, not at every new entry */
static bool inert_(V v,int d){if(!ISPTR(v))return true;if(d>200)return false;v=flat(v);Obj*o=OBJ(v);
 switch(o->type){case T_VEC:if(o->n>=64&&!vm->nlbl)return inert(v);for(u32 i=0;i<o->n;i++)if(!inert_(VEC(v)->d[i],d+1))return false;return true;
  case T_MAP:{if(o->n>=64&&!vm->nlbl)return inert(v);Map*m=MAP(v);u64 S=mslots(m->lg,m->o.n);for(u64 i=0;i<S;i++)if(m->e[i].h&&!(inert_(m->e[i].k,d+1)&&inert_(m->e[i].v,d+1)))return false;return true;}
  case T_FN:case T_CONT:case T_TAGD:case T_CACHE:case T_EXPR:return false;}return true;}
static bool inert(V v){vhash(v);u32 hs=(u32)(mix((u64)v)&255);if(vm->hcache[hs].v!=v)return false;if(vm->hcache[hs].in)return vm->hcache[hs].in==1;
 Obj*o=OBJ(v);bool r=true;if(o->type==T_VEC){for(u32 i=0;i<o->n&&r;i++)r=inert_(VEC(v)->d[i],1);}else{Map*m=MAP(v);u64 S=mslots(m->lg,m->o.n);for(u64 i=0;i<S&&r;i++)if(m->e[i].h)r=inert_(m->e[i].k,1)&&inert_(m->e[i].v,1);}
 if(vm->hcache[hs].v==v)vm->hcache[hs].in=r?1:2;return r;}
static bool reaches(V v,Obj*t){if(!ISPTR(v))return false;if(!vm->nlbl&&OBJ(v)->n>=64&&(OBJ(v)->type==T_VEC||OBJ(v)->type==T_MAP)&&inert(v))return false;if(--vm->budget<0||vm->depth_>2000)return true;vm->depth_++;bool r=reaches_(v,t);vm->depth_--;return r;}
static bool reaches_(V v,Obj*t){Obj*o=OBJ(v);if(o==t)return true;v=flat(v);o=OBJ(v);
 switch(o->type){case T_VEC:for(u32 i=0;i<o->n;i++)if(reaches(VEC(v)->d[i],t))return true;return false;case T_MAP:{Map*m=MAP(v);u64 S=mslots(m->lg,m->o.n);for(u64 i=0;i<S;i++)if(m->e[i].h&&(reaches(m->e[i].k,t)||reaches(m->e[i].v,t)))return true;return false;}
  case T_FN:for(u32 i=0;i<o->n;i++)if(reaches(FN(v)->cap[i],t))return true;return false;case T_CONT:for(u32 i=0;i<o->n;i++)if(reaches(((Cont*)o)->d[i],t))return true;return false;case T_TAGD:return reaches(CACHE(v)->v,t);case T_CACHE:return reaches(CACHE(v)->f,t)||reaches(CACHE(v)->v,t);case T_EXPR:return reaches(((Expr*)o)->form,t);}return false;}
// c, how many holders it had before, value, [arguments]. If c gained a holder while its value was computed, the value
// (or something filled meanwhile) holds it, and keeping the value would make a cycle; arguments could already hold it.
NAT(f_cput){ND;V c=a[0],x=a[2];Obj*o=OBJ(c);vm->budget=1000000;vm->depth_=0;bool no=o->rc>IVAL(a[1])||reaches(a[3],o);if(no){dec(x);dec(a[3]);}
 else CACHE(c)->v=mset(CACHE(c)->v,a[3],x);dec(c);return NIL;}
static V eval(V form);NAT(f_eval){ND;V x=a[0];a[0]=NIL;immortal(x);return eval(x);}
/* (%eval-with form env): eval inside the host, with the names in env ({'*println* f ...}) answered by env first (the notebook
   gives each cell its own *print* and *println*) */
static V hostget(V k);NAT(f_hostget){ND;V k=a[0];V r=hostget(k);dec(k);return r;} /* (%host-get '*println*): what the host gives for a name, or nil */
NAT(f_evalio){ND;V x=a[0];immortal(x);V old=vm->cur_env;vm->cur_env=a[1];bool ov=vm->io_vis;vm->io_vis=true;jmp_buf jb,*oj=vm->err_jb;if(setjmp(jb)){vm->err_jb=oj;vm->cur_env=old;vm->io_vis=ov;longjmp(*vm->err_jb,1);} /* the caller's frame still holds a[1] and drops it while unwinding */vm->err_jb=&jb;V r=eval(x);vm->err_jb=oj;vm->cur_env=old;vm->io_vis=ov;dec(a[1]);return r;}
// PEGs. A pattern is data, in Janet's vocabulary; matching is pure. A function in (/ p f) is not called here: the match
// yields a note of the call, and the prelude makes it once the whole match has succeeded.
enum{PG_bad,PG_seq,PG_alt,PG_notp,PG_any,PG_some,PG_opt,PG_between,PG_atl,PG_atm,PG_rep,PG_iff,PG_ifn,PG_look,PG_to,PG_thru,PG_cap,PG_group,PG_accum,PG_repl,PG_cons,PG_pos,PG_line,PG_col,PG_num,PG_drop,PG_bref,PG_bmat,PG_range,PG_set,PG_err,PG_subw,PG_spl,PG_tagd};
static const struct{const char*s;u8 op;}pegname[]={{"*",PG_seq},{"sequence",PG_seq},{"+",PG_alt},{"choice",PG_alt},{"!",PG_notp},{"not",PG_notp},{"any",PG_any},{"some",PG_some},{"?",PG_opt},{"opt",PG_opt},{"between",PG_between},{"at-least",PG_atl},{"at-most",PG_atm},{"repeat",PG_rep},{"if",PG_iff},{"if-not",PG_ifn},{">",PG_look},{"look",PG_look},{"to",PG_to},{"thru",PG_thru},{"<-",PG_cap},{"capture",PG_cap},{"quote",PG_cap},{"group",PG_group},{"%",PG_accum},{"accumulate",PG_accum},{"/",PG_repl},{"replace",PG_repl},{"constant",PG_cons},{"$",PG_pos},{"position",PG_pos},{"line",PG_line},{"column",PG_col},{"number",PG_num},{"drop",PG_drop},{"->",PG_bref},{"backref",PG_bref},{"backmatch",PG_bmat},{"range",PG_range},{"set",PG_set},{"error",PG_err},{"sub",PG_subw},{"split",PG_spl},{"tagged",PG_tagd}};
typedef struct{const char*s;i64 end;V*c,*tg;u32 n,cap,nt,ct;V g[64];u32 ng,deep;V src;}Peg; /* src: the string, for character positions */
#ifndef LN_PEGDEEP
#define LN_PEGDEEP 20000
#endif
static void pfree(Peg*P){for(u32 i=0;i<P->n;i++)dec(P->c[i]);for(u32 i=0;i<P->nt;i++)dec(P->tg[2*i+1]);free(P->c);free(P->tg);P->c=P->tg=0;P->n=P->nt=0;}
NI static void perr(Peg*P,const char*m,V v){pfree(P);Buf b={0};if(v!=HOLE)pr(&b,v,true);char t[200];snprintf(t,sizeof t,"%s",b.s?b.s:"");free(b.s);err("peg: %s%s",m,t);}
static void ppush(Peg*P,V v,V tag){if(P->n==P->cap){P->cap=P->cap?P->cap*2:16;P->c=realloc(P->c,8*P->cap);}P->c[P->n++]=v;
 if(tag!=NIL){if(P->nt==P->ct){P->ct=P->ct?P->ct*2:8;P->tg=realloc(P->tg,16*P->ct);}inc(v);P->tg[2*P->nt]=tag;P->tg[2*P->nt+++1]=v;}}
static void pback(Peg*P,u32 n,u32 nt){while(P->n>n)dec(P->c[--P->n]);while(P->nt>nt)dec(P->tg[2*--P->nt+1]);}
static V pgrab(Peg*P,u32 n){Vec*v=mkvec(P->n-n);if(P->n>n)memcpy(v->d,P->c+n,8ull*(P->n-n));P->n=n;return PTR(v);}
static V*ptag(Peg*P,V t){for(u32 i=P->nt;i--;)if(P->tg[2*i]==t)return &P->tg[2*i+1];return 0;}
#define LATER_N 77 /* an Expr whose n is this is a deferred PEG action: (f args) run once the match has succeeded */
static bool later(V v){if(IS(v,T_EXPR))return OBJ(v)->n==LATER_N;if(IS(v,T_VEC))for(u32 i=0;i<OBJ(v)->n;i++)if(later(VEC(v)->d[i]))return true;return false;}
static V mklater(V f,V args){Expr*e=(Expr*)mk(sizeof(Expr),T_EXPR,LATER_N,0);V p=PTR(mkvec(0));inc(f);p=vpush(p,f);e->form=vpush(p,args);return PTR(e);}
static int pcls(char k,u8 c){switch(k){case 'd':return c>='0'&&c<='9';case 'a':return (c|32)>='a'&&(c|32)<='z'&&c<128;case 'w':return (c>='0'&&c<='9')||((c|32)>='a'&&(c|32)<='z'&&c<128);case 's':return c==' '||(c>=9&&c<=13)||!c;
 case 'h':return (c>='0'&&c<='9')||((c|32)>='a'&&(c|32)<='f'&&c<128);case 'u':return c>='A'&&c<='Z';case 'l':return c>='a'&&c<='z';}return -1;}
static i64 pm(Peg*P,V x,i64 i);
NI static i64 pouter(Peg*P,V r,i64 i,u32 to){V sv[64];u32 ng=P->ng;memcpy(sv,P->g,8*ng);P->ng=to;i64 e=pm(P,r,i);P->ng=ng;memcpy(P->g,sv,8*ng);return e;}
static inline i64 prule(Peg*P,V r,i64 i,u32 to){return to==P->ng?pm(P,r,i):pouter(P,r,i,to);} // a rule sees its own grammar and those outside it
NI static void perr(Peg*P,const char*m,V v);
static i64 pm_(Peg*P,V x,i64 i){
 if(ISINT(x)){i64 n=IVAL(x),j=i,k=0;const u8*t=(const u8*)P->s;for(;k<(n<0?-n:n)&&j<P->end;k++)j+=clen(t,(u32)j,(u32)P->end); /* n characters */
  return n>=0?(k==n?j:-1):(k<-n?i:-1);}
 if(x==TRUE)return i;if(x==FALSE||x==NIL)return -1;
 if(IS(x,T_STR)){u32 n=OBJ(x)->n;return P->end-i>=n&&!memcmp(P->s+i,STR(x)->s,n)?i+n:-1;}
 if(ISKW(x)){for(u32 j=P->ng;j--;){V r=TOMB,m=P->g[j];if(IS(m,T_MAP))r=mget(m,vhash(x),x);else for(u32 k=1;k+1<OBJ(m)->n;k+=2)if(VEC(m)->d[k]==x)r=VEC(m)->d[k+1];
   if(r!=TOMB)return prule(P,r,i,j+1);}
  const char*k=nm(x);char c=k[0]|32,r=c?k[1]:0;bool neg=k[0]!=c;if(!c||pcls(c,0)<0||(r&&(k[2]||!strchr("+*?",r))))perr(P,"unknown rule ",x);
  /* the classes are ASCII, so a negated one matches a whole character */
#define PSTEP(i) ((i)+(neg?(i64)clen((const u8*)P->s,(u32)(i),(u32)P->end):1))
  if(!r)return i<P->end&&pcls(c,(u8)P->s[i])!=neg?PSTEP(i):-1;
  i64 b=i;while(i<P->end&&pcls(c,(u8)P->s[i])!=neg&&!(r=='?'&&i>b))i=PSTEP(i);return r=='+'&&i==b?-1:i;}
#undef PSTEP
 bool hm=IS(x,T_VEC)&&OBJ(x)->flag&&OBJ(x)->n&&VEC(x)->d[0]==vm->s_hm;
 if(IS(x,T_MAP)||hm){if(P->ng>=63)perr(P,"grammars nested too deeply",HOLE);P->g[P->ng++]=x;i64 e=pm(P,kw("main"),i);P->ng--;return e;}
 if(!IS(x,T_VEC)||!OBJ(x)->n)perr(P,"not a pattern: ",x);
 V*a=VEC(x)->d;u32 n=OBJ(x)->n;if(ISINT(a[0])&&n==2){i64 k=IVAL(a[0]);while(k-->0){i=pm(P,a[1],i);if(i<0)return -1;}return i;}

 if(UN(a[0]==vm->s_uq||a[0]==vm->s_uqs))perr(P,"the grammar is quoted with ', so its ~ is not done: write it with a backquote, `(...) ",x);
 int op=ISSYM(a[0])&&(a[0]>>3)<4096?vm->pegop[a[0]>>3]:0;u32 c0=P->n,t0=P->nt;i64 b=i,e;
#define PN(k) do{if(n<(k)+1)perr(P,"too few parts in ",x);}while(0)
#define PTAG(k) (n>(k)?a[k]:NIL)
 switch(op){
 case PG_seq:for(u32 k=1;k<n;k++){i=pm(P,a[k],i);if(i<0){pback(P,c0,t0);return -1;}}return i;
 case PG_alt:for(u32 k=1;k<n;k++){e=pm(P,a[k],i);if(e>=0)return e;pback(P,c0,t0);}return -1;
 case PG_notp:PN(1);e=pm(P,a[1],i);pback(P,c0,t0);return e<0?i:-1;
 case PG_any:case PG_some:case PG_between:case PG_atl:case PG_atm:case PG_rep:{i64 lo=0,hi=INT64_MAX;V p;if(op==PG_any||op==PG_some){PN(1);p=a[1];lo=op==PG_some;}else{PN(op==PG_between?3:2);if(!ISINT(a[1])||(op==PG_between&&!ISINT(a[2])))perr(P,"a count should be an int in ",x);i64 k=IVAL(a[1]);p=a[n-1];if(op!=PG_atm)lo=k;if(op==PG_atm||op==PG_rep)hi=k;if(op==PG_between){hi=IVAL(a[2]);p=a[3];}else p=a[2];}
  i64 k=0;while(k<hi){u32 c1=P->n,t1=P->nt;e=pm(P,p,i);if(e<0){pback(P,c1,t1);break;}k++;if(e==i){if(k<lo)k=lo;break;}i=e;}if(k<lo){pback(P,c0,t0);return -1;}return i;}
 case PG_opt:PN(1);e=pm(P,a[1],i);if(e<0){pback(P,c0,t0);return i;}return e;
 case PG_iff:PN(2);if(pm(P,a[1],i)<0||(e=pm(P,a[2],i))<0){pback(P,c0,t0);return -1;}return e;
 case PG_ifn:PN(2);e=pm(P,a[1],i);pback(P,c0,t0);return e<0?pm(P,a[2],i):-1;
 case PG_look:{i64 o=0;V p;PN(1);p=a[1];if(n>2){if(!ISINT(a[1]))perr(P,"an offset should be an int in ",x);o=IVAL(a[1]);p=a[2];}if(o){i64 at=(i64)schar(P->src,(u32)i)+o;if(at<0||at>scount(P->src)||(b=sbyte(P->src,at))>P->end)return -1;}e=pm(P,p,b); /* o characters on */if(e<0)pback(P,c0,t0);return e<0?-1:i;}
 case PG_to:case PG_thru:PN(1);if(IS(a[1],T_STR)&&OBJ(a[1])->n){const char*q=memmem(P->s+i,(size_t)(P->end-i),STR(a[1])->s,OBJ(a[1])->n);return q?q-P->s+(op==PG_thru?OBJ(a[1])->n:0):-1;}for(;i<=P->end;i+=i<P->end?(i64)clen((const u8*)P->s,(u32)i,(u32)P->end):1){e=pm(P,a[1],i);if(e>=0){if(op==PG_to)pback(P,c0,t0);return op==PG_to?i:e;}pback(P,c0,t0);}return -1;
 case PG_cap:PN(1);e=pm(P,a[1],i);if(e<0)return -1;ppush(P,mkstr(P->s+b,(size_t)(e-b)),PTAG(2));return e;
 case PG_group:PN(1);e=pm(P,a[1],i);if(e<0)return -1;ppush(P,pgrab(P,c0),PTAG(2));return e;
 case PG_drop:PN(1);e=pm(P,a[1],i);if(e>=0)pback(P,c0,t0);return e;
 case PG_accum:{PN(1);e=pm(P,a[1],i);if(e<0)return -1;V v=pgrab(P,c0);if(later(v)){int g=gfind(SYM("str"));ppush(P,mklater(vm->gl[g].v,v),PTAG(2));}else{Buf o={0};bput(&o,"",0);for(u32 k=0;k<OBJ(v)->n;k++)pr(&o,VEC(v)->d[k],false);dec(v);V t=mkstr(o.s,o.n);free(o.s);ppush(P,t,PTAG(2));}return e;}
 case PG_repl:{PN(2);e=pm(P,a[1],i);if(e<0)return -1;V y=a[2];if(ISSYM(y))perr(P,"put the function itself in the pattern, with ` and ~, not its name ",y);if(IS(y,T_VEC)&&OBJ(y)->flag==1&&OBJ(y)->n&&(VEC(y)->d[0]==SYM("unquote")||VEC(y)->d[0]==SYM("unquote-splicing")))perr(P,"the grammar is quoted with ', so its ~ is not done: write it with a backquote, `(...) ",y);
  if(IS(y,T_VEC)&&OBJ(y)->flag==1&&OBJ(y)->n&&(VEC(y)->d[0]==vm->s_fn||VEC(y)->d[0]==SYM("fn*")))perr(P,"this is the code of a function, not a function: quote the grammar with a backquote and put ~ before the fn, `(/ p ~(fn [x] ...)) ",y);
  V f=y,v=pgrab(P,c0);u32 m=OBJ(v)->n;bool hl=IS(y,T_VEC)&&OBJ(y)->flag&&OBJ(y)->n&&VEC(y)->d[0]==vm->s_hm;
  if(IS(y,T_MAP)||hl){V k=m?VEC(v)->d[m-1]:NIL;if(later(k)){if(hl){V mm=PTR(mknew(0,4));for(u32 q=1;q+1<OBJ(y)->n;q+=2){inc(VEC(y)->d[q]);inc(VEC(y)->d[q+1]);mm=mset(mm,VEC(y)->d[q],VEC(y)->d[q+1]);}V w=PTR(mkvec(0));inc(k);w=vpush(w,k);dec(v);ppush(P,mklater(mm,w),PTAG(3));dec(mm);}else{V w=PTR(mkvec(0));inc(k);w=vpush(w,k);dec(v);ppush(P,mklater(y,w),PTAG(3));}return e;}
   V r=NIL;if(hl){for(u32 q=1;q+1<OBJ(y)->n;q+=2)if(veq(VEC(y)->d[q],k))r=VEC(y)->d[q+1];}else{r=mget(y,vhash(k),k);if(r==TOMB)r=NIL;}inc(r);dec(v);ppush(P,r,PTAG(3));return e;}
  if(IS(f,T_FN)||IS(f,T_NATIVE)||IS(f,T_OP)||IS(f,T_CONT))ppush(P,mklater(f,v),PTAG(3));else{dec(v);inc(y);ppush(P,y,PTAG(3));}return e;}
 case PG_tagd:{PN(2);if(!ISSYM(a[1]))perr(P,"the tag should be a symbol, as in (tagged point patt): ",x);e=pm(P,a[2],i);if(e<0)return -1;V v=pgrab(P,c0),y;u32 m=OBJ(v)->n; /* one capture: it, tagged; none: the text matched; several: a vector of them */
  if(m==1){y=VEC(v)->d[0];inc(y);dec(v);}else if(!m){dec(v);y=mkstr(P->s+b,(size_t)(e-b));}else y=v;
  if(later(y)){V w=PTR(mkvec(0));inc(a[1]);w=vpush(w,a[1]);w=vpush(w,y);int g=gfind(SYM("tagged"));ppush(P,mklater(vm->gl[g].v,w),PTAG(3));}else{inc(a[1]);ppush(P,mktag(a[1],y),PTAG(3));}return e;}
 case PG_cons:PN(1);inc(a[1]);ppush(P,a[1],PTAG(2));return i;
 case PG_pos:ppush(P,INT(schar(P->src,(u32)i)),PTAG(1));return i;
 case PG_line:{i64 l=1;for(i64 k=0;k<i;k++)l+=P->s[k]=='\n';ppush(P,INT(l),PTAG(1));return i;}
 case PG_col:{i64 k=i;while(k>0&&P->s[k-1]!='\n')k--;ppush(P,INT(schar(P->src,(u32)i)-schar(P->src,(u32)k)+1),PTAG(1));return i;}
 case PG_num:{PN(1);e=pm(P,a[1],i);if(e<0)return -1;i64 l=e-b;char t[l<64?l+1:1];if(!l||l>63){pback(P,c0,t0);return -1;}memcpy(t,P->s+b,(size_t)l);t[l]=0;char*q;int base=n>2&&ISINT(a[2])?(int)IVAL(a[2]):10;errno=0;long long k=strtoll(t,&q,base);V v;
  if(!*q&&!errno&&k>=-((i64)1<<60)&&k<((i64)1<<60))v=INT(k);else{double d=strtod(t,&q);if(*q||base!=10){pback(P,c0,t0);return -1;}v=flo(d);}pback(P,c0,t0);ppush(P,v,PTAG(3));return e;}
 case PG_bref:{PN(1);V*t=ptag(P,a[1]);if(!t)return -1;V v=*t;inc(v);ppush(P,v,PTAG(2));return i;}
 case PG_bmat:{PN(1);V*t=ptag(P,a[1]);return t&&IS(*t,T_STR)?pm_(P,*t,i):-1;}
 case PG_range:if(i<P->end){const u8*t=(const u8*)P->s;u32 w=clen(t,(u32)i,(u32)P->end);i64 c=cpat(t+i,(u32)(P->end-i));for(u32 k=1;k<n;k++){if(!IS(a[k],T_STR)||scount(a[k])!=2)perr(P,"a range is two characters: ",x);const u8*r=(const u8*)STR(a[k])->s;u32 rn=OBJ(a[k])->n,l0=clen(r,0,rn);if(c>=cpat(r,rn)&&c<=cpat(r+l0,rn-l0))return i+w;}}return -1;
 case PG_set:PN(1);if(!IS(a[1],T_STR))perr(P,"a set is a string: ",x);if(i>=P->end)return -1;{const u8*t=(const u8*)P->s,*q=(const u8*)STR(a[1])->s;u32 w=clen(t,(u32)i,(u32)P->end),qn=OBJ(a[1])->n;
  for(u32 j=0;j<qn;j+=clen(q,j,qn))if(clen(q,j,qn)==w&&!memcmp(q+j,t+i,w))return i+w;}return -1; /* a set and a range match one character */
 case PG_err:if(n>1){e=pm(P,a[1],i);if(e<0)return -1;if(P->n>c0&&!later(P->c[P->n-1])){V v=P->c[P->n-1];inc(v);pfree(P);throwx(v,NOFLOOR,false);}}{perr(P,"match error at ",INT(schar(P->src,(u32)i)));}return -1;
 case PG_subw:{PN(2);e=pm(P,a[1],i);if(e<0)return -1;i64 en=P->end;P->end=e;i64 r=pm(P,a[2],i);P->end=en;if(r<0){pback(P,c0,t0);return -1;}return e;}
 case PG_spl:{PN(2);i64 en=P->end;for(;;){i64 k=i,q=-1;u32 c1=P->n,t1=P->nt;for(;k<=en;k+=k<en?(i64)clen((const u8*)P->s,(u32)k,(u32)en):1){q=pm(P,a[1],k);pback(P,c1,t1);if(q>k)break;q=-1;}i64 stop=q<0?en:k;P->end=stop;i64 r=pm(P,a[2],i);P->end=en;if(r<0){pback(P,c0,t0);return -1;}if(q<0)return en;i=q;}}
 }
 perr(P,"not a pattern: ",x);return -1;}
static i64 pm(Peg*P,V x,i64 i){if(UN(vm->cstack-(char*)__builtin_frame_address(0)>LN_DEEP/2||P->deep>LN_PEGDEEP))perr(P,"pattern nested too deeply (is a rule left-recursive?)",HOLE);P->deep++;i=pm_(P,x,i);P->deep--;return i;}
// pattern, text, start: [end captures] or nil. %peg-find looks from start on for the first match: [start end captures].
static V pegrun(V*a,int n_,bool find){if(!IS(a[1],T_STR))err("peg: takes a pattern and a string");i64 st=n_>2?(ISINT(a[2])?IVAL(a[2]):-1):0;i64 L=OBJ(a[1])->n;if(st<0||st>scount(a[1]))err("peg: start out of bounds");st=sbyte(a[1],st);
 a[0]=flat(a[0]);Peg P;memset(&P,0,sizeof P);P.s=STR(a[1])->s;P.end=L;P.src=a[1];V r=NIL;
 for(;st<=L;st++){i64 e=pm(&P,a[0],st);if(e>=0){Vec*v=mkvec(0);r=PTR(v);if(find)r=vpush(r,INT(schar(a[1],(u32)st)));r=vpush(r,INT(schar(a[1],(u32)e)));bool l=false;for(u32 i=0;i<P.n&&!l;i++)l=later(P.c[i]);r=vpush(r,pgrab(&P,0));r=vpush(r,BOOL(l));break;}pback(&P,0,0);if(!find)break;if(st<L)st+=clen((const u8*)P.s,(u32)st,(u32)L)-1;}
 pfree(&P);for(int i=0;i<n_;i++)dec(a[i]);return r;}
NAT(f_peg){return pegrun(a,n_,false);}NAT(f_pegfind){return pegrun(a,n_,true);}
NAT(f_runlevel){ND;(void)a;return LBL((u32)(++vm->labels&0x3fffffff)+16);}
/* a new run's label, like a cell's: its own, so a question kept after its run ended is answered by no other run. Paused
   programs compare and hash with labels matched up (as for cells), so the same program in the same place is equal (rule 1) */
NAT(f_markrun){ND;if(!ISLBL(a[0]))err("%%mark-run: not inside a run");for(u32 i=vm->mtop;i;i=vm->frs[i-1].prev){Frame*t=&vm->frs[i-1];if(isrun(t)){t->aux=(u32)(a[0]>>3);return NIL;}}err("%%mark-run: not inside a run");return NIL;}
/* Answering in place (rule 3): a loop that would answer every later question of a run the same way, and resume k at
   once, can say so: (k (%in-place answer g s)). The run's frame then keeps [g s] where its clause was, and each later
   question is answered on the spot by (g s args) -> [answer s'], as a plain clause, outside the program (so its errors
   and questions skip the program, as they would from the loop). When the program ends the run gives #%in-place-done
   [v s]. LN_NOINPLACE=1 turns it off: the loop then goes on as written. */
static bool noinplace(void){static int o=-1;if(o<0)o=getenv("LN_NOINPLACE")!=0;return o;}
NAT(f_inplace){ND;if(noinplace()){dec(a[1]);dec(a[2]);return a[0];}if(!IS(a[1],T_FN)||FN(a[1])->p->sig!=2)err("%%in-place: g takes [state args]");Vec*v=mkvec(3);v->d[0]=a[0];v->d[1]=a[1];v->d[2]=a[2];return mktag(vm->s_inplace,PTR(v));}
NAT(f_inplace_each){ND;if(noinplace()){dec(a[1]);return a[0];}Vec*v=mkvec(2);v->d[0]=a[0];v->d[1]=a[1];return mktag(vm->s_inplace,PTR(v));}
static V*ipuniq(V*sl){V t=*sl;if(OBJ(t)->rc>1||OBJ(CACHE(t)->v)->rc>1){V v=CACHE(t)->v;u32 m=OBJ(v)->n;Vec*w=mkvec(m);for(u32 i=0;i<m;i++){w->d[i]=VEC(v)->d[i];inc(w->d[i]);}*sl=mktag(vm->s_inplace,PTR(w));dec(t);}return sl;}
/* the answerer g returned [answer state'] to a question answered in place: keep state', answer with answer */
static void ipret(Frame*u){V*q=MR(u);Frame*h=&vm->frs[u->aux];V*sl=isrun(h)?runslot(h):0;V r=q[0];if(!sl||!isip(*sl))err("answering in place: the run is gone");if(!ISV(r)||countv(r)!=2)err("answering in place: the answerer should give [answer state]");
 ipuniq(sl);Vec*v=VEC(CACHE(*sl)->v);r=flat(r);V x=VEC(r)->d[0],st=VEC(r)->d[1];inc(x);inc(st);dec(r);dec(v->d[1]);v->d[1]=st;q[0]=x;}
NAT(f_runstate){ND;(void)a;for(u32 i=vm->mtop;i;){Frame*t=&vm->frs[i-1];if(isrun(t)){V*sl=runslot(t);if(sl&&isip(*sl)){V v=CACHE(*sl)->v;V s=OBJ(v)->n==2?VEC(v)->d[1]:NIL;inc(s);Vec*w=mkvec(1);w->d[0]=s;return PTR(w);}return NIL;}i=t->ip->op==OP_UNM?vm->frs[t->aux].prev:t->prev;}return NIL;}
NAT(f_ipdone){ND;Vec*v=mkvec(2);v->d[0]=a[0];v->d[1]=a[1];return mktag(vm->s_ipdone,PTR(v));}
NAT(f_ipdoneq){ND;V x=a[0];if(IS(x,T_TAGD)&&CACHE(x)->f==vm->s_ipdone){V v=CACHE(x)->v;inc(v);dec(x);return v;}dec(x);return NIL;}
/* The host: the outermost answer to the names in earmuffs a program uses. (%host :write "hi") is its raw question, keyed
   by the first argument; the prelude's %host-names builds *println*, *slurp* and the rest over it (hostget). */
#if !defined(LN_LIB)&&!defined(LN_AOT)
static V f_http(V*,int),f_chdir(V*,int);
#endif
static Ques*hostfind(V k){for(int i=0;i<vm->nhostq;i++)if(vm->hostq[i]->sym==k)return vm->hostq[i];return 0;}
static Ques*hostadd(const char*s,int np){V k=SYM(s);Ques*q=hostfind(k);if(!q){if(vm->nhostq>=64)err("too many host questions");q=(Ques*)mk(sizeof(Ques),T_OP,0,0);immortal(PTR(q));q->sym=k;vm->hostq[vm->nhostq++]=q;}q->np=np;q->host=0;q->uhost=0;return q;}
NAT(f_io){ /* on an error the caller's frame still holds the arguments and drops them */if(!n_||!ISKW(a[0])){err("%%host: the first argument says what to do, a keyword like :write");}impure("%%host");if(UN(vm->watch!=0)){inc(a[0]);watched(a[0]);if(n_>1&&IS(a[1],T_STR)&&!strcmp(nm(a[0]),"read-file")){inc(a[1]);watched(a[1]);}}Ques*o=hostfind(SYM(nm(a[0])));int n=n_-1;
 if(!o){err("the host does not answer :%s",nm(a[0]));}if(o->np>=0&&n!=o->np){err("*%s*: expected %d arguments, got %d",nm(a[0]),o->np,n);}
 if(o->uhost){V x=o->uhost(vm,o->ud,a+1,n);if(UN(vm->pend_set)){vm->pend_set=false;dec(x);for(int i=1;i<n_;i++)dec(a[i]);throwx(vm->pend,vm->pend_floor,true);}for(int i=1;i<n_;i++)dec(a[i]);return x;}
 if(!o->host){err("the host does not answer :%s",nm(a[0]));}return o->host(a+1,n);}
static V h_args(V*a,int n){(void)a;(void)n;inc(vm->cmd_args);return vm->cmd_args;}
NAT(f_tagged){ND;if(!ISSYM(a[0]))err("tagged: the tag should be a symbol");return mktag(a[0],a[1]);}NAT(f_tagof){ND;V v=a[0],t=IS(v,T_TAGD)&&!isseq(v)?CACHE(v)->f:NIL;dec(v);return t;}NAT(f_untag){ND;V v=a[0];if(!IS(v,T_TAGD)||isseq(v))err("untag: not tagged");V x=CACHE(v)->v;inc(x);dec(v);return x;}
static void md5(const u8*m,size_t n,u8*out){static const u32 mk_[64]={0xd76aa478,0xe8c7b756,0x242070db,0xc1bdceee,0xf57c0faf,0x4787c62a,0xa8304613,0xfd469501,0x698098d8,0x8b44f7af,0xffff5bb1,0x895cd7be,0x6b901122,0xfd987193,0xa679438e,0x49b40821,0xf61e2562,0xc040b340,0x265e5a51,0xe9b6c7aa,0xd62f105d,0x02441453,0xd8a1e681,0xe7d3fbc8,0x21e1cde6,0xc33707d6,0xf4d50d87,0x455a14ed,0xa9e3e905,0xfcefa3f8,0x676f02d9,0x8d2a4c8a,0xfffa3942,0x8771f681,0x6d9d6122,0xfde5380c,0xa4beea44,0x4bdecfa9,0xf6bb4b60,0xbebfbc70,0x289b7ec6,0xeaa127fa,0xd4ef3085,0x04881d05,0xd9d4d039,0xe6db99e5,0x1fa27cf8,0xc4ac5665,0xf4292244,0x432aff97,0xab9423a7,0xfc93a039,0x655b59c3,0x8f0ccc92,0xffeff47d,0x85845dd1,0x6fa87e4f,0xfe2ce6e0,0xa3014314,0x4e0811a1,0xf7537e82,0xbd3af235,0x2ad7d2bb,0xeb86d391};
 static const u8 mr_[64]={7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22,5,9,14,20,5,9,14,20,5,9,14,20,5,9,14,20,4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23,6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21};
 u32 h[4]={0x67452301,0xefcdab89,0x98badcfe,0x10325476};size_t ln_=((n+8)/64+1)*64;u8*b=calloc(ln_,1);memcpy(b,m,n);b[n]=0x80;u64 bits=(u64)n*8;for(int i=0;i<8;i++)b[ln_-8+i]=(u8)(bits>>(8*i));
 for(size_t o=0;o<ln_;o+=64){u32 w[16];for(int i=0;i<16;i++)w[i]=(u32)b[o+4*i]|(u32)b[o+4*i+1]<<8|(u32)b[o+4*i+2]<<16|(u32)b[o+4*i+3]<<24;u32 qa=h[0],qb=h[1],qc=h[2],qd=h[3];
  for(int i=0;i<64;i++){u32 F;int g;if(i<16){F=(qb&qc)|(~qb&qd);g=i;}else if(i<32){F=(qd&qb)|(~qd&qc);g=(5*i+1)%16;}else if(i<48){F=qb^qc^qd;g=(3*i+5)%16;}else{F=qc^(qb|~qd);g=(7*i)%16;}
   F+=qa+mk_[i]+w[g];qa=qd;qd=qc;qc=qb;qb+=(F<<mr_[i])|(F>>(32-mr_[i]));}h[0]+=qa;h[1]+=qb;h[2]+=qc;h[3]+=qd;}
 free(b);for(int i=0;i<16;i++)out[i]=(u8)(h[i/4]>>(8*(i%4)));}
static V hexof(const u8*d,int k){char t[65];for(int i=0;i<k;i++)snprintf(t+2*i,3,"%02x",d[i]);return mkstr(t,2*k);}
NAT(f_sbytes){ND;if(!IS(a[0],T_STR))err("str/bytes: takes a string");u32 n=OBJ(a[0])->n;Vec*v=mkvec(n);v->o.n=n;for(u32 i=0;i<n;i++)v->d[i]=INT((u8)STR(a[0])->s[i]);dec(a[0]);return PTR(v);}
NAT(f_md5){ND;if(!IS(a[0],T_STR))err("str/md5: takes a string");u8 d[16];md5((const u8*)STR(a[0])->s,OBJ(a[0])->n,d);dec(a[0]);return hexof(d,16);} /* of the string's bytes, as hex */
NAT(f_ssha){ND;if(!IS(a[0],T_STR))err("str/sha256: takes a string");u8 d[32];sha256((const u8*)STR(a[0])->s,OBJ(a[0])->n,d);dec(a[0]);return hexof(d,32);}
NAT(f_bset){ND;if(!ISINTY(a[0])||!ISINT(a[1])||IVAL(a[1])<0)err("bit-set: takes an integer and a bit number >= 0");if(ISINT(a[0])&&IVAL(a[1])<60)return INT(IVAL(a[0])|((i64)1<<IVAL(a[1])));V m=bshl(INT(1),(u64)IVAL(a[1])),r=bbit(1,a[0],m);dec(m);dec(a[0]);return r;}
NAT(f_bclr){ND;if(!ISINTY(a[0])||!ISINT(a[1])||IVAL(a[1])<0)err("bit-clear: takes an integer and a bit number >= 0");if(ISINT(a[0])&&IVAL(a[1])<60)return INT(IVAL(a[0])&~((i64)1<<IVAL(a[1])));V m=bshl(INT(1),(u64)IVAL(a[1])),n=arith(1,INT(-1),m),r=bbit(0,a[0],n);dec(m);dec(n);dec(a[0]);return r;}
NAT(f_apropos){ND;if(!IS(a[0],T_STR))err("apropos: takes a string");V out=PTR(mkvec(0));for(u32 g=0;g<vm->ngl;g++){if((vm->gl[g].v==HOLE&&vm->gl[g].lazy==NIL)||!vm->gl[g].v)continue;const char*c=nm(vm->gl[g].sym);if(*c=='%'||!strstr(c,STR(a[0])->s))continue;out=vpush(out,vm->gl[g].sym);}
 dec(a[0]);V t[1]={out};return f_sort(t,1);}
NAT(f_digest){ND;Buf b={0};if(!vcanon(&b,a[0],0)){free(b.s);err("digest: a paused program has no lasting identity");}u8 d[32];sha256((u8*)b.s,b.n,d);free(b.s);char t[65];for(int i=0;i<32;i++)snprintf(t+2*i,3,"%02x",d[i]);dec(a[0]);return mkstr(t,64);}
NAT(f_native);NAT(f_cload);NAT(f_islater){ND;bool b=IS(a[0],T_EXPR)&&OBJ(a[0])->n==LATER_N;dec(a[0]);return BOOL(b);}
NAT(f_type){ND;V v=a[0];static const char*const ty[]={"int","float","keyword","symbol","nil","bool","string","list","vector","set","map","later","seq","tagged","fn"};int i=ISINTY(v)?0:ISFLO(v)?1:ISKW(v)?2:ISSYM(v)?3:v==NIL?4:v==TRUE||v==FALSE?5:-1;
 if(i<0)switch(OBJ(v)->type){case T_STR:i=6;break;case T_VEC:i=OBJ(v)->flag?7:8;break;case T_OVEC:i=8;break;case T_OMAP:case T_MAP:i=ISSET(v)?9:10;break;case T_EXPR:i=11;break;case T_TAGD:i=isseq(v)?12:13;break;default:i=14;}
 if(UN(!vm->tykw[i]))vm->tykw[i]=(V)((u64)intern(ty[i],strlen(ty[i]))<<3|3);dec(v);return vm->tykw[i];} /* the keyword is looked up once a VM, at the first value of that type (generic functions and match ask for a type at every call) */
NAT(f_raise){ND;V v=a[0];a[0]=NIL;throwx(v,NOFLOOR,false);return NIL;}
NAT(f_copies){(void)a;ND;impure("%copies");return INT(vm->n_copies);}NAT(f_live){(void)a;ND;impure("%live");return INT(vm->n_live);}
NAT(f_refs){ND;impure("%refs");i64 c=ISPTR(a[0])?(OBJ(a[0])->rc&(IMMORTAL-1)):0;dec(a[0]);return INT(c);}
NAT(f_clock){(void)a;ND;impure("%clock");struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return flo(t.tv_sec*1e3+t.tv_nsec/1e6);}

NAT(f_qbegin){ND;(void)a;qtrim();if(vm->nqst==vm->qcap){vm->qcap=vm->qcap?2*vm->qcap:64;vm->qst=realloc(vm->qst,vm->qcap*sizeof*vm->qst);if(!vm->qst)err("out of memory");}
 vm->qst[vm->nqst]=(struct Qe){vm->mtop,vm->qlow,++vm->qids};vm->nqst++;vm->qlow=UINT32_MAX;return INT((i64)(vm->qids&0xffffffffffff));}
/* A force whose entry is gone (its frames were cut into a continuation, now resumed elsewhere) keeps nothing, and asks nothing of the code around it here. */
NAT(f_qend){ND;qtrim();u64 id=ISINT(a[0])?(u64)IVAL(a[0]):0;int j=vm->nqst;while(j&&(vm->qst[j-1].id&0xffffffffffff)!=id)j--;if(!j)return FALSE;
 qdrop(j);vm->nqst--;bool quiet=vm->qlow>vm->qst[vm->nqst].base;if(vm->qst[vm->nqst].saved<vm->qlow)vm->qlow=vm->qst[vm->nqst].saved;return BOOL(quiet);}
NAT(f_qq){ND;V r=qqf(a[0]);dec(a[0]);return r;}
// (try body... (catch pattern answer...)...) is (%handle (do body...) (raise [pattern] answer...)...)
NAT(f_trym){ND;V xs=a[0];if(xs!=NIL&&!ISV(xs))err("try takes forms");if(xs!=NIL)xs=flat(xs);u32 n=countv(xs)>0?(u32)countv(xs):0;V h=list(1,vm->s_handle),b=list(1,vm->s_do),cl=PTR(mkvec(0));bool seen=false;
 for(u32 i=0;i<n;i++){V c=VEC(xs)->d[i];bool isc=IS(c,T_VEC)&&OBJ(c)->flag==1&&OBJ(c)->n&&(HB(VEC(c)->d[0])==vm->s_catch||HB(VEC(c)->d[0])==vm->s_finally);
  if(!isc){if(seen)err("try takes body forms, then (catch pattern answer)");inc(c);b=vpush(b,c);continue;}seen=true;
  if(HB(VEC(c)->d[0])==vm->s_finally){dec(b);dec(cl);dec(h);err("finally: Lunula has no finally. A program holds nothing that needs cleaning up; to do something after body however it ends, catch the error, do it, and raise it again");}if(OBJ(c)->n<2)err("catch takes a pattern, then the answer");
  u32 at=1;{V k=VEC(c)->d[1];if(OBJ(c)->n>=4&&((ISSYM(k)&&nm(k)[0]>='A'&&nm(k)[0]<='Z'&&ISSYM(VEC(c)->d[2]))||k==kw("default")))at=2;} // (catch Exception e ...): Clojure's class is ignored; everything is caught
  V pv=PTR(mkvec(1));inc(VEC(c)->d[at]);VEC(pv)->d[0]=VEC(c)->d[at];V r=list(2,SYM("raise"),pv);for(u32 j=at+1;j<OBJ(c)->n;j++){inc(VEC(c)->d[j]);r=vpush(r,VEC(c)->d[j]);}cl=vpush(cl,r);}
 h=vpush(h,b);for(u32 i=0;i<OBJ(cl)->n;i++){inc(VEC(cl)->d[i]);h=vpush(h,VEC(cl)->d[i]);}dec(cl);dec(xs);return h;}
// the macro a form's head names, or nil: what macroexpand-1 calls
NAT(f_macroof){ND;V x=a[0];V r=NIL;if(IS(x,T_VEC)||IS(x,T_OVEC)){x=flat(x);if(OBJ(x)->flag==1&&OBJ(x)->n&&ISSYM(VEC(x)->d[0])){int g=gfind(VEC(x)->d[0]);if(g>=0&&vm->gl[g].macro&&vm->gl[g].v!=HOLE){r=vm->gl[g].v;inc(r);}}}dec(a[0]);return r;}
// what a global is, in a line: for doc, and for editors asking
// docs: symbol -> docstring, from (defn name "doc" ...)
NAT(f_setdoc){ND;if(!ISSYM(a[0])||!IS(a[1],T_STR))err("%%set-doc: takes a name and a string");if(!vm->docs)vm->docs=immortal(PTR(mknew(0,4)));OBJ(vm->docs)->rc-=IMMORTAL;vm->docs=mset(vm->docs,a[0],a[1]);OBJ(vm->docs)->rc+=IMMORTAL;return NIL;}
static const char*specials[][2]={{"loop","special form: (loop [name value ...] body...) binds as let does; (recur value ...) in tail position gives the names new values and runs body again"},{"recur","special form: (recur value ...) in tail position jumps back to the innermost loop, or to the top of the fn it is in, with new values"},{"quote","special form: (quote x) is x itself, unevaluated; 'x for short"},{"if","special form: (if test then else) evaluates then when test is not nil or false, else otherwise"},
 {"let","special form: (let [name value ...] body...) binds names in order; a later name may hide an earlier one"},{"fn","special form: (fn name? [params & rest] body...) makes a function that keeps the values of the outer names it uses; several arities: (fn ([x] ...) ([x y] ...))"},
 
 {"def","special form: (def name value) at top level defines a global"},{"defmacro","special form: (defmacro name [params] body...) defines a macro: a function from forms to a form"},
 {"set!","not in Lunula: names do not change. Use let, or loop and recur"},
 {"&","in a parameter vector, & takes the rest of the arguments as a vector"},{0,0}};
static const char*bdocs[][2]={{"try","(try body... (catch pattern body...)...): runs body; the first catch whose pattern fits what was raised gives the value"},{"match","(match x pattern body ...): the body of the first pattern that fits x; patterns are literals, names, _, vectors with & rest, maps {:key pat}, #tag pat"},{"defn","(defn name \"doc\"? [params] body...) or (defn name ([params] body...)...): defines a function"},{"do","(do body...): runs each form in order and gives the last"},{"import","(import \"path\" :as x): x/name for each name the file defines; \"std/json\" and friends are built in"},{"test","(test expr expected): an error unless expr gives what expected does (a value as printed will do, and (raises :kind)); lunula test runs a file of them; (test expr) gets expected from lunula test --accept"},{"->","(-> x (f a) (g b)) is (g (f x a) b): x goes in as the first argument of each form"},{"defmethod","(defmethod f [params] body...): a method of the generic function f, chosen when the kinds of the arguments fit: a param is name (any), :kind name, or #tag pattern; the most specific method wins"},{"derive","(derive :kind :parent): kind is below parent, and takes its methods"},{"isa?","(isa? :kind :parent): whether kind is parent or below it (:int and :float are :real, :real is :number, all are :any)"},{"defpromote","(defpromote :from :to f): a call of two kinds no method fits converts the :from one with f, and calls again"},{"asin","(asin x): arc sine, in radians"},{"acos","(acos x): arc cosine, in radians"},{"sinh","(sinh x)"},{"cosh","(cosh x)"},{"tanh","(tanh x)"},{"index-of","(index-of coll x): the index of the first item equal to x, or nil; on strings, str/index-of"},{"partition-all","(partition-all n coll) or (partition-all n step coll): like partition, keeping a short tail"},{"mulmod","(mulmod a b m): a*b mod m, exact for any 61-bit integers (the product is taken in 128 bits)"},{"powmod","(powmod b e m): b to the power e, mod m, exact"},{"take-nth","(take-nth n coll): every nth item, starting with the first"},{"digest","(digest v): the SHA-256 of a value's content, as hex: equal values have equal digests (for a string's bytes, str/sha256)"},{"byte","(byte n): the one-byte string of byte n (0-255); (ord s i) goes the other way"},{"dedupe","(dedupe c): c without consecutive repeats, as a vector"},{"apropos","(apropos text): the built-in and defined names containing text, sorted"},{"str/md5","(str/md5 s): the MD5 of the bytes of s, as 32 hex digits"},{"str/bytes","(str/bytes s): the UTF-8 bytes of s, as integers 0 to 255 ((byte n) makes a one-byte string)"},{"str/sha256","(str/sha256 s): the SHA-256 of the bytes of s, as 64 hex digits (digest is of a value, not of a string's bytes)"},{"bit-set","(bit-set a n): a with bit n set"},{"bit-clear","(bit-clear a n): a with bit n clear"},{"ensure","(ensure shape v): v if it has the shape, else a :contract error saying where (:path) and who is to blame; (ensure [:=> [in...] out] f) checks f's calls"},{"conj","(conj coll x ...): coll with x added: at the end of a vector, into a set, an [k v] entry into a map"},{"assoc","(assoc m k v ...): m with k set to v; for a vector, k is an index up to its count"},{"dissoc","(dissoc m k ...): m without the keys k"},{"hash-map","(hash-map k v ...): a map of the pairs"},{"hash-set","(hash-set x ...): a set of the values"},{"set?","(set? x): whether x is a set"},{"get","(get m k) or (get m k default): the value at key or index k, or default (nil)"},{"nth","(nth v i) or (nth v i default): item i of a vector or string; raises when out of range without a default"},{"count","(count c): the number of items (of characters, for a string)"},{"contains?","(contains? m k): whether m has key k (an index, for a vector)"},{"pop","(pop v): v without its last item"},{"peek","(peek v): the last item of v"},{"slice","(slice v start) or (slice v start end): items start up to end of a vector"},{"concat","(concat c ...): one vector of the items of each collection"},{"list","(list x ...): a list (code) of the values"},{"vector","(vector x ...): a vector of the values"},{"keys","(keys m): the keys of a map, as a vector"},{"vals","(vals m): the values of a map, as a vector"},{"entries","(entries m): the [k v] entries of a map, as a vector"},{"str","(str x ...): the values as one string (nil is empty)"},{"pr-str","(pr-str x ...): the values printed readably, as a string"},{"quot","(quot a b): integer division, toward zero"},{"rem","(rem a b): the remainder of quot, with the sign of a"},{"mod","(mod a b): the remainder with the sign of b"},{"sqrt","(sqrt x): the square root, a float"},{"floor","(floor x): the largest integer not above x"},{"ceil","(ceil x): the smallest integer not below x"},{"round","(round x): the nearest integer"},{"int","(int x): x as an integer (toward zero for a float)"},{"double","(double x): x as a float"},{"pow","(pow a b): a to the power b: an integer for integers and b >= 0, else a float"},{"exp","(exp x): e to the x"},{"log","(log x): the natural logarithm"},{"not","(not x): true for nil and false, else false"},{"compare","(compare a b): negative, zero or positive, by Lunula's order of values"},{"hash","(hash x): x's hash, equal for equal values"},{"gensym","(gensym) or (gensym prefix): a fresh symbol"},{"symbol","(symbol s): the symbol named s"},{"keyword","(keyword s): the keyword named s"},{"name","(name x): the name of a keyword or symbol, as a string"},{"type","(type x): :int, :float, :string, :vector, :list, :map, :set, :keyword, :symbol, :nil, :bool, :fn ..."},{"raise","(raise v): stops with the error v, which try/catch may catch; v is usually {:error :kind :message \"...\"}"},{"subs","(subs s start) or (subs s start end): the characters start up to end of s"},{"ord","(ord s): the code point of the first character of s; (ord s i): of character i"},{"parse-int","(parse-int s) or (parse-int s base): the integer s spells (blanks around allowed, of any size), or nil"},{"bit-not","(bit-not a): a with every bit flipped"},{"bit-test","(bit-test a n): whether bit n of a is set"},{"vector?","(vector? x): whether x is a vector or a list"},{"map?","(map? x): whether x is a map (not a set)"},{"str/upper-case","(str/upper-case s): s in upper case (ASCII)"},{"str/lower-case","(str/lower-case s): s in lower case (ASCII)"},{"str/trim","(str/trim s): s without blanks at either end"},{"str/index-of","(str/index-of s t) or (str/index-of s t from): the index of t in s (in characters), or nil"},{"str/includes?","(str/includes? s t): whether t occurs in s"},{"str/starts-with?","(str/starts-with? s t): whether s begins with t"},{"str/ends-with?","(str/ends-with? s t): whether s ends with t"},{"str/join","(str/join coll) or (str/join sep coll): the items as one string, sep between them"},{"char","(char n): the one-character string of code point n"},{"format","(format fmt x ...): C printf formatting: %d %s %f %x %.3f ..."},{"read-string","(read-string s): the first form s holds, as data"},{"min","(min x ...): the smallest number"},{"max","(max x ...): the largest number"},{"bit-and","(bit-and a b): bitwise and"},{"bit-or","(bit-or a b): bitwise or"},{"bit-xor","(bit-xor a b): bitwise exclusive or"},{"bit-shift-left","(bit-shift-left a n): a times 2^n (a big integer past 61 bits)"},{"bit-shift-right","(bit-shift-right a n): a shifted right n bits (floor of a / 2^n). All the bit- functions take integers of any size, as if in two's complement with the sign repeated forever"},{"freeze","(freeze x): x as bytes (a string), functions and paused runs included; thaw reverses it"},{"thaw","(thaw s): the value freeze made"},{"native","(native f): f compiled to C (cached by its content)"},{"eval","(eval form): the value of form"},{"abs","(abs x): x without its sign"},{"apply","(apply f x ... coll): f called with the xs and the items of coll"},{"assoc-in","(assoc-in m [k ...] v): m with the value at the path set to v"},{"butlast","(butlast c): all but the last item"},{"comp","(comp f g ...): a function calling the last first: ((comp f g) x) is (f (g x))"},{"complement","(complement f): a function giving (not (f ...))"},{"constantly","(constantly x): a function of any arguments giving x"},{"dec","(dec x): x - 1"},{"inc","(inc x): x + 1"},{"distinct","(distinct c): the items without repeats, in order"},{"drop","(drop n c): c without its first n items (shares c's storage)"},{"drop-while","(drop-while p c): c from the first item p is false for"},{"empty?","(empty? c): whether c has no items"},{"even?","(even? n): whether n is even"},{"odd?","(odd? n): whether n is odd"},{"every?","(every? p c): whether p is true for every item"},{"filter","(filter p c): the items p is true for, as a vector, or as a sequence worked out as it is read when c is one, as (range) is"},{"first","(first c): the first item, or nil (a map gives an [k v] entry)"},{"second","(second c): the second item, or nil"},{"last","(last c): the last item, or nil"},{"rest","(rest c): c without its first item, as a vector (it shares c's storage)"},{"flatten","(flatten c): the leaves of nested vectors, in order"},{"frequencies","(frequencies c): a map of each item to how often it occurs"},{"gcd","(gcd a b): the greatest common divisor"},{"lcm","(lcm a b): the least common multiple"},{"get-in","(get-in m [k ...]) or (get-in m path default): the value at the path"},{"group-by","(group-by f c): a map of (f item) to the vector of items with it"},{"identity","(identity x): x"},{"interleave","(interleave a b ...): the first items of each, then the second ..."},{"interpose","(interpose sep c): the items with sep between them"},{"into","(into to from): to with each item of from conj'ed"},{"iterate","(iterate f x): x, (f x), (f (f x)) ... without end, worked out as it is read: (take 3 (iterate inc 0))"},{"juxt","(juxt f ...): a function giving [(f x) ...]"},{"keep","(keep f c): the non-nil values of (f item)"},{"map","(map f c ...): (f item) for each item, as a vector, or as a sequence worked out as it is read when c is one, as (range) is; with several collections, f takes one from each, as many as the shortest has"},{"mapcat","(mapcat f c ...): the items of each (f item), as one vector"},{"map-indexed","(map-indexed f c): (f i item) for each item"},{"max-key","(max-key f x ...): the x for which (f x) is largest"},{"min-key","(min-key f x ...): the x for which (f x) is smallest"},{"memoize","(memoize f): f keeping each result by its arguments (only results that asked nothing outside: no host, no hold)"},{"merge","(merge m ...): the maps together, later keys winning"},{"merge-with","(merge-with f m ...): the maps together, (f old new) where keys meet"},{"neg?","(neg? x): whether x < 0"},{"pos?","(pos? x): whether x > 0"},{"zero?","(zero? x): whether x is 0 or 0.0"},{"nil?","(nil? x): whether x is nil"},{"some?","(some? x): whether x is not nil"},{"not=","(not= a b ...): (not (= a b ...))"},{"partial","(partial f x ...): f with its first arguments given"},{"partition","(partition n c): c cut into vectors of n (a short last one is dropped)"},{"partition-by","(partition-by f c): runs of items with the same (f item)"},{"range","(range end), (range start end) or (range start end step): integers, as a vector; (range): 0 1 2 ... without end"},{"reduce","(reduce f init c): (f (f init x0) x1) ...; it always takes init"},{"remove","(remove p c): the items p is false for"},{"repeat","(repeat n x): a vector of n x; (repeat x): x without end"},{"reverse","(reverse c): the items in reverse order"},{"select-keys","(select-keys m ks): m with only the keys ks"},{"some","(some p c): the first true (p item), or nil"},{"sort","(sort c) or (sort cmp c): the items in order (cmp is a < function or a comparator)"},{"sort-by","(sort-by f c) or (sort-by f cmp c): the items in order of (f item)"},{"sum","(sum c): the sum of the numbers"},{"take","(take n c): the first n items"},{"take-while","(take-while p c): the items before the first p is false for"},{"update","(update m k f x ...): m with the value at k replaced by (f old x ...)"},{"update-in","(update-in m [k ...] f x ...): update at a path"},{"vec","(vec c): c as a vector (a string gives its characters, a map its entries)"},{"zipmap","(zipmap ks vs): a map of ks to vs"},{"union","(union s ...): the sets together"},{"intersection","(intersection s ...): what the sets share"},{"difference","(difference s t ...): s without what the others hold"},{"disj","(disj s x ...): s without the xs"},{"set","(set c): the items as a set"},{"swap!","(swap! *st* f x ...): replace the state held by *st* (from hold) with (f old x ...), and give it"},{"reset!","(reset! *st* v): replace the state held by *st* with v"},{"deref","(deref *st*) or @*st*: the state held by *st* (from hold)"},{"peg-match","(peg-match pattern s), (peg-match pattern s start): the captures of a PEG matched at the start of s (or at start), or nil"},{"peg-find","(peg-find pattern s): the index of the first place pattern matches, or nil"},{"peg-find-all","(peg-find-all pattern s): the indexes of every place pattern matches"},{"peg-replace","(peg-replace pattern r s): s with the first match replaced by r (a string, or a function of the text matched and its captures)"},{"peg-replace-all","(peg-replace-all pattern r s): s with every match replaced by r (a string, or a function of the text matched and its captures)"},{"str/split","(str/split s sep): s cut at each sep, a string or a PEG"},{"str/split-lines","(str/split-lines s): the lines of s (blank ones kept, a final newline dropped)"},{"str/replace","(str/replace s from to): s with each from (a string or PEG) replaced"},{"str/blank?","(str/blank? s): whether s is nil or only blanks"},{"rand-int","(rand-int n): a random integer from 0 below n"},{"rand-nth","(rand-nth v): a random item of v"},{"shuffle","(shuffle v): the items in a random order"},{"prn","(prn x ...): print the values readably, then a newline"},{"pprint","(pprint x): print x readably, laid out over lines"},{"parse-double","(parse-double s): the float s spells, or nil"},{"parse-long","(parse-long s): the integer s spells, or nil"},{"when","(when test body...): body when test is true, else nil"},{"when-not","(when-not test body...): body when test is false, else nil"},{"if-let","(if-let [x e] then else): then with x bound when e is true"},{"when-let","(when-let [x e] body...): body with x bound when e is true"},{"cond","(cond test e ... :else e): the e of the first true test"},{"case","(case x v e ... default): the e of the first v equal to x"},{"and","(and x ...): the first false value, or the last"},{"or","(or x ...): the first true value, or the last"},{"doseq","(doseq [x c ...] body...): body for each item, for its effects; nil"},{"dotimes","(dotimes [i n] body...): body for i from 0 below n"},{"for","(for [x c :let [...] :when test ...] e): e for each combination: a vector, or a sequence made as it is read when a collection is one (so (for [x (range)] ...) works)"},{"time","(time e): e's value, printing how long it took"},{"some->","(some-> x form ...): -> that stops at a nil"},{"as->","(as-> x name form ...): each form with name bound to the value so far"},
 {"+","(+ x ...): the sum; (+) is 0. An int result is exact, of any size"},{"-","(- x y ...): x less the others; (- x) is x negated"},{"*","(* x ...): the product; (*) is 1. An int result is exact, of any size"},{"/","(/ x y ...): x divided by the others, always a float: (/ 6 3) is 2.0; (/ x) is 1/x. quot divides integers"},{"<","(< a b ...): whether the numbers rise from each to the next; compare orders any two values"},{"<=","(<= a b ...): whether no number is above the next"},{">","(> a b ...): whether the numbers fall from each to the next"},{">=","(>= a b ...): whether no number is below the next"},{"=","(= a b ...): whether the values are equal, by content: collections, functions and paused runs included. (= 1 1.0) is false; == compares numbers"},{"==","(== a b ...): whether the numbers are equal in value: (== 1 1.0) is true"},{"->>","(->> x (f a) (g b)) is (g b (f a x)): x goes in as the last argument of each form"},{"apply-map","(apply-map f m): m with each value v replaced by (f v)"},{"atan","(atan x): arc tangent, in radians"},{"atan2","(atan2 y x): the angle of the point (x, y), in radians"},{"sin","(sin x): sine of x radians"},{"cos","(cos x): cosine of x radians"},{"tan","(tan x): tangent of x radians"},{"boolean?","(boolean? x): whether x is true or false"},{"true?","(true? x): whether x is true itself"},{"false?","(false? x): whether x is false itself (nil is not)"},{"int?","(int? x): whether x is an integer, of any size"},{"float?","(float? x): whether x is a float"},{"number?","(number? x): whether x is an integer or a float"},{"string?","(string? x): whether x is a string"},{"keyword?","(keyword? x): whether x is a keyword"},{"symbol?","(symbol? x): whether x is a symbol"},{"fn?","(fn? x): whether x is a function"},{"capture","(capture 'name) in a macro: the name as the macro's user wrote it, so a local the macro binds with it is seen by the code the macro was given"},{"cycle","(cycle c): the items of c again and again without end, worked out as it is read: (take 5 (cycle [1 2]))"},{"dbg","(dbg e): e's value, printing the form and the value on standard error"},{"defc","(defc \"-lm\"? :pure? \"C prototypes\" \"C code\"?): defines a function for each C prototype, compiled with the C code given and linked with the -l flags; :pure says a call asks nothing, so memoize keeps its results"},{"doc","(doc name): prints what a global, special form or macro is, a defn's docstring and the names passed for you"},{"empty","(empty c): an empty collection of c's kind"},{"every-pred","(every-pred p ...): a function that says whether every p is true of its argument"},{"some-fn","(some-fn f ...): a function giving the first true (f x), or nil"},{"ffirst","(ffirst c): the first item of the first item"},{"filterv","(filterv p c): the same as filter"},{"mapv","(mapv f c ...): the same as map"},{"fnil","(fnil f d): f, taking d where its first argument is nil: (update m k (fnil inc 0))"},{"if-not","(if-not test then else): then when test is false or nil, else otherwise"},{"keep-indexed","(keep-indexed f c): the non-nil values of (f i item)"},{"macroexpand-1","(macroexpand-1 'form): the form a macro call becomes, expanded once"},{"macroexpand","(macroexpand 'form): the form expanded until it is no macro call"},{"not-empty","(not-empty c): c, or nil when it has no items"},{"nthrest","(nthrest c n): c without its first n items"},{"owned","(owned v): v, raising a :shared error when something else holds it too: a check that the next update is in place"},{"quasiquote","(quasiquote form), written `form: form as data, with ~x replaced by the value of x and ~@xs by the items of xs"},{"read-forms","(read-forms s): every form s holds, each as {:form :line :start :end}"},{"reduce-kv","(reduce-kv f init m): (f acc k v) over the entries of a map, or (f acc i x) over a vector"},{"str/capitalize","(str/capitalize s): s with its first character in upper case and the rest in lower (ASCII)"},{"str/last-index-of","(str/last-index-of s t): the index of the last t in s (in characters), or nil"},{"str/triml","(str/triml s): s without blanks at its start"},{"str/trimr","(str/trimr s): s without blanks at its end"},{"subset?","(subset? s t): whether every member of s is in t"},{"superset?","(superset? s t): whether every member of t is in s"},{"tag","(tag x): the tag of a tagged value, a symbol, or nil"},{"tagged","(tagged 'name x): x with the tag name, as #name x reads"},{"untag","(untag x): the value under a tag"},{0,0}}; /* doc for what has no docstring */
static void describe_(Buf*b,V s);
static void describe(Buf*b,V s){describe_(b,s);int g=ISSYM(s)?gfind(s):-1;if(g>=0&&impn(g)){bs(b,"; passed for you:");for(u32 i=0;i<impn(g);i++){bs(b," ");bs(b,nm(VEC(vm->gl[g].imp)->d[i]));}}}
static void describe_(Buf*b,V s){if(ISSYM(s))for(int i=0;specials[i][0];i++)if(!strcmp(nm(s),specials[i][0])){bs(b,specials[i][0]);bs(b,": ");bs(b,specials[i][1]);return;}
 if(ISSYM(s))gfind(s); /* loads a lazy prelude definition, and its docstring */
 if(ISSYM(s)&&vm->docs){V d=mget(vm->docs,vhash(s),s);if(d!=TOMB&&IS(d,T_STR)){bs(b,nm(s));bs(b,": ");bput(b,STR(d)->s,OBJ(d)->n);return;}}
 if(ISSYM(s))for(int i=0;bdocs[i][0];i++)if(!strcmp(nm(s),bdocs[i][0])){bs(b,bdocs[i][0]);bs(b,": ");bs(b,bdocs[i][1]);return;}
 int g=ISSYM(s)?gfind(s):-1;char t[160];if(g<0||!vm->gl[g].v||vm->gl[g].v==HOLE){snprintf(t,sizeof t,"%s is not defined",ISSYM(s)?nm(s):"?");bs(b,t);return;}V v=vm->gl[g].v;const char*n=nm(s);
 if(vm->gl[g].macro&&IS(v,T_FN)){Proto*p=FN(v)->p;snprintf(t,sizeof t,"%s: a macro of %d%s form%s",n,p->npar,p->rest?" or more":"",p->npar==1&&!p->rest?"":"s");}
 else if(IS(v,T_FN)){Proto*p=FN(v)->p;int np=p->npar-(int)impn(g);snprintf(t,sizeof t,"%s: a function of %d%s argument%s",n,np,p->rest?" or more":"",np==1&&!p->rest?"":"s");}
 else if(IS(v,T_NATIVE)){Native*x=(Native*)OBJ(v);if(x->hi<0)snprintf(t,sizeof t,"%s: a built-in function of %d or more arguments",n,x->lo);else if(x->lo==x->hi)snprintf(t,sizeof t,"%s: a built-in function of %d argument%s",n,x->lo,x->lo==1?"":"s");else snprintf(t,sizeof t,"%s: a built-in function of %d to %d arguments",n,x->lo,x->hi);}
 else if(IS(v,T_OP))snprintf(t,sizeof t,"%s: an op of %d argument%s; perform it inside a handle%s",n,((Ques*)OBJ(v))->np,((Ques*)OBJ(v))->np==1?"":"s",((Ques*)OBJ(v))->host?" (the host answers when no handler does)":"");
 else{Buf x={0};pr(&x,v,true);snprintf(t,sizeof t,"%s: %.100s%s",n,x.s,x.n>100?"...":"");free(x.s);}bs(b,t);}
NAT(f_implicits){ND;int g=ISSYM(a[0])?gfind(a[0]):-1;if(g<0||!impn(g))return NIL;inc(vm->gl[g].imp);return vm->gl[g].imp;}
NAT(f_globalraw){ND;int g=ISSYM(a[0])?gfind(a[0]):-1;if(g<0||vm->gl[g].v==HOLE)err("%s is not defined",ISSYM(a[0])?nm(a[0]):"?");inc(vm->gl[g].v);return vm->gl[g].v;} /* (%global-raw name): the function itself, to be given its *names* by hand */
NAT(f_docof){ND;Buf b={0};bput(&b,"",0);describe(&b,a[0]);V r=mkstr(b.s,b.n);free(b.s);return r;}
NAT(f_judged){ND;i64 i=ISINT(a[0])?IVAL(a[0]):-1;if(i<0||i>=vm->njt||!IS(a[1],T_STR))err("%%judged: bad test");Jt*t=&vm->jt[i];if(t->ran&&!t->ok){dec(a[1]);dec(a[3]);return NIL;} /* run again (in a function called twice): the first failure stays */free(t->got);t->got=strdup(STR(a[1])->s);t->ok=a[2]==TRUE;t->ran=true;free(t->is);t->is=IS(a[3],T_STR)?strdup(STR(a[3])->s):0;dec(a[1]);dec(a[3]);return NIL;}
// (import "lib.lun" :as m): run a library once, its top-level names given the prefix m/. A path is relative to the file
// doing the importing. :sha256 pins its content: the import fails if the file is not exactly what was pinned.
#ifdef LN_AOT
extern const struct LnImp{const char*p,*s;unsigned long n;}ln_imports[];extern const char*const ln_names[];extern const unsigned ln_globs[],ln_nglobs;
#endif
static V renm(V x,V nms){DEEP();if(ISSYM(x)){V y=mget(nms,vhash(x),x);if(y!=TOMB)return y;if(!strncmp(nm(x),"core/",5)&&nm(x)[5])return SYM(nm(x)+5);return x;} // core/NAME: the built-in, even where the library defines NAME
 if(!IS(x,T_VEC)&&!IS(x,T_OVEC)){inc(x);return x;}x=flat(x);Vec*v=VEC(x);if(v->o.flag==1&&v->o.n&&v->d[0]==vm->s_quote){inc(x);return x;}
 if(v->o.flag&&v->o.n&&HB(v->d[0])==vm->s_hm){if(!vm->k_keys){vm->k_keys=kw("keys");vm->k_strs=kw("strs");} /* {:keys [a]} names the key a: when a library renames a, the pattern becomes {:a lib/a} */
  V w=PTR(mkvec(0));OBJ(w)->flag=v->o.flag;OBJ(w)->pad=v->o.pad&0x7fff;inc(v->d[0]);w=vpush(w,v->d[0]);
  for(u32 i=1;i<v->o.n;i++){V k=v->d[i];if(i+1<v->o.n&&(i&1)&&(k==vm->k_keys||k==vm->k_strs)&&IS(v->d[i+1],T_VEC)){Vec*q=VEC(v->d[i+1]);V kp=PTR(mkvec(0));OBJ(kp)->flag=q->o.flag;
    for(u32 j=0;j<q->o.n;j++){V s=q->d[j],y=renm(s,nms);if(ISSYM(s)&&y!=s){w=vpush(w,k==vm->k_keys?kw(nm(s)):mkstr(nm(s),strlen(nm(s))));w=vpush(w,y);}else{dec(y);inc(s);kp=vpush(kp,s);}}
    inc(k);w=vpush(w,k);w=vpush(w,kp);i++;continue;}w=vpush(w,renm(k,nms));}
  return w;}
 Vec*w=mkvec(v->o.n);w->o.flag=v->o.flag;w->o.pad=v->o.pad&0x7fff; /* keeps its line */for(u32 i=0;i<v->o.n;i++)w->d[i]=renm(v->d[i],nms);return PTR(w);}
NAT(f_import){ND;if(!IS(a[0],T_STR))err("import takes a path");const char*p=STR(a[0])->s;char full[2048];if(*p=='/')snprintf(full,sizeof full,"%s",p);else snprintf(full,sizeof full,"%s/%s",vm->ldir,p);Buf b={0};bput(&b,"",0);
 if(!strncmp(p,"std/",4)){const char*nm_=p+4;size_t nml=strlen(nm_);if(nml>4&&!strcmp(nm_+nml-4,".lun"))nml-=4;int i=0;for(;stdlibs[i].name;i++)if(strlen(stdlibs[i].name)==nml&&!strncmp(stdlibs[i].name,nm_,nml))break;
  if(!stdlibs[i].name){free(b.s);Buf q={0};bput(&q,"",0);for(int j=0;stdlibs[j].name;j++){bs(&q," std/");bs(&q,stdlibs[j].name);}char m[1024];snprintf(m,sizeof m,"%s",q.s?q.s:"");free(q.s);err("import: there is no %.100s in the standard library; it has:%s",p,m);}
  snprintf(full,sizeof full,"%s",p);bput(&b,stdlibs[i].src,stdlibs[i].n);}
 else{
#ifdef LN_AOT
  bool got=false;for(int j=0;ln_imports[j].p;j++)if(!strcmp(ln_imports[j].p,p)){bput(&b,ln_imports[j].s,ln_imports[j].n);got=true;break;} /* a compiled program carries what it imports */
  if(!got)
#endif
  {FILE*f=fopen(full,"rb");if(!f){free(b.s);err("import: cannot open %.900s",full);}char t[4096];size_t n;while((n=fread(t,1,4096,f)))bput(&b,t,n);fclose(f);}
}
 if(UN(vm->watch!=0)&&strncmp(p,"std/",4))watched(mkstr(full,strlen(full)));
 u8 d[32];sha256((const u8*)b.s,b.n,d);char hex[65];for(int i=0;i<32;i++)snprintf(hex+2*i,3,"%02x",d[i]);
 if(IS(a[2],T_STR)&&strcmp(STR(a[2])->s,hex)){free(b.s);err("import: %.300s is not the version you pinned: its sha256 is %s",full,hex);}
 char al[256];if(ISSYM(a[1]))snprintf(al,sizeof al,"%s",nm(a[1]));else{const char*bn=strrchr(full,'/');bn=bn?bn+1:full;snprintf(al,sizeof al,"%s",bn);char*dot=strrchr(al,'.');if(dot)*dot=0;}
 if(UN(vm->watch!=0)){Vec*w=mkvec(1);w->d[0]=SYM(al);watched(PTR(w));}
 if(!vm->imported)vm->imported=immortal(PTR(mknew(0,4)));char key[400];snprintf(key,sizeof key,"%s:%s",hex,al);V k=mkstr(key,strlen(key));
 if(mget(vm->imported,vhash(k),k)!=TOMB){dec(k);free(b.s);dec(a[0]);dec(a[1]);dec(a[2]);return SYM(al);}
 vkeep(b.s);Rd r={b.s,b.s+b.n,1};V fs=PTR(mkvec(0));int*fl=0,nfl=0;for(;;){ws(&r);if(r.p>=r.e)break;fl=realloc(fl,sizeof(int)*(nfl+1));fl[nfl++]=r.line;fs=vpush(fs,rd(&r));}
 if(vm->nsrcs<64){vm->srcs[vm->nsrcs].s=b.s;vm->srcs[vm->nsrcs].e=b.s+b.n;vm->srcs[vm->nsrcs].name=vkeep(strdup(p));vm->nsrcs++;}const char*os_=vm->esrc,*oe_=vm->esrc_e;int oel=vm->eline,oeo=vm->eoff;vm->esrc=b.s;vm->esrc_e=b.s+b.n;vm->eoff=0;
 V nms=PTR(mknew(0,4));static const char*defs[]={"def","defn","defmacro","%defop","defc","native",0};
 for(u32 i=0;i<OBJ(fs)->n;i++){V x=VEC(fs)->d[i];if(!IS(x,T_VEC)||OBJ(x)->flag!=1||OBJ(x)->n<2||!ISSYM(VEC(x)->d[0])||!ISSYM(VEC(x)->d[1]))continue;bool isd=false;for(int j=0;defs[j];j++)if(VEC(x)->d[0]==SYM(defs[j]))isd=true;if(VEC(x)->d[0]==SYM("defmethod")){int g0=gfind(VEC(x)->d[1]);isd=!strchr(nm(VEC(x)->d[1]),'/')&&!(g0>=0&&vm->gl[g0].v!=HOLE&&(vm->gl[g0].std||vm->gl[g0].closed));} /* a generic function of its own is the library's name; a method of a built-in one, or of another library's (a/f), is not */if(!isd)continue;
  char q[512];snprintf(q,sizeof q,"%s/%s",al,nm(VEC(x)->d[1]));nms=mset(nms,VEC(x)->d[1],SYM(q));V h=VEC(x)->d[0];if(h==SYM("defn")||h==vm->s_def||h==vm->s_defop){int g_=gslot(SYM(q));vm->gl[g_].declared=true;}} /* later definitions can be named early, as in a file */
 char sv[1024];memcpy(sv,vm->ldir,sizeof sv);{char*sl=strrchr(full,'/');if(sl)snprintf(vm->ldir,sizeof vm->ldir,"%.*s",(int)(sl-full),full);}
 {bool ov=vm->io_vis;vm->io_vis=false;jmp_buf jb,*oj=vm->err_jb;bool ods0=vm->defsonly;if(setjmp(jb)){vm->defsonly=ods0;vm->err_jb=oj;vm->io_vis=ov;memcpy(vm->ldir,sv,sizeof sv);if(!vm->eloc_set&&!(vm->ntrc&&vm->trc[0].p->src==vm->esrc)){vm->eloc_set=true;vm->eloc_s=vm->esrc;vm->eloc_e=vm->esrc_e;vm->eloc_line=(vm->an_line>>LNB?0:vm->an_line)>=vm->eline?vm->an_line&LNM:vm->eline;vm->eloc_name=srcname(vm->esrc);}vm->esrc=os_;vm->esrc_e=oe_;vm->eline=oel;vm->eoff=oeo;free(fl);dec(fs);dec(nms);dec(k);longjmp(*vm->err_jb,1);}vm->err_jb=&jb; /* a library has no io: its code takes io from its caller */
  bool ods=vm->defsonly;vm->defsonly=false; /* a library's top level runs while a program is compiled too: its macros may read its defs, and it cannot do I/O */
  for(u32 i=0;i<OBJ(fs)->n;i++){V y=immortal(renm(VEC(fs)->d[i],nms));vm->eline=fl[i];vm->an_line=0;V o=eval(y);dec(o);}vm->defsonly=ods;vm->err_jb=oj;vm->io_vis=ov;}
 vm->esrc=os_;vm->esrc_e=oe_;vm->eline=oel;vm->eoff=oeo;free(fl);
 memcpy(vm->ldir,sv,sizeof sv);dec(fs);dec(nms);vm->imported=mset(vm->imported,k,TRUE);dec(a[0]);dec(a[1]);dec(a[2]);return SYM(al);}
// for the notebook: what code prints, cell by cell; where each top-level form is in a text; files' times
NAT(f_outbegin){ND;(void)a;if(vm->nout==16)err("%%out-begin: nested too deep");Buf*b=calloc(1,sizeof(Buf));bput(b,"",0);vm->outstack[vm->nout++]=vm->outcap;vm->outcap=b;return NIL;}
NAT(f_outend){ND;(void)a;if(!vm->nout||!vm->outcap)err("%%out-end without %%out-begin");Buf*b=vm->outcap;vm->outcap=vm->outstack[--vm->nout];V r=mkstr(b->s,b->n);free(b->s);free(b);return r;}
NAT(f_readforms){ND;if(!IS(a[0],T_STR))err("read-forms: takes a string");const char*t=STR(a[0])->s;Rd r={t,t+OBJ(a[0])->n,1};vm->rd_nolines=1;V out=PTR(mkvec(0));
 for(;;){ws(&r);if(r.p>=r.e)break;const char*st=r.p;int ln=r.line;V f=rd(&r);V m=PTR(mknew(0,4));m=mset(m,kw("form"),f);m=mset(m,kw("start"),INT(schar(a[0],(u32)(st-t))));m=mset(m,kw("end"),INT(schar(a[0],(u32)(r.p-t))));m=mset(m,kw("line"),INT(ln));out=vpush(out,m);}
 vm->rd_nolines=0;dec(a[0]);return out;}
NAT(f_readstr){ND;if(!IS(a[0],T_STR))err("read-string: takes a string");const char*t=STR(a[0])->s;Rd r={t,t+OBJ(a[0])->n,1};vm->rd_nolines=1;ws(&r);V d=NIL;if(r.p<r.e){V f=rd(&r);d=data(f);dec(f);}vm->rd_nolines=0;dec(a[0]);return d;}
// ───── The operating system, as host ops: a program asks, the host answers (an embedding app may refuse or fake any of them,
// and a handler may answer them in a test). Paths and arguments are strings.
static const char*sarg(V v,const char*who){if(!IS(v,T_STR)){Buf q={0};pr(&q,v,true);char t[100];snprintf(t,100,"%s",q.s);free(q.s);err("%s: takes a string, got %s",who,t);}return STR(v)->s;}
static ssize_t selfexe(char*d,size_t n){if(!n)return -1;
#if defined(__APPLE__)
 uint32_t sz=(uint32_t)n;if(_NSGetExecutablePath(d,&sz)!=0)return -1;char*r=realpath(d,0);if(r){snprintf(d,n,"%s",r);free(r);}return (ssize_t)strlen(d);
#elif defined(__linux__)
 ssize_t k=readlink("/proc/self/exe",d,n-1);if(k<0)return -1;d[k]=0;return k;
#else
 (void)d;return -1;
#endif
}
NAT(h_exit){ND;int c=ISINT(a[0])?(int)IVAL(a[0]):a[0]==NIL?0:1;if(vm->serving){V m=PTR(mknew(0,4));m=mset(m,kw("error"),kw("exit"));m=mset(m,kw("message"),mkstr("exit: not inside a server",25));m=mset(m,kw("code"),INT(c));throwx(m,NOFLOOR,false);}fflush(stdout);fflush(stderr);exit(c);}
NAT(h_getenv){ND;const char*v=getenv(sarg(a[0],"*getenv*"));dec(a[0]);return v?mkstr(v,strlen(v)):NIL;}
extern char**environ;
NAT(h_env){ND;(void)a;V m=PTR(mknew(0,4));for(char**e=environ;*e;e++){const char*q=strchr(*e,'=');if(!q)continue;m=mset(m,mkstr(*e,(size_t)(q-*e)),mkstr(q+1,strlen(q+1)));}return m;}
NAT(h_cwd){ND;(void)a;char b[4096];if(!getcwd(b,sizeof b))err("*cwd*: %s",strerror(errno));return mkstr(b,strlen(b));}
static V statv(V*a,bool link){struct stat st;const char*p=sarg(a[0],link?"*lstat*":"*stat*");V r=NIL;
 if(!(link?lstat(p,&st):stat(p,&st))){r=PTR(mknew(0,4));r=mset(r,kw("type"),kw(S_ISDIR(st.st_mode)?"dir":S_ISREG(st.st_mode)?"file":S_ISLNK(st.st_mode)?"link":"other"));r=mset(r,kw("size"),INT(st.st_size));
#if defined(__APPLE__)
  r=mset(r,kw("mtime"),flo((double)st.st_mtimespec.tv_sec+st.st_mtimespec.tv_nsec/1e9));
#else
  r=mset(r,kw("mtime"),flo((double)st.st_mtim.tv_sec+st.st_mtim.tv_nsec/1e9));
#endif
  r=mset(r,kw("mode"),INT(st.st_mode&07777));}dec(a[0]);return r;}
NAT(h_stat){ND;return statv(a,false);}NAT(h_lstat){ND;return statv(a,true);}
NAT(h_listdir){ND;DIR*d=opendir(sarg(a[0],"*list-dir*"));if(!d)err("*list-dir*: cannot open %.200s: %s",STR(a[0])->s,strerror(errno));V out=PTR(mkvec(0));struct dirent*e;
 while((e=readdir(d)))if(strcmp(e->d_name,".")&&strcmp(e->d_name,".."))out=vpush(out,mkstr(e->d_name,strlen(e->d_name)));closedir(d);dec(a[0]);return out;}
NAT(h_mkdir){ND;const char*p=sarg(a[0],"*mkdir*");if(mkdir(p,0777)&&errno!=EEXIST)err("*mkdir*: %.200s: %s",p,strerror(errno));dec(a[0]);return NIL;}
NAT(h_rm){ND;const char*p=sarg(a[0],"*rm*");if(remove(p))err("*rm*: %.200s: %s",p,strerror(errno));dec(a[0]);return NIL;}
NAT(h_rename){ND;const char*p=sarg(a[0],"*rename*"),*q=sarg(a[1],"*rename*");if(rename(p,q))err("*rename*: %.200s: %s",p,strerror(errno));dec(a[0]);dec(a[1]);return NIL;}
NAT(h_readline){ND;(void)a;Buf b={0};int c;bput(&b,"",0);while((c=getchar())!=EOF&&c!='\n'){char x=(char)c;bput(&b,&x,1);}if(c==EOF&&!b.n){free(b.s);return NIL;}V r=mkstr(b.s,b.n);free(b.s);return r;}
NAT(h_readstdin){ND;(void)a;Buf b={0};char x[4096];size_t n;bput(&b,"",0);while((n=fread(x,1,sizeof x,stdin)))bput(&b,x,n);V r=mkstr(b.s,b.n);free(b.s);return r;}
NAT(h_writeerr){ND;fwrite(sarg(a[0],"*eprint*"),1,OBJ(a[0])->n,stderr);dec(a[0]);return NIL;}
NAT(h_tty){ND;int fd=ISINT(a[0])?(int)IVAL(a[0]):1;return BOOL(isatty(fd));}
NAT(h_selfexe){ND;(void)a;char d[4096];ssize_t k=selfexe(d,sizeof d);if(k<0)return NIL;return mkstr(d,(size_t)k);}
NAT(h_sleep){ND;if(!ISINT(a[0])&&!ISFLO(a[0]))err("*sleep*: takes milliseconds");double ms=ISINT(a[0])?(double)IVAL(a[0]):fval(a[0]);dec(a[0]);if(!(ms>0))return NIL;struct timespec t={(time_t)(ms/1000),(long)(fmod(ms,1000)*1e6)},rem;while(nanosleep(&t,&rem)<0&&errno==EINTR)t=rem;return NIL;}
NAT(h_random){ND;(void)a;if(!vm->rnd_on){struct timespec t;clock_gettime(CLOCK_REALTIME,&t);vm->rnd_st=mix((u64)t.tv_nsec^(u64)t.tv_sec<<20^(u64)getpid());vm->rnd_on=true;}
 vm->rnd_st+=0x9e3779b97f4a7c15ull;u64 z=vm->rnd_st;z=(z^(z>>30))*0xbf58476d1ce4e5b9ull;z=(z^(z>>27))*0x94d049bb133111ebull;z^=z>>31;return flo((double)(z>>11)*(1.0/9007199254740992.0));}
// (sh argv opts): run a program (no shell) and wait; opts :in string, :dir, :env {name value} added to the environment. Answers {:exit :out :err}.
NAT(h_sh){ND;
#ifdef __EMSCRIPTEN__
 err("sh: there are no processes here");
#else
 V av=a[0],o=a[1];if(!IS(av,T_VEC)||!OBJ(av)->n)err("sh: takes a vector of strings, the program first");if(o!=NIL&&!ISM(o))err("sh: options are a map");o=flat(o);u32 n=OBJ(av)->n;
 char**argv=calloc(n+1,sizeof*argv);for(u32 i=0;i<n;i++){V x=VEC(av)->d[i];if(!IS(x,T_STR)){free(argv);err("sh: argument %u is not a string",i);}argv[i]=STR(x)->s;}
 V in=o==NIL?TOMB:mget(o,vhash(kw("in")),kw("in")),dir=o==NIL?TOMB:mget(o,vhash(kw("dir")),kw("dir")),env=o==NIL?TOMB:mget(o,vhash(kw("env")),kw("env"));
 if(in!=TOMB&&in!=NIL&&!IS(in,T_STR)){free(argv);err("sh: :in is a string");}if(dir!=TOMB&&dir!=NIL&&!IS(dir,T_STR)){free(argv);err("sh: :dir is a string");}
 int pi[2]={-1,-1},po[2]={-1,-1},pe[2]={-1,-1};
 if(pipe(pi)||pipe(po)||pipe(pe)){int e=errno;if(pi[0]>=0){close(pi[0]);close(pi[1]);}if(po[0]>=0){close(po[0]);close(po[1]);}if(pe[0]>=0){close(pe[0]);close(pe[1]);}free(argv);err("sh: %s",strerror(e));}
 fflush(stdout);fflush(stderr);pid_t pid=fork();
 if(pid<0){int e=errno;close(pi[0]);close(pi[1]);close(po[0]);close(po[1]);close(pe[0]);close(pe[1]);free(argv);err("sh: %s",strerror(e));}
 if(!pid){dup2(pi[0],0);dup2(po[1],1);dup2(pe[1],2);close(pi[0]);close(pi[1]);close(po[0]);close(po[1]);close(pe[0]);close(pe[1]);
  if(dir!=TOMB&&dir!=NIL&&chdir(STR(dir)->s)){fprintf(stderr,"sh: cannot enter %s: %s\n",STR(dir)->s,strerror(errno));_exit(127);}
  if(env!=TOMB&&env!=NIL&&IS(flat(env),T_MAP)){Map*m=MAP(flat(env));u64 S=mslots(m->lg,m->o.n);for(u64 i=0;i<S;i++)if(m->e[i].h&&IS(m->e[i].k,T_STR)&&IS(m->e[i].v,T_STR))setenv(STR(m->e[i].k)->s,STR(m->e[i].v)->s,1);}
  execvp(argv[0],argv);fprintf(stderr,"sh: cannot run %s: %s\n",argv[0],strerror(errno));_exit(127);}
 free(argv);close(pi[0]);close(po[1]);close(pe[1]);
#if defined(F_SETNOSIGPIPE)
 fcntl(pi[1],F_SETNOSIGPIPE,1);
#elif !defined(LN_LIB)
 signal(SIGPIPE,SIG_IGN);
#endif
 const char*ins=(in!=TOMB&&in!=NIL)?STR(in)->s:"";size_t inn=(in!=TOMB&&in!=NIL)?OBJ(in)->n:0,ino=0;if(!inn){close(pi[1]);pi[1]=-1;}else fcntl(pi[1],F_SETFL,O_NONBLOCK);
 Buf ob={0},eb={0};bput(&ob,"",0);bput(&eb,"",0);int open_=2;
 while(open_||pi[1]>=0){struct pollfd p[3]={{po[0],POLLIN,0},{pe[0],POLLIN,0},{pi[1],POLLOUT,0}};if(poll(p,3,-1)<0){if(errno==EINTR)continue;break;}
  for(int k=0;k<2;k++)if(p[k].fd>=0&&p[k].revents){char x[8192];ssize_t r=read(p[k].fd,x,sizeof x);if(r>0)bput(k?&eb:&ob,x,(size_t)r);else if(r==0||(errno!=EINTR&&errno!=EAGAIN&&errno!=EWOULDBLOCK)){close(p[k].fd);if(k)pe[0]=-1;else po[0]=-1;open_--;}}
  if(pi[1]>=0&&p[2].revents){ssize_t w=write(pi[1],ins+ino,inn-ino);if(w>0){ino+=(size_t)w;if(ino>=inn){close(pi[1]);pi[1]=-1;}}else if(w<0&&errno!=EINTR&&errno!=EAGAIN&&errno!=EWOULDBLOCK){close(pi[1]);pi[1]=-1;}}}
 int stt=0;while(waitpid(pid,&stt,0)<0&&errno==EINTR);
 V r=PTR(mknew(0,4));r=mset(r,kw("exit"),INT(WIFEXITED(stt)?WEXITSTATUS(stt):128+WTERMSIG(stt)));r=mset(r,kw("out"),mkstr(ob.s,ob.n));r=mset(r,kw("err"),mkstr(eb.s,eb.n));free(ob.s);free(eb.s);dec(a[0]);dec(a[1]);return r;
#endif
}
// (%here): the directory imports are relative to; (%here dir) sets it and answers the old one
// ───── Strings (bytes; case changes and trimming are ASCII, other bytes pass through)
static const char*sx(V v,const char*who){if(!IS(v,T_STR))err("%s: takes a string",who);return STR(v)->s;}
static V decs(V*a,int n,V r){for(int i=0;i<n;i++)dec(a[i]);return r;}
static V scase(V*a,int up){const char*t=sx(a[0],up?"str/upper-case":"str/lower-case");u32 n=OBJ(a[0])->n;V r=mkstr(t,n);char*d=STR(r)->s;for(u32 i=0;i<n;i++)if(up?(d[i]>='a'&&d[i]<='z'):(d[i]>='A'&&d[i]<='Z'))d[i]^=32;return decs(a,1,r);}
NAT(f_upper){ND;return scase(a,1);}NAT(f_lower){ND;return scase(a,0);}
static bool wsp(char c){return c==' '||c=='\t'||c=='\n'||c=='\r'||c=='\f'||c=='\v';}
static V strim(V*a,int l,int r){const char*t=sx(a[0],"str/trim");u32 i=0,j=OBJ(a[0])->n;if(l)while(i<j&&wsp(t[i]))i++;if(r)while(j>i&&wsp(t[j-1]))j--;return decs(a,1,mkstr(t+i,j-i));}
NAT(f_trim){ND;return strim(a,1,1);}NAT(f_triml){ND;return strim(a,1,0);}NAT(f_trimr){ND;return strim(a,0,1);}
static i64 sfind(const char*h,u32 hn,const char*nd,u32 nn,i64 from,bool last){if(nn>hn)return -1;if(last){for(i64 i=from<0||from>(i64)(hn-nn)?(i64)(hn-nn):from;i>=0;i--)if(!memcmp(h+i,nd,nn))return i;return -1;}
 for(i64 i=from<0?0:from;i+nn<=hn;i++)if(!memcmp(h+i,nd,nn))return i;return -1;}
static V sidx(V*a,int n,bool last){const char*h=sx(a[0],"str/index-of"),*nd=sx(a[1],"str/index-of");i64 from=n>2&&ISINT(a[2])?IVAL(a[2]):-1;if(!last&&from<0)from=0;if(from>0)from=from>=scount(a[0])?(i64)OBJ(a[0])->n+(from-scount(a[0])):sbyte(a[0],from);i64 r=sfind(h,OBJ(a[0])->n,nd,OBJ(a[1])->n,from,last);return decs(a,n,r<0?NIL:INT(schar(a[0],(u32)r)));}
NAT(f_indexof){return sidx(a,n_,false);}NAT(f_lastindexof){return sidx(a,n_,true);}
NAT(f_includes){ND;sx(a[0],"str/includes?");sx(a[1],"str/includes?");bool b=sfind(STR(a[0])->s,OBJ(a[0])->n,STR(a[1])->s,OBJ(a[1])->n,0,false)>=0;return decs(a,2,BOOL(b));}
NAT(f_startswith){ND;sx(a[0],"str/starts-with?");sx(a[1],"str/starts-with?");u32 n=OBJ(a[0])->n,m=OBJ(a[1])->n;bool b=m<=n&&!memcmp(STR(a[0])->s,STR(a[1])->s,m);return decs(a,2,BOOL(b));}
NAT(f_endswith){ND;sx(a[0],"str/ends-with?");sx(a[1],"str/ends-with?");u32 n=OBJ(a[0])->n,m=OBJ(a[1])->n;bool b=m<=n&&!memcmp(STR(a[0])->s+n-m,STR(a[1])->s,m);return decs(a,2,BOOL(b));}
NAT(f_sreplace){ND;const char*t=sx(a[0],"str/replace"),*m=sx(a[1],"str/replace"),*r=sx(a[2],"str/replace");u32 n=OBJ(a[0])->n,mn=OBJ(a[1])->n,rn=OBJ(a[2])->n;if(!mn)err("str/replace: the text to find is empty");
 Buf b={0};bput(&b,"",0);u32 i=0;for(;;){i64 k=sfind(t,n,m,mn,i,false);if(k<0)break;bput(&b,t+i,(size_t)k-i);bput(&b,r,rn);i=(u32)k+mn;}bput(&b,t+i,n-i);V v=mkstr(b.s,b.n);free(b.s);return decs(a,3,v);}
NAT(f_join){if(n_==1){a[1]=a[0];a[0]=mkstr("",0);}const char*sep=sx(a[0],"str/join");u32 sn=OBJ(a[0])->n;V c=a[1];if(ISM(c))c=a[1]=mseq(a[1],2);else if(isseq(c))c=a[1]=f_entries(&a[1],1);else if(c!=NIL&&!ISV(c))err("str/join: takes a collection");c=flat(c);Buf b={0};bput(&b,"",0);
 for(u32 i=0;c!=NIL&&i<OBJ(c)->n;i++){if(i)bput(&b,sep,sn);pr(&b,VEC(c)->d[i],false);}V v=mkstr(b.s,b.n);free(b.s);return decs(a,2,v);}
NAT(f_byte){ND;if(!ISINT(a[0])||IVAL(a[0])<0||IVAL(a[0])>255)err("byte: takes an integer from 0 to 255");char c=(char)IVAL(a[0]);return mkstr(&c,1);}
NAT(f_char){ND;if(!ISINT(a[0]))err("char: takes a code point");i64 c=IVAL(a[0]);char t[4];int k;if(c<0||c>0x10FFFF)err("char: %lld is not a code point",(long long)c);
 if(c<0x80){t[0]=(char)c;k=1;}else if(c<0x800){t[0]=(char)(0xC0|c>>6);t[1]=(char)(0x80|(c&63));k=2;}else if(c<0x10000){t[0]=(char)(0xE0|c>>12);t[1]=(char)(0x80|(c>>6&63));t[2]=(char)(0x80|(c&63));k=3;}else{t[0]=(char)(0xF0|c>>18);t[1]=(char)(0x80|(c>>12&63));t[2]=(char)(0x80|(c>>6&63));t[3]=(char)(0x80|(c&63));k=4;}return mkstr(t,(size_t)k);}
// (format "%s is %5.2f%%" x y): printf directives s d i x X o f e g c, flags and widths; s prints any value as str does
static void fmt_big(Buf*b,const char*spec,u32 k,V x){bool left=false,plus=false,sp=false,zero=false;int width=0;
 for(u32 j=1;j<k;j++){char c=spec[j];if(c=='-')left=true;else if(c=='+')plus=true;else if(c==' ')sp=true;else if(c=='0'&&!width)zero=true;else if(c>='0'&&c<='9'){if(width<100000)width=width*10+(c-'0');}else if(c=='.')break;}
 Buf q={0};bput(&q,"",0);bigstr(&q,x);const char*d=q.s;size_t dn=q.n;char sign=0;if(dn&&d[0]=='-'){sign='-';d++;dn--;}else if(plus)sign='+';else if(sp)sign=' ';
 size_t tot=dn+(sign!=0);size_t pad=(size_t)width>tot?(size_t)width-tot:0;
 if(!left&&!zero)for(size_t j=0;j<pad;j++)bput(b," ",1);
 if(sign)bput(b,&sign,1);
 if(!left&&zero)for(size_t j=0;j<pad;j++)bput(b,"0",1);
 bput(b,d,dn);
 if(left)for(size_t j=0;j<pad;j++)bput(b," ",1);
 free(q.s);}
NAT(f_format){const char*f=sx(a[0],"format");u32 n=OBJ(a[0])->n,ai=1;Buf b={0};bput(&b,"",0);
 for(u32 i=0;i<n;i++){if(f[i]!='%'){bput(&b,f+i,1);continue;}if(i+1<n&&f[i+1]=='%'){bput(&b,"%",1);i++;continue;}
  char spec[32];u32 k=0;spec[k++]='%';i++;while(i<n&&k<24&&strchr("-+ #0123456789.",f[i]))spec[k++]=f[i++];if(i>=n){free(b.s);err("format: the string ends inside a directive");}char cv=f[i];
  if((int)ai>=n_){free(b.s);err("format: more directives than arguments");}V x=a[ai++];char out[512];int w=0;
  if(cv=='s'){Buf q={0};pr(&q,x,false);spec[k++]='s';spec[k]=0;int need=snprintf(0,0,spec,q.s?q.s:"");if(need>0){char*o=malloc((size_t)need+1);snprintf(o,(size_t)need+1,spec,q.s?q.s:"");bput(&b,o,(size_t)need);free(o);}free(q.s);continue;}
  else if(cv=='c'){if(!ISINT(x)){free(b.s);err("format: %%c needs a code point");}V ch=f_char(&x,1);bput(&b,STR(ch)->s,OBJ(ch)->n);dec(ch);continue;}
  else if((cv=='d'||cv=='i')&&ISBIG(x)){fmt_big(&b,spec,k,x);continue;}
  else if(strchr("dixXo",cv)){if(!ISINT(x)){free(b.s);err(ISBIG(x)?"format: %%%c takes an integer of 61 bits; %%d prints any":"format: %%%c needs an integer",cv);}spec[k++]='l';spec[k++]='l';spec[k++]=cv;spec[k]=0;w=snprintf(out,sizeof out,spec,(long long)IVAL(x));
   if(w>=(int)sizeof out){char*o=malloc((size_t)w+1);snprintf(o,(size_t)w+1,spec,(long long)IVAL(x));bput(&b,o,(size_t)w);free(o);continue;}}
  else if(strchr("feEgG",cv)){if(!ISNUM(x)){free(b.s);err("format: %%%c needs a number",cv);}spec[k++]=cv;spec[k]=0;w=snprintf(out,sizeof out,spec,num(x));
   if(w>=(int)sizeof out){char*o=malloc((size_t)w+1);snprintf(o,(size_t)w+1,spec,num(x));bput(&b,o,(size_t)w);free(o);continue;}}
  else{free(b.s);err("format: unknown directive %%%c",cv);}if(w>0)bput(&b,out,(size_t)w);}
 if((int)ai<n_){free(b.s);err("format: more arguments than directives");}V v=mkstr(b.s,b.n);free(b.s);return decs(a,n_,v);}
NAT(f_here){ND;V old=mkstr(vm->ldir,strlen(vm->ldir));if(n_>0){if(!IS(a[0],T_STR))err("%%here: takes a directory");snprintf(vm->ldir,sizeof vm->ldir,"%s",STR(a[0])->s);dec(a[0]);}return old;}
NAT(f_isnative){ND;bool b=IS(a[0],T_NATIVE);dec(a[0]);return BOOL(b);}


// ───── freeze / thaw: any value to bytes and back, in this process or another. A closure is its code plus the values it
// copied when made (capture is by value, so that is all of it); code goes as bytecode with names for globals; a paused
// program goes as its frames and registers. Objects shared in the value stay shared. Handler labels are renewed on thaw.
typedef struct{Buf b;const void**pk;i64*pv;u32 pc,pn,next;u32 hl[64];int nh;u32 lb[256];int nlb;bool code;}Fz; /* hl: handler ids met, written as their index (rule 1: the bytes do not depend on how many handlers ran before); code: includes bytecode/continuations (stamped with fzstamp) */
static i64 pmget(Fz*z,const void*o){if(!z->pc)return -1;for(u32 i=(u32)((uintptr_t)o>>4)&(z->pc-1);z->pk[i];i=(i+1)&(z->pc-1))if(z->pk[i]==o)return z->pv[i];return -1;}
static void pmput(Fz*z,const void*o){if(2*(z->pn+1)>z->pc){u32 oc=z->pc;const void**ok=z->pk;i64*ov=z->pv;z->pc=oc?oc*2:256;z->pk=calloc(z->pc,sizeof*z->pk);z->pv=malloc(z->pc*8);z->pn=0;
  for(u32 i=0;i<oc;i++)if(ok[i]){u32 j=(u32)((uintptr_t)ok[i]>>4)&(z->pc-1);while(z->pk[j])j=(j+1)&(z->pc-1);z->pk[j]=ok[i];z->pv[j]=ov[i];z->pn++;}free(ok);free(ov);}
 u32 j=(u32)((uintptr_t)o>>4)&(z->pc-1);while(z->pk[j])j=(j+1)&(z->pc-1);z->pk[j]=o;z->pv[j]=z->next++;z->pn++;}
static void wb(Fz*z,int c){char x=(char)c;bput(&z->b,&x,1);}
static void wu(Fz*z,u64 x){while(x>=128){wb(z,(int)(x&127)|128);x>>=7;}wb(z,(int)x);}
static void wi(Fz*z,i64 x){wu(z,((u64)x<<1)^(u64)(x>>63));}
static void w8(Fz*z,u64 x){bput(&z->b,(const char*)&x,8);}
static void wname(Fz*z,const char*s){size_t n=strlen(s);wu(z,n);bput(&z->b,s,n);}
static bool isglobop(int o){return o==OP_GET_G||o==OP_DEF_G||o==OP_CALLG||o==OP_TCALLG||o==OP_ASK;}
static void fzv(Fz*z,V v);
// Code by content: a proto thawed whose digest matches one already here is that one, so thawing the same code again
// costs nothing and links to what is live (and compiled).
static u64 dkey(const u8*d){u64 h;memcpy(&h,d,8);return h|1;}
static Proto*pfind(const u8*d,V name){if(!vm->pregc)return 0;for(u32 i=(u32)dkey(d)&(vm->pregc-1);vm->preg[i];i=(i+1)&(vm->pregc-1))if(vm->preg[i]->name==name&&!memcmp(digest(vm->preg[i]),d,32))return vm->preg[i];return 0;} /* by code and by name: two functions written alike are two, or an error's trace would name the other */
static void padd(Proto*p){const u8*d=digest(p);if(pfind(d,p->name))return;if(2*(vm->pregn+1)>vm->pregc){u32 oc=vm->pregc;Proto**o=vm->preg;vm->pregc=oc?oc*2:256;vm->preg=calloc(vm->pregc,sizeof*vm->preg);vm->pregn=0;for(u32 i=0;i<oc;i++)if(o[i])padd(o[i]);free(o);}
 u32 i=(u32)dkey(d)&(vm->pregc-1);while(vm->preg[i])i=(i+1)&(vm->pregc-1);vm->preg[i]=p;vm->pregn++;}
static void fzp(Fz*z,Proto*p){z->code=true;if(p==&unm_proto){wb(z,'u');return;}if(p==&ipu_proto){wb(z,'i');return;}
 i64 ix=pmget(z,p);if(ix>=0){wb(z,'R');wu(z,(u64)ix);return;}wb(z,'P');pmput(z,p);padd(p);
 wu(z,(u64)p->nreg);wu(z,(u64)p->npar);wu(z,(u64)p->rest);wu(z,(u64)p->ncap);wu(z,(u64)p->ncode);wu(z,(u64)p->nk);wi(z,p->sig);fzv(z,p->name);
 char*kind=calloc((size_t)p->nk+1,1);for(int i=0;i<p->ncode;i++){const Ins*q=p->code+i;if(q->op==OP_CLOS)kind[q->k]='p';else if(q->op==OP_PUSHH)kind[q->k]='h';else if(q->op==OP_HALT&&i&&q[-1].op==OP_PUSHT)kind[q->k]='s';}
 for(int i=0;i<p->nk;i++){V k=p->k[i];switch(kind[i]){case'p':wb(z,'p');fzp(z,(Proto*)(uintptr_t)k);break;
   case'h':{int*t=(int*)(uintptr_t)k;wb(z,'h');wu(z,(u64)t[0]);for(int j=1;j<=t[0];j++){wu(z,(u64)(t[j]>>24)&255);wname(z,nm(vm->gl[t[j]&0xffffff].sym));}break;}
   case's':wb(z,'s');bput(&z->b,(const char*)(uintptr_t)k,sizeof(Set));break;default:wb(z,'v');fzv(z,k);}}
 free(kind);
 if(p->ngs)gs_apply(p,true);
 for(int i=0;i<p->ncode;i++){const Ins*q=p->code+i;wb(z,q->op);wb(z,q->a);wb(z,q->b);wb(z,q->c);if(isglobop(q->op))wname(z,nm(vm->gl[q->k].sym));else if(q->op==OP_LOADV||kwword(p->code,i))fzv(z,(V)(i64)q->k);else wi(z,q->k);}
 wu(z,(u64)p->ngs);for(int i=0;i<p->ngs;i++){const Gsite*g=&p->gs[i];wu(z,(u64)g->pc);wu(z,(u64)g->fb);wu(z,(u64)g->fe);wu(z,(u64)g->n);for(int k=0;k<g->n;k++){wname(z,nm(vm->gl[g->g[k]].sym));wu(z,(u64)(g->k[k]+1));}}
 if(p->ngs)gs_apply(p,false);}
static u32 lcanon(Fz*z,u32 l){for(int i=0;i<z->nlb;i++)if(z->lb[i]==l)return (u32)i+16;if(z->nlb>=256)return l;z->lb[z->nlb++]=l;return (u32)z->nlb+15;} /* labels of cells and runs, as their order of appearance */
static u32 hcanon(Fz*z,u32 h){for(int i=0;i<z->nh;i++)if(z->hl[i]==h)return (u32)i+1;if(z->nh>=64)err("freeze: too many handlers in one value");z->hl[z->nh++]=h;return (u32)z->nh;}
static void fzv(Fz*z,V v){DEEP();
 if(!ISPTR(v)){if(ISKW(v)||ISSYM(v)){wb(z,ISKW(v)?'k':'y');wname(z,nm(v));}else if(ISLBL(v)){z->code=true;wb(z,'L');wu(z,lcanon(z,(u32)(v>>3)));}else{wb(z,'r');w8(z,v);}return;}
 v=flat(v);Obj*o=OBJ(v);i64 ix=pmget(z,o);if(ix>=0){wb(z,'R');wu(z,(u64)ix);return;}
 switch(o->type){
  case T_FLO:wb(z,'f');{u64 u;memcpy(&u,&((Flo*)o)->d,8);w8(z,u);}break;
  case T_BIG:wb(z,'B');wu(z,o->flag);wu(z,o->n);for(u32 i=0;i<o->n;i++)wu(z,((Big*)o)->d[i]);break;
  case T_STR:wb(z,'S');wu(z,o->n);bput(&z->b,STR(v)->s,o->n);break;
  case T_VEC:wb(z,'V');wu(z,o->flag);wu(z,o->n);for(u32 i=0;i<o->n;i++)fzv(z,VEC(v)->d[i]);break;
  case T_MAP:{if(o->flag==1){wb(z,'Z');wu(z,o->n);u64 j=0;for(u32 i=0;i<o->n;i++)fzv(z,MAP(v)->e[vnth(v,&j)].k);break;}wb(z,'M');wu(z,o->n);u64 j=0;for(u32 i=0;i<o->n;i++){Ent*e=&MAP(v)->e[vnth(v,&j)];fzv(z,e->k);fzv(z,e->v);}break;}
  case T_FN:z->code=true;wb(z,'C');fzp(z,FN(v)->p);wu(z,o->n);for(u32 i=0;i<o->n;i++)fzv(z,FN(v)->cap[i]);break;
  case T_NATIVE:z->code=true;wb(z,'N');wname(z,((Native*)o)->name);break;
  case T_OP:z->code=true;wb(z,'O');wname(z,nm(((Ques*)o)->sym));break;
  case T_TAGD:wb(z,'T');fzv(z,CACHE(v)->f);fzv(z,CACHE(v)->v);break;
  case T_CACHE:z->code=true;wb(z,'c');wu(z,o->flag);fzv(z,CACHE(v)->f);fzv(z,CACHE(v)->v);break;
  case T_EXPR:z->code=true;wb(z,'E');wu(z,o->n);fzv(z,((Expr*)o)->form);break;
  case T_CONT:{z->code=true;Cont*c=(Cont*)o;Frame*g=CFR(c);wb(z,'K');wu(z,o->n);wu(z,o->cap);w8(z,c->mt);
   for(u32 i=0;i<o->cap;i++){Proto*q=(Proto*)(uintptr_t)((V*)g[i].p)[-1];fzp(z,q);wu(z,(u64)(g[i].ip-q->code));w8(z,(u64)(uintptr_t)g[i].r);wu(z,g[i].prev);wu(z,MARKED(g+i)&&g[i].ip->op==OP_PUSHH&&!isrun(g+i)?hcanon(z,g[i].aux):wither(g+i)||isrun(g+i)?lcanon(z,g[i].aux):g[i].aux);}
   for(u32 i=0;i<o->n;i++)fzv(z,c->d[i]);break;}
  default:err("freeze: cannot freeze this value");}
 pmput(z,o);}
typedef struct Tz{const u8*p,*e;V*t;u32 n,c;u32 lab[512];int nl;u32 hl[64];bool data_only;}Tz;
static u8 rb(Tz*z){if(z->p>=z->e)err("thaw: the bytes end too soon");return *z->p++;}
static u64 ru(Tz*z){u64 x=0;for(int s=0;;s+=7){u8 c=rb(z);x|=(u64)(c&127)<<s;if(!(c&128)||s>56)return x;}}
static i64 ri(Tz*z){u64 x=ru(z);return (i64)(x>>1)^-(i64)(x&1);}
static u64 r8(Tz*z){if(z->e-z->p<8)err("thaw: the bytes end too soon");u64 x;memcpy(&x,z->p,8);z->p+=8;return x;}
static V rname(Tz*z,bool kwd){u64 n=ru(z);if((u64)(z->e-z->p)<n)err("thaw: the bytes end too soon");V s=kwd?(V)((u64)intern((const char*)z->p,n)<<3|3):(V)((u64)intern((const char*)z->p,n)<<3|7);z->p+=n;return s;}
static void tput(Tz*z,V v){if(z->n==z->c){z->c=z->c?z->c*2:256;z->t=realloc(z->t,8ull*z->c);}z->t[z->n++]=v;}
static u32 relabel(Tz*z,u32 l){for(int i=0;i<z->nl;i+=2)if(z->lab[i]==l)return z->lab[i+1];if(z->nl>=510)return l;u32 m=(u32)(++vm->labels&0x3fffffff)+16;z->lab[z->nl++]=l;z->lab[z->nl++]=m;return m;}
static V*kof(Proto*p){return p==&unm_proto?unm_k+1:p==&ipu_proto?ipu_k+1:p->k;}
static V twv(Tz*z);
static Proto*twp_(Tz*z,bool nest);static Proto*twp(Tz*z){return twp_(z,false);}
static Proto*twp_(Tz*z,bool nest){if(z->data_only)err("thaw: damaged bytes");u8 c=rb(z);if(c=='u')return &unm_proto;if(c=='i')return &ipu_proto;
 if(c=='R'){u64 i=ru(z);if(i>=z->n||(TAG(z->t[i])!=1&&TAG(z->t[i])!=5)||(nest&&TAG(z->t[i])==5))err("thaw: damaged bytes");return (Proto*)(uintptr_t)(z->t[i]&~(V)7);}if(c!='P')err("thaw: damaged bytes");
 u64 nreg=ru(z),npar=ru(z),rest=ru(z),ncap=ru(z),ncode=ru(z),nk=ru(z);i64 sig=ri(z);
 if(ncode>(1u<<24)||nk>(1u<<24)||nreg>255||npar>255||rest>1||ncap>255||npar+rest>nreg||sig<-2||sig>255)err("thaw: damaged bytes");
 Proto*p=calloc(1,sizeof*p);u32 at=z->n;tput(z,(V)(uintptr_t)p|5);p->nreg=(int)nreg;p->npar=(int)npar;p->rest=(int)rest;p->ncap=(int)ncap;p->ncode=(int)ncode;p->nk=(int)nk;p->sig=(int)sig;
 p->name=twv(z);p->id=++vm->proto_id;V*k=calloc((size_t)p->nk+2,8);k[0]=(V)(uintptr_t)p;p->k=k+1;p->code=calloc((size_t)p->ncode+1,sizeof(Ins));
 if(!p->ncap){Fn*fn=(Fn*)mk(sizeof(Fn),T_FN,0,0);fn->p=p;p->self=PTR(fn);}else p->self=NIL;
 char*kr=calloc((size_t)p->nk+1,1);for(int i=0;i<p->nk;i++){u8 kd=rb(z);kr[i]=(char)kd;switch(kd){case'p':p->k[i]=(V)(uintptr_t)twp_(z,true);break;
   case'h':{u64 n=ru(z);if(n>255){free(kr);err("thaw: damaged bytes");}int*t=malloc(sizeof(int)*(n+1));t[0]=(int)n;for(u64 j=1;j<=n;j++){int fl=(int)(ru(z)&255);t[j]=(int)((unsigned)fl<<24|(unsigned)gslot(rname(z,false)));}p->k[i]=(V)(uintptr_t)t;break;}
   case's':{if((size_t)(z->e-z->p)<sizeof(Set)){free(kr);err("thaw: the bytes end too soon");}Set*x=malloc(sizeof(Set));memcpy(x,z->p,sizeof(Set));z->p+=sizeof(Set);p->k[i]=(V)(uintptr_t)x;break;}
   case'v':p->k[i]=twv(z);break;default:free(kr);err("thaw: damaged bytes");}}
 for(int i=0;i<p->ncode;i++){Ins*q=p->code+i;q->op=rb(z);q->a=rb(z);q->b=rb(z);q->c=rb(z);if(q->op>=NOPS){free(kr);err("thaw: damaged bytes");}
  if(isglobop(q->op))q->k=gslot(rname(z,false));else if(q->op==OP_LOADV||kwword(p->code,i)){V x=twv(z);if(ISPTR(x)){dec(x);free(kr);err("thaw: damaged bytes");}q->k=(int32_t)(i64)x;if((V)(i64)q->k!=x){free(kr);err("thaw: damaged bytes");}}else q->k=(int32_t)ri(z);}
 {u64 ng=ru(z);if(ng>(u64)p->ncode){free(kr);err("thaw: damaged bytes");}p->ngs=(int)ng;p->gs=calloc((size_t)ng+1,sizeof(Gsite));for(int i=0;i<p->ngs;i++){Gsite*g=&p->gs[i];u64 pc=ru(z),fb=ru(z),fe=ru(z),n=ru(z);if(pc>=fb||fb>=(u64)p->ncode||fe<fb||fe>(u64)p->ncode||n<1||n>GSN||(pc&&p->code[pc-1].op>=OP_JNLTI&&p->code[pc-1].op<=OP_JNEQI)||(p->code[fb-1].op>=OP_JNLTI&&p->code[fb-1].op<=OP_JNEQI)){free(kr);err("thaw: damaged bytes");}g->pc=(int)pc;g->fb=(int)fb;g->fe=(int)fe;g->n=(int)n;g->orig=p->code[pc];
   for(int k=0;k<g->n;k++){int gg=gslot(rname(z,false));u64 kk=ru(z);if(kk>(u64)p->nk||(kk&&kr[kk-1]!='v')){free(kr);err("thaw: damaged bytes");}g->g[k]=gg;g->k[k]=(int)kk-1;}}}
 for(int i=0;i<p->ncode;i++){const Ins*q=p->code+i;if((q->op==OP_CLOS||q->op==OP_PUSHH||q->op==OP_LOADK||q->op==OP_NATIVE||q->op==OP_CELL||q->op==OP_RCELL||q->op==OP_RPUT||(q->op==OP_HALT&&i&&q[-1].op==OP_PUSHT))&&(q->k<0||q->k>=p->nk)){free(kr);err("thaw: damaged bytes");}}
 {bool bad=false;char*kw=calloc((size_t)p->nk+1,1);for(int i=0;i<p->ncode;i++){const Ins*q=p->code+i;char want=q->op==OP_CLOS?'p':q->op==OP_PUSHH?'h':q->op==OP_HALT&&i&&q[-1].op==OP_PUSHT?'s':'v';if(q->k>=0&&q->k<p->nk&&(q->op==OP_CLOS||q->op==OP_PUSHH||q->op==OP_LOADK||q->op==OP_NATIVE||q->op==OP_CELL||q->op==OP_RCELL||q->op==OP_RPUT||want=='s')){if(kw[q->k]&&kw[q->k]!=want)bad=true;kw[q->k]=want;}}
  for(int i=0;i<p->nk;i++)if((kw[i]?kw[i]:'v')!=kr[i])bad=true;free(kw);free(kr);for(int i=0;i<p->ncode;i++){const Ins*q=p->code+i;switch(q->op){case OP_JMP:case OP_JF:case OP_PUSHT:case OP_JNLT:case OP_JNLE:case OP_JNEQ:case OP_JNLTI:case OP_JNLEI:case OP_JNGTI:case OP_JNGEI:case OP_JNVEC:case OP_JNEQI:if(i+(i64)q->k<0||i+(i64)q->k>p->ncode)bad=true;break;case OP_CAP:if(q->k<-1||q->k>=p->ncap)bad=true;break;case OP_QSET:case OP_QGET:{Ins g;if(!qset(p->code,p->ncode,i,p->k,p->nk,&g)||memcmp(&g,q,sizeof g))bad=true;break;}}if(q->op==OP_JNVEC&&(q->b&~11||i+1>=p->ncode||q[1].op!=OP_HALT||((q->b&8)&&!ISKW((V)(i64)q[1].k))))bad=true;
  if(q->a>=p->nreg+2||(q->op!=OP_JNVEC&&(q->b>=p->nreg+2||q->c>=p->nreg+2))||((q->op==OP_CALL||q->op==OP_TCALL||q->op==OP_CALLG||q->op==OP_TCALLG||q->op==OP_ASK)&&q->a+q->c>=p->nreg+2)){if(getenv("LN_THAWDBG"))fprintf(stderr,"thaw reject op=%d a=%d b=%d c=%d nreg=%d\n",q->op,q->a,q->b,q->c,p->nreg);bad=true;}}
  if(bad)err("thaw: damaged bytes");}
 z->t[at]=(V)(uintptr_t)p|1;Proto*o=pfind(digest(p),p->name);
 if(!o){for(int i=0;i<p->nk;i++)if(ISPTR(p->k[i]))immortal(p->k[i]);immortal(p->name);immortal(p->self);padd(p);gs_reg(p);pkeep(p);return p;}
 for(u32 i=at+1;i<z->n;i++){V x=z->t[i];if(IS(x,T_FN)&&FN(x)->p==p){z->t[i]=o->self;inc(o->self);dec(x);}} // the same code is here already: use it
 z->t[at]=(V)(uintptr_t)o|1;char*kind=calloc((size_t)p->nk+1,1);for(int i=0;i<p->ncode;i++){const Ins*q=p->code+i;if(q->op==OP_CLOS)kind[q->k]='p';else if(q->op==OP_PUSHH||(q->op==OP_HALT&&i&&q[-1].op==OP_PUSHT))kind[q->k]='x';}
 for(int i=0;i<p->nk;i++){if(kind[i]=='x')free((void*)(uintptr_t)p->k[i]);else if(!kind[i])dec(p->k[i]);}free(kind);dec(p->self);dec(p->name);free(p->code);free(p->k-1);free(p->dig);free(p->need0);free(p->own);free(p->gs);free(p);return o;}
static V twv(Tz*z){DEEP();u8 c=rb(z);V v=NIL;switch(c){
  case'r':{V x=(V)r8(z);if(TAG(x)==2||TAG(x)==3||TAG(x)==7||(TAG(x)==6&&x!=NIL&&x!=TRUE&&x!=FALSE&&x!=HOLE&&x!=TOMB))err("thaw: damaged bytes");return x;}case'k':return rname(z,true);case'y':return rname(z,false);case'L':if(z->data_only)err("thaw: damaged bytes");return LBL(relabel(z,(u32)ru(z)));
  case'R':{u64 i=ru(z);if(i>=z->n||!ISPTR(z->t[i]))err("thaw: damaged bytes");inc(z->t[i]);return z->t[i];}
  case'f':{u64 u=r8(z);double d;memcpy(&d,&u,8);Flo*f=(Flo*)mk(sizeof(Flo),T_FLO,0,0);f->d=d;v=PTR(f);break;}
  case'B':{u8 fl=(u8)ru(z);u64 n=ru(z);if(n>(u64)(z->e-z->p))err("thaw: damaged bytes");Big*b=bnew((u32)n);b->o.flag=fl!=0;for(u64 i=0;i<n;i++){u64 d=ru(z);if(d>>32)err("thaw: damaged bytes");b->d[i]=(u32)d;}v=bnorm(b);if(!ISPTR(v))return v;break;}
  case'S':{u64 n=ru(z);if((u64)(z->e-z->p)<n)err("thaw: the bytes end too soon");v=mkstr((const char*)z->p,n);z->p+=n;break;}
  case'V':{u64 fl=ru(z),n=ru(z);if(fl>1||n>(u64)(z->e-z->p))err("thaw: damaged bytes");Vec*x=mkvec((u32)n);x->o.flag=(u8)fl;for(u64 i=0;i<n;i++)x->d[i]=NIL;v=PTR(x);for(u64 i=0;i<n;i++)x->d[i]=twv(z);break;}
  case'Z':{u64 n=ru(z);if(n>(u64)(z->e-z->p))err("thaw: damaged bytes");v=PTR(mknew(0,4));OBJ(v)->flag=1;for(u64 i=0;i<n;i++){V k=twv(z);inc(k);v=mset(v,k,k);}break;}
  case'M':{u64 n=ru(z);if(n>(u64)(z->e-z->p))err("thaw: damaged bytes");v=PTR(mknew(0,4));for(u64 i=0;i<n;i++){V k=twv(z),x=twv(z);v=mset(v,k,x);}break;}
  case'C':{if(z->data_only)err("thaw: damaged bytes");Proto*p=twp(z);u64 n=ru(z);if(n!=(u64)p->ncap)err("thaw: damaged bytes");if(!n){v=p->self;inc(v);break;}Fn*f=(Fn*)mk(sizeof(Fn)+8*n,T_FN,(u32)n,0);f->p=p;for(u64 i=0;i<n;i++)f->cap[i]=NIL;v=PTR(f);for(u64 i=0;i<n;i++)f->cap[i]=twv(z);break;}
  case'N':case'O':{if(z->data_only)err("thaw: damaged bytes");V s=rname(z,false);int g=gfind(s);Ques*hq=c=='O'?hostfind(s):0;if(hq&&(g<0||!IS(vm->gl[g].v,T_OP))){v=PTR(hq);break;} /* a host question: this host's */
   if(g<0||!IS(vm->gl[g].v,c=='N'?T_NATIVE:T_OP))err("thaw: %s is not defined here",nm(s));v=vm->gl[g].v;inc(v);break;}
  case'T':{V t=twv(z);V x=twv(z);v=mktag(t,x);break;}
  case'c':{if(z->data_only)err("thaw: damaged bytes");int fl=(int)ru(z);V f=twv(z);V x=twv(z);(void)fl;v=newcache(f,x);break;}
  case'E':{if(z->data_only)err("thaw: damaged bytes");u32 n=(u32)ru(z);Expr*e=(Expr*)mk(sizeof(Expr),T_EXPR,n,0);e->form=twv(z);v=PTR(e);break;}
  case'K':{if(z->data_only)err("thaw: damaged bytes");u64 N=ru(z),F=ru(z);if(!F||N>NSTK||F>NFRM)err("thaw: damaged bytes");u64 mt=r8(z);if(mt>F)err("thaw: damaged bytes");Cont*k=(Cont*)mk(sizeof(Cont)+8*N+sizeof(Frame)*F,T_CONT,(u32)N,(u32)F);k->mt=mt;memset(k->d,0,8*N);Frame*g=CFR(k);
   for(u64 i=0;i<F;i++){Proto*q=twp(z);u64 off=ru(z);if(off>=(u64)(q==&unm_proto||q==&ipu_proto?2:q->ncode))err("thaw: damaged bytes");g[i].ip=q->code+off;u64 ro=r8(z);if((ro&~(u64)1)>8*N||(ro&6))err("thaw: damaged bytes");g[i].r=(V*)(uintptr_t)ro;g[i].p=(Proto*)kof(q);u64 pv=ru(z),ax=ru(z);if(MARKED(g+i)&&(pv>i||(g[i].ip->op==OP_UNM&&ax>=i)))err("thaw: damaged bytes");g[i].prev=(u32)pv;g[i].aux=(u32)ax;if(wither(g+i)||isrun(g+i))g[i].aux=relabel(z,g[i].aux);else if(MARKED(g+i)&&g[i].ip->op==OP_PUSHH&&!isrun(g+i)){u32 h=g[i].aux;if(h<1||h>64)err("thaw: damaged bytes");if(!z->hl[h-1])z->hl[h-1]=++vm->hids?vm->hids:++vm->hids;g[i].aux=z->hl[h-1];}}
   v=PTR(k);for(u64 i=0;i<N;i++)k->d[i]=twv(z);break;}
  default:err("thaw: damaged bytes");}
 tput(z,v);inc(v);return v;}
// bytecode changes between builds: the opcode table (names, in order) and the sizes of the structures frozen bytes describe stamp what thaw accepts.
// Pure data (no functions, continuations or host objects) uses LND1 with a stable format version so it survives Lunula upgrades.
#define STR_(...) #__VA_ARGS__
#define XSTR_(x) STR_(x)
static u64 fzstamp(void){static const char t[]=XSTR_(OPS(X));u64 sz[]={sizeof(Proto),sizeof(Set),sizeof(V),NOPS};return hbytes(t,sizeof t-1)^hbytes((const char*)sz,sizeof sz);}
static V freeze(V v){Fz z={0};bput(&z.b,"LND1",4);w8(&z,1);fzv(&z,v);free(z.pk);free(z.pv);if(z.code){memcpy(z.b.s,"LNF1",4);u64 st=fzstamp();memcpy(z.b.s+4,&st,8);}u64 h=hbytes(z.b.s,z.b.n);w8(&z,h);V s=mkstr(z.b.s,z.b.n);free(z.b.s);return s;}
static V thaw(const u8*p,size_t n){Tz*z=calloc(1,sizeof*z);bool isd=n>=20&&!memcmp(p,"LND1",4),isf=n>=20&&!memcmp(p,"LNF1",4);if(!isd&&!isf){free(z);err("thaw: these bytes were not made by freeze");}{u64 h;memcpy(&h,p+n-8,8);if(h!=hbytes((const char*)p,n-8)){free(z);err("thaw: the bytes are damaged (checksum)");}}{u64 st;memcpy(&st,p+4,8);if(isf?st!=fzstamp():st!=1){free(z);err("thaw: these bytes were made by a different build of lunula");}}z->data_only=isd;z->p=p+12;z->e=p+n-8;
 if(vm->tzpend){for(u32 i=0;i<vm->tzpend->n;i++)if(ISPTR(vm->tzpend->t[i]))dec(vm->tzpend->t[i]);free(vm->tzpend->t);free(vm->tzpend);}vm->tzpend=z;
 V v=twv(z);if(z->p!=z->e){dec(v);err("thaw: bytes left over");}
 vm->tzpend=0;for(u32 i=0;i<z->n;i++)if(ISPTR(z->t[i]))dec(z->t[i]);free(z->t);free(z);return v;}
NAT(f_freeze){ND;V s=freeze(a[0]);dec(a[0]);return s;}
NAT(f_thaw){ND;if(!IS(a[0],T_STR))err("thaw: takes a string that freeze made");V v=thaw((const u8*)STR(a[0])->s,OBJ(a[0])->n);dec(a[0]);return v;}
// ───── Generic functions (PLAN Revision 19). (defmethod + [#ratio a #ratio b] ...) adds a method to a built-in numeric
// function, or makes a generic function of a new name. A call goes to the method whose kinds (a tagged value's tag,
// else its type) fit the arguments most specifically; with none, a promotion converts one argument to the other's kind
// and the call is made again. Ints and floats never get here: only what would have raised :type does.
static V kwc(const char*w){return (V)((u64)intern(w,strlen(w))<<3|3);}
static V kindkey(V x){if(IS(x,T_TAGD))return isseq(x)?SYM("seq"):CACHE(x)->f;inc(x);V t[1]={x};return f_type(t,1);}
static void gen_clear(void){for(int i=0;i<1024;i++)if(vm->gcache[i].op){dec(vm->gcache[i].f);vm->gcache[i].op=0;}}
static V gen_safe(V f,V*a,int n){ // call(), above whatever is running, compiled code included
 struct Cur s=vm->cur;V*st=vm->rt_top;void*sf=vm->rt_topf;V*rb=vm->cur.fs?vm->cur.r+520:vm->stk;Frame*fb=vm->cur.fs?vm->cur.fs:vm->frs;
 if(vm->rt_top&&vm->rt_top+8>rb)rb=vm->rt_top+8; /* the frame is cur.fs whoever called: one taken from rt_topf (kept from an earlier call, or this one's +1) left frames nothing wrote under call()'s, and the trace read them */
 jmp_buf jb,*old=vm->err_jb;if(setjmp(jb)){vm->err_jb=old;vm->cur=s;vm->rt_top=st;vm->rt_topf=sf;longjmp(*vm->err_jb,1);}vm->err_jb=&jb;
 vm->cur.r=rb-520;vm->cur.fs=fb;V v=call(f,a,n);vm->err_jb=old;vm->cur=s;vm->rt_top=st;vm->rt_topf=sf;return v;}
static V gen_find(V op,V*a,int n){ // the method for these arguments (borrowed), owned, or NIL
 V k[n>0?n:1];u64 h=(u64)op*0x9E3779B97F4A7C15ull^(u64)n;for(int i=0;i<n;i++){k[i]=kindkey(a[i]);h=(h^(u64)k[i])*0x100000001B3ull;}
 struct Gc*c=&vm->gcache[(h^h>>29)&1023];
 if(n<=4&&c->op==op&&c->n==n){bool ok=true;for(int i=0;i<n;i++)if(c->k[i]!=k[i])ok=false;if(ok){inc(c->f);return c->f;}}
 int g=gfind(SYM("%resolve"));if(g<0)return NIL;Vec*v=mkvec((u32)n);for(int i=0;i<n;i++)v->d[i]=k[i];V t[2]={op,PTR(v)};V f=gen_safe(vm->gl[g].v,t,2);
 if(f==NIL)return NIL;if(n<=4){if(c->op)dec(c->f);c->op=op;c->n=n;for(int i=0;i<n;i++)c->k[i]=k[i];inc(f);c->f=f;}return f;}
static V generic(V op,V*a,int n){V f=gen_find(op,a,n);if(f==NIL)return HOLE;V r=gen_safe(f,a,n);dec(f);return r;} /* consumes a unless HOLE: no method */
static int gencmp(V a,V b){inc(a);inc(b);V t[2]={a,b};V r=generic(vm->gsy[3],t,2);if(r==HOLE){dec(a);dec(b);return 3;}bool l=!FALSY(r);dec(r);if(l)return -1;
 inc(a);inc(b);t[0]=b;t[1]=a;r=generic(vm->gsy[3],t,2);if(r==HOLE){dec(a);dec(b);return 3;}l=!FALSY(r);dec(r);return l?1:0;} /* < both ways: -1, 1, or 0 when neither */
static const char*gen_builtin[]={"+","-","*","/","<","sqrt","floor","ceil","round","int","double","pow","quot","rem","mod","atan","exp","log","sin","cos","tan","asin","acos","sinh","cosh","tanh",0};
static bool gen_isbuiltin(V op){for(int i=0;gen_builtin[i];i++)if(!strcmp(nm(op),gen_builtin[i]))return true;return false;}
NAT(f_watch){ND;V r=vm->watch?vm->watch:NIL;vm->watch=a[0]==TRUE?PTR(mkvec(0)):0;dec(a[0]);return r;} /* (%watch true) starts watching, (%watch false) stops; each gives what was seen until then */
/* (%undef name): as if name had not been defined; a built-in name is left as it is */
NAT(f_undef){ND;impure("%undef");int g=ISSYM(a[0])?gfindq(a[0]):-1;if(g<0||(u32)g<vm->nboot||vm->gl[g].std||vm->gl[g].closed)return NIL;Glob*G=&vm->gl[g];V o=G->v;G->v=HOLE;G->macro=G->declared=false;G->src=NIL;G->tm=0;G->srcp=0;G->imp=G->form=G->uses=0;vm->epoch++;if(G->inlined)gs_def(g);dec(o);return NIL;}
/* (%kinds): the methods, kinds and promotions there are; (%kinds x) goes back to those, and forgets which files are imported, since they may have added some */
NAT(f_kinds){ND;impure("%kinds");if(!n_){Vec*v=mkvec(3);V*q[]={&vm->gen_m,&vm->gen_par,&vm->gen_pro};for(int i=0;i<3;i++){inc(*q[i]);v->d[i]=*q[i];}return PTR(v);}
 if(!IS(a[0],T_VEC)||OBJ(a[0])->n!=3)err("%%kinds: takes what (%%kinds) gave");V*q[]={&vm->gen_m,&vm->gen_par,&vm->gen_pro};for(int i=0;i<3;i++){V o=*q[i],x=VEC(a[0])->d[i];inc(x);*q[i]=x;dec(o);}gen_clear();vm->imported=0;dec(a[0]);return NIL;}
NAT(f_madd){ND;if(UN(vm->watch!=0))watched(kw("kinds"));V op=a[0],ks=a[1],f=a[2];if(!ISSYM(op))err("defmethod: the name should be a symbol");
 if(!gen_isbuiltin(op)&&getv(vm->gen_m,op,HOLE)==HOLE){const char*w=nm(op);if(!strcmp(w,">")||!strcmp(w,"<=")||!strcmp(w,">="))err("defmethod: define < instead: > <= >= are made from it");
  if(!strcmp(w,"=")||!strcmp(w,"compare"))err("defmethod: %s is the same for every value (by content), and has no methods",w);
  int g=gfind(op);if(g>=0&&vm->gl[g].v!=HOLE)err("defmethod: %s is an ordinary function, not a generic one; the built-in ones with methods are + - * / < and the math functions (sqrt, sin, pow, mod...)",w);}
 if(gen_isbuiltin(op)){static const char*bk[]={"int","float","real","number","any",0};bool own=false;
  for(u32 i=0;i<OBJ(ks)->n;i++){V k=VEC(ks)->d[i];bool b=false;for(int j=0;bk[j];j++)if(ISKW(k)&&!strcmp(nm(k),bk[j]))b=true;if(!b)own=true;}
  if(!own)err("defmethod: a method of the built-in %s must name a kind that is not a number or :any (#ratio x, :symbol x): what %s does with numbers is the same in every program",nm(op),nm(op));}
 V ms=getv(vm->gen_m,op,NIL);if(ms==NIL)ms=PTR(mkvec(0));V o=PTR(mkvec(0));
 for(u32 i=0;i<OBJ(ms)->n;i++){V e=VEC(ms)->d[i];if(veq(VEC(e)->d[0],ks))continue;inc(e);V t[2]={o,e};o=f_conj(t,2);}dec(ms);
 Vec*e=mkvec(2);e->d[0]=ks;e->d[1]=f;V t[2]={o,PTR(e)};o=f_conj(t,2);if(vm->gen_m==NIL)vm->gen_m=f_hashmap(a,0);V u[3]={vm->gen_m,op,o};vm->gen_m=f_assoc(u,3);gen_clear();vm->gen_on=true;return NIL;}
NAT(f_mdecl){ND;V op=a[0];if(getv(vm->gen_m,op,HOLE)==HOLE){if(vm->gen_m==NIL)vm->gen_m=f_hashmap(a,0);V u[3]={vm->gen_m,op,PTR(mkvec(0))};vm->gen_m=f_assoc(u,3);}else dec(op);return NIL;} /* a new generic function's name */
NAT(f_isgeneric){ND;bool b=ISSYM(a[0])&&getv(vm->gen_m,a[0],HOLE)!=HOLE;dec(a[0]);return BOOL(b);}NAT(f_isbuiltgen){ND;bool b=ISSYM(a[0])&&gen_isbuiltin(a[0]);dec(a[0]);return BOOL(b);}
NAT(f_methods){ND;V r=getv(vm->gen_m,a[0],NIL);dec(a[0]);if(r==NIL)r=PTR(mkvec(0));return r;}
NAT(f_mderive){ND;if(UN(vm->watch!=0))watched(kw("kinds"));if(!ISKW(a[0])||!ISKW(a[1]))err("derive: takes two kinds, keywords: (derive :ratio :real)");{const char*w=nm(a[0]);if(!strcmp(w,"int")||!strcmp(w,"float")||!strcmp(w,"real")||!strcmp(w,"number")||!strcmp(w,"any"))err("derive: :%s has its place already (:int and :float are :real, :real is :number)",w);}if(vm->gen_par==NIL)vm->gen_par=f_hashmap(a,0);V u[3]={vm->gen_par,a[0],a[1]};vm->gen_par=f_assoc(u,3);gen_clear();vm->gen_on=true;return NIL;}
NAT(f_mparent){ND;V k=a[0];V r=getv(vm->gen_par,k,NIL);if(r!=NIL)return r;const char*w=ISKW(k)?nm(k):"";
 return !strcmp(w,"int")||!strcmp(w,"float")?kwc("real"):!strcmp(w,"real")?kwc("number"):NIL;}
NAT(f_mpromote){ND;if(UN(vm->watch!=0))watched(kw("kinds"));if(!ISKW(a[0])||!ISKW(a[1]))err("defpromote: takes two kinds, keywords, and a function: (defpromote :int :ratio f)");Vec*k=mkvec(2);k->d[0]=a[0];k->d[1]=a[1];if(vm->gen_pro==NIL)vm->gen_pro=f_hashmap(a,0);V u[3]={vm->gen_pro,PTR(k),a[2]};vm->gen_pro=f_assoc(u,3);gen_clear();vm->gen_on=true;return NIL;}
NAT(f_mpromotion){ND;Vec*k=mkvec(2);k->d[0]=a[0];k->d[1]=a[1];V kv=PTR(k);V r=getv(vm->gen_pro,kv,NIL);dec(kv);return r;}
NAT(f_mlookup){ND;V op=a[0],xs=a[1];if(!IS(xs,T_VEC))err("%%mlookup: takes a vector");V f=gen_find(op,VEC(xs)->d,(int)OBJ(xs)->n);dec(xs);return f;}
NAT(f_isdefined){ND;int g=ISSYM(a[0])?gfind(a[0]):-1;return BOOL(g>=0&&vm->gl[g].v!=HOLE);}
static const struct{const char*s;Nat f;int lo,hi;}nats[]={{"%seq?",f_isseq,1,1},{"%seq2?",f_isseq2,2,2},{"%mkseq",f_mkseq,1,1},{"%seqp",f_seqp,1,1},{"%count-e",f_counte,1,1},{"%seq-any?",f_seqany,2,2},{"%seq-take",f_seqtake,2,2},{"%chunk",f_chunk,1,1},{"%method-add!",f_madd,3,3},{"%method-decl!",f_mdecl,1,1},{"%methods",f_methods,1,1},{"%generic?",f_isgeneric,1,1},{"%builtin-generic?",f_isbuiltgen,1,1},{"%derive!",f_mderive,2,2},{"%parent",f_mparent,1,1},{"%promote!",f_mpromote,3,3},{"%promotion",f_mpromotion,2,2},{"%mlookup",f_mlookup,2,2},{"%defined?",f_isdefined,1,1},{"%eval-with",f_evalio,2,2},{"%host",f_io,1,-1},{"%host-get",f_hostget,1,1},{"%quiet-begin",f_qbegin,0,0},{"%quiet-end",f_qend,1,1},{"%implicits",f_implicits,1,1},{"%global-raw",f_globalraw,1,1},{"conj",f_conj,1,-1},{"%into",f_intov,2,2},{"assoc",f_assoc,3,-1},{"dissoc",f_dissoc,2,-1},{"hash-map",f_hashmap,0,-1},{"hash-set",f_hashset,0,-1},{"set?",f_isset,1,1},{"get",f_get,2,3},{"nth",f_nth,2,3},{"count",f_count,1,1},{"contains?",f_contains,2,2},{"pop",f_pop,1,1},{"slice",f_slice,2,3},{"concat",f_concat,0,-1},{"%concat-list",f_concatl,0,-1},{"list",f_list,0,-1},{"vector",f_vector,0,-1},{"keys",f_keys,1,1},{"vals",f_vals,1,1},{"entries",f_entries,1,1},{"str",f_str,0,-1},{"pr-str",f_prstr,1,1},{"%line",f_line,1,1},{"+",f_add,0,-1},{"-",f_sub,1,-1},{"*",f_mul,0,-1},{"<",f_lt,1,-1},{"<=",f_le,1,-1},{">",f_gt,1,-1},{">=",f_ge,1,-1},{"=",f_eq,1,-1},{"/",f_div,1,-1},{"quot",f_quot,2,2},{"rem",f_rem,2,2},{"mod",f_mod,2,2},{"mulmod",f_mulmod,3,3},{"powmod",f_powmod,3,3},{"sqrt",f_sqrt,1,1},{"floor",f_floor,1,1},{"ceil",f_ceil,1,1},{"round",f_round,1,1},{"int",f_int,1,1},{"double",f_double,1,1},{"pow",f_pow,2,2},{"exp",f_exp,1,1},{"log",f_log,1,1},{"sin",f_sin,1,1},{"cos",f_cos,1,1},{"tan",f_tan,1,1},{"atan",f_atan,1,2},{"asin",f_asin,1,1},{"acos",f_acos,1,1},{"sinh",f_sinh,1,1},{"cosh",f_cosh,1,1},{"tanh",f_tanh,1,1},{"atan2",f_atan2,2,2},{"not",f_not,1,1},{"compare",f_cmp,2,2},{"hash",f_hash,1,1},{"gensym",f_gensym,0,0},{"symbol",f_symbol,1,1},{"keyword",f_keyword,1,1},{"name",f_name,1,1},{"type",f_type,1,1},{"raise",f_raise,1,1},{"%copies",f_copies,0,0},{"%live",f_live,0,0},{"%refs",f_refs,1,1},{"%clock",f_clock,0,0},{"peek",f_peek,1,1},{"%sort",f_sort,1,1},{"%split",f_split,2,2},{"subs",f_subs,2,3},{"ord",f_ord,1,2},{"apropos",f_apropos,1,1},{"str/sha256",f_ssha,1,1},{"str/md5",f_md5,1,1},{"str/bytes",f_sbytes,1,1},{"bit-set",f_bset,2,2},{"bit-clear",f_bclr,2,2},{"parse-int",f_pint,1,2},{"%sort-keys",f_sortkeys,2,2},{"%runs",f_runs,2,2},{"%plain?",f_plain,1,1},{"%same?",f_same,2,2},{"%range",f_range,3,3},{"vector?",f_isvec,1,1},{"%vis",f_vis,2,2},{"%vat",f_vat,2,2},{"%vtag",f_vtag,3,3},{"%vtag+",f_vtagp,3,3},{"map?",f_ismap,1,1},{"owned",f_owned,1,1},{"%native?",f_isnative,1,1},{"%here",f_here,0,1},{"%set-doc",f_setdoc,2,2},{"str/upper-case",f_upper,1,1},{"str/lower-case",f_lower,1,1},{"str/trim",f_trim,1,1},{"str/triml",f_triml,1,1},{"str/trimr",f_trimr,1,1},{"str/index-of",f_indexof,2,3},{"str/last-index-of",f_lastindexof,2,3},{"str/includes?",f_includes,2,2},{"str/starts-with?",f_startswith,2,2},{"str/ends-with?",f_endswith,2,2},{"%str-replace",f_sreplace,3,3},{"str/join",f_join,1,2},{"char",f_char,1,1},{"byte",f_byte,1,1},{"format",f_format,1,-1},{"%out-begin",f_outbegin,0,0},{"%out-end",f_outend,0,0},{"%watch",f_watch,1,1},{"%undef",f_undef,1,1},{"%kinds",f_kinds,0,1},{"read-forms",f_readforms,1,1},{"read-string",f_readstr,1,1},{"%import",f_import,3,3},{"%judged",f_judged,4,4},{"%doc-of",f_docof,1,1},{"%macro-of",f_macroof,1,1},{"%qq",f_qq,1,1},{"%try-form",f_trym,1,1},{"freeze",f_freeze,1,1},{"thaw",f_thaw,1,1},{"min",f_min,1,-1},{"max",f_max,1,-1},{"bit-and",f_band,2,-1},{"bit-or",f_bor,2,-1},{"bit-xor",f_bxor,2,-1},{"bit-shift-left",f_shl,2,2},{"bit-not",f_bnot,1,1},{"bit-test",f_btest,2,2},{"%nth0",f_nth0,2,2},{"%drop",f_dropv,2,2},{"bit-shift-right",f_shr,2,2},{"%shares",f_shares,0,0},{"%peg",f_peg,2,3},{"%peg-find",f_pegfind,2,3},{"%later?",f_islater,1,1},{"%run-level",f_runlevel,0,0},{"%mark-run",f_markrun,1,1},{"%in-place",f_inplace,3,3},{"%in-place-each",f_inplace_each,2,2},{"%run-state",f_runstate,0,0},{"%done-with",f_ipdone,2,2},{"%done-in-place",f_ipdoneq,1,1},{"tagged",f_tagged,2,2},{"tag",f_tagof,1,1},{"digest",f_digest,1,1},{"native",f_native,1,1},{"%cload",f_cload,2,2},{"untag",f_untag,1,1},{"%later-form",f_exprform,1,1},{"%memo",f_memo,1,1},{"%cfn",f_cfn,1,1},{"%chas",f_chas,2,2},{"%cget",f_cget,2,2},{"%crefs",f_crefs,1,1},{"%cput",f_cput,4,4},{"eval",f_eval,1,1},{"%parse-long",f_plong,1,1},{0,0,0,0}};

// ───── Prelude
#if defined(LN_IMG)&&!defined(LN_AOT)
#include "prelude.h" /* ln_pimg: the image `make` wrote */
#endif
static const char prelude[]=
"(defmacro quasiquote [x] (%qq x)) (defmacro do [& body] (%concat-list (quote (let [])) body)) (defmacro try [& forms] (%try-form forms))\n"
"(defmacro defn [name & more] (let [d (get more 0) b (if (= (type d) :string) (slice more 1) more) f (if (= (type (get b 0)) :list) `(fn ~name ~@b) `(fn ~@b))] (if (= (type d) :string) `(do (def ~name ~f) (%set-doc (quote ~name) ~d)) `(def ~name ~f))))\n"
"(defmacro when [c & body] `(if ~c (do ~@body)))\n"
"(defn %v [c] (if (vector? c) c (vec c))) (defn first [v] (%nth0 v 0)) (defn rest [v] (if (%seq? v) (%snext v) (%drop v 1)))\n"
"(defn last [v] (%nth0 v (- (count v) 1))) (defn empty? [v] (= 0 (%count-e v))) (defn nil? [x] (= x nil))\n"
"(defn identity [x] x) (defn inc [x] (+ x 1)) (defn dec [x] (- x 1))\n"
"(defmacro cond [& cs] (if (empty? cs) nil `(if ~(first cs) ~(nth cs 1) (cond ~@(slice cs 2)))))\n"
"(defmacro and [& xs] (if (empty? xs) true (if (= 1 (count xs)) (first xs) (let [x (first xs)] (if (if (= (type x) :list) (contains? #{(quote <) (quote >) (quote <=) (quote >=) (quote =) (quote not=) (quote not) (quote nil?) (quote some?) (quote empty?) (quote zero?) (quote pos?) (quote neg?) (quote even?) (quote odd?) (quote contains?) (quote %vis) (quote %vat) (quote %vtag) (quote %vtag+)} (first x)) false) `(if ~x (and ~@(rest xs)) false) `(let [x# ~x] (if x# (and ~@(rest xs)) x#)))))))\n"
"(defmacro or [& xs] (if (empty? xs) nil (if (= 1 (count xs)) (first xs) `(let [x# ~(first xs)] (if x# x# (or ~@(rest xs)))))))\n"
"(defn partition [n & more] (if (%seq? (last more)) (%lpart n (if (= 2 (count more)) (first more) n) (last more) false) (do (when (> (count more) 2) (raise {:error :arity :message \"partition takes n, an optional step, and a collection; there is no pad: (partition n step (into xs pad))\"})) (let [step (if (= 2 (count more)) (first more) n) xs (last more) v (if (vector? xs) xs (into [] xs)) m (count v)] (%loop [i 0 o []] (if (> (+ i n) m) o (%recur (+ i step) (conj o (slice v i (+ i n))))))))))\n"
"(defmacro -> [x & fs] (if (empty? fs) x (let [f (first fs)] `(-> ~(if (= :list (type f)) (concat (list (first f) x) (rest f)) (list f x)) ~@(rest fs)))))\n"
"(defmacro ->> [x & fs] (if (empty? fs) x (let [f (first fs)] `(->> ~(if (= :list (type f)) (concat f (list x)) (list f x)) ~@(rest fs)))))\n"
"(defmacro as-> [x name & fs] `(let [~name ~x ~@(into [] (mapcat (fn [f] [name f]) fs))] ~name))\n"
"(defmacro some-> [x & fs] (if (empty? fs) x `(let [g# ~x] (if (nil? g#) nil (some-> (-> g# ~(first fs)) ~@(rest fs))))))\n"
"(defn not= [a b] (not (= a b))) (defn pos? [x] (> x 0)) (defn neg? [x] (< x 0))\n"
"(defn reduce [f init coll] (let [v (entries coll) n (count v)] (%loop [i 0 acc init] (if (< i n) (%recur (+ i 1) (f acc (nth v i))) acc))))\n"
"(defn %map2 [%f %a %b] (let [%v (entries %a) %w (entries %b) %n (min (count %v) (count %w))] (%loop [%i 0 %acc []] (if (< %i %n) (%recur (+ %i 1) (conj %acc (%f (nth %v %i) (nth %w %i)))) %acc))))\n"
"(defn %map-many [%f %cs] (let [%vs (reduce (fn [%a %c] (conj %a (entries %c))) [] %cs) %n (reduce (fn [%a %v] (min %a (count %v))) (count (nth %vs 0)) %vs)] (%loop [%i 0 %acc []] (if (< %i %n) (%recur (+ %i 1) (conj %acc (apply %f (reduce (fn [%a %v] (conj %a (nth %v %i))) [] %vs)))) %acc))))\n"
"(defn map [%f %coll & %more] (let [%coll %coll] (if (%seq-any? %coll %more) (%lmap-any %f %coll %more) (if (empty? %more) (let [%v (entries %coll) %n (count %v)] (%loop [%i 0 %acc []] (if (< %i %n) (let [%x (nth %v %i)] (%recur (+ %i 1) (conj %acc (%f %x)))) %acc))) (if (= 1 (count %more)) (%map2 %f %coll (first %more)) (%map-many %f (into [%coll] %more)))))))\n"
"(defn filter [%p %coll] (let [%coll %coll] (if (%seq? %coll) (%lfilter %p %coll) (let [%v (entries %coll) %n (count %v)] (%loop [%i 0 %acc []] (if (< %i %n) (let [%x (nth %v %i)] (%recur (+ %i 1) (if (%p %x) (conj %acc %x) %acc))) %acc))))))\n"
"(defn into [%to %coll] (let [%v (entries %coll)] (if (vector? %to) (%into %to %v) (let [%n (count %v)] (%loop [%i 0 %acc %to] (if (< %i %n) (let [%x (nth %v %i)] (%recur (+ %i 1) (conj %acc %x))) %acc))))))\n"
"(defn %range-end [x] (if (< (- x x) 1) x (raise {:error :invalid :message \"range: an end of ##Inf or ##NaN would never be reached: (range) and iterate make a sequence that never ends\"})))\n"
"(defn range [n & more] (let [m (count more) r (if (= m 0) (%range 0 n 1) (if (= m 1) (%range n (%nth0 more 0) 1) (%range n (%nth0 more 0) (%nth0 more 1))))] (if r r\n"
" (if (= m 0) (%loop [i 0 v [] n (%range-end n)] (if (< i n) (%recur (+ i 1) (conj v i) n) v)) (let [a n b (%range-end (first more)) st (if (> m 1) (nth more 1) 1)] (if (= st 0) (raise {:error :value :message \"range: a step of 0 never ends\"}) (%loop [i a v []] (if (if (> st 0) (< i b) (> i b)) (%recur (+ i st) (conj v i)) v))))))))\n"
"(defn update-in [m ks f & args] (let [g (if (empty? args) f (fn [x] (apply f x args)))] (if (= 1 (count ks)) (update m (first ks) g) (update m (first ks) (fn [c] (update-in c (rest ks) g))))))\n"
"(defn update [m k f & args] (if (empty? args) (update m k f) (update m k (fn [c] (apply f c args)))))\n"
"(defn %from [v i] (if (< i (count v)) (slice v i) [])) (defn second [v] (%nth0 v 1))\n"
"(defn get-in [m ks & d] (let [v (reduce (fn [a k] (if (= a :%none) a (get a k :%none))) m ks)] (if (= v :%none) (first d) v))) (defn assoc-in [m ks v] (if (= 1 (count ks)) (assoc m (nth ks 0) v) (update m (nth ks 0) (fn [c] (assoc-in c (rest ks) v)))))\n"
"(defn set [coll] (into (hash-set) coll)) (defn remove [%p %coll] (let [%coll %coll] (if (%seq? %coll) (%lfilter (complement %p) %coll) (let [%v (entries %coll) %n (count %v)] (%loop [%i 0 %acc []] (if (< %i %n) (let [%x (nth %v %i)] (%recur (+ %i 1) (if (%p %x) %acc (conj %acc %x)))) %acc))))))\n"
"(defn some [%p %coll] (let [%coll %coll] (if (%seq? %coll) (%lsome %p %coll) (let [%v (entries %coll) %n (count %v)] (%loop [%i 0] (if (< %i %n) (let [%r (%p (nth %v %i))] (if %r %r (%recur (+ %i 1)))) nil))))))\n"
"(defn every? [%p %coll] (let [%coll %coll] (if (%seq? %coll) (%levery %p %coll) (let [%v (entries %coll) %n (count %v)] (%loop [%i 0] (if (< %i %n) (if (%p (nth %v %i)) (%recur (+ %i 1)) false) true))))))\n"
"(defn mapcat [%f %coll & %more] (let [%coll %coll] (if (%seq-any? %coll %more) (%lcat (apply map %f %coll %more)) (if (empty? %more) (%mapcat1 %f %coll) (reduce into [] (%map-many %f (into [%coll] %more)))))))\n"
"(defn %mapcat1 [%f %coll] (let [%v (entries %coll) %n (count %v)] (%loop [%i 0 %acc []] (if (< %i %n) (let [%x (nth %v %i)] (%recur (+ %i 1) (let [%y (%f %x)] (if (vector? %y) (%into %acc %y) (into %acc %y))))) %acc)))) (defn keep [%f %coll] (let [%coll %coll] (if (%seq? %coll) (%lfilter some? (%lmap %f %coll)) (let [%v (entries %coll) %n (count %v)] (%loop [%i 0 %acc []] (if (< %i %n) (let [%x (nth %v %i)] (%recur (+ %i 1) (let [%y (%f %x)] (if (nil? %y) %acc (conj %acc %y))))) %acc))))))\n"
"(defn take [n v] (if (%seq? v) (%ltake n v) (let [v (%v v)] (slice v 0 (min n (count v)))))) (defn drop [n v] (if (%seq? v) (%ldrop n v) (%drop v n))) (defn index-of [v x] (if (string? v) (str/index-of v x) (let [c (count v)] (%loop [i 0] (if (< i c) (if (= (nth v i) x) i (%recur (+ i 1))) nil))))) (defn partition-all [n & more] (if (%seq? (last more)) (%lpart n (if (= 2 (count more)) (first more) n) (last more) true) (let [step (if (= 2 (count more)) (first more) n) v (%v (last more)) m (count v)] (%loop [i 0 o []] (if (< i m) (%recur (+ i step) (conj o (slice v i (min m (+ i n))))) o))))) (defn take-nth [n v] (if (%seq? v) (%ltakenth n v) (do (when (< n 1) (raise {:error :type :message \"take-nth: n must be at least 1\"})) (let [v (%v v) c (count v)] (%loop [i 0 o []] (if (< i c) (%recur (+ i n) (conj o (nth v i))) o)))))) (defn repeat [n x] (%loop [i 0 v []] (if (< i n) (%recur (+ i 1) (conj v x)) v)))\n"
"(defn reverse [v] (let [v (%v v)] (%loop [i (- (count v) 1) o []] (if (< i 0) o (%recur (- i 1) (conj o (nth v i)))))))\n"
"; sort and sort-by take an optional comparator, as in Clojure: it answers a number (negative: a goes first, like compare) or a\n"
"; boolean (true: a goes first, like <). Both sorts are stable. A map sorts as its [key value] entries.\n"
"(defn %before? [c a b] (let [r (c a b)] (if (= r true) true (if (= r false) false (if (nil? r) false (< r 0))))))\n"
"(defn %merge [c xs ys] (let [nx (count xs) ny (count ys)] (%loop [i 0 j 0 o []] (cond (= i nx) (into o (slice ys j)) (= j ny) (into o (slice xs i)) (%before? c (nth ys j) (nth xs i)) (%recur i (+ j 1) (conj o (nth ys j))) :else (%recur (+ i 1) j (conj o (nth xs i)))))))\n"
"(defn %msort [c v] (let [n (count v)] (if (< n 2) v (let [h (quot n 2)] (%merge c (%msort c (slice v 0 h)) (%msort c (slice v h)))))))\n"
"(defn %sortable [v] (if (map? v) (entries v) (if (vector? v) v (into [] v))))\n"
"(defn sort [a & more] (if (empty? more) (%sort a) (%msort a (%sortable (first more)))))\n"
"(defn sort-by [f a & more] (let [c (if (empty? more) nil a) v (%sortable (if (empty? more) a (first more)))]\n"
"  (if c (map peek (%msort (fn [x y] (c (x 0) (y 0))) (map (fn [x] [(f x) x]) v)))\n"
"    (%sort-keys (%loop [i 0 o [] n (count v)] (if (< i n) (%recur (+ i 1) (conj o (f (nth v i))) n) o)) v))))\n"
"(defn group-by [f coll] (reduce (fn [m x] (update m (f x) (fn [g] (conj g x)))) {} coll)) (defn sum [%coll] (let [%v (entries %coll) %n (count %v)] (%loop [%i 0 %acc 0] (if (< %i %n) (let [%x (nth %v %i)] (%recur (+ %i 1) (+ %acc %x))) %acc))))\n"
"(defn abs [x] (if (< x 0) (- x) x)) (defn even? [x] (= 0 (mod x 2))) (defn odd? [x] (= 1 (mod x 2))) (defn true? [x] (= x true)) (defn false? [x] (= x false)) (defn zero? [x] (if (= x 0) true (= x 0.0))) (defn == [a & more] (%loop [a a m more] (if (empty? m) true (if (and (<= a (first m)) (>= a (first m))) (%recur (first m) (rest m)) false)))) \n"
"(defn %for-eager? [e] (if (contains? #{:vector :map :set :string} (type e)) true (if (= :list (type e)) (if (> (count e) 1) (= (first e) 'range) false) false)))\n"
"(defn %for-lit? [bs] (%loop [i 0] (if (< i (count bs)) (if (if (= (get bs i) :when) true (if (= (get bs i) :let) true (%for-eager? (get bs (+ i 1))))) (%recur (+ i 2)) false) true)))\n"
"(defmacro %for [acc bs body] (if (empty? bs) `(conj ~acc ~body) (let [b (first bs) e (nth bs 1) more (slice bs 2)] (cond (= b :when) `(if ~e (%for ~acc ~more ~body) ~acc) (= b :let) `(let ~e (%for ~acc ~more ~body)) (%for-lit? bs) `(reduce (fn [a2# ~b] (%for a2# ~more ~body)) ~acc ~e) true `(let [c# ~e a# ~acc] (if (%seq2? c# a#) (%for-lazy a# (map (fn [~b] (%for [] ~more ~body)) c#)) (reduce (fn [a2# ~b] (%for a2# ~more ~body)) a# c#)))))))\n"
"(defn apply [f & xs] (apply f (into (pop xs) (peek xs))))\n"
"(defmacro for [bs body] `(%for [] ~bs ~body))\n"
"(defn apply-map [f m] (reduce (fn [acc e] (assoc acc (nth e 0) (f (nth e 1)))) {} m))\n"
"(defn %amp [p] (and (> (count p) 1) (= '& (get p (- (count p) 2))))) (defn %ismap [p] (and (= :list (type p)) (> (count p) 0) (= 'hash-map (get p 0))))\n"
"(defn %subs [p s f] (let [n (if (%amp p) (- (count p) 2) (count p))] (%loop [i 0 o []] (if (< i n) (%recur (+ i 1) (into o (f (get p i) (list 'get s i)))) o))))\n"
"(defn %pairs [p s f] (%loop [i 1 o []] (if (< i (count p)) (%recur (+ i 2) (into o (f (get p (+ i 1)) (list 'get s (get p i))))) o)))\n"
"(defn %istag [p] (and (= :list (type p)) (= 'tagged (first p))))\n"
"(defn %plist [p] (if (= :list (type p)) (if (contains? #{'quote 'hash-map 'hash-set 'tagged} (nth p 0)) nil (if (if (= 3 (count p)) (= :when (nth p 1)) false) :when (raise {:error :syntax :message (str \"match: \" (pr-str p) \" is not a pattern: a list is matched by a vector pattern, [a b], and a guard is (pattern :when test)\")}))) nil))\n"
"(defn %binds [p s] (cond (= '_ p) [] (= :symbol (type p)) [p s] (%plist p) (%binds (nth p 0) s) (= :vector (type p)) (let [b (%subs p s %binds)] (if (%amp p) (into b [(last p) (list '%from s (- (count p) 2))]) b)) (%ismap p) (%pairs p s %binds) (%istag p) (%binds (nth p 2) (list 'untag s)) true []))\n"
"(defn %test [p s] (cond (= :symbol (type p)) [] (%plist p) (conj (%test (nth p 0) s) (list 'let (%binds (nth p 0) s) (nth p 2))) (%istag p) (into [(list '= (nth p 1) (list 'tag s))] (%test (nth p 2) (list 'untag s))) (= :vector (type p)) (let [a (%amp p) n (if a (- (count p) 2) (count p)) t (%subs p s %test)] (if (if (> n 0) (= :keyword (type (nth p 0))) false) (into [(list (if a '%vtag+ '%vtag) s n (nth p 0))] (slice t 1)) (into [(list (if a '%vat '%vis) s n)] t)))\n"
" (%ismap p) (into (into [(list 'map? s)] (%loop [i 1 o []] (if (< i (count p)) (%recur (+ i 2) (conj o (list 'contains? s (get p i)))) o))) (%pairs p s %test)) true [(list '= s p)]))\n"
"(defn %once [b p] (let [ns (%loop [i 0 o []] (if (< i (count b)) (%recur (+ i 2) (conj o (nth b i))) o))] (if (= (count ns) (count (set ns))) b (raise {:error :syntax :message (str \"match: a name appears twice in the pattern \" (pr-str p) \": each name binds once; to require equal parts, bind two names and add :when (= a b)\")}))))\n"
"(defn %hoist [p s] (if (and (= :vector (type p)) (not (%amp p))) (reduce (fn [acc i] (let [sp (nth p i)] (if (and (= :vector (type sp)) (not (%amp sp))) (let [g (gensym)] (into (conj acc [(list 'get s i) g]) (%hoist sp g))) acc))) [] (range (count p))) []))\n"
"(defn %repl [x m] (let [t (type x) y (cond (= t :list) (apply list (map (fn [e] (%repl e m)) x)) (= t :vector) (into [] (map (fn [e] (%repl e m)) x)) true x)] (if (contains? m y) (get m y) y)))\n"
"(defn %clause [v p body next kn] (let [hs (%hoist p v) m (into {} hs) es (into {} (map (fn [[e g]] [g e]) hs)) t0 (%test p v)\n"
"   t0 (if (and (not= kn nil) (= kn (%head p))) (if (= :keyword (type kn)) (into [(list (if (%amp p) '%vat '%vis) v (nth (first t0) 2))] (slice t0 1)) (into [(first t0)] (slice t0 2))) t0)\n" /* under the case on the head: only the length is left to test */
"   ts (map (fn [t] (%repl t m)) t0) bs (%repl (%once (%binds p v) p) m)\n"
"   gs (reduce (fn [acc t] (if (and (= :list (type t)) (< 2 (count t)) (contains? #{'%vis '%vat '%vtag '%vtag+} (nth t 0)) (contains? es (nth t 1))) (conj acc [(nth t 1) [t]]) (conj (pop acc) [(nth (peek acc) 0) (conj (nth (peek acc) 1) t)]))) [[nil []]] ts)\n"
"   inner `(if (and ~@(nth (peek gs) 1)) (let ~bs ~body) ~next)]\n"
"  (reduce (fn [acc k] (let [g (nth (nth gs k) 0)] `(let [~g (if (and ~@(nth (nth gs (- k 1)) 1)) ~(%repl (get es g) {}))] ~acc))) inner (reverse (range 1 (count gs))))))\n"
"(defn %head [p] (if (and (= :vector (type p)) (> (count p) 0) (not (= '& (nth p 0)))) (let [h (nth p 0)] (if (contains? #{:keyword :int :string} (type h)) h :%any)) :%any))\n"
"(defmacro %match [v cs else & kn] (if (empty? cs) else\n"
"  (let [ps (take-nth 2 cs) hs (map %head ps) lits (reduce (fn [a h] (if (or (= h :%any) (contains? (set a) h)) a (conj a h))) [] hs)]\n"
"    (if (>= (count lits) 3)\n"
"      (let [h (gensym) pick (fn [l] (into [] (mapcat (fn [i] (if (contains? #{l :%any} (nth hs i)) [(nth cs (* 2 i)) (nth cs (+ 1 (* 2 i)))] [])) (range (count hs)))))]\n"
"        `(let [~h (if (vector? ~v) (get ~v 0))] (case ~h ~@(mapcat (fn [l] [l `(%match ~v ~(pick l) ~else ~l)]) lits) (%match ~v ~(pick :%none) ~else))))\n"
"      (%clause v (first cs) (nth cs 1) `(%match ~v ~(slice cs 2) ~else ~@kn) (first kn))))))\n"
"(defmacro match [x & cs] `(let [v# ~x] (%match v# ~cs (raise {:error :no-match :message (str \"no match for \" (pr-str v#)) :value v#}))))\n"
"(defmacro %catch [e & cs] `(%match ~e ~(%loop [i 0 o []] (if (< i (count cs)) (let [c (nth cs i)] (%recur (+ i 1) (conj (conj o (nth c 1)) (concat (list 'do) (slice c 2))))) o)) (raise ~e)))\n"
"(defn %peg-do [x] (cond (%later? x) (let [p (%later-form x) f (nth p 0) a (map %peg-do (nth p 1))] (if (map? f) (get f (last a)) (apply f a))) (and (vector? x) (not= :list (type x))) (map %peg-do x) true x))\n"
"(defn peg-match [p s & st] (let [r (apply %peg p s st)] (if r (if (nth r 2) (%peg-do (nth r 1)) (nth r 1)) nil)))\n"
"(defn peg-find [p s & st] (let [r (apply %peg-find p s st)] (if r (nth r 0) nil)))\n"
"(defn peg-find-all [p s] (%loop [i 0 o []] (let [r (if (> i (count s)) nil (%peg-find p s i))] (if r (%recur (max (+ 1 (nth r 0)) (nth r 1)) (conj o (nth r 0))) o))))\n"
"(defn %peg-rep [p f s all] (%loop [i 0 o \"\"] (let [r (if (> i (count s)) nil (%peg-find p s i))] (if r (let [b (nth r 0) e (nth r 1) o (str o (subs s i b) (if (= :string (type f)) f (apply f (subs s b e) (if (nth r 3) (%peg-do (nth r 2)) (nth r 2)))))] (if all (if (> e b) (%recur e o) (if (< b (count s)) (%recur (+ b 1) (str o (subs s b (+ b 1)))) o)) (str o (subs s e)))) (str o (subs s i))))))\n"
"(defn peg-replace [p f s] (%peg-rep p f s false)) (defn peg-replace-all [p f s] (%peg-rep p f s true))\n"
";; state is the function hold gives f: (st) reads it, (st v) replaces what it holds\n"
"(defn %not-state [who r] (raise {:error :type :message (str who \": \" (pr-str r) \" is not state; there are no atoms or refs: (hold init (fn [*st*] body)) keeps state for body\")}))\n"
"(defn deref [r] (if (fn? r) (r) (%not-state \"deref\" r)))\n"
"(defn reset! [r v] (if (fn? r) (do (r v) v) (%not-state \"reset!\" r)))\n"
"(defn swap! [r f & xs] (if (fn? r) (let [v (apply f (r) xs)] (r v) v) (%not-state \"swap!\" r)))\n"
"(defn macroexpand-1 [form] (let [m (%macro-of form)] (if m (apply m (rest form)) form)))\n"
"(defn macroexpand [form] (let [y (macroexpand-1 form)] (if (= y form) form (macroexpand y))))\n"
"(defmacro doc [name] (list (quote *println*) (list (quote %doc-of) (list (quote quote) name))))\n"
";; test: (test expr expected) checks, and raises when they differ; (test expr) gives the value as printed, for lunula test --accept to write in.\n"
";; It passes when expr's value prints as expected is written (a snapshot: (raises :kind), a list, a symbol), or is = to expected's value\n"
"(defn %test-try [thunk] (try [true (thunk)] (catch {:error k} [false (list (quote raises) k)]) (catch e [false (list (quote raises) e)])))\n"
";; [got ok value]: what expr gave and what expected evaluated to, as printed (value: nil when it was not evaluated, or is as written)\n"
"(defn %test-check [thunk has want wthunk] (let [r (%test-try thunk) g (pr-str (r 1)) w (pr-str want)]\n"
"  (if (or (not has) (= g w) (not wthunk)) [g (and has (= g w)) nil]\n"
"    (let [e (%test-try wthunk) v (pr-str (e 1))] [g (and (r 0) (e 0) (or (= (r 1) (e 1)) (= g v))) (if (= v w) nil v)]))))\n"
"(defn %test-run [form thunk has want wthunk id] (let [[g ok v] (%test-check thunk has want wthunk) w (pr-str want)]\n"
"  (if id (%judged id g ok v) nil)\n"
"  (cond ok nil (not has) g id nil :else (raise {:error :test :message (str \"test failed: \" (pr-str form) \"\\n  got  \" g \"\\n  want \" w (if v (str \"\\n  which is \" v) \"\")) :form form :got g :want w}))))\n"
";; can it be compiled? A snapshot of code may not be: (defn f ...) is for top level. Locals are not seen here, and %lax lets them by; nor is what is passed for you\n"
"(defn %test-code? [w] (try (do (eval (list (quote fn) [] (list (quote %lax) w))) true) (catch e (if (and (map? e) (string? (e :message)) (str/index-of (e :message) \"is not given here\")) true false))))\n"
"(defn %test-form [expr want id] (let [w (first want)] (list (quote %test-run) (list (quote quote) expr) (list (quote fn) [] expr) (if (empty? want) false true) (list (quote quote) w)\n"
"  (if (or (empty? want) (and (= (type w) :list) (= (first w) (quote raises))) (not (%test-code? w))) nil (list (quote fn) [] (list (quote %lax) w))) id)))\n"
"(defmacro test [expr & want] (%test-form expr want nil))\n"
"(defmacro %test-at [id expr & want] (%test-form expr want id))\n"
"(defn %import-opts [path opts] (let [bad (fn [m] (raise {:error :syntax :message (str \"import: \" m \"; write (import \" (pr-str path) \" :as name)\")}))]\n"
"  (if (odd? (count opts)) (bad (str \"the options come in pairs, got \" (pr-str opts))) nil)\n"
"  (reduce (fn [o [k v]] (cond (= k (quote as)) (bad \"the option is :as, a keyword\") (= k (quote sha256)) (bad \"the option is :sha256, a keyword\")\n"
"    (contains? o k) (bad (str (pr-str k) \" is given twice\")) (= k :as) (if (symbol? v) (assoc o k v) (bad (str \"the name after :as is a symbol, not \" (pr-str v))))\n"
"    (= k :sha256) (if (string? v) (assoc o k v) (bad (str \"the hash after :sha256 is a string, not \" (pr-str v)))) :else (bad (str \"unknown option \" (pr-str k) \": there are :as and :sha256\")))) {} (partition 2 opts))))\n"
"(defmacro import [path & opts] (let [o (%import-opts path opts)] (list (quote %import) path (list (quote quote) (o :as)) (o :sha256))))\n"
"(defn string? [x] (= (type x) :string))\n"
";; sets: #{...}, (set coll), (hash-set x ...); conj adds, disj removes, contains? and (s x) look up\n"
"(defn disj [s & xs] (if (empty? xs) s (apply dissoc s xs)))\n"
"(defn union [& ss] (if (empty? ss) #{} (reduce into (first ss) (rest ss))))\n"
"(defn intersection [s & ss] (reduce (fn [a b] (reduce (fn [o x] (if (contains? b x) o (disj o x))) a a)) s ss))\n"
"(defn difference [s & ss] (reduce (fn [a b] (reduce (fn [o x] (disj o x)) a b)) s ss))\n"
"(defn subset? [a b] (every? (fn [x] (contains? b x)) a))\n"
"(defn superset? [a b] (subset? b a))\n"
";; building functions from functions\n"
"(defn comp [& fs] (if (empty? fs) identity (let [fs (into [] fs) n (count fs)] (fn [& args] (%loop [i (- n 2) x (if (= (count args) 1) ((nth fs (- n 1)) (nth args 0)) (apply (nth fs (- n 1)) args))] (if (< i 0) x (%recur (- i 1) ((nth fs i) x))))))))\n"
"(defn partial [f & pre] (if (= (count pre) 1) (let [a (nth pre 0)] (fn [& args] (if (empty? args) (f a) (if (= (count args) 1) (f a (nth args 0)) (apply f (concat pre args)))))) (fn [& args] (apply f (concat pre args)))))\n"
"(defn juxt [& fs] (fn [& args] (into [] (map (fn [f] (apply f args)) fs))))\n"
"(defn complement [f] (fn [& args] (if (= (count args) 1) (not (f (nth args 0))) (not (apply f args)))))\n"
"(defn constantly [x] (fn [& _] x))\n"
"(defn every-pred [& ps] (fn [& xs] (every? (fn [p] (every? p xs)) ps)))\n"
"(defn some-fn [& ps] (fn [& xs] (some (fn [p] (some p xs)) ps)))\n"
"(defn fnil [f d] (fn [x & args] (if (empty? args) (f (if (nil? x) d x)) (apply f (if (nil? x) d x) args))))\n"
";; strings: str/... as Clojure code writes them (clojure.string as str)\n"
"(defn str/replace [s m r] (if (and (string? m) (string? r)) (%str-replace s m r) (peg-replace-all m (if (string? r) (fn [& _] r) r) s)))\n"
"(defn str/split [s sep] (if (string? sep) (%split s sep) (peg-match ['split sep '(<- (any 1))] s)))\n"
"(defn str/split-lines [s] (let [v (%split s \"\\n\")] (if (and (> (count v) 0) (= (last v) \"\")) (pop v) v)))\n"
"(defn str/blank? [s] (or (nil? s) (= (str/trim s) \"\")))\n"
"(defn str/capitalize [s] (if (= s \"\") s (str (str/upper-case (subs s 0 1)) (str/lower-case (subs s 1)))))\n"
";; predicates\n"
"(defn number? [x] (let [t (type x)] (or (= t :int) (= t :float))))\n"
"(defn int? [x] (= (type x) :int)) (defn float? [x] (= (type x) :float)) (defn boolean? [x] (= (type x) :bool))\n"
"(defn keyword? [x] (= (type x) :keyword)) (defn symbol? [x] (= (type x) :symbol)) (defn fn? [x] (= (type x) :fn))\n"
"(defn some? [x] (not (nil? x))) (defn not-empty [c] (if (empty? c) nil c))\n"
"(defn empty [c] (cond (set? c) #{} (map? c) {} (string? c) \"\" :else []))\n"
";; sequences (eager: every result is a vector)\n"
"(defn vec [c] (if (= (type c) :vector) c (into [] c))) (defn mapv [f c & more] (apply map f c more)) (defn filterv [p c] (filter p c))\n"
"(defn butlast [c] (let [v (vec c)] (if (empty? v) v (pop v)))) (defn ffirst [c] (first (first c)))\n"
"(defn nthrest [c n] (drop n c))\n"
"(defn take-while [p c] (if (%seq? c) (%ltakewhile p c) (let [v (entries c) n (count v)] (%loop [i 0] (if (and (< i n) (p (nth v i))) (%recur (+ i 1)) (slice v 0 i))))))\n"
"(defn drop-while [p c] (if (%seq? c) (%ldropwhile p c) (let [v (entries c) n (count v)] (%loop [i 0] (if (and (< i n) (p (nth v i))) (%recur (+ i 1)) (slice v i))))))\n"
"(defn distinct [c] (if (%seq? c) (%ldistinct c #{}) (nth (reduce (fn [[o seen] x] (if (contains? seen x) [o seen] [(conj o x) (conj seen x)])) [[] #{}] c) 0)))\n"
"(defn dedupe [c] (reduce (fn [o x] (if (and (> (count o) 0) (= (peek o) x)) o (conj o x))) [] c))\n"
"(defn interleave [a b] (if (or (%seq? a) (%seq? b)) (%linterleave a b) (let [a (entries a) b (entries b) n (min (count a) (count b))] (%loop [i 0 o []] (if (< i n) (%recur (+ i 1) (conj o (nth a i) (nth b i))) o)))))\n"
"(defn interpose [sep c] (reduce (fn [o x] (if (empty? o) [x] (conj o sep x))) [] c))\n"
"(defn zipmap [ks vs] (if (or (%seq? ks) (%seq? vs)) (apply zipmap (%fin [ks vs])) (let [ks (entries ks) vs (entries vs) n (min (count ks) (count vs))] (%loop [i 0 m {}] (if (< i n) (%recur (+ i 1) (assoc m (nth ks i) (nth vs i))) m)))))\n"
"(defn merge [& ms] (reduce (fn [a m] (if (nil? m) a (reduce (fn [a [k v]] (assoc a k v)) (if (nil? a) {} a) m))) nil ms))\n"
"(defn merge-with [f & ms] (reduce (fn [a m] (if (nil? m) a (reduce (fn [a [k v]] (if (contains? a k) (assoc a k (f (get a k) v)) (assoc a k v))) (if (nil? a) {} a) m))) nil ms))\n"
"(defn select-keys [m ks] (reduce (fn [o k] (if (contains? m k) (assoc o k (get m k)) o)) {} ks))\n"
"(defn map-indexed [f c] (if (%seq? c) (map f (range) c) (let [v (entries c) n (count v)] (%loop [i 0 o []] (if (< i n) (%recur (+ i 1) (conj o (f i (nth v i)))) o)))))\n"
"(defn keep-indexed [f c] (filter some? (map-indexed f c))) (defn %gcd [a b] (if (= b 0) (abs a) (%gcd b (rem a b)))) (defn gcd [a b] (%gcd a b)) (defn lcm [a b] (if (= 0 (* a b)) 0 (abs (* (quot a (%gcd a b)) b))))\n"
"(defn %pby [f v n ks] (let [m (count ks)] (%loop [i 0 o [] cur [] k nil] (if (< i n) (let [x (nth v i) fx (if (< i m) (nth ks i) (f x))] (if (or (empty? cur) (= fx k)) (%recur (+ i 1) o (conj cur x) fx) (%recur (+ i 1) (conj o cur) [x] fx))) (if (empty? cur) o (conj o cur))))))\n"
"(defn partition-by [f c] (let [v (entries c) n (count v)] (if (%same? f identity) (let [r (%runs v v)] (if r r (%pby f v n [])))\n"
" (%loop [i 0 ks []] (if (< i n) (let [fx (f (nth v i))] (if (%plain? fx) (%recur (+ i 1) (conj ks fx)) (%pby f v n (conj ks fx)))) (let [r (%runs v ks)] (if r r (%pby f v n ks))))))))\n"
"(defn flatten [c] (reduce (fn [o x] (if (or (vector? x) (= (type x) :list)) (into o (flatten x)) (conj o x))) [] c))\n"
"(defn max-key [f & xs] (first (reduce (fn [p b] (let [k (f b)] (if (>= k (p 1)) [b k] p))) [(first xs) (f (first xs))] (rest xs))))\n"
"(defn min-key [f & xs] (first (reduce (fn [p b] (let [k (f b)] (if (<= k (p 1)) [b k] p))) [(first xs) (f (first xs))] (rest xs))))\n"
"(defn reduce-kv [f init m] (if (vector? m) (%loop [i 0 a init] (if (< i (count m)) (%recur (+ i 1) (f a i (nth m i))) a)) (reduce (fn [a [k v]] (f a k v)) init m)))\n"
"(defn rand-int [n] (int (* (*rand*) n)))\n"
"(defn rand-nth [c] (nth (entries c) (rand-int (count c))))\n"
"(defn shuffle [c] (let [v (vec c)] (%loop [i (- (count v) 1) v v] (if (< i 1) v (let [j (rand-int (+ i 1)) x (nth v i)] (%recur (- i 1) (assoc (assoc v i (nth v j)) j x)))))))\n"
"(defn parse-long [s] (%parse-long s))\n"
"(defn parse-double [s] (let [x (try (read-string s) (catch e nil))] (if (number? x) (+ x 0.0) nil)))\n"
";; generic functions: (defmethod op [kinds and params] body) adds a method; the call goes to the most specific method that fits\n"
"(defn %kw [k] (if (symbol? k) (keyword (str k)) k))\n"
"(defn isa? [k t] (cond (= t :any) true (= k t) true :else (let [p (%parent k)] (if p (isa? p t) false))))\n"
"(defn %kind [x] (if (= (type x) :tagged) (keyword (str (tag x))) (type x)))\n"
"(defn %fits? [ts ks] (and (= (count ts) (count ks)) (every? (fn [i] (isa? (nth ks i) (nth ts i))) (range (count ks)))))\n"
"(defn %below? [a b] (every? (fn [i] (isa? (nth (first a) i) (nth (first b) i))) (range (count (first a)))))\n"
"; a promotion: for a built-in, a function of the arguments that converts one and calls op again; for a generic of the\n"
"; program's own, a function giving the converted arguments (the generic calls itself with them, passing its *names*)\n"
"(defn %promoted [op ks] (let [b (%builtin-generic? op) f (if b (%global-raw op) nil) n (count ks)]\n"
"  (cond (= n 2) (let [a (nth ks 0) c (nth ks 1) p (%promotion a c) q (%promotion c a)]\n"
"                  (cond (= a c) nil p (if b (fn [x y] (f (p x) y)) (fn [x y] [(p x) y])) q (if b (fn [x y] (f x (q y))) (fn [x y] [x (q y)])) :else nil))\n"
"        (= n 1) (let [p (%promotion (nth ks 0) :float)] (if p (if b (fn [x] (f (p x))) (fn [x] [(p x)])) nil))\n"
"        :else nil)))\n"
"(defn %resolve [op ks0] (let [ks (into [] (map %kw ks0)) ms (filter (fn [m] (%fits? (first m) ks)) (%methods op))]\n"
"  (if (empty? ms) (%promoted op ks)\n"
"    (let [best (filter (fn [m] (every? (fn [o] (%below? m o)) ms)) ms)]\n"
"      (if (= 1 (count best)) (nth (first best) 1)\n"
"        (raise {:error :type :message (str op \": more than one method fits \" (pr-str ks) \" and none is more specific: \" (pr-str (into [] (map first ms))))}))))))\n"
"; the generic function op over its methods, each a global [name arity]: a defn that calls each by name, so it needs the\n"
"; *names* its methods need and its callers pass them (each method is a defn of its own, and takes them as any defn does)\n"
"(defn %generic-form [op ms] (let [args (gensym) m (gensym)\n"
"      cl (reduce (fn [o e] (conj (conj o (list '= m (list 'quote (nth e 0)))) (apply list (into [(nth e 0)] (map (fn [i] (list 'nth args i)) (range (nth e 1))))))) [] ms)]\n"
"  (list 'defn op ['& args] (list 'let [m (list '%mlookup (list 'quote op) args)]\n"
"    (apply list (into (into ['cond] cl) [(list 'nil? m) (list 'raise (list 'hash-map :error :type :message (list 'str (str op \": no method for \") (list 'pr-str (list 'into [] (list 'map '%kind args))))))\n"
"                                         :else (list 'apply op (list 'apply m args))]))))))\n"
"(defn %mparams [ps] (%loop [i 0 ts [] xs [] bs []]\n"
"  (if (>= i (count ps)) [ts xs bs]\n"
"    (let [p (nth ps i)]\n"
"      (cond (keyword? p) (if (< (+ i 1) (count ps)) (%recur (+ i 2) (conj ts p) (conj xs (nth ps (+ i 1))) bs) (raise {:error :syntax :message (str \"defmethod: the kind \" p \" names no parameter after it\")}))\n"
"            (%istag p) (let [g (gensym) t (nth p 1)] (%recur (+ i 1) (conj ts (keyword (str (if (= :list (type t)) (nth t 1) t)))) (conj xs g) (conj (conj bs (nth p 2)) (list 'untag g))))\n"
"            :else (%recur (+ i 1) (conj ts :any) (conj xs p) bs))))))\n"
"(defmacro defmethod [op ps & body] (let [r (%mparams ps)]\n"
"  (if (if (%builtin-generic? op) true (if (%defined? op) (not (%generic? op)) false))\n"
"    ; a built-in's method is called from the runtime, with the *names* where it is defined; on an ordinary function, %method-add! says why not\n"
"    `(%method-add! (quote ~op) ~(nth r 0) (fn ~(symbol (str (name op) \"-method\")) ~(nth r 1) (let ~(nth r 2) ~@body)))\n"
"    (let [ks (nth r 0) me (symbol (str op \"-method\" (apply str ks)))\n"
"          old (into [] (map (fn [e] [(nth e 1) (count (nth e 0))]) (filter (fn [e] (if (symbol? (nth e 1)) (not= (nth e 1) me) false)) (%methods op))))]\n"
"      ; the generic over the methods it had, so the new one can call it; the new one; the generic over all of them\n"
"      (list 'do (list '%method-decl! (list 'quote op)) (%generic-form op old) `(defn ~me ~(nth r 1) (let ~(nth r 2) ~@body))\n"
"            (list '%method-add! (list 'quote op) ks (list 'quote me)) (%generic-form op (conj old [me (count ks)])))))))\n"
"(defmacro defpromote [from to f] (list '%promote! from to f))\n"
"(defn derive [k parent] (if (isa? parent k) (raise {:error :invalid :message (str \"derive: \" parent \" is already below \" k)}) (%derive! k parent)))\n"
"(%defop %question [id args])\n"
";; the host: the outermost answer to the names in earmuffs a program uses. (%host :op args...) is its raw question;\n"
";; these are the names it gives, built over it. A question the host answers that is not here is given as *op*.\n"

"(defn %h-print [& xs] (%host :write (str/join \" \" xs))) (defn %h-println [& xs] (%host :write (%line xs)))\n"
"(defn %h-eprintln [& xs] (%host :write-err (%line xs)))\n"
"(defn %h-slurp [path] (%host :read-file path)) (defn %h-rand [] (%host :random))\n"
"(defn %h-spit [path x & opts] (let [s (if (string? x) x (str x)) o (apply hash-map opts)] (if (o :append) (%host :append-file path s) (%host :write-file path s))))\n"
"(defn %host-names [] {'*print* %h-print '*println* %h-println '*eprintln* %h-eprintln '*slurp* %h-slurp '*spit* %h-spit '*rand* %h-rand '*args* (%host :args)})\n""(defn prn [& xs] (*println* (str/join \" \" (map pr-str xs))))\n"
"(defn %fill [o c items ind] (let [pad (str \"\\n\" ind (apply str (map (fn [_] \" \") (range (count o)))))] (%loop [i 0 out o w (+ (count ind) (count o))] (if (< i (count items)) (let [it (nth items i) sp (if (= i 0) \"\" \" \")] (if (and (> i 0) (> (+ w 1 (count it)) 79)) (%recur (+ i 1) (str out pad it) (+ (count ind) (count o) (count it))) (%recur (+ i 1) (str out sp it) (+ w (count sp) (count it))))) (str out c)))))\n"
"(defn %pp [x ind] (let [s (pr-str x)] (if (or (< (+ (count s) (count ind)) 80) (not (or (vector? x) (map? x) (set? x)))) s\n"
"  (let [[o c items] (cond (map? x) [\"{\" \"}\" (map (fn [[k v]] (let [ks (pr-str k)] (str ks \" \" (%pp v (str ind \" \" (apply str (map (fn [_] \" \") (range (+ 1 (count ks)))))))))) x)] (set? x) [\"#{\" \"}\" (map (fn [y] (%pp y (str ind \"  \"))) x)] :else [\"[\" \"]\" (map (fn [y] (%pp y (str ind \" \"))) x)])]\n"
"    (if (and (not (map? x)) (every? (fn [it] (not (str/includes? it \"\\n\"))) items)) (%fill o c items ind) (str o (str/join (str \"\\n\" ind (if (= o \"#{\") \"  \" \" \")) items) c))))))\n"
"(defn pprint [x] (*println* (%pp x \"\")))\n"
";; control\n"
"(defmacro if-not [c a & b] `(if ~c ~(first b) ~a))\n"
"(defmacro when-not [c & body] `(if ~c nil (do ~@body)))\n"
"(defmacro if-let [[name e] a & b] `(let [t# ~e] (if t# (let [~name t#] ~a) ~(first b))))\n"
"(defmacro when-let [[name e] & body] `(let [t# ~e] (if t# (let [~name t#] ~@body) nil)))\n"
"(defmacro dotimes [[i n] & body] `(let [n# ~n] (%loop [~i 0] (if (< ~i n#) (do ~@body (%recur (+ ~i 1))) nil))))\n"
"(defmacro doseq [bs & body] (if (empty? bs) `(do ~@body nil)\n"
"  (let [[x c & more] bs] (cond (= x :when) `(if ~c (doseq [~@more] ~@body) nil) (= x :let) `(let ~c (doseq [~@more] ~@body))\n"
"    :else `(%loop [s# ~c] (let [ch# (%chunk s#) v# (nth ch# 0) n# (count v#)] (%loop [i# 0] (if (< i# n#) (do (let [~x (nth v# i#)] (doseq [~@more] ~@body)) (%recur (+ i# 1))) nil)) (let [m# (nth ch# 1)] (if m# (%recur (m#)) nil))))))))\n"
"(defmacro case [e & cs] (let [g (gensym) n (count cs) pairs (partition 2 cs) dflt (if (odd? n) (last cs) `(raise {:error :case :message (str \"case: no clause for \" (pr-str ~g))}))]\n"
"  `(let [~g ~e] (cond ~@(mapcat (fn [[k v]] [(if (= (type k) :list) `(contains? ~(set k) ~g) `(= ~g (quote ~k))) v]) pairs) :else ~dflt))))\n"
"(defmacro time [e] `(let [t# (*clock*) r# ~e] (*println* (str \"Elapsed: \" (format \"%.3f\" (- (*clock*) t#)) \" ms\")) r#))\n"
"(defmacro dbg [e] `(let [r# ~e] (*eprintln* (str \"dbg \" (pr-str (quote ~e)) \" => \" (pr-str r#))) r#))\n"
"(defn %bad [c v path blame] (raise {:error :contract :message (str \"expected \" (pr-str c) \", got \" (pr-str v) (if (= [] path) \"\" (str \" at \" (pr-str path)))) :path path :value v :blame blame}))\n"
"(defn %fits [c v] (let [r (try (do (%chk c v [] :value) true) (catch {:error :contract} false))] r))\n"
"(defn %items [c v path b] (%loop [i 0 o v] (if (< i (count v)) (let [x (nth v i) y (%chk c x (conj path i) b)] (%recur (+ i 1) (if (= x y) o (assoc o i y)))) o)))\n"
"(defn %chk [c v path b] (let [t (type v) bad (fn [] (%bad c v path b))] (cond\n"
" (= :keyword (type c)) (if (or (= c :any) (= c t) (and (= c :number) (or (= t :int) (= t :float))) (and (= c :fn) (= t :op))) v (bad))\n"
" (= :tagged (type c)) (if (and (= t :tagged) (= (tag c) (tag v))) (tagged (tag c) (%chk (untag c) (untag v) (conj path (tag c)) b)) (bad))\n"
" (map? c) (if (map? v) (reduce (fn [o [k s]] (let [opt (and (vector? s) (= :opt (first s))) s (if opt (nth s 1) s)] (if (contains? v k) (let [x (v k) y (%chk s x (conj path k) b)] (if (= x y) o (assoc o k y))) (if opt o (%bad c v (conj path k) b))))) v c) (bad))\n"
" (vector? c) (let [h (first c)] (cond (= h :or) (%loop [i 1] (cond (= i (count c)) (bad) (%fits (nth c i) v) (%chk (nth c i) v path b) true (%recur (+ i 1)))) (= h :and) (reduce (fn [x s] (%chk s x path b)) v (rest c)) (= h :maybe) (if (nil? v) v (%chk (nth c 1) v path b))\n"
"  (= h :tuple) (if (and (= t :vector) (= (count v) (- (count c) 1))) (%loop [i 0 o v] (if (< i (count v)) (%recur (+ i 1) (assoc o i (%chk (nth c (+ i 1)) (nth v i) (conj path i) b))) o)) (bad))\n"
"  (= h :map-of) (if (map? v) (reduce (fn [o [k x]] (assoc o (%chk (nth c 1) k (conj path k) b) (%chk (nth c 2) x (conj path k) b))) {} v) (bad)) (= h :one-of) (if (contains? (nth c 1) v) v (bad))\n"
"  (= h :=>) (if (or (= t :fn) (= t :op)) (let [ins (nth c 1) out (nth c 2) f v n (count ins)] (fn [& xs] (if (= n (count xs)) (%chk out (apply f (map (fn [i] (%chk (nth ins i) (nth xs i) (conj path i) :caller)) (range n))) (conj path :out) :function) (%bad c xs path :caller)))) (bad))\n"
"  (= 1 (count c)) (if (= t :vector) (%items h v path b) (bad)) true (if (= c v) v (bad))))\n"
" (or (= :fn (type c)) (= :op (type c))) (if (c v) v (bad)) true (if (= c v) v (bad)))))\n"
"(defn ensure [c v] (%chk c v [] :value))\n"
"(def %c-top '{:main (any (+ :skip :fun 1)) :w (any (+ :s :com)) :com (+ (* \"/*\" (thru \"*/\")) (* \"//\" (to (+ \"\\n\" -1)))) :skip (+ :s :com (* \"#\" (to (+ \"\\n\" -1))) :str (* (+ \"typedef\" \"struct\" \"enum\" \"union\") (any (if-not (set \";{(\") 1)) (+ (* :body (any (if-not \";\" 1)) \";\") \";\"))) :str (* \"\\\"\" (any (+ (* \"\\\\\" 1) (if-not \"\\\"\" 1))) \"\\\"\")\n"
" :fun (group (* (<- (some (if-not (set \"(){};=#\\\"\") 1))) \"(\" (<- (any (if-not (set \"();{}\") 1))) \")\" :w (+ (* (! \"{\") (to \";\") \";\") :body))) :body (* \"{\" (any (+ :com :str :body (if-not \"}\" 1))) \"}\")})\n"
"(defn %c-words [s] (peg-match '(any (+ (<- (* (+ :a \"_\") (any (+ :w \"_\")))) (<- \"*\") (/ (* \"[\" (thru \"]\")) \"*\") 1)) s))\n"
"(def %c-qual #{\"const\" \"static\" \"inline\" \"extern\" \"restrict\" \"register\" \"volatile\" \"struct\" \"enum\" \"union\"})\n"
"(def %c-type #{\"void\" \"char\" \"short\" \"int\" \"long\" \"float\" \"double\" \"bool\" \"_Bool\" \"size_t\" \"unsigned\" \"signed\" \"const\"})\n"
"(defn %c-decl [s named] (let [ws (%c-words s) arr (and (> (count ws) 1) (= \"*\" (last ws)) (not (empty? (filter (fn [c] (= c \"[\")) (%split s \"\"))))) ws (if arr (pop ws) ws) l (last ws) base (filter (fn [w] (and (not (contains? %c-qual w)) (not= w \"*\"))) ws)\n"
"  nm (and (not= l \"*\") (not (contains? %c-type l)) (> (count base) 1))\n"
"  ts (filter (fn [w] (not (contains? #{\"static\" \"inline\" \"extern\" \"register\" \"volatile\" \"restrict\"} w))) (if nm (pop ws) ws)) stars (+ (if arr 1 0) (count (filter (fn [w] (= w \"*\")) ts)))\n"
"  core (filter (fn [w] (not (contains? #{\"*\" \"const\"} w))) ts)] {:name (if nm l nil) :const (contains? (set ts) \"const\") :stars stars :base (reduce (fn [a w] (if (= a \"\") w (str a \" \" w))) \"\" core)}))\n"
"(defn %c-kind [d] (let [b (d :base) s (d :stars) fl (or (= b \"double\") (= b \"float\")) vd (= b \"void\") ch (= b \"char\") iy (or (contains? #{\"int\" \"long\" \"short\" \"unsigned\" \"char\" \"size_t\" \"ssize_t\" \"long long\" \"unsigned int\" \"unsigned long\" \"unsigned char\" \"signed char\" \"unsigned long long\" \"int8_t\" \"int16_t\" \"int32_t\" \"int64_t\" \"uint8_t\" \"uint16_t\" \"uint32_t\" \"uint64_t\" \"intptr_t\" \"uintptr_t\"} b))]\n"
"  (cond (= s 0) (cond fl :num (or (= b \"bool\") (= b \"_Bool\")) :bool iy :int vd :void true (raise {:error :c :message (str \"defc: cannot pass a \" b \" by value\")})) (and (= s 1) ch) (if (d :const) :str :buf) (and (= s 1) fl) (if (d :const) :nums :nums&) (and (= s 1) iy) (if (d :const) :ints :ints&) true :ptr)))\n"
"(defn %c-fun [g] (let [h (%c-decl (nth g 0) true) t (nth g 1) ps (filter (fn [d] (not (and (= (d :base) \"void\") (= (d :stars) 0)))) (map (fn [s] (%c-decl s false)) (if (= \"\" (peg-replace-all :s \"\" t)) [] (%split t \",\"))))] (assoc h :params ps)))\n"
"(defn %c-parse [text] (vals (reduce (fn [m f] (if (contains? m (f :name)) m (assoc m (f :name) f))) {} (filter (fn [f] (and (f :name) (not= \"\" (f :base)) (not (contains? #{\"if\" \"while\" \"for\" \"switch\" \"return\" \"main\"} (f :name))))) (map %c-fun (peg-match %c-top text))))))\n"
"(defn %c-wrap [f pure] (let [n (f :name) ps (f :params) k (count ps) rk (%c-kind f) each (fn [g] (apply str (map (fn [i] (let [p (ps i)] (g i (%c-kind p) (p :base) (str \"a[\" i \"],\\\"\" n \"\\\",\" (+ i 1))))) (range k))))\n"
"  outs (filter (fn [i] (contains? #{:nums& :ints&} (%c-kind (ps i)))) (range k)) ret (cond (= rk :void) \"\" (= rk :num) \"R->flo((double)res)\" (= rk :bool) \"BOOL(res)\" (= rk :int) \"R->mkint((i64)res)\" (or (= rk :str) (= rk :buf)) \"ln_mkstr(res)\" true \"ln_mkptr(res)\")\n"
"  o (map (fn [i] (str \"LN_OUT(p\" i \",n\" i \",\" (if (= :nums& (%c-kind (ps i))) \"R->flo\" \"R->mkint\") \")\")) outs) rs (if (= ret \"\") o (into [ret] o))]\n"
" (str \"static V w_\" n \"(V*a,int n){(void)a;(void)n;const Rt*R=__atomic_load_n(&ln_rt,__ATOMIC_RELAXED)();(void)R;\" (if pure \"\" (str \"R->impure(\\\"\" n \"\\\");\"))\n"
"  (each (fn [i c b x] (cond (= c :num) (str b \" p\" i \"=(\" b \")ln_num(\" x \");\") (= c :int) (str b \" p\" i \"=LN_INT(\" b \",\" x \");\") (= c :bool) (str \"bool p\" i \"=!FALSY(a[\" i \"]);\") (= c :str) (str \"const char*p\" i \"=ln_str(\" x \");\") (= c :buf) (str \"const char*s\" i \"=ln_str(\" x \");\") (contains? #{:nums :nums&} c) (str b \"*p\" i \";u32 n\" i \"=ln_vec(\" x \");\") (or (= c :ints) (= c :ints&)) (str b \"*p\" i \";u32 n\" i \"=LN_IVEC(\" b \",\" x \");\") true (str \"void*p\" i \"=a[\" i \"]==NIL?0:(void*)(intptr_t)ln_int(\" x \");\"))))\n"
"  (each (fn [i c b x] (cond (= c :buf) (str \"char*p\" i \"=s\" i \"?__builtin_strdup(s\" i \"):0;\") (contains? #{:nums :nums&} c) (str \"LN_LOAD(\" b \",p\" i \",n\" i \",a[\" i \"],ln_num);\") (contains? #{:ints :ints&} c) (str \"LN_LOAD(\" b \",p\" i \",n\" i \",a[\" i \"],ln_int);\") true \"\")))\n"
"  (if (= rk :void) \"\" \"__auto_type res=\") n \"(\" (apply str (map (fn [i] (str (if (= i 0) \"\" \",\") \"p\" i)) (range k))) \");V o=\"\n"
"  (cond (empty? rs) \"NIL\" (= 1 (count rs)) (first rs) true (str \"({V q[]={\" (apply str (map (fn [x] (str x \",\")) rs)) \"};R->vec(q,\" (count rs) \");})\")) \";\"\n"
"  (each (fn [i c b x] (if (contains? #{:buf :nums :nums& :ints :ints&} c) (str \"__builtin_free(p\" i \");\") \"\"))) (each (fn [i c b x] (str \"dec(a[\" i \"]);\"))) \"return o;}\\n\")))\n"
"(defn %c-source [text fs pure] (str \"#include <math.h>\\n#include <stdlib.h>\\n#include <stdio.h>\\n#line 1 \\\"defc\\\"\\n\" text \"\\n\" (apply str (map (fn [f] (%c-wrap f pure)) fs)) \"const struct LnFn ln_fns[]={\" (apply str (map (fn [f] (str \"{\\\"\" (f :name) \"\\\",w_\" (f :name) \",\" (count (f :params)) \"},\")) fs)) \"{0,0,0}};\\n\"))\n"
"(defmacro defc [& xs] (let [pure (contains? (set xs) :pure) ss (filter (fn [x] (= :string (type x))) xs) flags (filter (fn [x] (= \"-\" (subs x 0 1))) ss) text (apply str (map (fn [x] (str x \"\\n\")) (filter (fn [x] (not= \"-\" (subs x 0 1))) ss))) fs (%c-parse text) g (gensym)]\n"
" (concat (list 'do (list 'def g (list '%cload (%c-source text fs pure) (apply str (map (fn [x] (str x \" \")) flags))))) (map (fn [i] (list 'def (symbol ((fs i) :name)) (list 'nth g i))) (range (count fs))))))\n"
"(defn %fn-arities [name cs] (let [arm (fn [c] (if (= (type c) :list) nil (raise {:error :syntax :message \"fn: each arity is ([params] body ...)\"})) (let [ps (nth c 0) _ (if (= (type ps) :vector) nil (raise {:error :syntax :message \"fn: an arity starts with its parameter vector\"})) k (%loop [i 0] (if (< i (count ps)) (if (= (str (nth ps i)) \"&\") i (%recur (+ i 1))) -1))] {:ps ps :body (slice c 1) :k (if (< k 0) (count ps) k) :var (>= k 0)})) arms (map arm cs) arms (into (filter (fn [a] (not (a :var))) arms) (filter (fn [a] (a :var)) arms)) _ (if (or (not (= (count (set (map (fn [a] [(a :k) (a :var)]) arms))) (count arms))) (> (count (filter (fn [a] (a :var)) arms)) 1)) (raise {:error :syntax :message \"fn: two arities take the same number of arguments\"}) nil) m (reduce (fn [x a] (max x (a :k))) 0 arms) va (some (fn [a] (a :var)) arms) slot (fn [i] (symbol (str \"%a\" i))) params (into (into [(quote %argc)] (map slot (range m))) (if va [(quote &) (quote %rest)] [])) clause (fn [a] (let [k (a :k) ps (a :ps) bs (%loop [i 0 b []] (if (< i k) (%recur (+ i 1) (conj (conj b (nth ps i)) (slot i))) b)) more (map slot (range k m)) rv (if (= k m) (quote %rest) (list (quote if) (list (quote >) (quote %argc) m) (list (quote into) (into [] more) (quote %rest)) (list (quote slice) (into [] more) 0 (list (quote -) (quote %argc) k)))) bs (if (a :var) (conj (conj bs (nth ps (+ k 1))) rv) bs)] [(list (if (a :var) (quote >=) (quote =)) (quote %argc) k) (concat (list (quote %loop) bs) (a :body))])) tail (list (quote raise) (list (quote hash-map) :error :arity :message (list (quote str) (if name (str name) \"fn\") \": no arity takes \" (quote %argc) \" argument\" (list (quote if) (list (quote =) (quote %argc) 1) \"\" \"s\")))) disp (reduce (fn [acc a] (let [[t b] (clause a)] (list (quote if) t b acc))) tail (reverse arms))] (concat (list (quote fn)) (if name [name] []) (list params disp))))\n"
"(defn %ip-each [f args] (apply f args))\n"
"(defn %run-done [v] (let [s (%run-state)] (if s (%done-with v (nth s 0)) (fn ([done ask] (done v)) ([done ask failed] (done v))))))\n"
"(defn run \"(run f) calls (f q), where q asks this run a question, and returns r, a function of what to do next.\n(r done ask failed) is (done value) when f finished, (ask k args...) when f called (q args...), or (failed e) when f\nstopped with an error; (k answer) carries on and gives the next r. Without failed, the error is raised where r is called.\" [f]\n"
"  (let [L (%run-level) q (fn [& args] (%question L args))]\n"
"    (%handle (do (%mark-run L) (%run-done (f q)))\n"
"      (raise [e] (fn ([done ask] (raise e)) ([done ask failed] (failed e))))\n"
"      (%question [i args] k (fn ([done ask] (apply ask k args)) ([done ask failed] (apply ask k args)))))))\n"
"(defmacro with-out-str \"(with-out-str body...): what body printed with *print* and *println*, as a string.\" [& body]\n"
"  `(hold \"\" (fn [acc#] (let [*print* (fn [& xs#] (swap! acc# str (str/join \" \" xs#))) *println* (fn [& xs#] (swap! acc# str (%line xs#)))] ~@body) @acc#)))\n""(defn answer \"(answer r f) answers every question of r with (f args...), and gives the value.\" [r f]\n"
"  ((fn step [r] (r identity (fn [k & args] (let [x (k (%in-place-each (apply f args) f)) d (%done-in-place x)] (if d (nth d 0) (step x)))))) r))\n"
"(defn %state-step [s args] (if (empty? args) [s s] [nil (nth args 0)]))\n"
"(defn %hold [s f]\n"
"  ((fn step [r s] (r (fn [v] [v s]) (fn [k & args] (let [a (%state-step s args) s2 (nth a 1) x (k (%in-place (nth a 0) %state-step s2)) d (%done-in-place x)] (if d d (step x s2)))))) (run f) s))\n"

"(defn %yield-step [acc args] [nil (conj acc (nth args 0))])\n"
";; the pieces over run: each is a name in earmuffs, given to f as its parameter, and the function that answers it\n"
"(defn yields \"(yields (fn [*yield*] ...)): a generator. Gives what (*yield* x) was called with, in order.\" [f]\n"
"  ((fn step [r acc] (r (fn [_] acc) (fn [k x] (let [acc2 (conj acc x) y (k (%in-place nil %yield-step acc2)) d (%done-in-place y)] (if d (nth d 1) (step y acc2)))))) (run f) []))\n"
"(defn all-results \"(all-results (fn [*choose*] ...)): a search. (*choose* xs) goes on once for each x, (*choose* []) gives up there. Gives every value.\" [f]\n"
"  ((fn step [r] (r (fn [v] [v]) (fn [k xs] (reduce (fn [acc x] (into acc (step (k x)))) [] xs)))) (run f)))\n"
"(defn hold \"(hold init (fn [*st*] ...)): state. @*st* is what it holds, (swap! *st* f args...) and (reset! *st* v) replace it. It lasts as long as f runs; a search inside forks it. Gives f's value.\" [init f]\n"
"  (nth (%hold init f) 0))\n"
"(defn first-result \"(first-result (fn [*choose*] ...)): a search that stops at the first value, trying choices in order. Gives nil if there is none, or none in (first-result f none).\" [f & none]\n"
"  (let [x ((fn step [r] (r (fn [v] [v]) (fn [k xs] ((fn again [i] (if (< i (count xs)) (let [y (step (k (nth xs i)))] (if y y (again (+ i 1)))) nil)) 0)))) (run f))] (if x (nth x 0) (first none))))\n"
"(defn escape \"(escape (fn [*return*] ...)): an early return. Gives what (*return* v) was called with, there and then, or f's value.\" [f]\n"
"  ((run f) identity (fn [k & v] (if (= 0 (count v)) nil (nth v 0)))))\n"

";; what memoize keeps is a value computed without asking anything of the code around: it cannot be stale\n"
"(defn %quiet [f] (let [q (%quiet-begin) x (f)] [x (%quiet-end q)]))\n"
"(defn memoize [f] (let [m (%memo f)] (fn [& args] (if (%chas m args) (%cget m args) (let [n (%crefs m) [x quiet] (%quiet (fn [] (apply f args)))] (if quiet (%cput m n x args) nil) x)))))\n"
"(defn %memo-self [f] (let [m (%memo f)] (fn me [& args] (if (%chas m args) (%cget m args) (let [n (%crefs m) [x quiet] (%quiet (fn [] (apply f me args)))] (if quiet (%cput m n x args) nil) x)))))\n"
";; a sequence made as it is read: #seq [x next inf], next a memoized function of no arguments giving the rest (a #seq,\n"
";; or a collection that ends it), inf true when it is known never to end. map, filter, take and the rest take them.\n"
"(defn %inf? [s] (if (%seq? s) (nth (%seqp s) 2) false))\n"
"(defn %lazy [x f inf] (%mkseq [x (memoize f) inf]))\n"
";; the rest of one, worked out here rather than in a native, so that what working it out asks (a *return*, a print\n"
";; caught by with-out-str) reaches the code around\n"
"(defn %snext [s] (let [r ((nth (%seqp s) 1))] (if (nil? r) [] r)))\n"
"(defn %ltake [n s] (%loop [s s n n o []] (if (<= n 0) o (if (%seq? s) (%recur (if (= n 1) nil (%snext s)) (- n 1) (conj o (first s))) (into o (take n s))))))\n"
"(defn %ldrop [n s] (%loop [s s n n] (if (and (> n 0) (%seq? s)) (%recur (%snext s) (- n 1)) (if (%seq? s) s (%drop s n)))))\n"
"(defmacro lazy-cons \"(lazy-cons x more): a sequence of x and then the items of more, which is worked out when it is first read: (defn from [n] (lazy-cons n (from (+ n 1))))\" [x more] `(%lazy ~x (fn [] ~more) false))\n"
"(defn iterate [f x] (%lazy x (fn [] (iterate f (f x))) true))\n"
"(defn %range0 [] (iterate inc 0)) (defn %repeat1 [x] (%lazy x (fn [] (%repeat1 x)) true))\n"
"(defn cycle [c] (let [v (entries c) n (count v)] (if (= n 0) [] ((fn go [i] (%lazy (nth v i) (fn [] (go (if (< (+ i 1) n) (+ i 1) 0))) true)) 0))))\n"
"(defn %gen [r] (r (fn [_] []) (fn [k x] (%lazy x (fn [] (%gen (k nil))) false))))\n"
"(defn generate \"(generate (fn [*yield*] ...)): a sequence of what (*yield* x) is called with, made as it is read: f runs only as far as what is taken from it.\" [f] (%gen (run f)))\n"
"(defn %lmap [f s] (if (%seq? s) (%lazy (f (first s)) (fn [] (%lmap f (rest s))) (%inf? s)) (map f s)))\n"
"(defn %fin [cs] (let [fs (remove %seq? cs)] (if (empty? fs) (map (fn [c] (into [] c)) cs) (let [n (apply min (map count fs))] (map (fn [c] (if (%seq? c) (take n c) c)) cs)))))\n"
"(defn %lmap-any [f c more] (if (empty? more) (%lmap f c) (%lmapn f (into [c] more))))\n"
"(defn %lmapn [f cs] (if (every? %seq? cs) (%lazy (apply f (map first cs)) (fn [] (%lmapn f (map rest cs))) (every? %inf? cs)) (apply map f (%fin cs))))\n"
"(defn %lfilter [p s] (%loop [s s] (if (%seq? s) (let [x (first s)] (if (p x) (%lazy x (fn [] (%lfilter p (rest s))) (%inf? s)) (%recur (rest s)))) (filter p s))))\n"
"(defn %lappend [c k inf] (if (%seq? c) (%lazy (first c) (fn [] (let [r (rest c)] (if (empty? r) (k) (%lappend r k inf)))) inf)\n"
"  (let [v (entries c) n (count v)] ((fn go [i] (%lazy (nth v i) (fn [] (if (< (+ i 1) n) (go (+ i 1)) (k))) inf)) 0))))\n"
"(defn %lcat [ss] (%loop [ss ss] (if (%seq? ss) (let [c (first ss)] (if (empty? c) (%recur (rest ss)) (%lappend c (fn [] (%lcat (rest ss))) (%inf? ss)))) (apply concat ss))))\n"
"(defn %lconcat [cs] (%loop [i 0] (if (< i (count cs)) (let [c (nth cs i)] (if (empty? c) (%recur (+ i 1)) (%lappend c (fn [] (%lconcat (slice cs (+ i 1)))) (some %inf? (slice cs i))))) [])))\n"
"(defn %for-lazy [acc m] (let [s (if (%seq? m) (%lcat m) (%lconcat m))] (if (%seq? acc) (concat acc s) (if (empty? acc) s (concat acc s)))))\n" /* for over a sequence: each level's results joined as read */
"(defn %ltakewhile [p s] (%loop [s s o []] (if (%seq? s) (let [x (first s)] (if (p x) (%recur (rest s) (conj o x)) o)) (into o (take-while p s)))))\n"
"(defn %ldropwhile [p s] (%loop [s s] (if (%seq? s) (if (p (first s)) (%recur (rest s)) s) (drop-while p s))))\n"
"(defn %lsome [p s] (%loop [s s] (if (%seq? s) (let [r (p (first s))] (if r r (%recur (rest s)))) (some p s))))\n"
"(defn %levery [p s] (%loop [s s] (if (%seq? s) (if (p (first s)) (%recur (rest s)) false) (every? p s))))\n"
"(defn %lpart [n step s all] (if (%seq? s) (let [c (%ltake n s)] (if (or (empty? c) (and (< (count c) n) (not all))) [] (%lazy c (fn [] (%lpart n step (drop step s) all)) (%inf? s)))) (if all (partition-all n step s) (partition n step s))))\n"
"(defn %ltakenth [n s] (%lazy (first s) (fn [] (let [r (drop n s)] (if (%seq? r) (%ltakenth n r) (take-nth n r)))) (%inf? s)))\n"
"(defn %linterleave [a b] (if (and (%seq? a) (%seq? b)) (let [inf (and (%inf? a) (%inf? b))] (%lazy (first a) (fn [] (%lazy (first b) (fn [] (%linterleave (rest a) (rest b))) inf)) inf)) (apply interleave (%fin [a b]))))\n"
"(defn %ldistinct [s seen] (%loop [s s] (if (%seq? s) (let [x (first s)] (if (contains? seen x) (%recur (rest s)) (%lazy x (fn [] (%ldistinct (rest s) (conj seen x))) (%inf? s)))) (distinct (remove (fn [x] (contains? seen x)) s)))))\n"
"(defn frequencies [%coll] (let [%v (entries %coll) %n (count %v)] (%loop [%i 0 %acc {}] (if (< %i %n) (let [%x (nth %v %i)] (%recur (+ %i 1) (assoc %acc %x (+ 1 (get %acc %x 0))))) %acc))))\n";

// ───── The image: built-ins compiled ahead (PLAN Revision 33). The prelude's functions compile when first named (force),
// which would be most of a small program's start. An image holds them compiled: `make` writes one into lunula (prelude.h,
// made by a first build run as `lunula %image`), and lunula build writes one into each program, of the built-ins the
// program loaded, with each function's C beside it. force takes a function from the image when there is one and
// compiles its text when there is none, so an image may hold any part of the prelude. It is our own bytes in our own
// binary: nothing is checked on the way in but a stamp (the instruction set, the prelude's text). What is checked is the
// writing: an entry is kept only if reading it back gives the function it was written from (imgsame), and LN_IMGCHECK=1
// compiles every function from text as well and compares. Not in an image, because the text path gives more than code:
// a function the compiler copies into callers (inl[]: its template comes from analysing it).
// The index (bixmake) is what reading the prelude leaves, without the reading: every name in the order it was made, every
// global in the order of its slot, the names the prelude uses (pusym), and for each top-level form where it starts and
// whether it is a function kept for later (then only its global is marked: force reads the form if it must compile it)
// or a form to read and run now (a handful: a few tables, an op). With it a start reads a few forms of the prelude's 280.
// Layout: "LNI1", stamp, flags (1: code has ENTER); the names (each name in the body is its index here); for each entry
// its global's name and where it starts; the entries: flags (1 macro, 2 docstring, 4 *names*), those, what compiling
// the text leaves besides the function (how many names and marks it makes, the built-ins it names: force loads them
// too, so that the same built-ins are loaded, and gensym gives the same names, as when every one compiles), the index of its
// first C function, the proto (a nested fn is written where the constant is).
typedef struct{Buf b;u32*ni,*nx;u32 nn,cn,cni;bool bad;Proto**pv;u32 npv,cpv;}Iw; /* ni: a name's number -> its index + 1; nx: the names in order; pv: the protos written, in order */
typedef struct{const u8*p;Proto*self;u32 nat;}Ir;
static void iwb(Iw*z,int c){char x=(char)c;bput(&z->b,&x,1);}
static void iwu(Iw*z,u64 x){while(x>=128){iwb(z,(int)(x&127)|128);x>>=7;}iwb(z,(int)x);}
static void iwi(Iw*z,i64 x){iwu(z,((u64)x<<1)^(u64)(x>>63));}
static u32 iwn(Iw*z,V s){if(s>>HSH)z->bad=true; /* a mark: the reader would not give it back */u32 i=(u32)(HB(s)>>3);if(i>=z->cni){u32 c=vm->nnames+256;z->ni=realloc(z->ni,4ull*c);memset(z->ni+z->cni,0,4ull*(c-z->cni));z->cni=c;}
 if(!z->ni[i]){if(z->nn==z->cn){z->cn=z->cn?z->cn*2:256;z->nx=realloc(z->nx,4ull*z->cn);}z->nx[z->nn]=i;z->ni[i]=++z->nn;}return z->ni[i]-1;}
static void iwsym(Iw*z,V s){iwu(z,iwn(z,s));}
static int gheld(V v,V s){u32 i=(u32)(HB(s)>>3);int g=i<vm->csymglob?vm->symglob[i]-1:-1;return g>=0&&vm->gl[g].v==v&&(u32)g<vm->nboot&&vm->bootv[g]==v?g:-1;} /* the built-in of that name is this very value */
static u64 imgstamp(void){u64 h[2];fh128((const u8*)prelude,sizeof prelude-1,h);return h[0]^fzstamp()^LN_ABI;}
/* the index, written: what this boot, which read the prelude, left */
static void bixmake(void){Iw z={0};bput(&z.b,"LNB1",4);{u64 st=imgstamp();bput(&z.b,(const char*)&st,8);}iwu(&z,vm->nnames);for(u32 i=0;i<vm->nnames;i++){iwu(&z,vm->names[i].n);bput(&z.b,vm->names[i].s,vm->names[i].n);}
 iwu(&z,vm->ngl);for(u32 g=0;g<vm->ngl;g++){iwu(&z,vm->gl[g].sym>>3);iwb(&z,vm->gl[g].declared);}iwu(&z,vm->nnames);for(u32 i=0;i<vm->nnames;i+=8){int c=0;for(u32 j=i;j<i+8&&j<vm->nnames;j++)c|=(j<vm->cpusym&&vm->pusym[j])<<(j-i);iwb(&z,c);}
 iwu(&z,vm->nbx);for(u32 i=0;i<vm->nbx;i++){iwu(&z,vm->bx[i].off);iwu(&z,vm->bx[i].line);iwu(&z,vm->bx[i].k);}vm->bxb=z.b;}
/* the index, applied. First the names, before anything else is interned (a built program has made them already, with its own after them:
   then they must be the same ones); then, when the natives have their slots, the globals, the names the prelude uses, and where the forms are. */
static u64 iru(Ir*z);
static const u8*bixnames(const u8*b,size_t n){if(!b||n<13||memcmp(b,"LNB1",4)||getenv("LN_NOIMG")||getenv("LN_EAGER")||vm->brec)return 0;u64 st;memcpy(&st,b+4,8);if(st!=imgstamp())return 0;Ir z={b+12,0,0};u32 nn=(u32)iru(&z);
 for(u32 i=0;i<nn;i++){u64 k=iru(&z);if(intern((const char*)z.p,k)!=i){if(!i)return 0;fprintf(stderr,"error: the names of this program do not match its runtime (%.*s): compile it again\n",(int)k,(const char*)z.p);exit(1);}z.p+=k;}return z.p;}
static void bixglobs(const u8*at){Ir z={at,0,0};u32 ng=(u32)iru(&z);for(u32 i=0;i<ng;i++){V s=(V)(iru(&z)<<3|7);bool d=*z.p++;int g=gslot(s);if(g!=(int)i){fprintf(stderr,"error: the built-ins of this program do not match its runtime (%s): compile it again\n",nm(s));exit(1);}if(d)vm->gl[g].declared=true;}
 u32 nn=(u32)iru(&z),c=4096;while(c<=vm->nnames)c*=2;vm->pusym=calloc(c,1);vm->cpusym=c; /* nn: the names the prelude made; a built program has its own after them */for(u32 i=0;i<nn;i+=8){u8 x=*z.p++;for(u32 j=i;j<i+8&&j<nn;j++)vm->pusym[j]=x>>(j-i)&1;}vm->bix=z.p;vm->bixon=true;}
static bool compilable(Proto*p);static void bfmt(Buf*b,const char*f,...);static void iwp(Iw*z,Proto*p);static Proto*irp(Ir*z);static bool imgsame(Proto*a,Proto*b);
static void iwv(Iw*z,V v,Proto*self){DEEP();
 if(!ISPTR(v)){if(ISKW(v)||ISSYM(v)){iwb(z,ISKW(v)?'k':'y');iwsym(z,v);}else if(ISLBL(v))z->bad=true;else{iwb(z,'r');bput(&z->b,(const char*)&v,8);}return;}
 Obj*o=OBJ(v);switch(o->type){
  case T_FLO:iwb(z,'f');bput(&z->b,(const char*)&((Flo*)o)->d,8);break;
  case T_BIG:iwb(z,'B');iwu(z,o->flag);iwu(z,o->n);for(u32 i=0;i<o->n;i++)iwu(z,((Big*)o)->d[i]);break;
  case T_STR:iwb(z,'S');iwu(z,o->n);bput(&z->b,STR(v)->s,o->n);break;
  case T_VEC:iwb(z,'V');iwu(z,o->flag);iwu(z,o->n);for(u32 i=0;i<o->n;i++)iwv(z,VEC(v)->d[i],self);break;
  case T_MAP:{bool st=o->flag==1;iwb(z,st?'Z':'M');iwu(z,o->n);u64 j=0;for(u32 i=0;i<o->n;i++){Ent*e=&MAP(v)->e[vnth(v,&j)];iwv(z,e->k,self);if(!st)iwv(z,e->v,self);}break;}
  case T_FN:{Proto*q=FN(v)->p;if(o->n||q->self!=v){z->bad=true;break;}if(q==self)iwb(z,'u');else if(q->name!=NIL&&gheld(v,q->name)>=0){iwb(z,'G');iwsym(z,q->name);}else{iwb(z,'F');iwp(z,q);}break;} /* a fn that holds nothing is one value: the function's own, a built-in's, or one written here (a fn literal that captures nothing) */
  case T_NATIVE:{V s=SYM(((Native*)o)->name);if(gheld(v,s)<0){z->bad=true;break;}iwb(z,'G');iwsym(z,s);break;}
  case T_OP:if(gheld(v,((Ques*)o)->sym)<0){z->bad=true;break;}iwb(z,'G');iwsym(z,((Ques*)o)->sym);break;
  default:z->bad=true;}}
static void iwp(Iw*z,Proto*p){if(p->ngs||p->ninl||p->src||(p->name!=NIL&&!ISSYM(p->name))){z->bad=true;return;}if(p->lines)for(int i=0;i<p->ncode;i++)if(p->lines[i]){z->bad=true;return;} /* the prelude's code has no lines and no guarded copies: an image keeps none */
 if(z->npv==z->cpv){z->cpv=z->cpv?z->cpv*2:256;z->pv=realloc(z->pv,sizeof*z->pv*z->cpv);}z->pv[z->npv++]=p;
 iwu(z,(u64)p->nreg);iwu(z,(u64)p->npar);iwu(z,(u64)p->rest);iwu(z,(u64)p->ncap);iwu(z,(u64)p->ncode);iwu(z,(u64)p->nk);iwi(z,p->sig);if(p->name==NIL)iwu(z,0);else{iwu(z,1);iwsym(z,p->name);}
 char*kind=calloc((size_t)p->nk+1,1);for(int i=0;i<p->ncode;i++){const Ins*q=p->code+i;if(q->op==OP_CLOS)kind[q->k]='p';else if(q->op==OP_PUSHH)kind[q->k]='h';else if(q->op==OP_HALT&&i&&q[-1].op==OP_PUSHT)kind[q->k]='s';}
 for(int i=0;i<p->nk&&!z->bad;i++){V k=p->k[i];switch(kind[i]){case'p':iwb(z,'p');iwp(z,(Proto*)(uintptr_t)k);break;
   case'h':{int*t=(int*)(uintptr_t)k;iwb(z,'h');iwu(z,(u64)t[0]);for(int j=1;j<=t[0];j++){iwu(z,(u64)(t[j]>>24)&255);iwsym(z,vm->gl[t[j]&0xffffff].sym);}break;}
   case's':iwb(z,'s');bput(&z->b,(const char*)(uintptr_t)k,sizeof(Set));break;default:iwb(z,'v');iwv(z,k,p);}}
 free(kind);
 for(int i=0;i<p->ncode;i++){const Ins*q=p->code+i;bput(&z->b,(const char*)q,4);if(isglobop(q->op))iwsym(z,vm->gl[q->k].sym);else if(q->op==OP_LOADV||kwword(p->code,i)){V x=(V)(i64)q->k;if(ISKW(x)||ISSYM(x)){iwb(z,ISKW(x)?'k':'y');iwsym(z,x);}else{iwb(z,'r');iwi(z,q->k);}}else iwi(z,q->k);}}
static u64 iru(Ir*z){u64 x=0;for(int s=0;;s+=7){u8 c=*z->p++;x|=(u64)(c&127)<<s;if(!(c&128))return x;}}
static i64 iri(Ir*z){u64 x=iru(z);return (i64)(x>>1)^-(i64)(x&1);}
static V irsym(Ir*z){u32 i=(u32)iru(z);V s=vm->imgsym[i];if(!s){Ir t={vm->imgnm[i],0,0};u64 n=iru(&t);s=vm->imgsym[i]=(V)((u64)intern((const char*)t.p,n)<<3|7);}return s;}
static V irv(Ir*z){u8 c=*z->p++;switch(c){
  case'r':{V x;memcpy(&x,z->p,8);z->p+=8;return x;}case'k':return irsym(z)^4;case'y':return irsym(z);case'u':inc(z->self->self);return z->self->self;case'F':{V f=irp(z)->self;inc(f);return f;}
  case'G':{int g=gslot(irsym(z));V v=vm->gl[g].v;inc(v);return v;} /* gslot: a built-in not loaded yet is loaded now */
  case'f':{Flo*f=(Flo*)mk(sizeof(Flo),T_FLO,0,0);memcpy(&f->d,z->p,8);z->p+=8;return PTR(f);}
  case'B':{u8 fl=(u8)iru(z);u32 n=(u32)iru(z);Big*b=bnew(n);b->o.flag=fl;for(u32 i=0;i<n;i++)b->d[i]=(u32)iru(z);return PTR(b);}
  case'S':{u64 n=iru(z);V v=mkstr((const char*)z->p,n);z->p+=n;return v;}
  case'V':{u8 fl=(u8)iru(z);u32 n=(u32)iru(z);Vec*x=mkvec(n);x->o.flag=fl;for(u32 i=0;i<n;i++)x->d[i]=NIL;for(u32 i=0;i<n;i++)x->d[i]=irv(z);return PTR(x);}
  case'Z':{u64 n=iru(z);V v=PTR(mknew(0,4));OBJ(v)->flag=1;for(u64 i=0;i<n;i++){V k=irv(z);inc(k);v=mset(v,k,k);}return v;}
  default:{u64 n=iru(z);V v=PTR(mknew(0,4));for(u64 i=0;i<n;i++){V k=irv(z),x=irv(z);v=mset(v,k,x);}return v;}}}
static Proto*irp(Ir*z){Proto*p=calloc(1,sizeof*p),*up=z->self;p->nreg=(int)iru(z);p->npar=(int)iru(z);p->rest=(int)iru(z);p->ncap=(int)iru(z);p->ncode=(int)iru(z);p->nk=(int)iru(z);p->sig=(int)iri(z);p->name=iru(z)?irsym(z):NIL;p->id=++vm->proto_id;
 V*k=malloc(8ull*((size_t)p->nk+2));k[0]=(V)(uintptr_t)p;p->k=k+1;Ins*c=malloc(sizeof(Ins)*((size_t)p->ncode+1));p->code=c;p->lines=calloc((size_t)p->ncode+1,sizeof(int));
 if(!p->ncap){Fn*fn=(Fn*)mk(sizeof(Fn),T_FN,0,0);fn->p=p;p->self=immortal(PTR(fn));}else p->self=NIL;
 if(vm->imgf)p->nat=vm->imgf[z->nat];z->nat++;z->self=p;
 for(int i=0;i<p->nk;i++)switch(*z->p++){case'p':k[i+1]=(V)(uintptr_t)irp(z);break;
   case'h':{int n=(int)iru(z);int*t=malloc(sizeof(int)*((size_t)n+1));if(vm->nhtabs==vm->chtabs){vm->chtabs=vm->chtabs?2*vm->chtabs:64;vm->htabs=realloc(vm->htabs,sizeof*vm->htabs*vm->chtabs);}vm->htabs[vm->nhtabs++]=t;t[0]=n;for(int j=1;j<=n;j++){int fl=(int)iru(z);t[j]=(int)((unsigned)fl<<24|(unsigned)gslot(irsym(z)));}k[i+1]=(V)(uintptr_t)t;break;}
   case's':{Set*x=vkeep(malloc(sizeof(Set)));memcpy(x,z->p,sizeof(Set));z->p+=sizeof(Set);k[i+1]=(V)(uintptr_t)x;break;}
   default:k[i+1]=immortal(irv(z));}
 for(int i=0;i<p->ncode;i++){Ins*q=c+i;memcpy(q,z->p,4);z->p+=4;if(isglobop(q->op))q->k=gslot(irsym(z));else if(q->op==OP_LOADV||kwword(c,i)){u8 t=*z->p++;q->k=t=='r'?(int32_t)iri(z):(int32_t)(i64)(t=='k'?irsym(z)^4:irsym(z));}else q->k=(int32_t)iri(z);}
 for(int i=0;i<p->ncode;i++)if(c[i].op==OP_QSET||c[i].op==OP_QGET){Ins g;if(qset(c,p->ncode,i,p->k,p->nk,&g))c[i]=g;} /* written again from what follows it, as thaw checks it: it may hold a keyword by number */
 pkeep(p);if(vm->nallp==vm->callp){vm->callp=vm->callp?vm->callp*2:256;vm->allp=realloc(vm->allp,sizeof*vm->allp*vm->callp);}vm->allp[vm->nallp++]=p;vm->nimgl++;
#ifdef LN_VERIFY
 owned(p);
#endif
 z->self=up;return p;}
/* Is b, read from an image, the function a that the compiler made? Everything a run or a trace can see. */
static bool ceq(V x,V y,Proto*a,Proto*b){if(!ISPTR(x)||!ISPTR(y))return x==y;Obj*o=OBJ(x),*q=OBJ(y);if(o->type!=q->type||o->n!=q->n||o->flag!=q->flag)return false;switch(o->type){
  case T_FLO:return !memcmp(&((Flo*)o)->d,&((Flo*)q)->d,8);case T_BIG:return !memcmp(((Big*)o)->d,((Big*)q)->d,4ull*o->n);case T_STR:return !memcmp(STR(x)->s,STR(y)->s,o->n);
  case T_VEC:for(u32 i=0;i<o->n;i++)if(!ceq(VEC(x)->d[i],VEC(y)->d[i],a,b))return false;return true;
  case T_MAP:{u64 i=0,j=0;for(u32 k=0;k<o->n;k++){Ent*e=&MAP(x)->e[vnth(x,&i)],*f=&MAP(y)->e[vnth(y,&j)];if(!ceq(e->k,f->k,a,b)||!ceq(e->v,f->v,a,b))return false;}return true;} /* and in the same order */
  case T_FN:return x==y||(a&&x==a->self&&y==b->self)||(a&&x!=a->self&&y!=b->self&&FN(x)->p->self==x&&FN(y)->p->self==y&&imgsame(FN(x)->p,FN(y)->p));default:return x==y;}}
static bool imgsame(Proto*a,Proto*b){if(a->nreg!=b->nreg||a->npar!=b->npar||a->rest!=b->rest||a->ncap!=b->ncap||a->ncode!=b->ncode||a->nk!=b->nk||a->sig!=b->sig||a->name!=b->name||a->ngs||b->ngs||a->ninl||b->ninl||a->src||b->src||(a->self==NIL)!=(b->self==NIL)||!a->lines||!b->lines)return false;
 if(memcmp(a->code,b->code,sizeof(Ins)*(size_t)a->ncode)||memcmp(a->lines,b->lines,sizeof(int)*(size_t)a->ncode))return false;
 char*kind=calloc((size_t)a->nk+1,1);for(int i=0;i<a->ncode;i++){const Ins*q=a->code+i;if(q->op==OP_CLOS)kind[q->k]='p';else if(q->op==OP_PUSHH)kind[q->k]='h';else if(q->op==OP_HALT&&i&&q[-1].op==OP_PUSHT)kind[q->k]='s';}
 bool ok=true;for(int i=0;i<a->nk&&ok;i++){V x=a->k[i],y=b->k[i];switch(kind[i]){case'p':ok=imgsame((Proto*)(uintptr_t)x,(Proto*)(uintptr_t)y);break;case'h':{int*s=(int*)(uintptr_t)x,*t=(int*)(uintptr_t)y;ok=s[0]==t[0]&&!memcmp(s,t,sizeof(int)*((size_t)s[0]+1));break;}
   case's':ok=!memcmp((void*)(uintptr_t)x,(void*)(uintptr_t)y,sizeof(Set));break;default:ok=ceq(x,y,a,b);}}
 free(kind);return ok;}
/* this VM's image: b (n bytes), with each function's C in f (0: none). Not ours (another build's prelude or instructions): no image. */
static void imgset(const u8*b,size_t n,NatF const*f){if(!b||n<14||memcmp(b,"LNI1",4)||getenv("LN_NOIMG"))return;u64 st;memcpy(&st,b+4,8);if(st!=imgstamp())return;vm->img=b;vm->imgent=b[12]&1;vm->imgf=f;{const char*e=getenv("LN_IMGCHECK");vm->imgchk=e?atoi(e):0;}}
static void imgopen(void){Ir z={vm->img+13,0,0};u32 nn=(u32)iru(&z);vm->imgnm=vkeep(malloc(sizeof(u8*)*((size_t)nn+1)));vm->imgsym=vkeep(calloc((size_t)nn+1,8));for(u32 i=0;i<nn;i++){vm->imgnm[i]=z.p;u64 n=iru(&z);z.p+=n;}
 u32 ne=(u32)iru(&z);vm->nimgat=vm->ngl;vm->imgat=vkeep(calloc((size_t)vm->ngl+1,4));for(u32 i=0;i<ne;i++){u32 s=(u32)(irsym(&z)>>3),at=(u32)iru(&z);int g=s<vm->csymglob?vm->symglob[s]-1:-1;if(g>=0&&(u32)g<vm->nimgat)vm->imgat[g]=at+1;}vm->imgbody=z.p;}
static bool imghas(int g){if(!vm->img||vm->nocopy||vm->digson||(vm->natmode&&vm->natboot)!=vm->imgent)return false; /* the code an image holds is the code of one way of compiling */if(!vm->imgat)imgopen();return (u32)g<vm->nimgat&&vm->imgat[g];}
static void setdoc(V s,V d){if(!vm->docs)vm->docs=immortal(PTR(mknew(0,4)));OBJ(vm->docs)->rc-=IMMORTAL;vm->docs=mset(vm->docs,s,d);OBJ(vm->docs)->rc+=IMMORTAL;}
/* An entry read: the function, and what else its def leaves in the global (macro, *names*, a docstring). */
typedef struct{Proto*p;bool macro;V imp,doc;u32 gd,hd,nd;const u8*dp;}Ie;
static Ie imgread(const u8*at){Ir z={at,0,0};Ie e={0};u8 fl=*z.p++;e.macro=fl&1;if(fl&2){u64 n=iru(&z);e.doc=mkstr((const char*)z.p,n);z.p+=n;}if(fl&4)e.imp=immortal(irv(&z));e.gd=(u32)iru(&z);e.hd=(u32)iru(&z);e.nd=(u32)iru(&z);e.dp=z.p;for(u32 i=0;i<e.nd;i++)iru(&z);z.nat=(u32)iru(&z);e.p=irp(&z);return e;}
static u32 depsof(int g,u32**o){u32*d=malloc(4ull*(vm->nfdep/2+1)),n=0;for(u32 i=0;i<vm->nfdep;i+=2)if(vm->fdep[i]==(u32)g){u32 t=vm->fdep[i+1],j=0;while(j<n&&d[j]!=t)j++;if(j==n)d[n++]=t;}*o=d;return n;}
/* force, from the image: what running the def would leave, without reading or compiling it */
static bool imgforce(int g){if(vm->imgchk||!imghas(g))return false;Ie e=imgread(vm->imgbody+vm->imgat[g]-1);Glob*G=&vm->gl[g];G->v=e.p->self;G->macro=e.macro;G->std=true;G->src=NIL;G->tm=0;G->srcp=e.p;G->imp=e.imp;if(e.doc)setdoc(G->sym,e.doc);vm->epoch++;impure("def");
 vm->gsn+=e.gd;vm->hynext+=e.hd;Ir d={e.dp,0,0};for(u32 i=0;i<e.nd;i++){int t=gfindq(irsym(&d));if(t>=0&&vm->gl[t].lazy!=NIL)force(t);}return true;} /* and what compiling its text leaves besides: the names and marks it made, the built-ins it loaded */
/* LN_IMGCHECK: g has just been compiled from its text; its entry must read back as the same */
NI static void imgcheck(int g){if(!imghas(g))return;NatF const*f=vm->imgf;vm->imgf=0;Ie e=imgread(vm->imgbody+vm->imgat[g]-1);vm->imgf=f;Glob*G=&vm->gl[g];V d=vm->docs?mget(vm->docs,vhash(G->sym),G->sym):TOMB;
 const char*w=!G->srcp||!imgsame(G->srcp,e.p)?"code":memcmp(digest(G->srcp),digest(e.p),32)||memcmp(fkey(G->srcp),fkey(e.p),16)?"digest":G->v!=G->srcp->self?"value":G->macro!=e.macro?"macro":!ceq(G->imp?G->imp:NIL,e.imp?e.imp:NIL,0,0)?"*names*":!ceq(d==TOMB?NIL:d,e.doc?e.doc:NIL,0,0)?"docstring":G->src!=NIL||G->tm?"template":G->gsd!=e.gd||G->hyd!=e.hd?"the names it makes":0;
 if(!w){u32*dp,n=depsof(g,&dp);Ir d={e.dp,0,0};if(n!=e.nd)w="what it loads";for(u32 i=0;!w&&i<n;i++)if(vm->gl[dp[i]].sym!=irsym(&d))w="what it loads";free(dp);}
 if(w){fprintf(stderr,"image: %s differs from its text (%s)\n",nm(G->sym),w);exit(1);}if(e.doc)dec(e.doc);vm->nimgok++;}
/* The image of every built-in now loaded whose def left what an entry holds. ent: the functions compiled with ENTER
   (lunula build); ps: the functions that have C, in the order of their digests (nat: each entry's, by that index). */
static Buf imgmake(bool ent,Proto**ps,int m,Buf*nat){Iw z={0};struct{u32 s,at;}*dir=malloc(sizeof*dir*((size_t)vm->ngl+1));u32 nd=0;
 for(u32 g=0;g<vm->nboot;g++){Glob G=vm->gl[g];if(!G.std||G.lazy!=NIL||!IS(G.v,T_FN)||OBJ(G.v)->n||!G.srcp||FN(G.v)->p!=G.srcp||G.srcp->self!=G.v||G.src!=NIL||G.tm||vm->bootv[g]!=G.v||!G.srcp->ncode||(G.srcp->code[0].op==OP_ENTER)!=ent||!G.txt)continue;
  size_t b0=z.b.n;u32 n0=z.npv;z.bad=false;V d=vm->docs?mget(vm->docs,vhash(G.sym),G.sym):TOMB;bool im=G.imp&&G.imp!=NIL;if(d!=TOMB&&!IS(d,T_STR))continue;
  iwb(&z,G.macro|(d!=TOMB)<<1|im<<2);if(d!=TOMB){iwu(&z,OBJ(d)->n);bput(&z.b,STR(d)->s,OBJ(d)->n);}if(im)iwv(&z,G.imp,0);iwu(&z,G.gsd);iwu(&z,G.hyd);{u32*dp,n=depsof((int)g,&dp);iwu(&z,n);for(u32 i=0;i<n;i++)iwsym(&z,vm->gl[dp[i]].sym);free(dp);}iwu(&z,n0);iwp(&z,G.srcp);
  if(!z.bad){V*sy=malloc(8ull*((size_t)z.nn+1)),*os=vm->imgsym;for(u32 i=0;i<z.nn;i++)sy[i]=(V)((u64)z.nx[i]<<3|7);NatF const*of=vm->imgf;vm->imgsym=sy;vm->imgf=0;u32 nl=vm->nimgl; /* read it back, with the names as the writer has them */
   Ie e=imgread((const u8*)z.b.s+b0);vm->imgsym=os;vm->imgf=of;vm->nimgl=nl;free(sy);z.bad=!imgsame(G.srcp,e.p)||e.macro!=G.macro||!ceq(im?G.imp:NIL,e.imp?e.imp:NIL,0,0);if(e.doc)dec(e.doc);}
  if(z.bad){z.b.n=b0;z.npv=n0;if(getenv("LN_IMGSTAT"))fprintf(stderr,"image: not %s\n",nm(G.sym));continue;}
  dir[nd].s=iwn(&z,G.sym);dir[nd++].at=(u32)b0;}
 Iw h={0};bput(&h.b,"LNI1",4);{u64 st=imgstamp();bput(&h.b,(const char*)&st,8);}iwb(&h,ent);iwu(&h,z.nn);for(u32 i=0;i<z.nn;i++){Nm*x=&vm->names[z.nx[i]];iwu(&h,x->n);bput(&h.b,x->s,x->n);}
 iwu(&h,nd);for(u32 i=0;i<nd;i++){iwu(&h,dir[i].s);iwu(&h,dir[i].at);}bput(&h.b,z.b.s?z.b.s:"",z.b.n);
 if(nat)for(u32 i=0;i<z.npv;i++){Proto*p=z.pv[i];int lo=0,hi=m,at=-1;if(compilable(p))while(lo<hi){int md=(lo+hi)/2,c=memcmp(digest(ps[md]),digest(p),32);if(!c){at=md;break;}if(c<0)lo=md+1;else hi=md;}if(at<0)bs(nat,"0,");else bfmt(nat,"fn%d,",at);}
 if(getenv("LN_IMGSTAT"))fprintf(stderr,"image: %u built-ins, %u functions, %zu bytes\n",nd,z.npv,h.b.n);
 free(z.b.s);free(z.ni);free(z.nx);free(z.pv);free(dir);return h.b;}
// ───── Compiled code
// A proto's bytecode as one C function. Numbers whose kind is known live in C locals, unboxed; every other value lives in
// its register, as in the VM. Whatever the C does not handle it leaves before doing it: registers are written back and the
// interpreter goes on from that instruction. So effects and errors are the interpreter's alone.
// The code is versioned by what is known: x is an int here, a float there.
LN_PR_DECL(Frame)
#define LN_PR_CHK(f) _Static_assert(offsetof(Proto,f)==offsetof(Pr,f),"Proto." #f " layout mismatch with Pr")
LN_PR_CHK(code);LN_PR_CHK(k);LN_PR_CHK(nreg);LN_PR_CHK(npar);LN_PR_CHK(rest);LN_PR_CHK(ncap);LN_PR_CHK(ncode);LN_PR_CHK(nk);LN_PR_CHK(self);LN_PR_CHK(name);LN_PR_CHK(own);LN_PR_CHK(sig);LN_PR_CHK(id);LN_PR_CHK(need0);LN_PR_CHK(dig);LN_PR_CHK(nat);
#undef LN_PR_CHK
static void rt_take(V*r,const void*i);static bool rt_callnat(V*q,int n);static void*rt_vprep(V f,V*q,int n);static bool rt_apply(V*q,int n);static void*rt_tail(V*r,V*q,int n,void*fs,const void*ip,int ap);static V rt_getw(V m,const V*w,int n,V d);static V rt_massocw(V m,const V*w,int n,V v);static V rt_conjw(V m,const V*w,int n);static V rt_clos(void*p,V*a,int n);static V rt_vec(V*a,int n);
static V rt_call(void*t,V*a,int n){return ncall(t,a,n);}static i64 rt_count(V v){return countv(v);}static i64 countve(V v);static i64 rt_counte(V v){return countve(v);}static void rt_free(void*o){freeobj(o);}
static V rt_massoc(V m,V k,V v){if(ISSET(m))err("assoc: a set takes conj, not assoc");if(IS(m,T_MAP)&&OBJ(m)->rc==1)return PTR(mput(MAP(m),k,v));return mset(m,k,v);} /* m a map; all owned */
static const Rt*rt_cur(void){return &vm->rt;}
#ifdef LN_AOT
Rt ln_aot_rt;
#endif
static void rt_init(void){if(vm->rt.flo)return;vm->rt=(Rt){flo,rt_free,arith_d,lt_d,le_d,eq_d,nthv,getv,rt_count,rt_call,rt_clos,rt_vec,rt_take,rt_callnat,(void*)&vm->cur,(void*)&vm->gl,vm->stk_end,vm->fr_end,&vm->cstack,mkstr,mkint,err,impure,rt_massoc,&vm->rt_top,&vm->rt_topf,rt_counte,&vm->bootv,&vm->gsbad,rt_vprep,rt_apply,rt_tail,rt_getw,rt_massocw,rt_conjw};
#ifdef LN_AOT
 ln_aot_rt=vm->rt; /* a built program has one VM: its code reads the table at this fixed place, not from the argument each function is passed (that pointer, live through every function, costs 3-12%) */
#endif
}
/* (get m k) for a map or set m and a key that is n ints compiled code has not made a vector of ('W'): the key is a vector on the C
   stack for as long as the search takes. getv hashes it and compares it and keeps nothing of it. */
typedef struct{Obj o;V d[4];}Wk;static inline Wk wkey(const V*w,int n){Wk k;k.o=(Obj){IMMORTAL,T_VEC,0,0,(u32)n,(u32)n};for(int i=0;i<n;i++)k.d[i]=w[i];return k;}
static inline u64 whash(const V*w,int n){u64 h=0x1357;for(int i=0;i<n;i++){u64 x=mix(w[i]^0x9e3779b97f4a7c15ull);h=mix(h*31+(x?x:1));}return h?h:1;} /* what vhash_ gives the vector */
static inline bool weq(V k,const V*w,int n){if(LIKELY(IS(k,T_VEC)&&OBJ(k)->n==(u32)n)){int i=0;while(i<n&&VEC(k)->d[i]==w[i])i++;if(i==n)return true;}Wk t=wkey(w,n);return veq(k,PTR(&t));} /* the same hash and not the same words: rare, and veq's to say */
static inline Ent*wfind(Map*m,u64 h,const V*w,int n){Ent*e=m->e;if(!m->lg){for(u32 i=0;i<m->o.n;i++,e++)if(e->h==h&&weq(e->k,w,n))return e;return 0;}
 for(e+=h>>(64-m->lg);e->h&&e->h<=h;e++)if(e->h==h&&weq(e->k,w,n))return e;return 0;}
static V rt_getw(V m,const V*w,int n,V d){if(IS(m,T_MAP)){Ent*e=wfind(MAP(m),whash(w,n),w,n);V r=d;if(e){r=e->v;vm->lastm=MAP(m);vm->laste=e;}inc(r);return r;}Wk k=wkey(w,n);return getv(m,PTR(&k),d);}
/* (assoc m k v) and (conj set k) for such a key: the vector is made only when it goes in. m and v owned, m a map or set (conjw: a flat set) */
static V rt_massocw(V m,const V*w,int n,V v){if(ISSET(m))err("assoc: a set takes conj, not assoc");
 if(IS(m,T_MAP)&&OBJ(m)->rc==1){Map*q=MAP(m);Ent*e=vm->laste;if(!(vm->lastm==q&&e<q->e+mslots(q->lg,q->o.n)&&e->h&&weq(e->k,w,n)))e=wfind(q,whash(w,n),w,n);if(e){hdrop(&q->o);V o=e->v;e->v=v;dec(o);return m;}}
 return mset(m,rt_vec((V*)(uintptr_t)w,n),v);}
static V rt_conjw(V m,const V*w,int n){if(wfind(MAP(m),whash(w,n),w,n))return m;V k=rt_vec((V*)(uintptr_t)w,n);inc(k);return mset(m,k,k);}
static V rt_clos(void*p,V*a,int n){Fn*f=(Fn*)mk(sizeof(Fn)+8ull*(u32)n,T_FN,(u32)n,0);f->p=p;for(int i=0;i<n;i++)f->cap[i]=a[i];return PTR(f);}
static V rt_vec(V*a,int n){Vec*v=mkvec((u32)n);memcpy(v->d,a,8ull*(u32)n);return PTR(v);}
static bool rt_callnat(V*q,int n){V f=q[0];if(ISV(f)||ISKW(f)||ISM(f)){enter_slow(q,n,f);return true;} /* a vector, keyword, map or set called: as the VM does it */
 if(!IS(f,T_NATIVE))return false;Native*t=(Native*)OBJ(f);if(n<t->lo||(t->hi>=0&&n>t->hi))return false;q[0]=ncall(t,q+1,n);OBJ(f)->rc--;return true;}
/* A function with & rest or several arities, called from compiled code with n arguments at q[1..n]: they are packed as the VM
   packs them, and the caller then enters its C as it enters any other. 0: no such function, no C, or a count the VM must refuse. */
static void*rt_vprep(V f,V*q,int n){Proto*p=FN(f)->p;if(p->sig>=0||!p->nat||(p->sig==-1?n<p->npar:!p->rest&&n>p->npar-1))return 0;return enter_slow(q,n,f);}
/* apply in compiled code, when what is applied is a native or a collection: the answer is in q[0]. A function is the VM's. */
static bool rt_apply(V*q,int n){V f=q[0];if(!IS(f,T_NATIVE)&&!ISV(f)&&!ISKW(f)&&!ISM(f))return false;n=spread(q,n);if(q+n+8>vm->rt_top)vm->rt_top=q+n+8;enter_slow(q,n,f);vm->xn=0;return true;}
/* A function called last from compiled code (ap: applied, its last argument spread first), as the VM's TCALL has it: the function
   and its n arguments at q move down to the frame's own registers, and the answer is the proto whose C the caller then runs in
   its own place. 0: not for here (no function, no C, a count the VM must refuse), nothing touched. 1, an apply only: the call was
   made another way and q[0] has its value. */
static void*rt_tail(V*r,V*q,int n,void*fs,const void*ip,int ap){V f=q[0];if(!IS(f,T_FN))return 0;Proto*p=FN(f)->p;if(!p->nat)return 0;
 if(ap){n=spread(q,n);if(q+n+8>vm->rt_top)vm->rt_top=q+n+8;if(p->sig!=n){p=enter_slow(q,n,f);vm->xn=0;if(!p)return (void*)1;n=p->npar+p->rest;}vm->xn=0;}
 else if(p->sig!=n){if(p->sig>=0||(p->sig==-1?n<p->npar:!p->rest&&n>p->npar-1))return 0;p=enter_slow(q,n,f);n=p->npar+p->rest;}
 if(UN(r+p->nreg+600>vm->stk_end||(Frame*)fs+4>vm->fr_end))err("stack overflow");
 if(!p->ncap)OBJ(f)->rc--;dec(r[0]);r[0]=p->ncap?f:0;for(int i=1;i<=n;i++)r[i]=q[i];vm->tcs[(Frame*)fs-vm->frs]=(struct Tc){ip,p->k};return p;}
static void rt_take(V*r,const void*i){const Ins*ip=i;V m=B,k=C,x=NIL;
 if(ISM(m)){u64 h=vhash(k);if(IS(m,T_MAP)&&OBJ(m)->rc==1){hdrop(OBJ(m));Ent*e=mfind(MAP(m),h,k);if(e){x=e->v;e->v=HOLE;}}
  else if(mget(m,h,k)!=TOMB){bool had;inc(k);V*s=mslot(&m,h,k,&had);B=m;x=*s;*s=HOLE;}}
 else if(ISV(m)){if(ISINT(k)&&IVAL(k)==OBJ(m)->n)m=vpush(flatown(m),NIL);if(!ISINT(k)||IVAL(k)<0||IVAL(k)>=OBJ(m)->n)err("update: index out of range");V*s=vslot(&m,(u32)IVAL(k));B=m;x=*s;*s=HOLE;}
 else if(m!=NIL)err("update: not a collection");A=x;}
                     // protos made since the last attach, waiting for code
static void natattach(Proto*p){const u64*d=fkey(p);for(int i=vm->naots;i--;){int lo=0,hi=vm->aots[i]->n;while(lo<hi){int m=(lo+hi)/2;const struct LnAotE*e=&vm->aots[i]->e[m];if(e->k[0]==d[0]&&e->k[1]==d[1]){p->nat=e->f;return;}if(e->k[0]<d[0]||(e->k[0]==d[0]&&e->k[1]<d[1]))lo=m+1;else hi=m;}}}
static bool compilable(Proto*p);
static void natadd(Proto*p){if(nnp==cnp){cnp=cnp?cnp*2:64;nps=realloc(nps,sizeof*nps*(size_t)cnp);}nps[nnp++]=p;if(vm->naots){natattach(p);if(compilable(p)){vm->natn++;vm->nathit+=p->nat!=0;if(!p->nat&&vm->natstat>1)fprintf(stderr,"native: none for %s\n",p->name==NIL?"fn":nm(p->name));}}}
static void natload(const struct LnAot*a){rt_init();if(a->abi!=LN_ABI)err("compiled code is for another version");if(vm->naots==64)err("too many compiled modules");vm->aots[vm->naots++]=a;}
typedef struct{u8 t[256],s[256];u8 ck;}Ctx; /* ck: the copies that start at the next instruction have been checked (echeck); 2: those its branch leads to */typedef struct{int pc;Ctx c;bool done;}Ver;
typedef struct{Buf*b;Proto*p;Ver*v;int nv,cv;bool*join;Set*own;Proto**all;int nall;bool budget;int hpc;}Em;
#define EM(...) bfmt(e->b,__VA_ARGS__)
static void bfmt(Buf*b,const char*f,...){char t[900];va_list a;va_start(a,f);int n=vsnprintf(t,sizeof t,f,a);va_end(a);if(n>=(int)sizeof t)err("compile: line too long");bput(b,t,(size_t)n);}
static void cnorm(Em*e,int pc,Ctx*c){for(int i=0;i<256;i++){if(c->t[i]&&!has(&e->own[pc],i))c->t[i]=0;if(c->t[i]!='A'&&c->t[i]!='W')c->s[i]=0;}}
static void espill(Em*e,int r,Ctx*c){if(c->t[r]=='I')EM("r[%d]=i_%d;",r,r);else if(c->t[r]=='F')EM("r[%d]=R->flo(f_%d);",r,r);else if(c->t[r]=='U'||c->t[r]=='K')EM("r[%d]=u_%d;",r,r);else if(c->t[r]=='W')EM("r[%d]=R->vec(w_%d,%d);",r,r,c->s[r]);else if(c->t[r]=='A'){int s=c->s[r];if(c->t[s]=='U')espill(e,s,c);EM("r[%d]=r[%d];inc(r[%d]);",r,s,r);}c->t[r]=0;}
static int version(Em*e,int pc,const Ctx*c){for(int i=0;i<e->nv;i++)if(e->v[i].pc==pc&&!memcmp(&e->v[i].c,c,sizeof*c))return i;
 if(e->nv==e->cv){e->cv=e->cv?e->cv*2:32;e->v=realloc(e->v,sizeof(Ver)*(size_t)e->cv);}e->v[e->nv]=(Ver){pc,*c,false};return e->nv++;}
static bool samevecs(const Ctx*x,const Ctx*y){for(int i=0;i<256;i++)if((x->t[i]=='U')!=(y->t[i]=='U'))return false;return true;}
/* at a join, at most 4 versions per set of 'U' registers: past that, numbers are spilled (and then the vectors, if the
   join is crowded anyway) */
static void ego(Em*e,int pc,Ctx c,bool edge){cnorm(e,pc,&c);if(c.ck)c.ck=pc==e->hpc?2:gsfb(e->p,pc,0)>=0; /* 2: the same branch again, with a type learnt */if(edge){int n=0,all=0;bool hit=false;for(int i=0;i<e->nv;i++)if(e->v[i].pc==pc){all++;if(samevecs(&e->v[i].c,&c))n++;hit|=!memcmp(&e->v[i].c,&c,sizeof c);}
  if(!hit&&(n>=4||all>=12))for(int i=0;i<256;i++)if(c.t[i]!='U'||all>=12)espill(e,i,&c);}
 EM("goto L%d;}\n",version(e,pc,&c));}   // closes the block it was opened in
static void eexit(Em*e,int pc,Ctx c){cnorm(e,pc,&c);EM("{");for(int i=0;i<256;i++)espill(e,i,&c);EM("return leave(code+%d,r,fs,K);}",pc);}
// Something may raise here: give every register the frame owns a value that can be dropped, and say where we are.
static void esee(Em*e,int pc,const Ctx*c){for(int i=0;i<256;i++)if(c->t[i]&&has(&e->own[pc],i)){if(c->t[i]=='I')EM("r[%d]=i_%d;",i,i);else if(c->t[i]=='U'||c->t[i]=='K')EM("r[%d]=u_%d;",i,i);else EM("r[%d]=0;",i);}EM("at(code+%d,r,fs,K);",pc);}
static const char*evl(const Ctx*c,int r,char*t){if(c->t[r]=='I')sprintf(t,"((V)i_%d)",r);else if(c->t[r]=='F')sprintf(t,"R->flo(f_%d)",r);else if(c->t[r]=='U'||c->t[r]=='K')sprintf(t,"u_%d",r);else sprintf(t,"r[%d]",r);return t;}
/* 'U': a flat vector only this register holds (rc 1), kept in the C local uN. Made where assoc or conj found one in
   place; assoc, conj, nth and count then need only the index checks. Every other reader gets it spilled to r[N]. */
static int ureads(const Ins*q,int*rs){int n=0;switch(q->op){
 case OP_ENTER:case OP_QSET:case OP_QGET:case OP_LOADK:case OP_LOADV:case OP_CAP:case OP_GET_G:case OP_JMP:case OP_HALT:return 0;
 case OP_MOV:case OP_COPY:case OP_ADDI:case OP_MULI:ARI3I:case OP_NTHI:case OP_GETI:case OP_COUNT:rs[n++]=q->b;return n;
 case OP_DROP:case OP_JF:case OP_RET:case OP_JNLTI:case OP_JNLEI:case OP_JNGTI:case OP_JNGEI:case OP_JNVEC:case OP_JNEQI:rs[n++]=q->a;return n;
 case OP_ADD:case OP_SUB:case OP_MUL:ARI3:case OP_LT:case OP_LE:case OP_EQ:case OP_NTH:case OP_GET:case OP_TAKE:rs[n++]=q->b;rs[n++]=q->c;return n;
 case OP_JNLT:case OP_JNLE:case OP_JNEQ:rs[n++]=q->a;rs[n++]=q->b;return n;
 case OP_CALL:case OP_CALLG:case OP_TCALL:case OP_TCALLG:for(int j=0;j<=q->c;j++)rs[n++]=q->a+j;return n;
 case OP_CLOS:case OP_MKVEC:case OP_NATIVE:for(int j=0;j<q->c;j++)rs[n++]=q->b+j;return n;
 default:return -1;}}
/* 'K': an immediate value (nil, a boolean, a keyword) kept in uN; nothing to count. */
static bool uaware(Proto*p,const Ins*q,int r,char k){switch(q->op){case OP_MOV:case OP_DROP:case OP_RET:return true;case OP_NTHI:case OP_COUNT:return k=='U';case OP_NTH:return k=='U'&&r==q->b&&r!=q->c;
 case OP_NATIVE:{const char*s=((Native*)OBJ(p->k[q->k]))->name;bool as=q->c==3&&!strcmp(s,"assoc"),cj=q->c==2&&!strcmp(s,"conj");
  if(k=='U')return r==q->b&&(as||cj);return (as&&r==q->b+2)||(cj&&r==q->b+1);}default:return false;}}
/* 'W': a vector of up to 4 ints written out here ([(+ x dx) (+ y dy)]) and not made yet: its items are in the C local wN, s[N] is
   how many. The ops below read it there, an item read is an int at once, and a vector only taken apart is never made; before any
   other op, and wherever the code leaves, it is made (espill). Ints only, so there is nothing to drop when an error unwinds. */
static bool waware(Proto*p,const Ins*q,int r,int n);
/* A copy of one: unmade too only when the next op to read the copy reads it unmade. Otherwise two vectors would be made where the
   program has one (a key looked up and then stored: the vector is made once and counted twice). */
static bool wcopy(Proto*p,const Ins*q,int n){int rs[260];for(const Ins*i=q+1;i<p->code+p->ncode&&i<q+12;i++){int m=ureads(i,rs);if(m<0)return false;
  for(int j=0;j<m;j++)if(rs[j]==q->a)return i->op==OP_MOV||(i->op==OP_COPY?wcopy(p,i,n):waware(p,i,q->a,n)&&!(i->op==OP_NATIVE&&*((Native*)OBJ(p->k[i->k]))->name!='g')); /* not a copy that is stored: what is stored twice is one vector */
  switch(i->op){case OP_JMP:case OP_HALT:case OP_JF:case OP_RET:case OP_JNLTI:case OP_JNLEI:case OP_JNGTI:case OP_JNGEI:case OP_JNVEC:case OP_JNEQI:case OP_JNLT:case OP_JNLE:case OP_JNEQ:return false;default:;}}return false;}
static bool waware(Proto*p,const Ins*q,int r,int n){switch(q->op){ /* GET, get, a call with one argument: the key of a map or set (R->getw) */case OP_MOV:case OP_DROP:return true;case OP_COPY:return wcopy(p,q,n);case OP_COUNT:case OP_GETI:return r==q->b;case OP_NTHI:return r==q->b&&q->k<n;case OP_JNVEC:return r==q->a;case OP_GET:return r==q->c&&r!=q->b;case OP_CALL:case OP_CALLG:case OP_TCALL:return q->c==1&&r==q->a+1;
 case OP_NATIVE:{const char*s=((Native*)OBJ(p->k[q->k]))->name;return r==q->b+1&&(((q->c==2||q->c==3)&&!strcmp(s,"get"))||(q->c==3&&!strcmp(s,"assoc"))||(q->c==2&&!strcmp(s,"conj")));}default:return false;}}
static const char*edb(const Ctx*c,int r,char*t){if(c->t[r]=='I')sprintf(t,"(double)(i_%d>>3)",r);else sprintf(t,"f_%d",r);return t;}
// Learn which kind of number r is, and go on in the version that knows.
static void elearn(Em*e,int pc,int r,const Ctx*c);static void elearni(Em*e,int pc,int r,const Ctx*c){Ctx x=*c;x.t[r]='I';EM("if(ISINT(r[%d])){i_%d=(i64)r[%d];",r,r,r);ego(e,pc,x,false);eexit(e,pc,*c);EM("\n");} /* ints only: a bit op on anything else is the VM's to run */
static void elearn(Em*e,int pc,int r,const Ctx*c){if(e->nv>40){elearni(e,pc,r,c);return;} /* many versions already: floats go back to the VM */Ctx x=*c;x.t[r]='I';EM("if(ISINT(r[%d])){i_%d=(i64)r[%d];",r,r,r);ego(e,pc,x,false);x.t[r]='F';EM("if(ISFLO(r[%d])){f_%d=unflo(r[%d]);",r,r,r);ego(e,pc,x,false);eexit(e,pc,*c);EM("\n");}
static const char*cc2[]={"<","<=","=="};
// a two-way test: leaves the truth in t. kind 0 lt 1 le 2 eq. A register or (b<0) the int k. Returns false when the block ended.
static bool etest(Em*e,int pc,Ctx*c,int kind,int a,int b,i64 k,int fl){char t1[40],t2[40];char ta=c->t[a],tb=b<0?'I':c->t[b];
 if(kind==2){if(ta=='I'&&tb=='I'){if(b<0&&fl&2)EM("t=0;");else if(b<0)EM("t=i_%d==%lldll;",a,(long long)k*8);else EM("t=i_%d==i_%d;",a,b);return true;}
  if((!ta&&tb=='I'&&!(b<0&&fl&2))||(ta=='I'&&!tb)){int u=ta?b:a;EM("{V x=r[%d];if(UN(ISEXPR(x))){",u);eexit(e,pc,*c);if(ta)EM("}t=x==(V)i_%d;",a);else if(b<0)EM("}t=x==(V)%lldll;",(long long)k*8);else EM("}t=x==(V)i_%d;",b);if(fl&(ta?2:1))EM("dec(x);");EM("}");return true;} /* an int equals only itself: same() need not be asked, and the C compiler need not guess what y is */
  EM("{V x=%s,y=",evl(c,a,t1));if(b<0)EM("(V)%lldll",(long long)(fl&2?k:k*8));else EM("%s",evl(c,b,t2));EM(";if(UN(ISEXPR(x)||ISEXPR(y))){");if(ta=='F')EM("dec(x);");if(tb=='F')EM("dec(y);");eexit(e,pc,*c);EM("}t=same(x,y);");if((fl&1&&!ta)||ta=='F')EM("dec(x);");if((b>=0&&fl&2&&!tb)||tb=='F')EM("dec(y);");EM("}");return true;}
 if(ta=='I'&&tb=='I'){if(b<0)EM("t=i_%d%s%lldll;",a,cc2[kind],(long long)k*8);else EM("t=i_%d%si_%d;",a,cc2[kind],b);return true;}
 if(ta=='F'&&tb=='F'){EM("t=f_%d%sf_%d;",a,cc2[kind],b);return true;}
 if(!e->budget){if(!ta){elearn(e,pc,a,c);return false;}if(!tb){elearn(e,pc,b,c);return false;}}
 EM("{V x=%s,y=",evl(c,a,t1));if(b<0)EM("(V)%lldll",(long long)k*8);else EM("%s",evl(c,b,t2));EM(";if(!((x|y)&7))t=(i64)x%s(i64)y;else if(!(ISNUM(x)&&ISNUM(y)))",cc2[kind]);if(ta=='F'||tb=='F')EM("{t=0;if(ISPTR(x)&&%d)dec(x);if(ISPTR(y)&&%d)dec(y);",ta=='F',tb=='F'),eexit(e,pc,*c),EM("}");else eexit(e,pc,*c);
 EM("else t=R->%s(x,y,%d);}",kind?"le_d":"lt_d",(ta=='F'?1:ta?0:fl&1)|(tb=='F'?2:tb?0:fl&2));return true;}
/* (get m k): a flat vector and an int in range are read here; the rest is getv's. dm, dk: m and k are consumed. */
static void eget(Em*e,int pc,Ctx*c,int a,int m,int k,bool dm,bool dk){
 bool aa=c->t[m]=='A';int sm=aa?c->s[m]:m;if(aa)dm=false;espill(e,sm,c);
 if(c->t[k]=='W'){EM("{V m=r[%d],x;if(LIKELY(ISPTR(m)&&(OB(m)->type==%d||OB(m)->type==%d)))x=R->getw(m,w_%d,%d,NIL);else{",sm,T_MAP,T_OMAP,k,c->s[k]);esee(e,pc,c);EM("V k=r[%d]=R->vec(w_%d,%d);x=ln_getv(m,k,NIL);r[%d]=0;dec(k);}",k,k,c->s[k],k);if(dm)EM("dec(m);");EM("r[%d]=x;}",a);if(aa)c->t[m]=0;if(dk)c->t[k]=0;c->t[a]=0;return;} /* a key not made: sought as it is in a map or set; for anything else it is made, for getv to refuse or to look up */
 bool ki=c->t[k]=='I';if(!ki)espill(e,k,c);EM("{V m=r[%d],x;",sm);
 if(ki)EM("if(ISVEC(m)&&(u64)(i_%d>>3)<OB(m)->n){x=((V*)(OB(m)+1))[i_%d>>3];inc(x);}else{",k,k);else EM("V k=r[%d];if(ISVEC(m)&&ISINT(k)&&(u64)((i64)k>>3)<OB(m)->n){x=((V*)(OB(m)+1))[(i64)k>>3];inc(x);}else{",k);
 if(ki)EM("if(ISPTR(m)&&OB(m)->type==%d&&((LnMap*)OB(m))->lg){LnEnt*q=ln_mfi(m,(V)i_%d);x=q?q->v:NIL;inc(x);}else{",T_MAP,k);
 esee(e,pc,c);if(ki)EM("x=ln_getv(m,(V)i_%d,NIL);}}",k);else EM("x=ln_getv(m,k,NIL);}");if(dm)EM("dec(m);");if(dk&&!ki)EM("dec(k);");EM("r[%d]=x;}",a);if(aa)c->t[m]=0;if(dk)c->t[k]=0;c->t[a]=0;}
static void enative(Em*e,int pc,Ctx*c,const Ins*q,bool*ended){Native*t=(Native*)OBJ(e->p->k[q->k]);int b=q->b,n=q->c,a=q->a;const char*s=t->name;char x1[40],x2[40];
 int bit=n>=2&&!strncmp(s,"bit-",4)?(!strcmp(s+4,"and")?1:!strcmp(s+4,"or")?2:!strcmp(s+4,"xor")?3:n>2?0:!strcmp(s+4,"shift-right")?4:!strcmp(s+4,"shift-left")?5:0):0;
 if(bit>=1&&bit<=3&&n>2){if(!e->budget)for(int i=0;i<n;i++)if(!c->t[b+i]){elearni(e,pc,b+i,c);*ended=true;return;}
  bool all=true;for(int i=0;i<n;i++)all&=c->t[b+i]=='I';
  if(all){EM("i_%d=i_%d",a,b);for(int i=1;i<n;i++)EM("%si_%d",bit==1?"&":bit==2?"|":"^",b+i);EM(";");for(int i=0;i<n;i++)c->t[b+i]=0;c->t[a]='I';return;}}
 bool two=n==2&&(bit||!strcmp(s,"quot")||!strcmp(s,"rem")||!strcmp(s,"mod")||!strcmp(s,"/")||!strcmp(s,"min")||!strcmp(s,"max")),one=n==1&&!strcmp(s,"sqrt");
 if((two||one)&&!e->budget){for(int i=0;i<n;i++)if(!c->t[b+i]){(bit?elearni:elearn)(e,pc,b+i,c);*ended=true;return;}}
 char u=n>0?c->t[b]:0,w=n>1?c->t[b+1]:0;
 if(two&&u&&w){bool ii=u=='I'&&w=='I',ff=u=='F'&&w=='F';
  if(!strcmp(s,"/")){EM("f_%d=%s/%s;",a,edb(c,b,x1),edb(c,b+1,x2));c->t[b]=c->t[b+1]=0;c->t[a]='F';return;}
  if(bit&&ii){if(bit<=3)EM("i_%d=i_%d%si_%d;",a,b,bit==1?"&":bit==2?"|":"^",b+1); /* tagged ints: the tag bits are 0, so and/or/xor work on them as they are */
   else{EM("{i64 x=i_%d>>3,y=i_%d>>3;if(UN(y<0%s))",b,b+1,bit==5?"||y>62":"");eexit(e,pc,*c);
    if(bit==4)EM("i_%d=(y>62?(x<0?-1:0):x>>y)*8;}",a);else{EM("i64 z=(i64)((u64)x<<y);if(UN(x&&(z>>y!=x||z>%lldll||z<%lldll)))",(long long)INTMAX61,(long long)INTMIN61);eexit(e,pc,*c);EM("i_%d=z*8;}",a);}}
   c->t[b]=c->t[b+1]=0;c->t[a]='I';return;}
  if(ii&&(*s=='q'||*s=='r'||!strcmp(s,"mod"))){EM("{i64 x=i_%d>>3,y=i_%d>>3;if(UN(!y||y==-1))",b,b+1);eexit(e,pc,*c);EM("i_%d=",a);if(*s=='q')EM("(x/y)*8;}");else if(*s=='r')EM("(x%%y)*8;}");else EM("({i64 m=x%%y;(m&&(m<0)!=(y<0)?m+y:m)*8;});}");c->t[b]=c->t[b+1]=0;c->t[a]='I';return;}
  if((ii||ff)&&*s=='m'&&s[1]!='o'){char k=ii?'i':'f';if(ff){EM("if(f_%d!=f_%d||f_%d!=f_%d)",b,b,b+1,b+1);eexit(e,pc,*c);}EM("%c_%d=%c_%d%s%c_%d?%c_%d:%c_%d;",k,a,k,b+1,s[1]=='i'?"<":">",k,b,k,b+1,k,b);c->t[b]=c->t[b+1]=0;c->t[a]=ii?'I':'F';return;}}
 if(one&&u){EM("f_%d=__builtin_sqrt(%s);",a,edb(c,b,x1));c->t[b]=0;c->t[a]='F';return;}
 if(n==1&&!strcmp(s,"not")){if(u)EM("r[%d]=FALSE;",a);else EM("{V x=r[%d];r[%d]=BOOL(FALSY(x));dec(x);}",b,a);c->t[b]=0;c->t[a]=0;return;}
 if(n==2&&!strcmp(s,"get")&&b+1!=a){eget(e,pc,c,a,b,b+1,true,true);return;}
 /* (< a b c ...) on ints: the chain, with no call */
 {const char*o=n>=3&&n<=8?!strcmp(s,"<")?"<":!strcmp(s,"<=")?"<=":!strcmp(s,">")?">":!strcmp(s,">=")?">=":0:0;
  if(o){if(!e->budget)for(int i=0;i<n;i++)if(!c->t[b+i]){elearn(e,pc,b+i,c);*ended=true;return;}
   bool all=true;for(int i=0;i<n;i++)all&=c->t[b+i]=='I';
   if(all){EM("r[%d]=BOOL(",a);for(int i=0;i+1<n;i++)EM("%si_%d%si_%d",i?"&&":"",b+i,o,b+i+1);EM(");");for(int i=0;i<n;i++)c->t[b+i]=0;c->t[a]=0;return;}}}
 /* assoc and conj in place: nothing can raise there, so where we are is written down only on the way to the call. When
    it worked, the result is a vector only that register holds: 'U', and the next assoc or conj on it checks less. */
 /* a key not made: made only if it goes in (R->massocw, R->conjw), or for a vector to refuse or take */
 if(w=='W'&&n==3&&!strcmp(s,"assoc")){for(int i=0;i<3;i+=2)espill(e,b+i,c);esee(e,pc,c);EM("{V v=r[%d];if(LIKELY(ISPTR(v)&&(OB(v)->type==%d||OB(v)->type==%d)))r[%d]=R->massocw(v,w_%d,%d,r[%d]);else{r[%d]=R->vec(w_%d,%d);*R->top=r+%d;*R->topf=fs;r[%d]=R->ncall((void*)(K[%d]-2),r+%d,3);}}",b,T_MAP,T_OMAP,a,b+1,c->s[b+1],b+2,b+1,b+1,c->s[b+1],e->p->nreg,a,q->k,b);c->t[b+1]=0;c->t[a]=0;return;}
 if(w=='W'&&n==2&&!strcmp(s,"conj")){if(u!='U'){espill(e,b,c);u=0;EM("if(ISPTR(r[%d])&&OB(r[%d])->type==%d&&OB(r[%d])->flag==1){",b,b,T_MAP,b);esee(e,pc,c);EM("r[%d]=R->conjw(r[%d],w_%d,%d);",a,b,b+1,c->s[b+1]);Ctx x=*c;x.t[b]=x.t[b+1]=x.t[a]=0;ego(e,pc+1,x,false);}espill(e,b+1,c);w=0;}
 if(n==3&&!strcmp(s,"assoc")&&(!u||u=='U')&&w!='F'&&w!='U'&&w!='K'){char vx[40],ix[40];const char*val=evl(c,b+2,x2);sprintf(vx,u=='U'?"u_%d":"r[%d]",b);sprintf(ix,w=='I'?"i_%d":"r[%d]",b+1);
  EM("{V v=%s;i64 j=(i64)%s>>3;if(LIKELY(%s%s(u64)j<OB(v)->n)){V*sl=(V*)(OB(v)+1)+j;V o=*sl;*sl=%s;dec(o);u_%d=v;",vx,ix,u=='U'?"":"ISVEC(v)&&OB(v)->rc==1&&!(OB(v)->pad&0x8000)&&",w=='I'?"":"ISINT(r[%d])&&"[0]?(sprintf(x1,"ISINT(r[%d])&&",b+1),x1):"",val,a);
  {Ctx x=*c;x.t[b]=x.t[b+1]=x.t[b+2]=0;x.t[a]='U';ego(e,pc+1,x,false);}
  /* a map only this register holds, with the int key in it: the value is replaced here, as ln_massoc would */
  if(!u&&(w=='I'||!w)&&c->t[b+2]!='A'&&c->t[b+2]!='W'){char kx[40];sprintf(kx,w=='I'?"(V)i_%d":"r[%d]",b+1);if(!w)sprintf(x1,"ISINT(r[%d])&&",b+1);
   EM("{LnEnt*q;if(LIKELY(%sISPTR(v)&&OB(v)->type==%d&&OB(v)->rc==1&&!OB(v)->flag&&!(OB(v)->pad&0x8000)&&((LnMap*)OB(v))->lg&&(q=ln_mfi(v,%s)))){V o=q->v;q->v=%s;dec(o);r[%d]=v;",w?"":x1,T_MAP,kx,val,a);
   {Ctx x=*c;x.t[b]=x.t[b+1]=x.t[b+2]=0;x.t[a]=0;ego(e,pc+1,x,false);}EM("}");}
  for(int i=0;i<n;i++)espill(e,b+i,c);esee(e,pc,c);EM("if(ISPTR(v)&&(OB(v)->type==%d||OB(v)->type==%d))r[%d]=ln_massoc(v,r[%d],r[%d]);else{*R->top=r+%d;*R->topf=fs;r[%d]=R->ncall((void*)(K[%d]-2),r+%d,%d);}}",T_MAP,T_OMAP,a,b+1,b+2,e->p->nreg,a,q->k,b,n);c->t[a]=0;return;}
 if(n==2&&!strcmp(s,"conj")&&(!u||u=='U')&&w!='U'){char vx[40];const char*val=evl(c,b+1,x2);sprintf(vx,u=='U'?"u_%d":"r[%d]",b);
  EM("{V v=%s;if(LIKELY(%sOB(v)->n<OB(v)->cap)){((V*)(OB(v)+1))[OB(v)->n++]=%s;u_%d=v;",vx,u=='U'?"":"ISVEC(v)&&OB(v)->rc==1&&!(OB(v)->pad&0x8000)&&",val,a);
  {Ctx x=*c;x.t[b]=x.t[b+1]=0;x.t[a]='U';ego(e,pc+1,x,false);}
  for(int i=0;i<n;i++)espill(e,b+i,c);esee(e,pc,c);EM("*R->top=r+%d;*R->topf=fs;r[%d]=R->ncall((void*)(K[%d]-2),r+%d,%d);}",e->p->nreg,a,q->k,b,n);c->t[a]=0;return;}
 /* what destructuring and match ask of a flat vector, answered here; anything else is the native's */
 int cl=0;if(!u&&n<=2&&(n==1||w=='I'||!w)){const char*ix=w=='I'?"i_%d":"(i64)r[%d]";char i1[40];sprintf(i1,ix,b+1);
  if(n==2&&!strcmp(s,"%nth0")){EM("{V m=r[%d];if(LIKELY(ISVEC(m)&&%s(u64)(%s>>3)<OB(m)->n)){V x=((V*)(OB(m)+1))[%s>>3];inc(x);dec(m);r[%d]=x;}else{",b,w?"":(sprintf(x1,"ISINT(r[%d])&&",b+1),x1),i1,i1,a);cl=2;}
  else if(n==2&&w=='I'&&!strcmp(s,"%vis")){EM("{V m=r[%d];if(LIKELY(!ISPTR(m)||OB(m)->type==%d)){r[%d]=BOOL(ISPTR(m)&&(i64)OB(m)->n==i_%d>>3);dec(m);}else{",b,T_VEC,a,b+1);cl=2;}
  else if(n==1&&!strcmp(s,"vector?")){EM("{V m=r[%d];if(LIKELY(!ISPTR(m)||OB(m)->type==%d)){r[%d]=BOOL(ISPTR(m));dec(m);}else{",b,T_VEC,a);cl=2;}
  else if(n==1&&!strcmp(s,"entries")){EM("{V m=r[%d];if(LIKELY(ISVEC(m)))r[%d]=m;else{",b,a);cl=2;}}
 bool am=(n==2||n==3)&&!strcmp(s,"get")&&c->t[b]=='A';int bm=am?c->s[b]:b;if(am)espill(e,bm,c);
 if((n==2||n==3)&&c->t[b+1]=='W'&&!strcmp(s,"get")){int kn=c->s[b+1];if(!am)espill(e,b,c);if(n==3)espill(e,b+2,c);esee(e,pc,c);sprintf(x1,"r[%d]",b+2);const char*df=n==3?x1:"NIL"; /* a key not made: R->getw */
  EM("{V m=r[%d],x;if(LIKELY(ISPTR(m)&&(OB(m)->type==%d||OB(m)->type==%d)))x=R->getw(m,w_%d,%d,%s);else{V k=r[%d]=R->vec(w_%d,%d);x=ln_getv(m,k,%s);r[%d]=0;dec(k);}%s",bm,T_MAP,T_OMAP,b+1,kn,df,b+1,b+1,kn,df,b+1,am?"":"dec(m);");
  if(n==3)EM("dec(r[%d]);",b+2);EM("r[%d]=x;}",a);if(am)c->t[b]=0;c->t[b+1]=0;c->t[a]=0;return;}
  /* (get m k d) on a map with an int key: looked up here, with nothing spilled */
 if((n==2||n==3)&&!cl&&!strcmp(s,"get")&&c->t[b+1]=='I'&&(!c->t[b]||am)&&(n==2||!c->t[b+2]||c->t[b+2]=='I')){
  if(n==3)evl(c,b+2,x2);else strcpy(x2,"NIL");sprintf(x1,"r[%d]",bm);
  EM("{V m=%s;if(LIKELY(ISPTR(m)&&OB(m)->type==%d&&((LnMap*)OB(m))->lg)){LnEnt*q=ln_mfi(m,(V)i_%d);V x=q?q->v:%s;inc(x);",x1,T_MAP,b+1,x2);
  if(!am)EM("dec(m);");if(n==3&&!c->t[b+2])EM("dec(%s);",x2);EM("r[%d]=x;}else{",a);cl=2;}
 for(int i=am?1:0;i<n;i++)espill(e,b+i,c);
 esee(e,pc,c);
 if((n==2||n==3)&&!strcmp(s,"get")){sprintf(x1,"r[%d]",b+2);EM("{V x=ln_getv(r[%d],r[%d],%s);%sdec(r[%d]);",bm,b+1,n==3?x1:"NIL",am?"":(sprintf(x2,"dec(r[%d]);",b),x2),b+1);if(n==3)EM("dec(r[%d]);",b+2);EM("r[%d]=x;}",a);while(cl--)EM("}");if(am)c->t[b]=0;c->t[a]=0;return;}
 EM("*R->top=r+%d;*R->topf=fs;r[%d]=R->ncall((void*)(K[%d]-2),r+%d,%d);",e->p->nreg,a,q->k,b,n);while(cl--)EM("}");c->t[a]=0;}
/* 'A': register a is a copy of register s[a] that has not been counted yet: (v i) or (get m k) copies v/m only to read it,
   which needs no count. aok: an op between the COPY and that read that leaves both registers alone;
   before any other op the copy is made for real (espill). While it is not, r[a] is as an 'F' register: esee gives
   it a 0 to drop. */
static bool aok(const Ins*q,int a,int b){int x=q->a,y=q->b,z=q->c;switch(q->op){
 case OP_QSET:case OP_QGET:return true;case OP_LOADK:case OP_LOADV:case OP_GET_G:case OP_CAP:return x!=a&&x!=b;case OP_COPY:return x!=a&&x!=b&&y!=a;
 case OP_MOV:case OP_ADDI:case OP_MULI:ARI3I:case OP_NTHI:case OP_COUNT:return x!=a&&x!=b&&y!=a&&y!=b;
 case OP_ADD:case OP_SUB:case OP_MUL:ARI3:case OP_NTH:case OP_GET:return x!=a&&x!=b&&y!=a&&y!=b&&z!=a&&z!=b;
 case OP_NATIVE:return x!=a&&x!=b&&!(a>=y&&a<y+z)&&!(b>=y&&b<y+z);
 case OP_CALL:case OP_CALLG:return !(a>=x&&a<=x+z)&&!(b>=x&&b<=x+z);default:return false;}}
static bool acall(Proto*p,const Ins*q,int a){
 if((q->op==OP_CALL||q->op==OP_TCALL)&&q->a==a&&q->c==1)return true;
 if(q->op==OP_GET&&q->b==a&&q->c!=a&&(q->k&1))return true;
 if(q->op==OP_NATIVE&&(q->c==2||q->c==3)&&q->b==a&&!strcmp(((Native*)OBJ(p->k[q->k]))->name,"get"))return true;
 return false;}
static bool alias(Em*e,int pc){const Ins*q=e->p->code+pc;int a=q->a,b=q->b;if(a==b)return false;for(int k=pc+1;k<pc+24&&k<e->p->ncode&&!e->join[k];k++){if(acall(e->p,q+(k-pc),a))return true;if(!aok(q+(k-pc),a,b))break;}return false;}
/* (v i), (m k) and (:k m) with no call, as the VM's COLLCALL: the C variable f on r[a+1], the value to r[a]. f is
   owned, or borrowed (fl&1; fl&2: known to be a flat vector). Ends in "else ": the caller writes what happens otherwise,
   then one more "}". A key that is a pointer goes the usual way: hashing it may raise. */
static void ecoll(Em*e,Ctx*c,int a,int fl){const char*df=fl&1?"":"dec(f);",*iv=fl&2?"":"ISVEC(f)&&";if(c->t[a+1]!='I'&&c->t[a+1]!='W')espill(e,a+1,c);
 if(c->t[a+1]=='W')EM("if(ISPTR(f)&&(OB(f)->type==%d||OB(f)->type==%d)){V x=R->getw(f,w_%d,%d,NIL);%sr[%d]=x;}else{",T_MAP,T_OMAP,a+1,c->s[a+1],df,a); /* a key not made yet, sought as it is */
 else if(c->t[a+1]=='I')EM("if(%s(u64)(i_%d>>3)<OB(f)->n){V x=((V*)(OB(f)+1))[i_%d>>3];inc(x);%sr[%d]=x;}else{",iv,a+1,a+1,df,a);
 else EM("if(%sISINT(r[%d])&&(u64)((i64)r[%d]>>3)<OB(f)->n){V x=((V*)(OB(f)+1))[(i64)r[%d]>>3];inc(x);%sr[%d]=x;}else{",iv,a+1,a+1,a+1,df,a);
 espill(e,a+1,c);EM("V k=r[%d];if(!ISPTR(k)&&ISPTR(f)&&OB(f)->type==%d){V x=ln_getv(f,k,NIL);%sr[%d]=x;}else if(TAG(f)==3&&ISPTR(k)&&OB(k)->type==%d){V x=R->getv(k,f,NIL);dec(k);r[%d]=x;}else ",a+1,T_MAP,df,a,T_MAP,a);}
/* mod quot rem and the bit operations on two small ints x and y (as they are: times 8) into d; fail is what to do with anything
   the VM's instruction would hand to the native. nz: y is known not to be 0. */
static void ebin(Buf*b,int op,bool nz,bool tg,const char*d,const char*fail){switch(op){ /* nz: y is a constant, not 0; tg: divide the tagged words (see case 0) */
 case 0:if(!nz){bs(b,"if(UN(!y))");bs(b,fail);}bfmt(b,tg?"{i64 m=x%%y;%s=m&&(m^y)<0?m+y:m;}":"{i64 y_=y>>3,m=(x>>3)%%y_;%s=(m&&(m^y_)<0?m+y_:m)*8;}",d);break; /* the values are divided, as the VM does (a division takes longer the longer its operands); the tagged words only by a constant in the usual tier, where measured it was the faster (2017d15's loop: 157 against 176 ms), and in the fast tier the slower (338 against 396 ms) */
 case 1:bs(b,nz?"if(UN(x==(-9223372036854775807ll-1)))":"if(UN(!y||x==(-9223372036854775807ll-1)))");bs(b,fail);bfmt(b,tg?"%s=(x/y)*8;":"%s=((x>>3)/(y>>3))*8;",d);break;
 case 2:if(!nz){bs(b,"if(UN(!y))");bs(b,fail);}bfmt(b,tg?"%s=x%%y;":"%s=((x>>3)%%(y>>3))*8;",d);break;
 case 3:case 4:case 5:bfmt(b,"%s=x%sy;",d,op==3?"&":op==4?"|":"^");break;
 case 6:bs(b,"if(UN((u64)y>480||(i64)((u64)x<<(y>>3))>>(y>>3)!=x))");bs(b,fail);bfmt(b,"%s=(i64)((u64)x<<(y>>3));",d);break;
 case 7:bs(b,"if(UN((u64)y>480))");bs(b,fail);bfmt(b,"%s=(x>>(y>>3))&~7ll;",d);break;}}
static void eafter(Em*e,int pc,int a,const Ctx*c){Ctx x=*c;x.t[a]=0;EM("if(UN(v==GONE)){");for(int i=0;i<256;i++)if(x.t[i]&&has(&e->own[pc+1],i))espill(e,i,&x);EM("return GONE;}r[%d]=v;",a);}
/* A copy starts at pc: if a global it copied holds something else now, the VM goes on from the call behind it. Before a branch
   that leads straight to a copy the check is made early (at: the branch, where the VM then goes on), and Ctx.ck tells the copy
   so: a check inside one arm of a small if would keep the C compiler from turning the if into a select. */
static void echeck(Em*e,int pc,int at,Ctx c){Proto*p=e->p;for(int gi=-1;(gi=gsfb(p,pc,gi+1))>=0;){const Gsite*g=&p->gs[gi];EM("if(UN(*R->gsbad)&&(0");for(int k=0;k<g->n;k++)if(g->k[k]<0)EM("||GLOB(%d)!=BOOTV(%d)",g->g[k],g->g[k]);else EM("||GLOB(%d)!=K[%d]",g->g[k],g->k[k]);EM("))");eexit(e,at<0?g->fb:at,c);EM("\n");}}
static void eblock(Em*e,int vi){int pc=e->v[vi].pc;Ctx c=e->v[vi].c;Proto*p=e->p;e->v[vi].done=true;EM("L%d:;",vi);bool first=true;char t1[40],t2[40];
 for(;;){if(!first&&(e->join[pc])){EM("{");ego(e,pc,c,true);return;}first=false;cnorm(e,pc,&c);{bool skip=c.ck==1,hd=c.ck==2;c.ck=0;const Ins*q0=p->code+pc;int o0=q0->op;if(!skip)echeck(e,pc,-1,c);
   if(p->ngs&&(o0==OP_JF||(o0>=OP_JNLT&&o0<=OP_JNEQI))){int nx=pc+(o0>=OP_JNLTI&&o0<=OP_JNEQI?2:1),tg=pc+q0->k;bool h=gsfb(p,nx,0)>=0||gsfb(p,tg,0)>=0;if(h){if(!hd){echeck(e,nx,pc,c);if(tg!=nx)echeck(e,tg,pc,c);}c.ck=1;e->hpc=pc;}}}e->budget=e->nv>400; /* past 40 versions, learning is ints only (one version each), so it stays linear */const Ins*q=p->code+pc;int a=q->a,b=q->b,cc=q->c;
  bool al=q->op==OP_COPY&&(!c.t[b]||c.t[b]=='U')&&alias(e,pc);for(int i=0;i<256;i++)if(c.t[i]=='A'&&!acall(p,q,i)&&!aok(q,i,c.s[i]))espill(e,i,&c);
  {int rs[260],n=ureads(q,rs);if(n<0){for(int i=0;i<256;i++)if(c.t[i]=='U'||c.t[i]=='K'||c.t[i]=='W')espill(e,i,&c);}else for(int i=0;i<n;i++)if(rs[i]<256&&(c.t[rs[i]]=='W'?!waware(p,q,rs[i],c.s[rs[i]]):(c.t[rs[i]]=='U'||c.t[rs[i]]=='K')&&!al&&!uaware(p,q,rs[i],c.t[rs[i]])))espill(e,rs[i],&c);}
  switch(q->op){
  case OP_ENTER:case OP_QSET:case OP_QGET:break; /* the C has its own shortcut in the NATIVE */
  case OP_LOADK:{V v=p->k[q->k];if(ISINT(v)){EM("i_%d=%lldll;",a,(long long)(i64)v);c.t[a]='I';}else if(ISFLO(v)&&isfinite(fval(v))){EM("f_%d=%a;",a,fval(v));c.t[a]='F';}else{EM("{V v=K[%d];inc(v);r[%d]=v;}",q->k,a);c.t[a]=0;}break;}
  case OP_LOADV:if(ISINT((V)(i64)q->k)){EM("i_%d=%d;",a,q->k);c.t[a]='I';}else{EM("u_%d=(V)(i64)%d;",a,q->k);c.t[a]='K';}break;
  case OP_MOV:case OP_COPY:{char t=c.t[b];if(al){c.t[a]='A';c.s[a]=(u8)b;break;}if(t=='U'||t=='K')EM("u_%d=u_%d;",a,b);else if(t=='I')EM("i_%d=i_%d;",a,b);else if(t=='F')EM("f_%d=f_%d;",a,b);else if(t=='W'){if(a!=b)EM("__builtin_memcpy(w_%d,w_%d,%d);",a,b,8*c.s[b]);c.s[a]=c.s[b];}else{EM("r[%d]=r[%d];",a,b);if(q->op==OP_COPY)EM("inc(r[%d]);",a);}if(q->op==OP_MOV&&a!=b)c.t[b]=0;c.t[a]=(u8)t;break;}
  case OP_DROP:if(c.t[a]=='U')EM("dec(u_%d);",a);else if(c.t[a]=='K'||c.t[a]=='W'){}else if(!c.t[a])EM("dec(r[%d]);",a);c.t[a]=0;break;
  case OP_CAP:if(q->k<0)EM("r[%d]=r[0];",a);else EM("r[%d]=((V*)(r[0]-2))[%d+%d];",a,(int)(offsetof(Fn,cap)/8),q->k);EM("inc(r[%d]);",a);c.t[a]=0;break;
  case OP_GET_G:EM("{V v=GLOB(%d);if(UN(v==HOLE))",q->k);eexit(e,pc,c);EM("inc(v);r[%d]=v;}",a);c.t[a]=0;break;
  case OP_JMP:if(q->k==1)break; /* the no-op a copy with a loop starts with (gen, N_GUARD) */EM("{");ego(e,pc+q->k,c,true);return;
  case OP_JF:if(!c.t[a]){EM("if(FALSY(r[%d])){",a);Ctx x=c;ego(e,pc+q->k,x,true);EM("if(UN(ISEXPR(r[%d])))",a);eexit(e,pc,c);EM("dec(r[%d]);",a);}c.t[a]=0;break;
  case OP_ADD:case OP_SUB:case OP_MUL:{char u=c.t[b],w=c.t[cc];int op=q->op-OP_ADD;static const char*nm3[]={"add","sub","mul"},*sy3[]={"+","-","*"};
   if(u&&w){if(u=='I'&&w=='I'){EM("{i64 x;if(UN(__builtin_%s_overflow(i_%d%s,i_%d,&x)))",nm3[op],b,op==2?">>3":"",cc);eexit(e,pc,c);EM("i_%d=x;}",a);c.t[b]=q->k&1?0:c.t[b];c.t[cc]=q->k&2?0:c.t[cc];c.t[a]='I';}
    else{EM("f_%d=%s%s%s;",a,edb(&c,b,t1),sy3[op],edb(&c,cc,t2));if(q->k&1)c.t[b]=0;if(q->k&2)c.t[cc]=0;c.t[a]='F';}break;}
   if(!e->budget){elearn(e,pc,u?cc:b,&c);return;}
   espill(e,b,&c);espill(e,cc,&c);EM("{V x=r[%d],y=r[%d];i64 z;if(!((x|y)&7)){if(UN(__builtin_%s_overflow((i64)x%s,(i64)y,&z)))",b,cc,nm3[op],op==2?">>3":"");eexit(e,pc,c);EM("r[%d]=(V)z;}else if(ISNUM(x)&&ISNUM(y))r[%d]=R->arith_d(%d,x,y,%d);else",a,a,op,q->k);eexit(e,pc,c);EM("}");c.t[a]=0;break;}
  case OP_ADDI:case OP_MULI:{char u=c.t[b];bool mu=q->op==OP_MULI;const char*o=mu?"mul":"add";long long k=mu?q->k:(long long)q->k*8; /* a small int times k is the product, as it is */
   if(!u){if(!e->budget){elearn(e,pc,b,&c);return;}EM("{V x=r[%d];i64 z;if(ISINT(x)){if(UN(__builtin_%s_overflow((i64)x,%lldll,&z)))",b,o,k);eexit(e,pc,c);EM("r[%d]=(V)z;}else if(ISFLO(x))r[%d]=R->arith_d(%d,x,(V)%lldll,%d);else",a,a,mu?2:0,(long long)q->k*8,cc);eexit(e,pc,c);EM("}");c.t[a]=0;break;}
   if(u=='I'){EM("{i64 x;if(UN(__builtin_%s_overflow(i_%d,%lldll,&x)))",o,b,k);eexit(e,pc,c);EM("i_%d=x;}",a);}else EM("f_%d=f_%d%s%d.0;",a,b,mu?"*":"+",q->k);if(cc)c.t[b]=0;c.t[a]=(u8)u;break;}
  ARI3:ARI3I:{bool im=q->op>=OP_MODI;int op=q->op-(im?OP_MODI:OP_MOD);char d[16];
   if(!e->budget){if(!c.t[b]){elearni(e,pc,b,&c);return;}if(!im&&!c.t[cc]){elearni(e,pc,cc,&c);return;}}
   if((c.t[b]&&c.t[b]!='I')||(!im&&c.t[cc]&&c.t[cc]!='I')){eexit(e,pc,c);EM("\n");return;} /* a float: the VM's */
   Buf x={0};bput(&x,"",0);{Buf*o=e->b;e->b=&x;eexit(e,pc,c);e->b=o;}EM("{");if(!c.t[b]){EM("if(UN(!ISINT(r[%d])))",b);bs(e->b,x.s);}if(!im&&!c.t[cc]){EM("if(UN(!ISINT(r[%d])))",cc);bs(e->b,x.s);}
   EM(c.t[b]?"i64 x=i_%d,y=":"i64 x=(i64)r[%d],y=",b);if(im)EM("%lldll;",(long long)q->k*8);else EM(c.t[cc]?"i_%d;":"(i64)r[%d];",cc);
   sprintf(d,"i_%d",a);ebin(e->b,op,im&&q->k,im&&q->k,d,x.s);EM("}");free(x.s);if(im?cc:q->k&1)c.t[b]=0;if(!im&&q->k&2)c.t[cc]=0;c.t[a]='I';break;}
  case OP_LT:case OP_LE:case OP_EQ:if(!etest(e,pc,&c,q->op-OP_LT,b,cc,0,q->k))return;if(q->k&1)c.t[b]=0;if(q->k&2)c.t[cc]=0;EM("r[%d]=BOOL(t);",a);c.t[a]=0;break;
  case OP_JNLT:case OP_JNLE:case OP_JNEQ:if(!etest(e,pc,&c,q->op-OP_JNLT,a,b,0,cc&3))return;if(cc&1)c.t[a]=0;if(cc&2)c.t[b]=0;EM(cc&4?"if(t){":"if(!t){");ego(e,pc+q->k,c,true);break;
  case OP_JNLTI:case OP_JNLEI:case OP_JNEQI:{int kd=q->op==OP_JNLTI?0:q->op==OP_JNLEI?1:2;i64 k=q[1].k;
   if(kd<2&&c.t[a]=='F')EM("t=f_%d%s%lld.0;",a,cc2[kd],(long long)k);else if(!etest(e,pc,&c,kd,a,-1,k,b&3))return;if(b&1)c.t[a]=0;EM(b&4?"if(t){":"if(!t){");ego(e,pc+q->k,c,true);pc++;break;}
  case OP_JNVEC:{if(c.t[a]=='W'){bool ok=b&2?c.s[a]>=cc:c.s[a]==cc;if(ok&&b&8)EM("t=w_%d[0]==(V)%lldull;",a,(long long)q[1].k);else EM("t=%d;",ok);if(b&1)c.t[a]=0;EM("if(!t){");ego(e,pc+q->k,c,true);pc++;break;}espill(e,a,&c);EM("{V v=r[%d];t=0;if(ISPTR(v)&&(OB(v)->type==%d||OB(v)->type==%d)&&OB(v)->n%s%du){",a,T_VEC,T_OVEC,b&2?">=":"==",cc);
   if(b&8){EM("if(OB(v)->n){if(OB(v)->type==%d)t=((V*)(OB(v)+1))[0]==(V)%lldull;else{",T_VEC,(long long)q[1].k);esee(e,pc,&c);EM("V x=R->getv(v,(V)0,NIL);t=x==(V)%lldull;dec(x);}}",(long long)q[1].k);}else EM("t=1;");
   EM("}%s}",b&1?"dec(v);":"");if(b&1)c.t[a]=0;EM("if(!t){");ego(e,pc+q->k,c,true);pc++;break;}
  case OP_JNGTI:case OP_JNGEI:{i64 k=q[1].k;const char*o=q->op==OP_JNGTI?">":">=";
   if(c.t[a]=='F')EM("t=f_%d%s%lld.0;",a,o,(long long)k);else if(c.t[a]=='I')EM("t=i_%d%s%lldll;",a,o,(long long)k*8);else if(!e->budget){elearn(e,pc,a,&c);return;}
   else{EM("{V x=r[%d];if(ISINT(x))t=(i64)x%s%lldll;else if(ISFLO(x))t=R->%s((V)%lldll,x,%d);else",a,o,(long long)k*8,q->op==OP_JNGTI?"lt_d":"le_d",(long long)k*8,(b&1)<<1);eexit(e,pc,c);EM("}");}
   if(b&1)c.t[a]=0;EM(b&4?"if(t){":"if(!t){");ego(e,pc+q->k,c,true);pc++;break;}
  case OP_NTH:{if(c.t[b]=='U'&&c.t[cc]!='F'){if(!c.t[cc]){EM("if(UN(!ISINT(r[%d])))",cc);eexit(e,pc,c);}
    EM("{V v=u_%d,x;i64 j=(i64)%s>>3;if(LIKELY((u64)j<OB(v)->n)){x=((V*)(OB(v)+1))[j];inc(x);}else{",b,evl(&c,cc,t1));esee(e,pc,&c);EM("x=R->nthv(v,(V)(j*8));}");if(q->k&1){EM("dec(v);");c.t[b]=0;}EM("r[%d]=x;}",a);if(q->k&2)c.t[cc]=0;c.t[a]=0;break;}
   if(c.t[b]||c.t[cc]=='F'){eexit(e,pc,c);EM("\n");return;}if(!c.t[cc]){EM("if(UN(!ISINT(r[%d])))",cc);eexit(e,pc,c);}
   EM("{V v=r[%d],x;i64 j=(i64)%s>>3;if(ISVEC(v)&&(u64)j<((Obj*)(v-2))->n){x=((V*)(v-2))[2+j];inc(x);}else{",b,evl(&c,cc,t1));esee(e,pc,&c);EM("x=R->nthv(v,(V)(j*8));}");if(q->k&1)EM("dec(v);");EM("r[%d]=x;}",a);if(q->k&2)c.t[cc]=0;c.t[a]=0;break;}
  case OP_NTHI:{if(c.t[b]=='W'){EM("i_%d=(i64)w_%d[%d];",a,b,q->k);if(cc)c.t[b]=0;c.t[a]='I';break;}if(c.t[b]=='U'){EM("{V v=u_%d,x;if(LIKELY(%lldull<OB(v)->n)){x=((V*)(OB(v)+1))[%lld];inc(x);}else{",b,(long long)q->k,(long long)q->k);esee(e,pc,&c);EM("x=R->nthv(v,(V)(%lldll*8));}",(long long)q->k);if(cc){EM("dec(v);");c.t[b]=0;}EM("r[%d]=x;}",a);c.t[a]=0;break;}
   if(c.t[b]){eexit(e,pc,c);EM("\n");return;}
   EM("{V v=r[%d],x;if(ISVEC(v)&&%lldull<((Obj*)(v-2))->n){x=((V*)(v-2))[2+%lld];inc(x);}else{",b,(long long)q->k,(long long)q->k);esee(e,pc,&c);EM("x=R->nthv(v,(V)(%lldll*8));}",(long long)q->k);if(cc)EM("dec(v);");EM("r[%d]=x;}",a);c.t[a]=0;break;}
  case OP_COUNT:if(c.t[b]=='W'){EM("i_%d=%d;",a,8*c.s[b]);if(q->k)c.t[b]=0;c.t[a]='I';break;}if(c.t[b]=='U'){EM("i_%d=(i64)OB(u_%d)->n*8;",a,b);if(q->k){EM("dec(u_%d);",b);c.t[b]=0;}c.t[a]='I';break;}
   if(c.t[b]){eexit(e,pc,c);EM("\n");return;}EM("{V v=r[%d];if(ISVEC(v))i_%d=(i64)((Obj*)(v-2))->n*8;else{",b,a);esee(e,pc,&c);EM(q->c?"i_%d=R->countve(v)*8;}":"i_%d=R->countv(v)*8;}",a);if(q->k)EM("dec(v);");EM("}");c.t[a]='I';break;
  case OP_GETI:if(c.t[b]=='W'){bool in=q->k>=0&&q->k<c.s[b];if(in)EM("i_%d=(i64)w_%d[%d];",a,b,q->k);else EM("u_%d=NIL;",a);if(cc)c.t[b]=0;c.t[a]=in?'I':'K';break;}espill(e,b,&c);EM("{V m=r[%d],x;if(LIKELY(ISVEC(m)&&%lldull<OB(m)->n)){x=((V*)(OB(m)+1))[%lld];inc(x);}else{",b,(long long)q->k,(long long)q->k);esee(e,pc,&c);EM("x=R->getv(m,(V)(%lldll*8),NIL);}",(long long)q->k);if(cc)EM("dec(m);");EM("r[%d]=x;}",a);c.t[a]=0;break;
  case OP_GET:eget(e,pc,&c,a,b,cc,q->k&1,q->k&2);break;
  case OP_NATIVE:{bool end=false;enative(e,pc,&c,q,&end);if(end)return;break;}
  case OP_MKVEC:{bool w=cc&&cc<=4;for(int i=0;i<cc;i++)w&=c.t[b+i]=='I';if(w){for(int i=0;i<cc;i++){EM("w_%d[%d]=(V)i_%d;",a,i,b+i);c.t[b+i]=0;}c.t[a]='W';c.s[a]=(u8)cc;break;}}
   for(int i=0;i<cc;i++)espill(e,b+i,&c);EM("r[%d]=R->vec(r+%d,%d);",a,b,cc);c.t[a]=0;break;
  case OP_CLOS:for(int i=0;i<cc;i++)espill(e,b+i,&c);EM("r[%d]=R->clos((void*)K[%d],r+%d,%d);",a,q->k,b,cc);c.t[a]=0;break;
  case OP_TAKE:espill(e,b,&c);espill(e,cc,&c);esee(e,pc,&c);EM("R->take(r,code+%d);",pc);c.t[a]=0;break;
  case OP_CALL:case OP_CALLG:{bool g=q->op==OP_CALLG;int me=-1;if(g){V f=vm->gl[q->k].v;if(IS(f,T_FN)&&FN(f)->p->sig==cc)for(int i=0;i<e->nall;i++)if(e->all[i]==FN(f)->p)me=i;}
   if(g&&me>=0&&vm->efastset&&vm->efastset[me]){bool fl=false;for(int i=1;i<=cc;i++)fl|=c.t[a+i]=='F';
    if(!fl){EM("if(__atomic_load_n(&fzskip%d,__ATOMIC_RELAXED)==0&&({V f=GLOB(%d);ISFN(f)&&FNP(f)->nat==fn%d;})",me,q->k,me);for(int i=1;i<=cc;i++)if(!c.t[a+i])EM("&&ISINT(r[%d])",a+i);EM("&&fzok%d(R)){i64 v=fz%d(*R->cstack-4000000,fzat(R,r,fs)",me,me);
     for(int i=1;i<=cc;i++){if(c.t[a+i])EM(",i_%d",a+i);else EM(",(i64)r[%d]",a+i);}
     EM(");if(LIKELY(!(v&7))){i_%d=v;",a);Ctx x=c;for(int i=1;i<=cc;i++)x.t[a+i]=0;x.t[a]='I';ego(e,pc+1,x,false);
     EM("{unsigned fm_=__atomic_add_fetch(&fzmiss%d,1,__ATOMIC_RELAXED);__atomic_store_n(&fzskip%d,v==9?1u<<20:1u<<(fm_<20?fm_:20),__ATOMIC_RELAXED);}}\n",me,me);}} /* the fast tier straight from here: no frame, and the result stays an int */
   bool cf=cc==1&&(!g||({V f=vm->gl[q->k].v;ISV(f)||ISM(f);})),aa=!g&&c.t[a]=='A';int sa=c.s[a]; /* a collection is likely here: tried first, the index still unboxed */
   if(aa)c.t[a]=0;for(int i=g?1:0;i<=cc;i++)if(!cf||i!=1)espill(e,a+i,&c);EM("{V f=");if(g)EM("GLOB(%d)",q->k);else EM(aa&&c.t[sa]=='U'?"u_%d":"r[%d]",aa?sa:a);EM(";Pr*p;");if(cf)ecoll(e,&c,a,aa?c.t[sa]=='U'?3:1:g);
   if(aa)EM("{r[%d]=f;inc(f);",a); /* not a collection after all (or an index that raises): the copy is made, and the usual way takes it */
   EM("{");esee(e,pc,&c);EM("if(LIKELY(ISFN(f)&&(LIKELY((p=FNP(f))->sig==%d)||(p=R->vprep(f,r+%d,%d)))&&p->nat)){",cc,a,cc);EM("fs->ip=code+%d;fs->r=r;fs->p=K;",pc+1); /* vprep: & rest or several arities, the arguments packed */
   if(g)EM("if(p->ncap){inc(f);r[%d]=f;}else r[%d]=0;",a,a);else EM("if(!p->ncap){((Obj*)(f-2))->rc--;r[%d]=0;}",a);
   EM("V v=");if(me>=0)EM("p->nat==fn%d?fn%d(R,r+%d,fs+1,p->k,0):",me,me,a);EM("p->nat(R,r+%d,fs+1,p->k,0);",a);eafter(e,pc,a,&c);EM("}else ");
   if(g){if(cc==1&&!cf)ecoll(e,&c,a,true);EM("{");Ctx x=c;eexit(e,pc,x);EM("}}}");if(cc==1)EM("}");}else{EM("{*R->top=r+%d;*R->topf=fs;if(!R->callnat(r+%d,%d))",p->nreg,a,cc);eexit(e,pc,c);EM("}}}");if(cf)EM("}");if(aa)EM("}");}c.t[a]=0;break;}
  case OP_TCALL:{bool aa=cc==1&&c.t[a]=='A';int sa=c.s[a];if(aa)c.t[a]=0;for(int i=0;i<=cc;i++)if(cc!=1||!i)espill(e,a+i,&c);if(cc==1){EM(aa&&c.t[sa]=='U'?"{V f=u_%d;":"{V f=r[%d];",aa?sa:a);ecoll(e,&c,a,aa?c.t[sa]=='U'?3:1:0);}else EM("{{");EM("{");if(aa)EM("r[%d]=f;inc(f);",a);if(cc==1)espill(e,a+1,&c);esee(e,pc,&c);EM("{Pr*p;if(ISFN(r[%d])&&(p=R->tail(r,r+%d,%d,fs,code+%d,0)))LN_TAIL return p->nat(R,r,fs,p->k,0);}",a,a,cc,pc);EM("*R->top=r+%d;*R->topf=fs;if(!R->callnat(r+%d,%d))",p->nreg,a,cc);eexit(e,pc,c);EM("}}}{V v=r[%d];",a);if(p->ncap)EM("dec(r[0]);");EM("return v;}\n");return;} /* a function with C: its code runs in this frame's place (R->tail); a collection or a native: called, and its value returned */
  case OP_APPLY:if(!b){eexit(e,pc,c);EM("\n");return;}for(int i=0;i<=cc;i++)espill(e,a+i,&c);esee(e,pc,&c);EM("*R->top=r+%d;*R->topf=fs;if(!R->apply(r+%d,%d)){Pr*p=R->tail(r,r+%d,%d,fs,code+%d,1);if(!p)",p->nreg,a,cc,a,cc,pc);eexit(e,pc,c);EM("if(p!=(Pr*)1)LN_TAIL return p->nat(R,r,fs,p->k,0);}");if(b){EM("{V v=r[%d];",a);if(p->ncap)EM("dec(r[0]);");EM("return v;}\n");return;}c.t[a]=0;break; /* a native or a collection applied last in the function; a function is the VM's, and so is an apply with code after it (compiling what follows made the C 2% longer for no call it saved) */
  case OP_TCALLG:{V f=vm->gl[q->k].v;if(p->ncap||p->rest||!IS(f,T_FN)||FN(f)->p!=p||cc!=p->npar){for(int i=1;i<=cc;i++)espill(e,a+i,&c);esee(e,pc,&c); /* another function: as TCALL, the global in the callee's register for as long as R->tail looks */
    EM("{V f=GLOB(%d);Pr*p;if(ISFN(f)){inc(f);r[%d]=f;if((p=R->tail(r,r+%d,%d,fs,code+%d,0)))LN_TAIL return p->nat(R,r,fs,p->k,0);r[%d]=0;OB(f)->rc--;}}",q->k,a,a,cc,pc,a);eexit(e,pc,c);EM("\n");return;}
   EM("{V f=GLOB(%d);if(UN(!ISFN(f)||FNP(f)!=(Pr*)K[-1]))",q->k);eexit(e,pc,c);EM("}");Ctx x;memset(&x,0,sizeof x);for(int i=1;i<=cc;i++){char t=c.t[a+i];if(t=='I')EM("i_%d=i_%d;",i,a+i);else if(t=='F')EM("f_%d=f_%d;",i,a+i);else EM("r[%d]=r[%d];",i,a+i);x.t[i]=(u8)t;}EM("{");ego(e,0,x,true);return;}
  case OP_RET:if(p->ncap||c.t[a]!='I'){EM("{V v=%s;",evl(&c,a,t1));if(p->ncap)EM("dec(r[0]);");EM("return v;}\n");}else EM("return (V)i_%d;\n",a);return;
  default:eexit(e,pc,c);EM("\n");return;}
  EM("\n");pc++;}}
static bool compilable(Proto*p){if(!p->ncode||p->code[0].op!=OP_ENTER)return false;for(int i=0;i<p->ncode;i++){int o=p->code[i].op;if(o==OP_PUSHT||o==OP_PUSHH||o==OP_WITH)return false;}return true;}
static void eproto(Buf*b,Proto*p,int id,Proto**all,int nall){Em E={b,p,0,0,0,calloc((size_t)p->ncode+1,1),owned(p),all,nall,false,0},*e=&E;
 {u8*lv=0;if(p->ngs){lv=malloc((size_t)p->ncode+1);memset(lv,1,(size_t)p->ncode+1);for(int i=0;i<p->ngs;i++)memset(lv+p->gs[i].fb,0,(size_t)(p->gs[i].fe-p->gs[i].fb));} /* the call behind a copy is left to the VM (fb to fe, when it lies past the function's end): its jump back joins nothing here */
  for(int i=0;i<p->ncode;i++){const Ins*q=p->code+i;int o=q->op;if(o==OP_ENTER)e->join[i]=true;if((lv&&!lv[i])||(o==OP_JMP&&q->k==1))continue;if(o==OP_JMP||o==OP_JF||(o>=OP_JNLT&&o<=OP_JNEQI))e->join[i+q->k]=true;}free(lv);}
 Buf body={0};bput(&body,"",0);e->b=&body;Ctx z;memset(&z,0,sizeof z);int ent[256],ne=0;for(int i=0;i<p->ncode&&ne<256;i++)if(p->code[i].op==OP_ENTER){ent[ne++]=i;version(e,i,&z);}
 for(int i=0;i<e->nv;i++)if(!e->v[i].done)eblock(e,i);
 bfmt(b,"static V fn%d(const Rt*R,V*r,Fr*fs,V*K,int e){const Ins*code=((Pr*)K[-1])->code;int t;(void)t;LN_R0 ",id);
 for(int i=0;i<p->nreg;i++)bfmt(b,"i64 i_%d;double f_%d;V u_%d,w_%d[4];(void)i_%d;(void)f_%d;(void)u_%d;(void)w_%d;",i,i,i,i,i,i,i,i);
 bfmt(b,"\nif(UN(e==0&&(r+%d>R->stk_end||fs+4>R->fr_end||*R->cstack-(char*)__builtin_frame_address(0)>4000000)))return leave(code+1,r,fs,K);\n",p->nreg+600);
 if(vm->efastset&&vm->efastset[id]){bfmt(b,"if(e==0&&({unsigned fs_=__atomic_load_n(&fzskip%d,__ATOMIC_RELAXED);fs_==0||(__atomic_store_n(&fzskip%d,fs_-1,__ATOMIC_RELAXED),0);})",id,id);for(int i=1;i<=p->npar;i++)bfmt(b,"&&ISINT(r[%d])",i);bfmt(b,"&&fzok%d(R)){i64 x=fz%d(*R->cstack-4000000,fzat(R,r,fs)",id,id);for(int i=1;i<=p->npar;i++)bfmt(b,",(i64)r[%d]",i);bfmt(b,");if(LIKELY(!(x&7))){__atomic_store_n(&fzmiss%d,0,__ATOMIC_RELAXED);return (V)x;}unsigned fm_=__atomic_add_fetch(&fzmiss%d,1,__ATOMIC_RELAXED);__atomic_store_n(&fzskip%d,x==9?1u<<20:1u<<(fm_<20?fm_:20),__ATOMIC_RELAXED);}\n",id,id,id);}
 bfmt(b,"switch(e){");
 for(int i=0;i<ne;i++){cnorm(e,ent[i],&z);bfmt(b,"case %d:if(UN(r+%d>R->stk_end||fs+4>R->fr_end)){at(code+%d,r,fs,K);R->err(\"stack overflow\");}goto L%d;",ent[i],p->nreg+600,ent[i],version(e,ent[i],&z));} /* entered mid-function (a loop head, after a call): the stacks may be full too */bfmt(b,"default:__builtin_unreachable();}\n");
 bput(b,body.s,body.n);bfmt(b,"}\n");free(body.s);free(e->v);free(e->join);}
// ───── The fast tier: inferred from the code, invisible in what it does
// A function whose arguments are ints, whose every value is an int, and which calls only such functions (by global name)
// is also written as plain C on tagged i64s, with no frames. Such code asks nothing, allocates nothing and changes
// nothing, so when it meets what it does not handle (an overflow, a division by zero, a deep stack) it gives up, and the
// function runs again from its start the usual way: running it twice cannot be seen. A result of 1 (no int has low
// bits) means it gave up, 9 that the stack ran out (no use trying again soon, deeper down). The usual entry tries the fast code when every argument is an int and every global it calls
// still holds the function it was written against; after a give-up it waits 2, 4, 8 ... entries before it tries again.
static int fastcallee(const Ins*q,Proto**all,int nall){V f=vm->gl[q->k].v;if(!IS(f,T_FN))return -1;Proto*t=FN(f)->p;if(t->sig!=q->c)return -1;for(int i=0;i<nall;i++)if(all[i]==t)return i;return -1;}
static int fastnat(Proto*p,const Ins*q){V t=p->k[q->k];if(!IS(t,T_NATIVE)||q->c!=2)return 0;const char*s=((Native*)OBJ(t))->name;static const char*ok[]={"quot","rem","mod","min","max"};for(int i=0;i<5;i++)if(!strcmp(s,ok[i]))return i+1;return 0;}
/* The instructions fast code can reach. The call behind a copy (Gsite) is not among them: the globals copied are checked when the fast
   code is entered (efastok), and fast code changes no global. */
static u8*fzlive(Proto*p){u8*l=calloc((size_t)p->ncode+1,1);int*st=malloc(sizeof(int)*(size_t)(p->ncode+2)),n=0;st[n++]=0;
 while(n){int i=st[--n];while(i>=0&&i<p->ncode&&!l[i]){l[i]=1;const Ins*q=p->code+i;int o=q->op;if(o==OP_JMP){i+=q->k;continue;}if(o==OP_RET||o==OP_TCALL||o==OP_TCALLG||o==OP_HALT)break;
  if(o==OP_JF||(o>=OP_JNLT&&o<=OP_JNEQI))st[n++]=i+q->k;i+=o>=OP_JNLTI&&o<=OP_JNEQI?2:1;}}free(st);return l;}
static int fzcopied(Proto*p,int k,Proto**all,int nall){V f=p->k[k];if(!IS(f,T_FN)||OBJ(f)->n)return -1;for(int i=0;i<nall;i++)if(all[i]==FN(f)->p)return i;return -1;}
static bool fastshape_(Proto*p,const bool*fast,Proto**all,int nall,const u8*lv);
static bool fastshape(Proto*p,const bool*fast,Proto**all,int nall){if(p->ncap||p->rest||p->sig<1||p->sig!=p->npar||p->npar>16||!compilable(p))return false;u8*lv=fzlive(p);bool r=fastshape_(p,fast,all,nall,lv);free(lv);return r;}
static bool fastshape_(Proto*p,const bool*fast,Proto**all,int nall,const u8*lv){
 for(int i=0;i<p->ngs;i++)if(lv[p->gs[i].pc])for(int k=0;k<p->gs[i].n;k++)if(p->gs[i].k[k]>=0&&fzcopied(p,p->gs[i].k[k],all,nall)<0)return false;
 Set w;memset(&w,0,sizeof w);for(int i=1;i<=p->npar;i++)add(&w,i);
 #define RD(x) if(!has(&w,(x)))return false
 #define WR(x) add(&w,(x))
 for(int pass=0;pass<2;pass++)for(int pc=0;pc<p->ncode;pc++){const Ins*q=p->code+pc;bool chk=pass==1;if(!lv[pc])continue;switch(q->op){ /* pass 0 learns what is written; pass 1 checks every read */
  case OP_ENTER:case OP_JMP:case OP_HALT:break; /* a HALT that is reached gives up */
  case OP_LOADV:if(!ISINT((V)(i64)q->k))return false;WR(q->a);break;
  case OP_LOADK:if(!ISINT(p->k[q->k]))return false;WR(q->a);break;
  case OP_MOV:case OP_COPY:if(chk){RD(q->b);}WR(q->a);break;
  case OP_DROP:if(chk){RD(q->a);}break;
  case OP_ADD:case OP_SUB:case OP_MUL:ARI3:if(chk){RD(q->b);RD(q->c);}WR(q->a);break;
  case OP_ADDI:case OP_MULI:ARI3I:if(chk){RD(q->b);}WR(q->a);break;
  case OP_JNLT:case OP_JNLE:case OP_JNEQ:if(chk){RD(q->a);RD(q->b);}break;
  case OP_JNLTI:case OP_JNLEI:case OP_JNEQI:case OP_JNGTI:case OP_JNGEI:if(chk){RD(q->a);}pc++;break;
  case OP_NATIVE:if(!fastnat(p,q))return false;if(chk){RD(q->b);RD(q->b+1);}WR(q->a);break;
  case OP_CALLG:case OP_TCALLG:{int j=fastcallee(q,all,nall);if(j<0||!fast[j])return false;if(chk)for(int i=1;i<=q->c;i++){RD(q->a+i);}WR(q->a);break;}
  case OP_RET:if(chk){RD(q->a);}break;
  default:return false;}}
 #undef RD
 #undef WR
 return true;}
static void efast(Buf*b,Proto*p,int id,Proto**all,int nall){
 bfmt(b,"static i64 fz%d(char*fzlim,i64 d",id);for(int i=1;i<=p->npar;i++)bfmt(b,",i64 x%d",i);bfmt(b,"){");for(int i=0;i<p->nreg;i++)if(i<1||i>p->npar)bfmt(b,"i64 x%d;(void)x%d;",i,i);
 bfmt(b,"int t;(void)t;\nP0:if(UN(d<=0||(char*)__builtin_frame_address(0)<fzlim))return 9;\n");
 u8*lv=fzlive(p);for(int pc=1;pc<p->ncode;pc++){const Ins*q=p->code+pc;int a=q->a,bb=q->b,c=q->c;bfmt(b,"P%d:;",pc);if(!lv[pc]){bs(b,"return 1;\n");continue;}switch(q->op){
  case OP_ENTER:break;

  case OP_LOADV:bfmt(b,"x%d=(i64)%#llxull;",a,(unsigned long long)(i64)q->k);break;
  case OP_LOADK:bfmt(b,"x%d=(i64)%#llxull;",a,(unsigned long long)p->k[q->k]);break;
  case OP_MOV:case OP_COPY:bfmt(b,"x%d=x%d;",a,bb);break;
  case OP_DROP:break;
  case OP_ADD:case OP_SUB:case OP_MUL:{static const char*nm3[]={"add","sub","mul"};int op=q->op-OP_ADD;bfmt(b,"if(UN(__builtin_%s_overflow(x%d%s,x%d,&x%d)))return 1;",nm3[op],bb,op==2?">>3":"",c,a);break;}
  case OP_ADDI:bfmt(b,"if(UN(__builtin_add_overflow(x%d,%lldll,&x%d)))return 1;",bb,(long long)q->k*8,a);break;
  case OP_MULI:bfmt(b,"if(UN(__builtin_mul_overflow(x%d,%lldll,&x%d)))return 1;",bb,(long long)q->k,a);break;
  ARI3:ARI3I:{bool im=q->op>=OP_MODI;char d[16];sprintf(d,"x%d",a);bfmt(b,"{i64 x=x%d,y=",bb);if(im)bfmt(b,"%lldll;",(long long)q->k*8);else bfmt(b,"x%d;",c);ebin(b,q->op-(im?OP_MODI:OP_MOD),im&&q->k,false,d,"return 1;");bs(b,"}");break;}
  case OP_JMP:bfmt(b,"goto P%d;",pc+q->k);break;
  case OP_JNLT:case OP_JNLE:case OP_JNEQ:bfmt(b,"t=x%d%sx%d;if(%st)goto P%d;",a,cc2[q->op-OP_JNLT],bb,c&4?"":"!",pc+q->k);break;
  case OP_JNLTI:case OP_JNLEI:case OP_JNEQI:{int kd=q->op==OP_JNLTI?0:q->op==OP_JNLEI?1:2;i64 k=q[1].k;
   if(kd==2&&bb&2)bs(b,"t=0;");else bfmt(b,"t=x%d%s%lldll;",a,cc2[kd],(long long)k*8);bfmt(b,"if(%st)goto P%d;",bb&4?"":"!",pc+q->k);pc++;bfmt(b,"P%d:;",pc);break;}
  case OP_JNGTI:case OP_JNGEI:bfmt(b,"t=x%d%s%lldll;if(%st)goto P%d;",a,q->op==OP_JNGTI?">":">=",(long long)q[1].k*8,bb&4?"":"!",pc+q->k);pc++;bfmt(b,"P%d:;",pc);break;
  case OP_NATIVE:{int n=fastnat(p,q);if(n<=3){bfmt(b,"{i64 x=x%d>>3,y=x%d>>3;if(UN(!y||y==-1))return 1;x%d=",bb,bb+1,a);bs(b,n==1?"(x/y)*8;}":n==2?"(x%y)*8;}":"({i64 m=x%y;(m&&(m<0)!=(y<0)?m+y:m)*8;});}");}
   else bfmt(b,"x%d=x%d%sx%d?x%d:x%d;",a,bb+1,n==4?"<":">",bb,bb+1,bb);break;}
  case OP_CALLG:case OP_TCALLG:{int j=fastcallee(q,all,nall);bool self=q->op==OP_TCALLG&&all[j]==p;
   if(self){bs(b,"{");for(int i=1;i<=c;i++)bfmt(b,"i64 a%d=x%d;",i,a+i);for(int i=1;i<=c;i++)bfmt(b,"x%d=a%d;",i,i);bs(b,"goto P0;}");break;}
   bfmt(b,"%s fz%d(fzlim,%s",q->op==OP_TCALLG?"return":"{i64 v=",j,q->op==OP_TCALLG?"d":"d-1");for(int i=1;i<=c;i++)bfmt(b,",x%d",a+i); /* a tail call takes no frame the usual way either */bfmt(b,q->op==OP_TCALLG?");":");if(UN(v&7))return v;x%d=v;}",a);break;}
  case OP_RET:bfmt(b,"return x%d;",a);break;
  default:bs(b,"return 1;");break;}
  bs(b,"\n");}
 free(lv);bs(b,"return 1;}\n");}
// the globals a fast function's code may reach, checked when it is entered
static void efastok(Buf*b,Proto*p,int id,const bool*fast,Proto**all,int nall){bool*seen=calloc((size_t)nall,1);int*st=malloc(sizeof(int)*(size_t)nall),ns=0;seen[id]=true;st[ns++]=id;int gs[256],ng=0;
 bfmt(b,"static int fzok%d(const Rt*R){LN_R0 ",id);while(ns){Proto*q=all[st[--ns]];u8*lv=fzlive(q);for(int pc=0;pc<q->ncode;pc++){const Ins*x=q->code+pc;bool two=x->op>=OP_JNLTI&&x->op<=OP_JNEQI;if(!lv[pc]||(x->op!=OP_CALLG&&x->op!=OP_TCALLG)){pc+=two;continue;}int j=fastcallee(x,all,nall),gk=x->k;pc+=two;
  bool dup=false;for(int i=0;i<ng;i++)dup|=gs[i]==gk;if(dup)continue;if(ng<256)gs[ng++]=gk;
  bfmt(b,"{V g=GLOB(%d);if(!ISFN(g)||FNP(g)->nat!=fn%d)return 0;}",gk,j);if(!seen[j]){seen[j]=true;st[ns++]=j;}}
  for(int i=0;i<q->ngs;i++)if(lv[q->gs[i].pc])for(int k=0;k<q->gs[i].n;k++){int g=q->gs[i].g[k];if(q->gs[i].k[k]<0)bfmt(b,"if(UN(*R->gsbad)&&GLOB(%d)!=BOOTV(%d))return 0;",g,g);else bfmt(b,"{V g=GLOB(%d);if(!ISFN(g)||FNP(g)->nat!=fn%d)return 0;}",g,fzcopied(q,q->gs[i].k[k],all,nall));}free(lv);}
 bs(b,"return 1;}\n");free(seen);free(st);(void)p;(void)fast;}
static int digcmp(const void*a,const void*b){return memcmp(digest(*(Proto*const*)a),digest(*(Proto*const*)b),32);}
static int fkcmp(const void*a,const void*b){const u64*x=fkey((*(Proto*const*)a)),*y=fkey((*(Proto*const*)b));return x[0]!=y[0]?(x[0]<y[0]?-1:1):x[1]!=y[1]?(x[1]<y[1]?-1:1):0;}
static void bcstr(Buf*b,const char*s,size_t n){bs(b,"\"");for(size_t i=0;i<n;i++){u8 c=(u8)s[i];char t[8];if(c=='\n'){bs(b,"\\n\"\n\"");continue;}if(c=='"'||c=='\\'||c<32||c>126||c=='?')snprintf(t,8,"\\%03o",c);else{t[0]=(char)c;t[1]=0;}bs(b,t);}bs(b,"\"");}
static V cpart(int i,int k){return VEC(VEC(VEC(vm->cmods[i])->d[1])->d[2])->d[1+k];}
static Buf ctext(int i){Buf b={0};bput(&b,"",0);bs(&b,rt_preamble);bs(&b,ffi_preamble);V t=cpart(i,0);bput(&b,STR(t)->s,OBJ(t)->n);return b;}
// C for every proto in nps, with the program's source when it is a program.
static Buf emitc_(const char*src,size_t n);static Buf emitc(const char*src,size_t n){jmp_buf jb,*oj=vm->err_jb;if(setjmp(jb)){vm->err_jb=oj;gs_all(false);longjmp(*vm->err_jb,1);}vm->err_jb=&jb;gs_all(true);Buf b=emitc_(src,n);gs_all(false);vm->err_jb=oj;return b;}
static Buf emitc_(const char*src,size_t n){Buf b={0};bput(&b,"",0);bs(&b,"// Written by lunula.\n");bs(&b,rt_preamble);bfmt(&b,"#define LN_ABI %uu\n#define GLOBSZ %zu\n#define GLOBV %zu\n",LN_ABI,sizeof(Glob),offsetof(Glob,v));bs(&b,src?"extern Rt ln_aot_rt;\n#define LN_R0 R=&ln_aot_rt;\n":"#define LN_R0 (void)R;\n");Proto**ps=malloc(sizeof*ps*(size_t)(nnp+1));int m=0;for(int i=0;i<nnp;i++)if(compilable(nps[i]))ps[m++]=nps[i];
 qsort(ps,(size_t)m,sizeof*ps,digcmp);int m0=m;Proto**ps0=malloc(sizeof*ps*(size_t)(m+1));memcpy(ps0,ps,sizeof*ps*(size_t)m); /* ps0: with the functions that are the same as another, for the list of names below */
 int k=0;for(int i=0;i<m;i++)if(!k||memcmp(digest(ps[k-1]),digest(ps[i]),32))ps[k++]=ps[i];m=k;
 for(int i=0;i<m;i++)bfmt(&b,"static V fn%d(const Rt*,V*,Fr*,V*,int);",i);bs(&b,"\n");
 bool*fast=calloc((size_t)m+1,1);if(!getenv("LN_NOFAST")){for(int i=0;i<m;i++)fast[i]=true;for(bool ch=true;ch;){ch=false;for(int i=0;i<m;i++)if(fast[i]&&!fastshape(ps[i],fast,ps,m)){fast[i]=false;ch=true;}}} /* assume all, drop what fails, until nothing changes */
 for(int i=0;i<m;i++)if(fast[i]){bfmt(&b,"static i64 fz%d(char*,i64",i);for(int j=1;j<=ps[i]->npar;j++)bfmt(&b,",i64");bfmt(&b,");static int fzok%d(const Rt*);static unsigned fzmiss%d,fzskip%d;",i,i,i);}int nrm=1;for(int i=0;i<m;i++)if(fast[i]&&ps[i]->nreg>nrm)nrm=ps[i]->nreg;
 /* No deeper than the usual way could go from here (each of its levels takes a frame and fewer than nrm registers),
    counted in an argument d, so a recursion too deep for it fails the same way; and no deeper than 4 MB of C stack. */
 bfmt(&b,"static __attribute__((unused)) inline i64 fzat(const Rt*R,V*r,Fr*fs){long nf=(long)(R->fr_end-fs)-8,nr=((long)(R->stk_end-r)-%d)/%d;return nf<nr?nf:nr;}\n",nrm+700,nrm);
 for(int j=0,i=0;j<m0;j++){while(i<m-1&&memcmp(digest(ps[i]),digest(ps0[j]),32))i++;V nmv=ps0[j]->name;if(fast[i]&&nmv!=NIL&&!strpbrk(nm(nmv),"\n\\"))bfmt(&b,"// fast: %s\n",nm(nmv));}free(ps0); /* every function that has a fast tier, by name (none that would end the comment early or late): tests/fast.py counts the program's own */
 for(int i=0;i<m;i++)if(fast[i]){efast(&b,ps[i],i,ps,m);efastok(&b,ps[i],i,fast,ps,m);}
 vm->efastset=fast;for(int i=0;i<m;i++)eproto(&b,ps[i],i,ps,m);vm->efastset=0;free(fast);
 {struct{Proto*p;int i;}*pk=malloc(sizeof*pk*(size_t)(m+1));for(int i=0;i<m;i++){pk[i].p=ps[i];pk[i].i=i;}qsort(pk,(size_t)m,sizeof*pk,fkcmp); /* the functions stay in the order of their digests; the table is in the order of the keys natattach looks them up by */
  bs(&b,"static const struct LnAotE es[]={");for(int i=0;i<m;i++){const u64*d=fkey(pk[i].p);if(i&&!fkcmp(&pk[i-1],&pk[i]))err("build: two functions have one key (%s)",ISSYM(pk[i].p->name)?nm(pk[i].p->name):"fn"); /* 2^-128 a pair: the wrong C would run */bfmt(&b,"{{0x%llxull,0x%llxull},fn%d},",(unsigned long long)d[0],(unsigned long long)d[1],pk[i].i);}bs(&b,"{{0,0},0}};\n");free(pk);}
 if(src&&vm->ncmods){for(int i=0;i<vm->ncmods;i++)bfmt(&b,"extern const struct LnFn ln_fns_%d[];extern LnRtFn ln_rt_%d;",i,i);bs(&b,"static const struct LnC cs[]={");for(int i=0;i<vm->ncmods;i++){Buf t=ctext(i);u8 d[32];sha256((u8*)t.s,t.n,d);free(t.s);bs(&b,"{\"");for(int j=0;j<32;j++)bfmt(&b,"\\%03o",d[j]);bfmt(&b,"\",ln_fns_%d,&ln_rt_%d},",i,i);}bs(&b,"};\n");}
 if(src){bs(&b,"static const char src[]=");bcstr(&b,src,n);bs(&b,";\n");bs(&b,"const struct LnImp{const char*p,*s;unsigned long n;}ln_imports[]={");for(int i=0;i<vm->nrecimp;i++){bs(&b,"{");bcstr(&b,vm->recimp[i].p,strlen(vm->recimp[i].p));bs(&b,",");bcstr(&b,vm->recimp[i].s,vm->recimp[i].n);bfmt(&b,",%zuul},",vm->recimp[i].n);}bs(&b,"{0,0,0}};\n");
  bs(&b,"const char*const ln_names[]={");for(u32 i=0;i<vm->nnames;i++){bcstr(&b,vm->names[i].s,vm->names[i].n);bs(&b,",");}bs(&b,"0};\n"); /* every name in the order it was made: a symbol in compiled code is its number */
  bs(&b,"const unsigned ln_globs[]={");for(u32 i=0;i<vm->ngl;i++)bfmt(&b,"%u,",(u32)(vm->gl[i].sym>>3));bfmt(&b,"0};const unsigned ln_nglobs=%u;\n",vm->ngl);} /* and every global's name in the order of the slots: a global in compiled code is its slot */
 size_t ni=0;if(src&&!vm->nocopy&&!getenv("LN_NOIMG")){Buf nt={0};bput(&nt,"",0);Buf im=imgmake(true,ps,m,&nt);ni=im.n;bs(&b,"static const unsigned char img[]=");bcstr(&b,im.s,im.n);bs(&b,";\nstatic V(*const imgf[])(const Rt*,V*,Fr*,V*,int)={");bs(&b,nt.s);bs(&b,"0};\n");free(im.s);free(nt.s);} /* the built-ins the program loaded, compiled (The image) */
 size_t nx=0;
#if defined(LN_IMG)&&!defined(LN_AOT)
 if(src&&vm->bixon&&!getenv("LN_NOIMG")){nx=LN_PBIXN;bs(&b,"static const unsigned char bix[]=");bcstr(&b,(const char*)ln_pbix,nx);bs(&b,";\n");} /* and the index of the prelude, when this lunula started by it: then the program's names and globals are in its order */
#endif
 bfmt(&b,"const struct LnAot ln_aot={LN_ABI,%d,es,%s,%zu,%d,%s,%s,%zu,%s,%s,%zu};\n",m,src?"src":"0",n,src?vm->ncmods:0,src&&vm->ncmods?"cs":"0",ni?"img":"0",ni,ni?"imgf":"0",nx?"bix":"0",nx);free(ps);return b;}

static void need_ok(int rc,const char*log){if(!rc){if(log)remove(log);return;}char t[420]="";if(log){FILE*f=fopen(log,"rb");if(f){size_t n=fread(t,1,sizeof t-1,f);t[n]=0;fclose(f);}remove(log);}char*e=strstr(t,"error:");err("C: %.300s",e?e:*t?t:"the compiler failed");}
static void cpath(char*o,size_t n,const char*p){if(strchr(p,'\'')||strlen(p)+8>n)err("compile: cannot use the path %s",p);snprintf(o,n,"%s",p);}
/* the C compiler for native code: $LN_CC, else the one lunula was built with (make passes it: the VM in a compiled
   program runs ~1.5x slower built by clang 18 than by the clang 22 of zig cc), else clang, else cc */
#ifndef LN_CCDEF
#define LN_CCDEF "clang"
#endif
static const char*ccmd(void){const char*c=getenv("LN_CC");if(c)return c;static char b[400];if(!*b){char w[64]={0};sscanf(LN_CCDEF,"%63s",w);
 snprintf(b,sizeof b,"$( (command -v %s >/dev/null 2>&1 && echo '%s') || command -v clang || command -v cc)",w,LN_CCDEF);}return b;}
static void spew(const char*path,const char*s,size_t n){FILE*f=fopen(path,"wb");if(!f||fwrite(s,1,n,f)!=n)err("cannot write %s",path);fclose(f);}
#ifndef LN_NOCC
#include <dlfcn.h>
#include <sys/stat.h>
#include <unistd.h>
// where compiled code is kept: $LN_CACHE, else ~/.cache/lunula. False (and dir still named) if it is not a folder only this user can write to.
static bool cachedir(char*dir,size_t n){const char*e=getenv("LN_CACHE"),*h=getenv("HOME");char t[400];if(e)snprintf(t,sizeof t,"%s",e);else{snprintf(t,sizeof t,"%s/.cache",h?h:"/tmp");mkdir(t,0700);snprintf(t,sizeof t,"%s/.cache/lunula",h?h:"/tmp");}cpath(dir,n,t);mkdir(dir,0700);
 struct stat st;return !stat(dir,&st)&&S_ISDIR(st.st_mode)&&st.st_uid==geteuid()&&!(st.st_mode&022);}
// C text in, a loaded shared object out. The object's name is the hash of its text and compiler, so it is built once.
static unsigned cload_seq;
static void*cload(const char*src,size_t n,const char*flags){Buf k={0};bput(&k,src,n);bs(&k,ccmd());bs(&k,flags);u8 d[32];sha256((u8*)k.s,k.n,d);free(k.s);char hex[65],dir[400],so[512],tmp[560],cmd[3000];for(int i=0;i<32;i++)snprintf(hex+2*i,3,"%02x",d[i]);
 if(!cachedir(dir,sizeof dir))err("compile: the cache folder %s must be yours alone, with no group or other write (it holds code that is loaded): chmod 700 %s, or set LN_CACHE",dir,dir);
 snprintf(so,sizeof so,"%s/%s.so",dir,hex);if(access(so,R_OK)){unsigned sq=__atomic_add_fetch(&cload_seq,1,__ATOMIC_RELAXED);snprintf(tmp,sizeof tmp,"%s/%s.%d.%u",dir,hex,(int)getpid(),sq);char c[600];snprintf(c,sizeof c,"%s.c",tmp);spew(c,src,n);
  snprintf(cmd,sizeof cmd,"%s -std=gnu11 -O2 -w -fPIC -shared -o '%s' '%s' %s",ccmd(),tmp,c,flags);char lg[580];snprintf(lg,sizeof lg,"%s.log",tmp);size_t cl=strlen(cmd);snprintf(cmd+cl,sizeof cmd-cl," 2>'%s'",lg);need_ok(system(cmd),lg);rename(tmp,so);snprintf(tmp,sizeof tmp,"%s/%s.c",dir,hex);rename(c,tmp);}
 void*l=dlopen(so,RTLD_NOW|RTLD_LOCAL);if(!l)err("compile: %s",dlerror());return l;}
#else
static void*cload(const char*src,size_t n,const char*flags){(void)src;(void)n;(void)flags;err("no C compiler here");return 0;}
static void*dlsym(void*l,const char*s){(void)l;(void)s;return 0;}
#endif
static V eval_native(V form);
// C source and flags in, its functions out. The wrappers are written in the prelude.
NAT(f_cload){ND;free(vm->cpend);vm->cpend=0;impure("defc");if(!IS(a[0],T_STR)||!IS(a[1],T_STR))err("defc: takes strings");Buf b={0};bput(&b,"",0);bs(&b,rt_preamble);bs(&b,ffi_preamble);bput(&b,STR(a[0])->s,OBJ(a[0])->n);rt_init();u8 d[32];sha256((u8*)b.s,b.n,d);const struct LnC*e0=0;for(int i=0;i<vm->naots&&!e0;i++)for(int j=0;j<vm->aots[i]->nc;j++)if(!memcmp(vm->aots[i]->c[j].dig,d,32))e0=vm->aots[i]->c+j;
 const struct LnFn*e;LnRtFn*r;if(e0){free(b.s);e=e0->fns;r=e0->rt;}else{vm->cpend=b.s;void*l=cload(b.s,b.n,STR(a[1])->s);vm->cpend=0;free(b.s);e=dlsym(l,"ln_fns");r=dlsym(l,"ln_rt");}if(!e||!r)err("defc: bad object");__atomic_store_n(r,rt_cur,__ATOMIC_RELAXED);V o=PTR(mkvec(0));for(;e->s;e++){Native*t=(Native*)mk(sizeof(Native),T_NATIVE,0,0);t->f=(Nat)e->f;t->name=e->s;t->lo=t->hi=e->n;t->fl=0;o=vpush(o,immortal(PTR(t)));}dec(a[0]);dec(a[1]);return o;}
static V native_global(V x);
NAT(f_native){ND;impure("native");V x=a[0];a[0]=NIL;if(IS(x,T_FN)){V y=native_global(x);if(y){dec(x);return y;}}immortal(x);return eval_native(x);}
static V eval_native(V form){bool on=vm->natmode;struct Nl mine={0},*up=vm->nl;vm->nl=&mine;vm->natmode=true;Arena*sa=vm->arena;Fc*sf=vm->curf;vm->arena=0;vm->curf=0;Fc f={0};Node*b=an(&f,form,true);Proto*p=compile_fn(&f,b,0,0,NIL,0);vm->curf=sf;while(vm->arena){Arena*a=vm->arena;vm->arena=a->next;free(a);}vm->arena=sa;vm->natmode=on;
 free(vm->cpend);Buf c=emitc(0,0);vm->cpend=c.s;const struct LnAot*m=dlsym(cload(c.s,c.n,""),"ln_aot");vm->cpend=0;free(c.s);if(!m)err("compile: no code in the object");bool have=false;for(int i=0;i<vm->naots;i++)have|=vm->aots[i]==m;if(!have)natload(m);for(int i=0;i<nnp;i++)natattach(nps[i]);free(nps);vm->nl=up;return call(p->self,0,0);}

// (native f) for a function defined with def or defn: its definition, and those of the functions it names, are
// compiled again with code (equal by content, so nothing else changes) and given C. 0 when f is no such function.
static V native_global(V x){int g=-1;for(u32 i=0;i<vm->ngl;i++)if(vm->gl[i].v==x&&vm->gl[i].form&&!vm->gl[i].std){g=(int)i;break;}if(g<0)return 0;
 int*todo=malloc(sizeof(int)*vm->ngl),nt=0;bool*seen=calloc(vm->ngl,1);todo[nt++]=g;seen[g]=true;
 for(int i=0;i<nt;i++){V u=vm->gl[todo[i]].uses;if(!u)continue;for(u32 j=0;j<OBJ(u)->n;j+=2){int d=gfind(VEC(u)->d[j]);if(d>=0&&!seen[d]&&vm->gl[d].form&&!vm->gl[d].std&&IS(vm->gl[d].v,T_FN)){seen[d]=true;todo[nt++]=d;}}}
 bool on=vm->natmode;struct Nl mine={0},*up=vm->nl;vm->nl=&mine;vm->natmode=true;jmp_buf jb,*old=vm->err_jb;if(setjmp(jb)){vm->err_jb=old;vm->natmode=on;vm->nl=up;free(mine.a);free(todo);free(seen);longjmp(*vm->err_jb,1);}vm->err_jb=&jb;
 for(int i=nt;i--;){V r=eval(vm->gl[todo[i]].form);dec(r);}vm->natmode=on;
 free(vm->cpend);Buf c=emitc(0,0);vm->cpend=c.s;const struct LnAot*m=dlsym(cload(c.s,c.n,""),"ln_aot");vm->cpend=0;free(c.s);if(!m)err("compile: no code in the object");bool have=false;for(int i=0;i<vm->naots;i++)have|=vm->aots[i]==m;if(!have)natload(m);for(int i=0;i<nnp;i++)natattach(nps[i]);
 vm->err_jb=old;free(nps);vm->nl=up;free(todo);free(seen);V y=vm->gl[g].v;inc(y);return y;}
static bool simpledef(V x){if(!IS(x,T_VEC)||OBJ(x)->flag!=1||!OBJ(x)->n)return false;V h=VEC(x)->d[0];if(h==SYM("defn")||h==vm->s_defmacro||h==vm->s_defop||h==SYM("import"))return true; /* import: a compiled program compiles what it imports too */if(h!=vm->s_def||OBJ(x)->n!=3)return false;V y=VEC(x)->d[2];if(!IS(y,T_VEC))return !ISSYM(y);return isfn(y)||(OBJ(y)->n&&VEC(y)->d[0]==vm->s_quote);}
static void imp_cascade(void);
static V eval(V form){Arena*sa=vm->arena;Fc*sc=vm->curf;vm->arena=0;vm->curf=0;Fc f={0};int nc0=vm->nchkc;
 ImpSt isv=vm->imp;bool onm=vm->no_imp,olx=vm->lax;vm->imp=(ImpSt){0};vm->no_imp=vm->lax=false;jmp_buf jb,*oj=vm->err_jb;if(setjmp(jb)){vm->err_jb=oj;vm->imp=isv;vm->no_imp=onm;vm->lax=olx;longjmp(*vm->err_jb,1);}vm->err_jb=&jb;
 Node*b=an(&f,form,true);Proto*p=compile_fn(&f,b,0,0,NIL,0);vm->err_jb=oj;vm->imp=isv;vm->no_imp=onm;vm->curf=sc;
 while(vm->arena){Arena*a=vm->arena;vm->arena=a->next;free(a);}vm->arena=sa;if(vm->defsonly&&!simpledef(form)){for(int i=nc0;i<vm->nchkc;i++)if(vm->chkc[i].n==-1)vm->chkc[i].n=-2;return NIL;}V r=call(p->self,0,0);if(vm->nimp_changed&&!vm->imp_busy)imp_cascade();return r;}
/* a function whose callee now takes other *names* than when it was compiled is compiled again, from its def */
static void imp_cascade(void){int guard=0;while(vm->nimp_changed&&guard++<100000){int c=vm->imp_changed[--vm->nimp_changed];V k=vm->gl[c].sym,cu=impv(c);
 for(u32 d=0;d<vm->ngl;d++){V u=vm->gl[d].uses;if(!u||!vm->gl[d].form||(int)d==c)continue;for(u32 i=0;i<OBJ(u)->n;i+=2)if(VEC(u)->d[i]==k){if(!veq(VEC(u)->d[i+1],cu)){V r=eval(vm->gl[d].form);dec(r);}break;}}}}
// The prelude's functions compile when something first names them (gfind), which keeps startup short.
static void force(int g){V form=vm->gl[g].lazy;vm->gl[g].lazy=NIL;int of=vm->fcur;i64 g0=vm->gsn,gi=vm->gsin,h0=(i64)vm->hynext,hi=vm->hyin;vm->gsin=vm->hyin=0;vm->fcur=0;
 if(imgforce(g))vm->nimgf++;else{vm->fcur=g+1;bool ob=vm->booting,od=vm->defsonly;vm->booting=true;vm->defsonly=false;int ol=vm->an_line;const char*os=vm->esrc,*oe=vm->esrc_e;vm->an_line=0;vm->esrc=vm->esrc_e=0;if(!ISPTR(form)){Rd q={prelude+(IVAL(form)>>1),prelude+sizeof prelude-1,1};int on=vm->rd_nolines;bool oj=vm->judging;vm->rd_nolines=0;vm->judging=false;form=immortal(rd(&q));vm->rd_nolines=on;vm->judging=oj;} /* marked by the index: its text is read only now */V r=eval(form);dec(r);vm->an_line=ol;vm->esrc=os;vm->esrc_e=oe;vm->booting=ob;vm->defsonly=od;vm->ntxtf++;vm->fcur=0;{Glob*G=&vm->gl[g];G->txt=true;G->gsd=(u32)(vm->gsn-g0-vm->gsin);G->hyd=(u32)((i64)vm->hynext-h0-vm->hyin);}if(vm->imgchk)imgcheck(g);if(vm->imgst>1&&vm->bootv)fprintf(stderr,"image: %s compiled from text\n",nm(vm->gl[g].sym));}
 vm->gsin=gi+(vm->gsn-g0);vm->hyin=hi+((i64)vm->hynext-h0);vm->fcur=of;if((u32)g<vm->nboot){vm->bootv[g]=vm->gl[g].v;if(vm->gl[g].inlined)gs_def(g);}}
static bool lazydef(V x){if(!vm->lazyboot||!IS(x,T_VEC)||OBJ(x)->flag!=1||OBJ(x)->n<4)return false;V h=VEC(x)->d[0],m=VEC(x)->d[1];if(!ISSYM(h)||(strcmp(nm(h),"defn")&&strcmp(nm(h),"defmacro"))||!ISSYM(m))return false;
 u32 i=m>>3;int g=i<vm->csymglob?vm->symglob[i]-1:-1;if(g<0)g=gslot(m);if(vm->gl[g].v!=HOLE||vm->gl[g].lazy!=NIL)return false;inc(x);vm->gl[g].lazy=immortal(x);vm->gl[g].declared=vm->gl[g].lz=true;return true;}
// Evaluate every form in src. Returns 0 on success; *out gets the last value (owned).
// ───── Errors people read: the message, where, the line, and a hint
static int edist(const char*a,const char*b){int n=(int)strlen(a),m=(int)strlen(b);if(n>30||m>30)return 99;int d[32][32];for(int i=0;i<=n;i++)d[i][0]=i;for(int j=0;j<=m;j++)d[0][j]=j;
 for(int i=1;i<=n;i++)for(int j=1;j<=m;j++){int c=d[i-1][j-1]+(a[i-1]!=b[j-1]);if(d[i-1][j]+1<c)c=d[i-1][j]+1;if(d[i][j-1]+1<c)c=d[i][j-1]+1;if(i>1&&j>1&&a[i-1]==b[j-2]&&a[i-2]==b[j-1]&&d[i-2][j-2]+1<c)c=d[i-2][j-2]+1;d[i][j]=c;}return d[n][m];}
static const char*ekind(void){if(IS(vm->err_last,T_MAP)){V e=mget(vm->err_last,vhash(kw("error")),kw("error"));if(ISKW(e))return nm(e);}return "error";}
static void hint(Buf*b){const char*m=vm->err_msg;const char*u=strstr(m,"undefined: ");
 if(u){const char*w=u+11;char best[3][64];int nb=0,bd=3;size_t wl=strcspn(w," \n");char word[64];snprintf(word,sizeof word,"%.*s",(int)(wl<63?wl:63),w);
  static const char*alias[][2]={{"defmulti","defmethod: methods are chosen by the kinds of all the arguments, with no dispatch function"},{"defprotocol","defmethod on each function: generic functions dispatch on all their arguments' kinds"},{"rationalize","(import \"std/ratio\" :as q) (q/rationalize x)"},{"numerator","std/ratio: q/numerator"},{"cons","(into [x] xs), or conj to add at the end"},{"seq","the collection itself: map, filter and reduce take any collection"},{"atom","(hold v (fn [*st*] body)): in body, @*st*, reset! and swap! read and replace the state; values never change"},{"ref","(hold v (fn [*st*] body)): in body, @*st*, reset! and swap! read and replace the state; values never change"},{"volatile!","(hold v (fn [*st*] body)): in body, @*st*, reset! and swap! read and replace the state; values never change"},{"defun","defn"},{"lambda","fn"},{"setq","let, or state: (hold v (fn [*st*] body))"},{"progn","do"},{"begin","do"},{"reduced","(escape (fn [*return*] ... (*return* v))): *return* ends the reduce with v"},{"each","doseq"},{"letfn","defn at top level, or (fn name [args] ...) for a local function"},
 {"throw","raise"},{"error","(raise {:error :kind :message \"...\"})"},{"car","first"},{"cdr","rest"},{"cadr","second"},{"call/cc","(run f): f is given q, and (r done ask) gives the rest of f as k when f asks; for an escape, (escape (fn [*return*] ...))"},{"call/ec","(escape (fn [*return*] ... (*return* v)))"},{"let/ec","(escape (fn [*return*] ... (*return* v)))"},{"return","(escape (fn [*return*] ... (*return* v))): *return* is a name in earmuffs, passed for you"},{"break","(escape (fn [*return*] ... (*return* v)))"},{"amb","(all-results (fn [*choose*] ... (*choose* xs))), or first-result"},{"generator","(yields (fn [*yield*] ...)) for all of them at once, or (generate (fn [*yield*] ...)) for a sequence made as it is read"},{"fiber","(generate (fn [*yield*] ...)) for a generator; (run f) to resume code by hand"},{"handle","a run: (run f) gives f a question to ask, and its caller answers it, once, many times or never; the usual ones are escape, yields, generate, all-results and hold"},{"perform","a run: (run f) gives f a question to ask, and its caller answers it, once, many times or never; the usual ones are escape, yields, generate, all-results and hold"},{"resume","a run: ((run f) done ask) gives ask the rest k, and (k answer) carries on"},{"coroutine","(generate (fn [*yield*] ...)) for a generator; (run f) to resume code by hand: ((run f) done ask) gives ask the rest k"},{"lazy","(memoize (fn [] e)): call it to get the value, computed once"},{"delay","(memoize (fn [] e)): call it to get the value, computed once"},{"force","a call: (d), where d is (memoize (fn [] e))"},{"lazy-seq","(lazy-cons x more) makes one, more worked out when read; map, filter, iterate, (range), cycle, repeat and generate give them too"},{"cons-stream","(lazy-cons x more)"},{"stream-cons","(lazy-cons x more)"},{"while","loop and recur, or doseq and dotimes"},{"condp","match, or cond: (cond (= x 1) :a (= x 2) :b :else :c)"},{"cond->","(let [x v x (if t (f x) x)] x), or ->"},{"cond->>","(let [x v x (if t (f x) x)] x), or ->>"},{"some->>","some->, or when-let"},{"pr","(*print* (pr-str x))"},{"printf","(*print* (format fmt args...))"},{"binding","let: (let [*x* v] body) gives *x* to the functions body calls"},{"call-with-current-continuation","(run f): f is given q, and (r done ask) gives the rest of f as k when f asks"},
 {"define","def, or defn for a function"},{"display","*print*"},{"newline","(*println*)"},{"let*","let: its bindings are already made in order"},{"letrec","defn at top level, or (fn name [args] ...) for a local function that calls itself"},{"quotient","quot"},{"remainder","rem"},{"modulo","mod"},{"expt","pow (integers give an integer)"},{"pair?","vector? (lists are vectors)"},{"list?","vector? (lists are vectors)"},{"caddr","(nth v 2)"},{"cddr","(drop 2 v)"},{"exact->inexact","double"},{"inexact->exact","int"},{"float","double"},{"runtime","(*clock*), in milliseconds"},{"else",":else, in cond"},{"split","str/split (a string or a PEG)"},{"lines","str/split-lines"},{"deftest","(test expr expected) forms in a *_test.lun file, run by lunula test"},{"md5","str/md5"},{"sha256","str/sha256 (digest is of a value)"},{"string-split","str/split"},{"null?","empty? or nil?"},{"eq?","="},{"equal?","="},{"eqv?","="},{"length","count"},{"len","count"},
 {"string-append","str"},{"append","concat, or into"},{"list-ref","nth"},{"vector-ref","nth"},{"hash-table","a map: {}"},{"dict","a map: {}"},{"require","(import \"lib.lun\" :as m), or (import \"std/NAME\" :as m)"},{"ns","import: there are no namespaces"},{"assert","(when-not ok (raise {:error :assert :message \"...\"}))"},
 {"re-find","peg-find: there are PEGs instead of regular expressions"},{"re-seq","peg-find-all: there are PEGs instead of regular expressions"},{"re-matches","peg-match: there are PEGs instead of regular expressions"},{"atom?","not a collection: (not (or (vector? x) (map? x) (set? x)))"},
 {"var","def"},{"string/join","str/join"},{"string/split","str/split"},{"string/format","format"},{"os/shell","(*sh* [\"prog\" \"arg\"] nil)"},{"os/getenv","*getenv*"},{"file/read","*slurp*"},{"-main","(defn main [] ...): the host calls it, giving it the names in earmuffs it uses"},{"write","(*print* (pr-str x)), which the host gives"},{"command-line-args","*args*, a vector the host gives"},{"random","(*rand*)"},{"array","a vector: []"},{"table","a map: {}"},{"yield","*yield*, a name in earmuffs: (yields (fn [*yield*] ... (*yield* x))), or generate"}};
  if(strlen(word)<100){char t[104];snprintf(t,sizeof t,"*%s*",word);V h=hostget(SYM(t));if(h!=NIL){dec(h);bs(b,"\n  hint: the host gives it as ");bs(b,t);bs(b,": (");bs(b,t);bs(b," ...). A name in earmuffs is passed for you to the functions that use it");return;}}
  if(!strcmp(word,"unquote")||!strcmp(word,"unquote-splicing")){bs(b,"\n  hint: ~ and ~@ belong inside a backquote template, `(f ~x ~@xs); outside one there is nothing to fill in");return;}
  if(vm->hyundef&&HCOL(vm->hyundef)>HGLOB&&!strcmp(word,nm(vm->hyundef))){vm->hyundef=0;bs(b,"\n  hint: a macro wrote this name. A name a macro writes is the macro's own local or a global, never a local of the code that uses the macro; in the macro, (capture '");bs(b,word);bs(b,") is the name as its user wrote it");return;}vm->hyundef=0;
  for(u32 i=0;i<sizeof alias/sizeof*alias;i++)if(!strcmp(alias[i][0],word)){bs(b,"\n  hint: there is no ");bs(b,word);bs(b,"; use ");bs(b,alias[i][1]);return;}
  for(u32 g=0;g<vm->ngl;g++){if((vm->gl[g].v==HOLE&&vm->gl[g].lazy==NIL)||!vm->gl[g].v)continue;const char*c=nm(vm->gl[g].sym);c+=2*!strncmp(c,"./",2); /* lunula check: the file's own names */if(*c=='%')continue;if(strlen(word)<3||strlen(c)<3)continue;int d=edist(word,c);int lim=strlen(word)<5?1:2;if(d>lim||d==0)continue;
   if(d<bd){bd=d;nb=0;}if(d==bd&&nb<3)snprintf(best[nb++],64,"%s",c);}
  if(nb){bs(b,"\n  hint: did you mean ");for(int i=0;i<nb;i++){if(i)bs(b,i==nb-1?" or ":", ");bs(b,"`");bs(b,best[i]);bs(b,"`");}bs(b,"?");}
  else bs(b,"\n  hint: nothing has that name here. def it (at top level) before code that runs uses it, or bind it with let");return;}
 static const char*h[][2]={{"no handler for","a question is answered by the run that gave it: call it while that run, answer, yields, all-results or hold is around"},
  {"not a number: nil","a nil reached arithmetic: a missing map key, (first []) or an if without an else?"},
  {"stack overflow","the recursion is too deep: a call in tail position uses no stack, so carry the result in a loop and recur"},
  {"too deeply","the data or recursion is too deep: a call in tail position runs in constant space"},
  {"names this function","a function never changes; give the new value a new name"},
  {"is shared","the place is used elsewhere at the same time; take a copy, or finish one use first"},
  {"unexpected )","there is a ) with no ( to close: count the parens on this line"},
  {"unexpected end","a ( or [ or { or \" is never closed: the form starts on this line"},
  {"def belongs at top level","inside a function, (let [x ...]) binds a local name; a value that changes as code repeats is a loop name that recur rebinds"},
  {"there is no std/test","tests are (test expr expected) forms in a *_test.lun file, no library needed: lunula test runs them, and --accept fills in what they got"},{"reduce: expected 3 arguments","reduce always takes an initial value: (reduce f init coll), as (reduce + 0 xs)"},{"min: wrong number of arguments (0)","min and max take at least one value; over a collection that may be empty, (reduce min init xs)"},{"max: wrong number of arguments (0)","min and max take at least one value; over a collection that may be empty, (reduce max init xs)"},};
 for(u32 i=0;i<sizeof h/sizeof*h;i++)if(strstr(m,h[i][0])){bs(b,"\n  hint: ");bs(b,h[i][1]);return;}}
static void srcline(Buf*b,const char*src,const char*e,int line,int off){const char*p=src;for(int l=1;l<line&&p<e;p++)if(*p=='\n')l++;const char*q=p;while(q<e&&*q!='\n')q++;
 char t[32];snprintf(t,32,"\n %4d | ",line+off);bs(b,t);bput(b,p,(size_t)(q-p)>160?160:(size_t)(q-p));}
static const char*errshow(void){Buf b={0};bs(&b,"error: ");bs(&b,vm->err_msg);bs(&b," [:");bs(&b,ekind());bs(&b,"]");
 int k=-1;for(int i=0;i<vm->ntrc;i++)if(vm->trc[i].line>0&&vm->trc[i].p->src){k=i;break;}
 if(vm->eloc_set&&vm->eloc_s){srcline(&b,vm->eloc_s,vm->eloc_e,vm->eloc_line,0);if(vm->eloc_name){bs(&b,"\n  in ");bs(&b,vm->eloc_name);}k=-1;} /* found while compiling an imported file */
 if(k>=0){srcline(&b,vm->trc[k].p->src,vm->trc[k].p->src_e,vm->trc[k].line,vm->trc[k].p->src==vm->esrc?vm->eoff:0);
  for(int i=0;i<vm->ntrc;i++){Proto*p=vm->trc[i].p;if(p->name==NIL&&!vm->trc[i].line)continue;if(i&&i==vm->ntrc-1&&!vm->trc_more&&p->name==NIL&&p->src==vm->esrc&&vm->esrc&&vm->trc[i].line==vm->eline)break; /* the top-level form: said below */char t[200];snprintf(t,sizeof t,"\n  %s %s",i?"called from":"in",p->name==NIL?"a fn":nm(p->name));bs(&b,t);
   if(vm->trc[i].line){const char*fnm=srcname(p->src);snprintf(t,sizeof t,", line %d%s%s",vm->trc[i].line,fnm?" of ":"",fnm?fnm:"");bs(&b,t);}if(vm->trc[i].n>1){snprintf(t,sizeof t," (%d times)",vm->trc[i].n);bs(&b,t);}}if(vm->trc_more){char t[64];snprintf(t,sizeof t,"\n  ... and %d more",vm->trc_more);bs(&b,t);}
  if(vm->esrc&&vm->eline>0&&(vm->trc[vm->ntrc-1].line!=vm->eline||(vm->ntrc>1&&vm->trc[vm->ntrc-1].p->name==NIL))){char t[64];snprintf(t,sizeof t,"\n  from the top-level form at line %d",vm->eline+vm->eoff);bs(&b,t);}}
 else if(vm->eloc_set&&vm->eloc_s){}
 else if(vm->esrc&&vm->eline>0){int al=vm->an_line>>LNB?0:vm->an_line,el=al>=vm->eline?al:vm->eline; /* found while compiling: the innermost form */const char*p=vm->esrc;for(int l=1;l<el&&p<vm->esrc_e;p++)if(*p=='\n')l++;const char*q=p;while(q<vm->esrc_e&&*q!='\n')q++;char t[32];snprintf(t,32,"\n %4d | ",el+vm->eoff);bs(&b,t);bput(&b,p,(size_t)(q-p)>160?160:(size_t)(q-p));}
 hint(&b);snprintf(vm->err_full,sizeof vm->err_full,"%s",b.s);free(b.s);return vm->err_full;}
/* lunula check: an error that ended a form. A macro that read a global whose def did not run (its value is made when the program runs) says nothing of the program */
static void chk_err(int im){const char*m=vm->err_msg;if(im&&!strncmp(m,"undefined: ",11))fprintf(stderr,"%s:%d: not checked: a macro here reads %s, which has its value only when the program runs\n",vm->chkf,CHKLINE+vm->eoff,m+11+2*!strncmp(m+11,"./",2));else chk_say(CHKLINE,"%s",m);}
/* a def anywhere in the text declares its name, quoted too: (eval '(def x 1)) defines x when the program runs. A file may be a library, which can name what it defines as a built-in is named:
   in a file with such a name every top-level name is read as whoever imports the file reads it, with a prefix (chkall: the second pass); in any other file none is (a macro may take a name apart) */
static void chk_decl(V x,bool top){if(!IS(x,T_VEC))return;Vec*v=VEC(x);V h=v->o.n>2&&v->o.flag==1?HB(v->d[0]):NIL,m=h!=NIL?v->d[1]:NIL;
 if(ISSYM(m)&&(h==vm->s_def||h==SYM("defn")||h==vm->s_defmacro)){int g=gfind(m);bool b=top&&!strchr(nm(m),'/')&&g>=0&&(vm->gl[g].v!=HOLE||vm->gl[g].lazy!=NIL);vm->chkall|=b;if(b||(top&&vm->chkall)){char q[300];snprintf(q,sizeof q,"./%s",nm(m));m=SYM(q);vm->chkn=mset(vm->chkn,v->d[1],m);}if(h!=vm->s_defmacro){g=gslot(m);vm->gl[g].declared=true;}}
 for(u32 i=0;i<v->o.n;i++)chk_decl(v->d[i],false);}
#ifndef LN_LIB
static void chk_end(void){int mg=gfind(SYM("main"));
 for(int i=vm->nchkc;mg>=0&&i--;)if(vm->chkc[i].g==mg&&vm->chkc[i].n<0){for(u32 j=0;j<impn(mg);j++){V k=VEC(vm->gl[mg].imp)->d[j],h=hostget(k);if(h==NIL)chk_say(vm->chkc[i].line,"main needs %s, which the host does not give: bind it inside main, with (let [%s ...] ...), or check its spelling",nm(k),nm(k));dec(h);}break;} /* as the host says when it calls main */
 for(int i=0;i<vm->nchkc;i++){struct Cc c=vm->chkc[i];V v=vm->gl[c.g].v;if(c.n<0||vm->gl[c.g].macro||(c.v!=HOLE&&c.v!=v))continue; /* judged by the one definition the call can reach */
  bool sure=true;for(int j=0;j<vm->nchkc;j++)if(vm->chkc[j].g==c.g&&vm->chkc[j].n==-2)sure=false;if(!sure)continue;const char*nmg=nm(vm->gl[c.g].sym);nmg+=2*!strncmp(nmg,"./",2);int k=(int)impn(c.g);
  if(IS(v,T_NATIVE)){Native*t=(Native*)OBJ(v);if(c.n<t->lo||(t->hi>=0&&c.n>t->hi))chk_say(c.line,"%s: wrong number of arguments (%d)",nmg,c.n);}
  else if(IS(v,T_FN)){Proto*p=FN(v)->p;if(p->sig==-2){if(!k&&!p->rest&&c.n>p->npar-1)chk_say(c.line,"%s: no arity takes %d argument%s",nmg,c.n,c.n==1?"":"s");}
   else if((p->rest?c.n<p->npar-k:c.n!=p->npar-k)&&arity_alt(v,c.n)==HOLE)chk_say(c.line,"%s: expected %d%s arguments, got %d",nmg,p->npar-k,p->rest?"+":"",c.n);}}}
#endif
static int eval_src(const char*src0,size_t n,V*out){const u8*bx=vm->booting&&src0==prelude?vm->bix:0; /* the prelude, and its index says where its forms are: only those run now are read */char*src=bx?(char*)(uintptr_t)src0:vkeep(malloc(n+1));if(!bx){memcpy(src,src0,n);src[n]=0;} /* kept: the functions compiled from it point into it for their errors */
 if(vm->jsrc==src0)vm->jsrc=src;
 jmp_buf jb,*old=vm->err_jb;V last=NIL;Rd r={src,src+n,1};vm->rd_nolines=0;vm->an_line=0;const char*osrc=vm->esrc,*osrc_e=vm->esrc_e;int oline=vm->eline;vm->edepth++;vm->esrc=src;vm->esrc_e=src+n;vm->eline=0;int*volatile lines=0;u32*volatile lk=0;volatile u32 nlines=0,ci=0;V volatile fsv=NIL,lastv=NIL;Arena*sa=vm->arena;
 if(setjmp(jb)){int im=vm->in_macro;vm->err_jb=old;vm->draining=false;vm->in_macro=0;vm->nqst=0;vm->rd_pct=0;vm->arena=afree(sa);vm->curf=0;if(CHK&&ci&&vm->edepth==1){vm->nlbl=vm->lbl_moved=0;errtext();chk_err(im);vm->err_jb=&jb;goto more;} /* lunula check: the error ends its form, not the file */dec(fsv);dec(lastv);vm->nlbl=vm->lbl_moved=0;errtext();free(lines);free(lk);if(--vm->edepth>0){vm->esrc=osrc;vm->esrc_e=osrc_e;vm->eline=oline;}return 1;}vm->err_jb=&jb;
 V fs=PTR(mkvec(0));fsv=fs;if(bx){Ir z={bx,0,0};u32 nf=(u32)iru(&z);lines=malloc(sizeof(int)*(nf+1));lk=malloc(4ull*(nf+1));for(u32 i=0;i<nf;i++){u32 off=(u32)iru(&z);lines[i]=(int)iru(&z);u32 k=(u32)iru(&z);lk[i]=k;nlines=i+1;if(k)fs=vpush(fs,INT((u64)off<<1|(k&1)));else{Rd q={src+off,src+n,lines[i]};vm->eline=q.line;fs=vpush(fs,rd(&q));}fsv=fs;}}
 else for(;;){ws(&r);if(r.p>=r.e)break;vm->eline=r.line;{int*l2=realloc(lines,sizeof(int)*(nlines+1));l2[nlines]=r.line;lines=l2;nlines=nlines+1;}if(vm->brec&&vm->booting&&!vm->bootv){if(!(vm->nbx&(vm->nbx+1)))vm->bx=realloc(vm->bx,sizeof*vm->bx*(2*vm->nbx+2));vm->bx[vm->nbx++]=(struct Bx){(u32)(r.p-src),(u32)r.line,0};}fs=vpush(fs,rd(&r));fsv=fs;}
 V sd=SYM("defn");if(!bx)for(u32 i=0;i<OBJ(fs)->n;i++){V x=VEC(fs)->d[i];if(IS(x,T_VEC)&&OBJ(x)->flag==1&&OBJ(x)->n>2){V h=VEC(x)->d[0],m=VEC(x)->d[1];if(ISSYM(m)&&(h==sd||h==vm->s_def||h==vm->s_defop)){int g=gslot(m);vm->gl[g].declared=true;}}}  // later definitions in this source can be named early
 if(CHK&&vm->edepth==1){vm->chkn=PTR(mknew(0,4));for(int k=0;k<1+vm->chkall;k++)for(u32 i=0;i<OBJ(fs)->n;i++)chk_decl(VEC(fs)->d[i],true);immortal(vm->chkn);}
 more:fs=fsv;last=lastv;while(ci<OBJ(fs)->n){u32 i=ci++;vm->eline=lines[i];vm->an_line=0;if(bx){if(lk[i]){Glob*G=&vm->gl[(lk[i]>>1)-1];G->lazy=VEC(fs)->d[i];G->declared=G->lz=true;continue;}}else{if(vm->booting&&!vm->bootv)pumark(VEC(fs)->d[i]);if(lazydef(VEC(fs)->d[i])){if(vm->brec&&vm->booting&&!vm->bootv&&vm->edepth==1){V x=VEC(fs)->d[i];vm->bx[i].k=(u32)(gfindq(VEC(x)->d[1])+1)<<1|(VEC(x)->d[0]==vm->s_defmacro);}continue;}}V y=eval(CHK&&vm->edepth==1?immortal(renm(VEC(fs)->d[i],vm->chkn)):VEC(fs)->d[i]);dec(last);last=y;lastv=y;}
 fsv=lastv=NIL;free(lines);free(lk);dec(fs);vm->err_jb=old;*out=last;vm->esrc=osrc;vm->esrc_e=osrc_e;vm->eline=oline;vm->edepth--;return 0;}
#ifndef LN_LIB
static int chk_file(const char*in){FILE*f=fopen(in,"rb");if(!f){perror(in);return 1;}Buf b={0};char t[4096];size_t n;bput(&b,"",0);while((n=fread(t,1,4096,f)))bput(&b,t,n);fclose(f);V o;vm->chkf=in;vm->defsonly=vm->io_vis=true;vm->nocopy=2; /* no copies: every call by name is a call, on its own line */
 snprintf(vm->ldir,sizeof vm->ldir,"%s",in);char*sl=strrchr(vm->ldir,'/');if(sl)*sl=0;else snprintf(vm->ldir,sizeof vm->ldir,".");if(eval_src(b.s,b.n,&o))chk_say(vm->eline,"%s",vm->err_msg);else chk_end();fflush(stdout);return vm->chkb.n>0;}
#ifdef LN_AOT
extern const struct LnAot ln_aot;
static void natstat(void){fprintf(stderr,"native: %d of %d functions compiled as the program ran found their C\n",vm->nathit,vm->natn);} /* LN_NATSTAT=1 (2: and names each that found none): such a function still runs, as bytecode, so only this shows it */
#else
static int compile_file(const char*in,const char*out);
#endif
#endif
/* whether a built-in written in Lunula is named by another one (or by a macro's code): then redefining it would change
   them, so it is closed; one no other built-in names (gcd, sum...) a program may take for its own */
static bool vhas(V x,V s){if(x==s)return true;if(IS(x,T_VEC)){for(u32 i=0;i<OBJ(x)->n;i++)if(vhas(VEC(x)->d[i],s))return true;}return false;}
static bool src_uses(const char*src,size_t n,V s,bool skipown){Rd r={src,src+n,0};bool hit=false;
 for(;!hit;){ws(&r);if(r.p>=r.e)break;V x=rd(&r);bool own=skipown&&IS(x,T_VEC)&&OBJ(x)->n>=2&&VEC(x)->d[1]==s;hit=!own&&vhas(x,s);dec(x);}return hit;}
static bool prelude_uses(V s){int onl=vm->rd_nolines;vm->rd_nolines=1;bool hit=src_uses(prelude,sizeof prelude-1,s,true); /* and the std library: (import "std/csv") must not change with it */
 for(int i=0;!hit&&stdlibs[i].name;i++)hit=src_uses(stdlibs[i].src,stdlibs[i].n,s,false);vm->rd_nolines=onl;return hit;}
static int natflags(const char*s){static const char*aware[]={"%plain?","%same?","%seq?","%seq-any?","%count-e","%nth0","%drop","empty?","conj","%into","assoc","dissoc","get","nth","count","contains?","pop","peek","vector","list","hash-map","type","not","=","raise","pr-str","str","compare","vector?","map?","owned","%line","hash","%later-form","%memo","%chas","%cget","%cput","%crefs","%cfn",0},
 *reads[]={"nth","get","count","contains?","peek","type","not","=","<","<=",">",">=","compare","hash","mod","quot","rem","/","sqrt","+","-","*","min","max","name","ord","parse-int","subs","bit-and","bit-or","bit-xor","bit-shift-right","bit-shift-left","bit-not","bit-test","bit-set","bit-clear","str/md5","str/sha256","%nth0","keys","vals","entries","pr-str","vector?","map?",0},
 *eff[]={"%method-add!","%method-decl!","%derive!","%promote!","%mlookup","%eval-with","%host","%host-get","%quiet-begin","%quiet-end","raise","gensym","owned","%copies","%live","%shares","%refs","%clock","%peg","%peg-find","%memo","%crefs","%chas","%cget","%cput","%cfn","eval","native","%cload","%judged","%import","%out-begin","%out-end","%watch","%undef","%kinds","%http-serve","%doc-of","%macro-of","thaw","%here","append-file","%run-level","%mark-run","%in-place","%in-place-each","%run-state",0};int f=0;

 static const char*fast[]={"assoc","conj","mod","quot","rem","get","%nth0","bit-and","bit-or","bit-xor",0};for(int i=0;fast[i];i++)if(!strcmp(s,fast[i]))f|=(i+1)<<8;
 for(int i=0;aware[i];i++)if(!strcmp(s,aware[i]))f|=1;for(int i=0;reads[i];i++)if(!strcmp(s,reads[i]))f|=2;for(int i=0;eff[i];i++)if(!strcmp(s,eff[i]))f|=4;return f;}
static void imgstat(void){if(!vm)return;if(vm->imgchk)fprintf(stderr,"image: %u entries read back as their text compiles\n",vm->nimgok);else fprintf(stderr,"image: %u built-ins from the image (%u functions), %u compiled from text; the prelude %s\n",vm->nimgf,vm->nimgl,vm->ntxtf,vm->bixon?"by its index":"read whole");} /* LN_IMGSTAT=1 (2: and names each one compiled from text) */
#if defined(LN_AOT)
#define BIX ln_aot.bix
#define BIXN ln_aot.nbix
#elif defined(LN_IMG)
#define BIX ln_pbix
#define BIXN LN_PBIXN
#else
#define BIX 0
#define BIXN 0
#endif
static void boot(void){__atomic_store_n(&unm_k[0],(V)(uintptr_t)&unm_proto,__ATOMIC_RELAXED);__atomic_store_n(&ipu_k[0],(V)(uintptr_t)&ipu_proto,__ATOMIC_RELAXED); /* the same in every VM */vm->stk=malloc(8ull*NSTK);vm->frs=malloc(sizeof(Frame)*NFRM);vm->fr_ip=calloc(NFRM,sizeof*vm->fr_ip);vm->fr_K=calloc(NFRM,sizeof*vm->fr_K);vm->tcs=calloc(NFRM,sizeof*vm->tcs);vm->stk_end=vm->stk+NSTK;vm->fr_end=vm->frs+NFRM;
#ifdef LN_AOT
 /* A built program's C holds names and globals by number. Each takes the number it had in the build before anything else
    can: the prelude read whole (LN_EAGER), or a name the program makes as it runs, would otherwise take one first. */
 for(u32 i=0;ln_names[i];i++)if(intern(ln_names[i],strlen(ln_names[i]))!=i){fprintf(stderr,"error: the names of this compiled program do not match this runtime (%s): compile it again\n",ln_names[i]);exit(1);}
 for(u32 i=0;i<ln_nglobs;i++){V s=(V)((u64)ln_globs[i]<<3|7);if(gslot(s)!=(int)i){fprintf(stderr,"error: the names of this compiled program do not match this runtime (%s): compile it again\n",nm(s));exit(1);}}
#endif
 const u8*bxg=bixnames(BIX,BIXN);
 vm->gen_m=vm->gen_par=vm->gen_pro=NIL;vm->gsy[0]=SYM("+");vm->gsy[1]=SYM("-");vm->gsy[2]=SYM("*");vm->gsy[3]=SYM("<");vm->s_question=SYM("%question");vm->s_inplace=SYM("%in place");vm->s_ipdone=SYM("%in place done");vm->s_fn=SYM("fn");vm->s_let=SYM("let");vm->s_if=SYM("if");vm->s_do=SYM("do");vm->s_def=SYM("def");vm->s_quote=SYM("quote");vm->s_loop=SYM("%loop");vm->s_recur=SYM("%recur");vm->s_amp=SYM("&");vm->s_qq=SYM("quasiquote");vm->s_uq=SYM("unquote");vm->s_uqs=SYM("unquote-splicing");vm->s_defmacro=SYM("defmacro");vm->s_update=SYM("update");vm->s_hm=SYM("hash-map");vm->s_set=SYM("%set!");SYM("%mark"); /* unused, but a QGET holds its keyword by number and digest hashes that: the names after this one keep theirs */vm->s_handle=SYM("%handle");vm->s_try=SYM("%try");vm->s_catch=SYM("catch");vm->s_finally=SYM("finally");vm->s_defop=SYM("%defop");vm->s_apply=SYM("apply");
 for(int i=0;nats[i].s;i++){Native*t=(Native*)mk(sizeof(Native),T_NATIVE,0,0);t->f=nats[i].f;t->name=nats[i].s;t->lo=nats[i].lo;t->hi=nats[i].hi;t->fl=natflags(nats[i].s);int g=gslot(SYM(nats[i].s));vm->gl[g].v=immortal(PTR(t));vm->gl[g].closed=true;}
 {static const char*an[]={"mod","quot","rem","bit-and","bit-or","bit-xor","bit-shift-left","bit-shift-right"};for(int i=0;i<8;i++){int g=gslot(SYM(an[i]));vm->arinat[i]=(Native*)OBJ(vm->gl[g].v);}}
 for(u32 i=0;i<sizeof pegname/sizeof*pegname;i++)vm->pegop[SYM(pegname[i].s)>>3]=pegname[i].op;
 static const struct{const char*s;Nat f;int n;}hosts[]={{"write",h_write,1},{"now",h_now,0},{"read-file",h_slurp,1},{"write-file",h_spit,2},{"append-file",h_append,2},{"exit",h_exit,1},{"getenv",h_getenv,1},{"env",h_env,0},{"cwd",h_cwd,0},{"stat",h_stat,1},{"lstat",h_lstat,1},{"list-dir",h_listdir,1},{"mkdir",h_mkdir,1},{"rm",h_rm,1},{"rename",h_rename,2},{"read-line",h_readline,0},{"read-stdin",h_readstdin,0},{"write-err",h_writeerr,1},{"sleep",h_sleep,1},{"tty?",h_tty,1},{"self-exe",h_selfexe,0},{"random",h_random,0},{"sh",h_sh,2}};
 for(u32 i=0;i<sizeof hosts/sizeof*hosts;i++)hostadd(hosts[i].s,hosts[i].n)->host=hosts[i].f;hostadd("args",0)->host=h_args;
 /* the same names are interned in every build: compiled code refers to symbols by their intern order */
 Ques*qh=hostadd("http-serve",3),*qc=hostadd("chdir",1);
#if !defined(LN_LIB)&&!defined(LN_AOT)
 qh->host=f_http;qc->host=f_chdir;
#else
 (void)qh;(void)qc;
#endif
 hostadd("clock",0)->host=f_clock;vm->cmd_args=immortal(PTR(mkvec(0)));
 
 vm->booting=true;vm->lazyboot=!getenv("LN_EAGER");{const char*e=getenv("LN_NOINLINE");vm->nocopy=!e?0:atoi(e)>=2?2:1;}{const char*e=getenv("LN_DIGESTS");if(e&&*e){vm->digson=1;atexit(digdump);}}V o;struct timespec bt0,bt1;clock_gettime(CLOCK_MONOTONIC,&bt0);if(bxg)bixglobs(bxg);int pe=eval_src(prelude,sizeof prelude-1,&o);vm->bix=0;clock_gettime(CLOCK_MONOTONIC,&bt1);if(getenv("LN_BOOTT"))fprintf(stderr,"prelude %.2f ms\n",(bt1.tv_sec-bt0.tv_sec)*1e3+(bt1.tv_nsec-bt0.tv_nsec)/1e6);vm->booting=false;vm->lazyboot=false;if(pe){fprintf(stderr,"prelude: %s\n",errshow());exit(1);}gslot(SYM("%argv"));{Native*t=(Native*)mk(sizeof(Native),T_NATIVE,0,0);t->f=f_capture;t->name="capture";t->lo=t->hi=1;t->fl=natflags("capture");int g=gslot(SYM("capture"));vm->gl[g].v=immortal(PTR(t));vm->gl[g].closed=true;} /* named after the prelude is read: a name interned before it would move the number of every symbol the prelude holds, and LOADV of a symbol is hashed by number */vm->nboot=vm->ngl;vm->bootv=malloc(8ull*(vm->ngl+1));for(u32 i=0;i<vm->ngl;i++)vm->bootv[i]=vm->gl[i].v;if(vm->brec)bixmake();
#if defined(LN_IMG)&&!defined(LN_AOT)
 imgset(ln_pimg,LN_PIMGN,0);if(vm->imgchk>1)for(u32 g=0;g<vm->ngl;g++)if(vm->gl[g].lazy!=NIL)force(g); /* LN_IMGCHECK=2: every entry now */
#endif
 {const char*e=getenv("LN_IMGSTAT");if(e&&*e&&!vm->imgst){vm->imgst=atoi(e);atexit(imgstat);}}}
// ───── Embedding: see lunula.h
static void enter(char*base){if(!vm->cur.fs)vm->cstack=base;}
static int e_eval(const char*s,size_t n,V*out){enter((char*)__builtin_frame_address(0));V o=NIL;bool ov=vm->io_vis;vm->io_vis=true;int e=eval_src(s,n,&o);vm->io_vis=ov;if(e)return 1;if(out)*out=o;else dec(o);return 0;}
static int e_call(V f,const V*args,int n,V*out){enter((char*)__builtin_frame_address(0));if(vm->pend_set){for(int i=0;i<n;i++)dec(args[i]);return 2;}jmp_buf jb,*old=vm->err_jb;V a[64];if(n>64){for(int i=0;i<n;i++)dec(args[i]);return 1;}for(int i=0;i<n;i++)a[i]=args[i];
 if(setjmp(jb)){vm->err_jb=old;vm->draining=false;if(vm->err_abort){vm->pend=vm->err_val;vm->pend_floor=vm->err_floor;vm->err_val=NIL;vm->pend_set=true;vm->err_abort=false;return 2;}vm->last_floor=vm->err_floor;errtext();return 1;}vm->err_jb=&jb;V o=call(f,a,n);vm->err_jb=old;if(out)*out=o;else dec(o);return 0;}
static V e_global(const char*s){int g=gfind(SYM(s));if(g<0||vm->gl[g].v==HOLE)return NIL;inc(vm->gl[g].v);return vm->gl[g].v;}
static void e_raise(V v){if(vm->pend_set){vm->pend_set=false;dec(v);throwx(vm->pend,vm->pend_floor,true);}throwx(v,v==vm->err_last?vm->last_floor:NOFLOOR,false);}
static void e_defop(const char*s,int n,ln_host h,void*ud){Ques*q=hostadd(s,n);q->uhost=h;q->ud=ud;}
/* the host's answer to a name in earmuffs: what %eval-with gave, then the prelude's %host-names, then *x* for a host
   question x an embedding added with ln_defop. Owned; NIL when the host does not give it */
static V hostget(V k){if(!ISSYM(k)||!isear(k))return NIL;if(vm->cur_env!=NIL){V r=e_get(vm->cur_env,k);if(r!=NIL)return r;}
 if(vm->hostnames==NIL){int g=gfind(SYM("%host-names"));if(g<0||vm->gl[g].v==HOLE)return NIL;vm->hostnames=immortal(call(vm->gl[g].v,0,0));}
 {V r=e_get(vm->hostnames,k);if(r!=NIL)return r;}const char*c=nm(k);size_t L=strlen(c);static const char*raw[]={"write","write-err","read-file","write-file","append-file","random","args",0};
 if(L>2&&L<120){char t[128];snprintf(t,sizeof t,"%.*s",(int)L-2,c+1);for(int i=0;raw[i];i++)if(!strcmp(raw[i],t))return NIL;Ques*q=hostfind(SYM(t));if(q&&(q->host||q->uhost))return PTR(q);}return NIL;} /* the question itself: calling it asks the host */
static int e_call_global(const char*s,const V*args,int n,V*out){int g=gfind(SYM(s));const char*why=0;char t[256];V b[64];int m=0;
 if(g<0||vm->gl[g].v==HOLE)why="is not defined";else for(u32 i=0;i<impn(g)&&!why;i++){V k=VEC(vm->gl[g].imp)->d[i];V h=hostget(k);if(h==NIL){snprintf(t,sizeof t,"needs %s, which the host does not give",nm(k));why=t;}else b[m++]=h;}
 if(!why&&n+m>64)why="has too many arguments";if(why){snprintf(vm->err_msg,sizeof vm->err_msg,"%s %s",s,why);for(int i=0;i<n;i++)dec(args[i]);for(int i=0;i<m;i++)dec(b[i]);return 1;}
 for(int i=0;i<n;i++)b[m++]=args[i];return e_call(vm->gl[g].v,b,m,out);}
static V e_string(const char*s,size_t n){return mkstr(s,n);}static V e_keyword(const char*s){return kw(s);}
static ln_type e_typeof(V v){if(v==NIL)return LN_NIL;if(v==TRUE||v==FALSE)return LN_BOOL;if(ISINTY(v))return LN_INT;if(ISFLO(v))return LN_FLOAT;if(ISKW(v))return LN_KEYWORD;if(ISSYM(v))return LN_SYMBOL;if(IS(v,T_STR))return LN_STRING;if(ISV(v))return LN_VECTOR;if(ISSET(v))return LN_SET;if(ISM(v))return LN_MAP;if(IS(v,T_TAGD)&&!isseq(v))return LN_TAGGED;return LN_FUNCTION;}
static bool e_to_int64(V v,int64_t*out){if(ISINT(v)){if(out)*out=IVAL(v);return true;}if(ISBIG(v)&&OBJ(v)->n==2){u64 m=(u64)BG(v)->d[0]|(u64)BG(v)->d[1]<<32;if(OBJ(v)->flag?m<=(1ull<<63):m<(1ull<<63)){if(out)*out=OBJ(v)->flag?(int64_t)(0-m):(int64_t)m;return true;}}return false;}
static int64_t e_as_int(V v){int64_t x=0;e_to_int64(v,&x);return x;}static double e_as_float(V v){return ISNUM(v)?num(v):0;}
static const char*e_as_string(V v,size_t*n){if(IS(v,T_STR)){if(n)*n=OBJ(v)->n;return STR(v)->s;}if(ISKW(v)||ISSYM(v)){if(n)*n=vm->names[v>>3].n;return nm(v);}if(n)*n=0;return 0;}
static V e_vector(const V*a,int n){Vec*v=mkvec(n);memcpy(v->d,a,8ull*n);return PTR(v);}static V e_map(void){return PTR(mknew(0,4));}
static size_t e_count(V v){return ISV(v)||ISM(v)?OBJ(v)->n:IS(v,T_STR)?(size_t)scount(v):0;}
static V e_nth(V v,size_t i){if(!ISV(v)||i>=OBJ(v)->n)return NIL;V r=vat(v,(u32)i);inc(r);return r;}
static bool e_keyok(V k,int d){if(d>64)return false;if(!ISPTR(k))return !ISLBL(k);switch(OBJ(k)->type){case T_STR:case T_FLO:case T_BIG:return true;
 case T_VEC:case T_OVEC:{V f=flat(k);for(u32 i=0;i<OBJ(f)->n;i++)if(!e_keyok(VEC(f)->d[i],d+1))return false;return true;}
 case T_MAP:case T_OMAP:{V f=flat(k);Map*m=MAP(f);u64 S=mslots(m->lg,m->o.n);for(u64 i=0;i<S;i++)if(m->e[i].h&&(!e_keyok(m->e[i].k,d+1)||!e_keyok(m->e[i].v,d+1)))return false;return true;}
 case T_TAGD:return !isseq(k)&&e_keyok(CACHE(k)->v,d+1);default:return false;}}
static V e_get(V m,V k){if(!ISM(m)||!e_keyok(k,0))return NIL;V r=mget(m,vhash(k),k);if(r==TOMB)return NIL;inc(r);return r;}
static V e_push(V v,V x){if(!ISV(v)){dec(x);return v;}return vadd(v,x);}static V e_set(V m,V k,V x){if(!ISM(m)||ISSET(m)||!e_keyok(k,0)){dec(k);dec(x);return m;}return mset(m,k,x);}
static V e_entries(V v){if(ISM(v)){V f=flat(v);inc(f);return mseq(f,2);}if(ISV(v)){V f=flat(v);inc(f);return f;}return NIL;}
static V e_tag(V v){return IS(v,T_TAGD)&&!isseq(v)?CACHE(v)->f:NIL;}
static V e_untag(V v){if(!IS(v,T_TAGD)||isseq(v))return NIL;V x=CACHE(v)->v;inc(x);return x;}
static char*e_print(V v){Buf b={0};bput(&b,"",0);pr(&b,v,true);return b.s;}
/* The API. Each function makes its VM the thread's for the call and puts back the one that was, so a host function of one VM may use another. */
#define IN(L,T,e) {LnVM*w_=vm;vm=(L);T r_=(e);vm=w_;return r_;}
#define INV(L,e) {LnVM*w_=vm;vm=(L);e;vm=w_;}
LnVM*ln_open(void){LnVM*w=vm,*m=vmnew();if(!m)return 0;char b;vm=m;vm->cstack=&b;boot();vm=w;return m;}
/* Its objects go wholesale, by the lists of what was allocated: no count is looked at, so a value the program still holds is gone too. Then the tables. */
void ln_close(LnVM*L){if(!L)return;for(int i=0;i<64;i++)free(L->scache[i].ix);while(L->nbig)if(!((uintptr_t)L->big[--L->nbig]&1))free(L->big[L->nbig]);free(L->big);
 for(u32 i=0;i<L->nchunk;i++){char*c=L->chunk[i];
#ifdef HUGEMAP
  if((uintptr_t)c&1){munmap(c-1,HUGE_AT);continue;}
#endif
  free(c);}
 free(L->chunk);while(L->nkmem)free(L->kmem[--L->nkmem]);free(L->kmem);for(u32 i=0;i<L->nnames;i++)free(L->names[i].s);free(L->names);free(L->ntab);
 for(u32 i=0;i<L->npkept;i++){Proto*p=L->pkept[i];free(p->code);if(p->k)free(p->k-1);free(p->lines);free(p->need0);free(p->dig);free(p->own);free(p->gs);free(p);}free(L->pkept);free(L->allp);
 for(u32 i=0;i<L->nhtabs;i++)free(L->htabs[i]);free(L->htabs);
 free(L->stk);free(L->frs);free(L->fr_ip);free(L->fr_K);free(L->tcs);free(L->dead);free(L->keep);free(L->gl);free(L->symglob);free(L->bootv);free(L->qst);free(L->jt);free(L->mx);free(L->pusym);free(L->fdep);free(L->hmt);free(L->gsp);free(L->nl0.a);free(L->digbuf.s);free(L->chkb.s);free(L->chkc);free(L->preg);free(L->cpend);free(L->sortbuf);
 if(vm==L)vm=0;free(L);}
int ln_eval(LnVM*L,const char*s,size_t n,V*out)IN(L,int,e_eval(s,n,out))
int ln_call(LnVM*L,V f,const V*a,int n,V*out)IN(L,int,e_call(f,a,n,out))
int ln_call_global(LnVM*L,const char*s,const V*a,int n,V*out)IN(L,int,e_call_global(s,a,n,out))
V ln_global(LnVM*L,const char*s)IN(L,V,e_global(s))
void ln_defop(LnVM*L,const char*s,int n,ln_host h,void*ud)INV(L,e_defop(s,n,h,ud))
void ln_raise(LnVM*L,V v){vm=L;e_raise(v);}
const char*ln_error_text(LnVM*L){return L->err_msg;}V ln_error(LnVM*L){inc(L->err_last);return L->err_last;}
V ln_ref(LnVM*L,V v){(void)L;inc(v);return v;}void ln_unref(LnVM*L,V v)INV(L,dec(v))
V ln_int(LnVM*L,int64_t x)IN(L,V,mkint(x))
V ln_float(LnVM*L,double d)IN(L,V,flo(d))
V ln_bool(LnVM*L,bool b){(void)L;return BOOL(b);}
V ln_string(LnVM*L,const char*s,size_t n)IN(L,V,e_string(s,n))
V ln_keyword(LnVM*L,const char*s)IN(L,V,e_keyword(s))
ln_type ln_typeof(LnVM*L,V v)IN(L,ln_type,e_typeof(v))
int64_t ln_as_int(LnVM*L,V v){(void)L;return e_as_int(v);}bool ln_to_int64(LnVM*L,V v,int64_t*out){(void)L;return e_to_int64(v,out);}double ln_as_float(LnVM*L,V v){(void)L;return e_as_float(v);}bool ln_truthy(LnVM*L,V v){(void)L;return !FALSY(v);}
const char*ln_as_string(LnVM*L,V v,size_t*n)IN(L,const char*,e_as_string(v,n))
V ln_vector(LnVM*L,const V*a,int n)IN(L,V,e_vector(a,n))
V ln_map(LnVM*L)IN(L,V,e_map())
size_t ln_count(LnVM*L,V v)IN(L,size_t,e_count(v))
V ln_nth(LnVM*L,V v,size_t i)IN(L,V,e_nth(v,i))
V ln_get(LnVM*L,V m,V k)IN(L,V,e_get(m,k))
V ln_push(LnVM*L,V v,V x)IN(L,V,e_push(v,x))
V ln_set(LnVM*L,V m,V k,V x)IN(L,V,e_set(m,k,x))
V ln_entries(LnVM*L,V v)IN(L,V,e_entries(v))
V ln_tag(LnVM*L,V v)IN(L,V,e_tag(v))
V ln_untag(LnVM*L,V v)IN(L,V,e_untag(v))
char*ln_print(LnVM*L,V v)IN(L,char*,e_print(v))
size_t ln_live(LnVM*L){return (size_t)L->n_live;}
#ifndef LN_LIB
#ifndef LN_AOT
// lunula -c in.lun [out]: C on stdout, or a program. Definitions of functions and macros are run, the rest is only compiled.
/* the files a program imports (found by reading it: the import forms), to be carried in the compiled program */
static void recimports(const char*src,size_t n,const char*dir){Rd r={src,src+n,1};vm->rd_nolines=1;for(;;){ws(&r);if(r.p>=r.e)break;V x=rd(&r);
  if(IS(x,T_VEC)&&OBJ(x)->flag==1&&OBJ(x)->n>=2&&VEC(x)->d[0]==SYM("import")&&IS(VEC(x)->d[1],T_STR)){const char*p=STR(VEC(x)->d[1])->s;bool seen=!strncmp(p,"std/",4);for(int j=0;j<vm->nrecimp;j++)if(!strcmp(vm->recimp[j].p,p))seen=true;
   if(!seen&&vm->nrecimp<64){char full[2048];if(*p=='/')snprintf(full,sizeof full,"%s",p);else snprintf(full,sizeof full,"%s/%s",dir,p);FILE*f=fopen(full,"rb");
    if(f){Buf b={0};bput(&b,"",0);char t[4096];size_t k;while((k=fread(t,1,4096,f)))bput(&b,t,k);fclose(f);int i=vm->nrecimp++;vm->recimp[i].p=strdup(p);vm->recimp[i].s=b.s;vm->recimp[i].n=b.n;
     char d2[1024];snprintf(d2,sizeof d2,"%s",full);char*sl=strrchr(d2,'/');if(sl)*sl=0;else snprintf(d2,sizeof d2,".");recimports(b.s,b.n,d2);}}}
  dec(x);}vm->rd_nolines=0;}
#define RTFLAGS "-std=gnu11 -O2 -g0 -fomit-frame-pointer -falign-functions=64 -w -DLN_AOT"
// lunula build: the runtime (lunula.c in folder d), compiled once and kept. The object's name is the hash of its sources, flags,
// compiler and the compiler's --version. False: there is none (no cache folder, a compiler that failed), and lunula.c is compiled with the program.
static bool rtobj(const char*d,char*o,size_t on){char dir[400],t[4096],cmd[4000];size_t n;if(!cachedir(dir,sizeof dir))return false;
 Buf k={0};bput(&k,"",0);bs(&k,RTFLAGS);bs(&k,ccmd());const char*const fs[]={"lunula.c","lunula.h","lunula_rt.h","std.h"};
 for(int i=0;i<4;i++){snprintf(t,sizeof t,"%s/%s",d,fs[i]);FILE*f=fopen(t,"rb");if(!f){free(k.s);return false;}bput(&k,"",1);while((n=fread(t,1,sizeof t,f)))bput(&k,t,n);fclose(f);}
 snprintf(cmd,sizeof cmd,"%s --version 2>/dev/null",ccmd());FILE*f=popen(cmd,"r");if(f){while((n=fread(t,1,sizeof t,f)))bput(&k,t,n);pclose(f);}
 u8 h[32];sha256((u8*)k.s,k.n,h);free(k.s);char hex[65],tmp[560];for(int i=0;i<32;i++)snprintf(hex+2*i,3,"%02x",h[i]);snprintf(o,on,"%s/%s.o",dir,hex);if(!access(o,R_OK))return true;
 if(isatty(2))fprintf(stderr,"lunula: compiling the runtime (once)...\n");
 snprintf(tmp,sizeof tmp,"%s/%s.%d.o",dir,hex,(int)getpid());snprintf(cmd,sizeof cmd,"%s " RTFLAGS " -I'%s' -c -o '%s' '%s/lunula.c' 2>/dev/null",ccmd(),d,tmp,d);
 if(system(cmd)||rename(tmp,o)){remove(tmp);return false;}return true;}
static int compile_file(const char*in,const char*out){FILE*f=fopen(in,"rb");if(!f){perror(in);return 1;}Buf b={0};char t[4096];size_t n;bput(&b,"",0);while((n=fread(t,1,4096,f)))bput(&b,t,n);fclose(f);V o;vm->natmode=vm->defsonly=vm->natboot=true;vm->io_vis=true; /* the program's top level sees the host, as when it runs */
 {char dir[1024];snprintf(dir,sizeof dir,"%s",in);char*sl=strrchr(dir,'/');if(sl)*sl=0;else snprintf(dir,sizeof dir,".");jmp_buf jb,*oj=vm->err_jb;if(!setjmp(jb)){vm->err_jb=&jb;recimports(b.s,b.n,dir);}vm->err_jb=oj;vm->rd_nolines=0;snprintf(vm->ldir,sizeof vm->ldir,"%s",dir);}
 if(eval_src(b.s,b.n,&o)){fprintf(stderr,"error: %s\n",vm->err_msg);return 1;}jmp_buf jb;if(setjmp(jb)){errtext();fprintf(stderr,"error: %s\n",vm->err_msg);return 1;}vm->err_jb=&jb;
 {const char*const rt[]={"%host-names","range","repeat","%range0","%repeat1","%ip-each","%lconcat","%resolve"};for(int i=0;i<7+vm->gen_on;i++)gfind(SYM(rt[i]));} /* the built-ins the runtime itself asks for by name as a program runs (the host's names, range and repeat with no count, updates in place; what calls a method, when the program has any): no code of the program names them, and without this they would have no C and no place in the image. Kept short: each is C in every program (75 functions; what calls a method is 71 more) */
 Buf c=emitc(b.s,b.n);if(!out){fwrite(c.s,1,c.n,stdout);return 0;}
 char p[600],q[600],d[600],cmd[4000];cpath(q,sizeof q,out);snprintf(p,sizeof p,"%s.c",q);spew(p,c.s,c.n);const char*h=getenv("LN_HOME");if(h)cpath(d,sizeof d,h);else{if(!selfexe(d,sizeof d))err("compile: set LN_HOME to where lunula.c is");char*e=strrchr(d,'/');if(e)*e=0;char t[700];snprintf(t,sizeof t,"%s/lunula.c",d);if(access(t,R_OK)){snprintf(t,sizeof t,"%s/../share/lunula",d);snprintf(d,sizeof d,"%s",t);}cpath(cmd,sizeof cmd,d);}
 Buf x={0};bput(&x,"",0);for(int i=0;i<vm->ncmods;i++){Buf t=ctext(i);char cp[640];snprintf(cp,sizeof cp,"%s.%d.c",q,i);Buf w={0};bput(&w,"",0);bfmt(&w,"#define ln_fns ln_fns_%d\n#define ln_rt ln_rt_%d\n",i,i);bput(&w,t.s,t.n);spew(cp,w.s,w.n);bfmt(&x," '%s'",cp);}
 for(int i=0;i<vm->ncmods;i++)bfmt(&x," %s",STR(cpart(i,1))->s);
 const char*cf=getenv("LN_CFLAGS");char ro[640];if((cf&&*cf)||!rtobj(d,ro,sizeof ro))snprintf(ro,sizeof ro,"%s/lunula.c",d); /* LN_CFLAGS are for the runtime too, and may be anything */
 snprintf(cmd,sizeof cmd,"%s " RTFLAGS " -I'%s' -o '%s' '%s' '%s' %s %s -lm",ccmd(),d,q,p,ro,x.s,cf?cf:"");need_ok(system(cmd),0);return 0;}

// ───── lunula nrepl [port]: an nREPL server (bencode over TCP, one client at a time) for Conjure, CIDER and friends.
// Writes .nrepl-port. Code arrives as Lunula; the few Clojure forms editors send on their own are answered or skipped.
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
static int bgetc(FILE*f){return fgetc(f);}
static V bdec(FILE*f,int c){DEEP();if(c==EOF)return HOLE;
 if(c=='i'){long long x=0;int s=1,d,nd=0;if((d=bgetc(f))=='-')s=-1;else if(d>='0'&&d<='9'){x=d-'0';nd++;}else return HOLE;while((d=bgetc(f))!='e'){if(d<'0'||d>'9'||nd>17)return HOLE;x=x*10+(d-'0');nd++;}if(!nd)return HOLE;return INT(s*x);}
 if(c=='l'){V v=PTR(mkvec(0));int d;while((d=bgetc(f))!='e'){V x=bdec(f,d);if(x==HOLE){dec(v);return HOLE;}v=vpush(v,x);}return v;}
 if(c=='d'){V m=PTR(mknew(0,4));int d;while((d=bgetc(f))!='e'){V k=bdec(f,d);if(k==HOLE){dec(m);return HOLE;}V x=bdec(f,bgetc(f));if(x==HOLE){dec(k);dec(m);return HOLE;}m=mset(m,k,x);}return m;}
 if(c>='0'&&c<='9'){size_t n=(size_t)(c-'0');int d;while((d=bgetc(f))!=':'){if(d==EOF||d<'0'||d>'9'||n>(1u<<28))return HOLE;n=n*10+(size_t)(d-'0');}char*b=malloc(n+1);if(fread(b,1,n,f)!=n){free(b);return HOLE;}V s=mkstr(b,n);free(b);return s;}
 return HOLE;}
static const char*mstr(V m,const char*k){V key=mkstr(k,strlen(k));V v=mget(m,vhash(key),key);dec(key);return IS(v,T_STR)?STR(v)->s:0;}
static void bstr(Buf*b,const char*s,size_t n){char t[24];snprintf(t,24,"%zu:",n);bs(b,t);bput(b,s,n);}
static void bstr0(Buf*b,const char*s){bstr(b,s,strlen(s));}
typedef struct{const char*k,*v;}KV;
// one reply: id and session echoed, the pairs given (keys in order), then status words, if any
static void reply(FILE*o,V m,const KV*kv,int n,const char*raw_k,const char*raw_v,const char*st1,const char*st2){Buf b={0};bs(&b,"d");
 const char*id=mstr(m,"id"),*se=mstr(m,"session");const char*ks[16];const char*vs[16];int nk=0;
 for(int i=0;i<n;i++){ks[nk]=kv[i].k;vs[nk++]=kv[i].v;}if(id){ks[nk]="id";vs[nk++]=id;}if(se){ks[nk]="session";vs[nk++]=se;}if(raw_k){ks[nk]=raw_k;vs[nk++]=0;}if(st1){ks[nk]="status";vs[nk++]=0;}
 for(int i=0;i<nk;i++)for(int j=i+1;j<nk;j++)if(strcmp(ks[j],ks[i])<0){const char*t=ks[i];ks[i]=ks[j];ks[j]=t;t=vs[i];vs[i]=vs[j];vs[j]=t;}
 for(int i=0;i<nk;i++){bstr0(&b,ks[i]);if(vs[i])bstr0(&b,vs[i]);else if(!strcmp(ks[i],"status")){bs(&b,"l");bstr0(&b,st1);if(st2)bstr0(&b,st2);bs(&b,"e");}else bs(&b,raw_v);}
 bs(&b,"e");fwrite(b.s,1,b.n,o);fflush(o);free(b.s);}
static void nrepl_eval(FILE*o,V m,const char*code){
 // Clojure that Conjure sends unasked: the platform probe, its preamble, ns switches
 if(!strncmp(code,"#?(",3)){KV kv[]={{"value","unknown"},{"ns","user"}};reply(o,m,kv,2,0,0,0,0);reply(o,m,0,0,0,0,"done",0);return;}
 if(strstr(code,"conjure.internal")||!strncmp(code,"(ns ",4)||!strncmp(code,"(require ",9)||!strncmp(code,"(in-ns ",7)){KV kv[]={{"value","nil"},{"ns","user"}};reply(o,m,kv,2,0,0,0,0);reply(o,m,0,0,0,0,"done",0);return;}
 Buf src={0};bput(&src,"",0);for(const char*p=code;*p;){if(*p=='"'){bput(&src,p++,1);while(*p&&*p!='"'){if(*p=='\\'&&p[1])bput(&src,p++,1);bput(&src,p++,1);}if(*p)bput(&src,p++,1);continue;} // strings are left alone
  static const char*pre[]={"clojure.core/","clojure.repl/","clojure.walk/",0};bool hit=false;for(int i=0;pre[i];i++)if(!strncmp(p,pre[i],strlen(pre[i]))){p+=strlen(pre[i]);hit=true;break;}if(!hit)bput(&src,p++,1);}
 Buf out={0};bput(&out,"",0);vm->outcap=&out;V v=NIL;int bad=eval_src(src.s,src.n,&v);vm->outcap=0;char e[2100];if(bad){const char*ln=mstr(m,"line");V lv=0;{V key=mkstr("line",4);lv=mget(m,vhash(key),key);dec(key);}vm->eoff=ISINT(lv)&&IVAL(lv)>0?(int)IVAL(lv)-1:ln?atoi(ln)-1:0;vm->esrc=src.s;vm->esrc_e=src.s+src.n;snprintf(e,sizeof e,"%s\n",errshow());}vm->esrc=0;vm->eoff=0;free(src.s);
 if(out.n){KV kv[]={{"out",out.s}};reply(o,m,kv,1,0,0,0,0);}free(out.s);
 if(bad){KV kv[]={{"err",e}};reply(o,m,kv,1,0,0,0,0);KV ex[]={{"ex",ekind()},{"root-ex",ekind()}};reply(o,m,ex,2,0,0,"eval-error",0);reply(o,m,0,0,0,0,"done",0);return;}
 Buf b={0};bput(&b,"",0);pr(&b,v,true);dec(v);KV kv[]={{"value",b.s},{"ns","user"}};reply(o,m,kv,2,0,0,0,0);free(b.s);reply(o,m,0,0,0,0,"done",0);}
static void nrepl_msg(FILE*o,V m){const char*op=mstr(m,"op");if(!op)op="";static int sess;
 if(!strcmp(op,"clone")){char t[64];unsigned long long r=(unsigned long long)time(0)*2654435761ull^(unsigned long long)getpid()<<20^(unsigned long long)++sess*0x9e3779b97f4a7c15ull;snprintf(t,64,"%08x-%04x-4%03x-a%03x-%012llx",(unsigned)(r>>32),(unsigned)(r>>16)&0xffff,(unsigned)sess&0xfff,(unsigned)(r>>4)&0xfff,(r*0x2545F4914F6CDD1Dull)&0xffffffffffffull);KV kv[]={{"new-session",t}};reply(o,m,kv,1,0,0,"done",0);}
 else if(!strcmp(op,"describe")){static const char*ops[]={"clone","close","completions","describe","eval","info","interrupt","load-file","lookup","ls-sessions",0};Buf b={0};bs(&b,"d");for(int i=0;ops[i];i++){bstr0(&b,ops[i]);bs(&b,"de");}bs(&b,"e");reply(o,m,0,0,"ops",b.s,"done",0);free(b.s);}
 else if(!strcmp(op,"eval")){const char*c=mstr(m,"code");nrepl_eval(o,m,c?c:"");}
 else if(!strcmp(op,"load-file")){const char*c=mstr(m,"file");nrepl_eval(o,m,c?c:"");}
 else if(!strcmp(op,"completions")||!strcmp(op,"complete")){const char*p=mstr(m,"prefix");if(!p)p=mstr(m,"symbol");if(!p)p="";size_t pl=strlen(p);Buf b={0};bs(&b,"l");int k=0;
  for(u32 g=0;g<vm->ngl&&k<200;g++){if(!vm->gl[g].v||(vm->gl[g].v==HOLE&&vm->gl[g].lazy==NIL))continue;const char*n=nm(vm->gl[g].sym);if(*n=='%'&&*p!='%')continue;if(strncmp(n,p,pl))continue;V v=vm->gl[g].v;
   const char*ty=vm->gl[g].lazy!=NIL?((ISPTR(vm->gl[g].lazy)?!strcmp(nm(VEC(vm->gl[g].lazy)->d[0]),"defmacro"):IVAL(vm->gl[g].lazy)&1)?"macro":"function"):vm->gl[g].macro?"macro":IS(v,T_FN)||IS(v,T_NATIVE)?"function":IS(v,T_OP)?"function":"var";bs(&b,"d");bstr0(&b,"candidate");bstr0(&b,n);bstr0(&b,"type");bstr0(&b,ty);bs(&b,"e");k++;}
  static const char*forms[]={"quote","if","let","fn","def","defmacro","loop","recur",0};for(int i=0;forms[i];i++)if(!strncmp(forms[i],p,pl)){bs(&b,"d");bstr0(&b,"candidate");bstr0(&b,forms[i]);bstr0(&b,"type");bstr0(&b,"special-form");bs(&b,"e");}
  bs(&b,"e");reply(o,m,0,0,"completions",b.s,"done",0);free(b.s);}
 else if(!strcmp(op,"info")||!strcmp(op,"lookup")){const char*s=mstr(m,"sym");if(!s)s=mstr(m,"symbol");if(!s){reply(o,m,0,0,0,0,"done","no-info");return;}V y=SYM(s);int g=gfind(y);
  if(g<0||!vm->gl[g].v||vm->gl[g].v==HOLE){reply(o,m,0,0,0,0,"done","no-info");return;}Buf d={0};bput(&d,"",0);describe(&d,y);Buf b={0};bs(&b,"d");bstr0(&b,"doc");bstr0(&b,d.s);bstr0(&b,"name");bstr0(&b,s);bstr0(&b,"ns");bstr0(&b,"user");bs(&b,"e");
  if(!strcmp(op,"info")){KV kv[]={{"doc",d.s},{"name",s},{"ns","user"}};reply(o,m,kv,3,0,0,"done",0);}else reply(o,m,0,0,"info",b.s,"done",0);free(b.s);free(d.s);}
 else if(!strcmp(op,"ls-sessions")){reply(o,m,0,0,"sessions","le","done",0);}
 else if(!strcmp(op,"interrupt")){reply(o,m,0,0,0,0,"done","session-idle");}
 else if(!strcmp(op,"close")){reply(o,m,0,0,0,0,"done",0);}
 else reply(o,m,0,0,0,0,"done","unknown-op");}

// (%http-serve port handler): serve 127.0.0.1:port forever; (handler path) answers [status content-type body]. For the notebook.
static void http_send(int c,const char*b,size_t n){for(size_t o=0;o<n;){ssize_t w=write(c,b+o,n-o);if(w<=0)return;o+=(size_t)w;}}
static bool http_hdr_ok(const char*s,size_t n){for(size_t i=0;i<n;i++)if(s[i]=='\r'||s[i]=='\n'||s[i]==0)return false;return true;}
static void http_reply(int c,int st,V hdrs,const char*ct,const char*body,size_t n,bool head){Buf h={0};char t[256];snprintf(t,sizeof t,"HTTP/1.1 %d %s\r\nContent-Length: %zu\r\nConnection: close\r\n",st,st==200?"OK":st==404?"Not Found":st<300?"OK":st<400?"Redirect":st<500?"Client Error":"Server Error",n);bs(&h,t);
 bool hasct=false;if(hdrs!=NIL&&ISM(hdrs)){V m=flat(hdrs);u64 S=mslots(MAP(m)->lg,MAP(m)->o.n);for(u64 i=0;i<S;i++){Ent*e=&MAP(m)->e[i];if(!e->h||!IS(e->k,T_STR)||!IS(e->v,T_STR))continue;const char*ks=STR(e->k)->s,*vs=STR(e->v)->s;size_t kn=OBJ(e->k)->n,vn=OBJ(e->v)->n;if(!kn||!http_hdr_ok(ks,kn)||!http_hdr_ok(vs,vn)||memchr(ks,':',kn))continue;if(!strcasecmp(ks,"content-type"))hasct=true;bs(&h,ks);bs(&h,": ");bs(&h,vs);bs(&h,"\r\n");}}
 if(!hasct){const char*cts=ct&&http_hdr_ok(ct,strlen(ct))?ct:"text/plain; charset=utf-8";bs(&h,"Content-Type: ");bs(&h,cts);bs(&h,"\r\n");}bs(&h,"\r\n");http_send(c,h.s,h.n);free(h.s);if(!head)http_send(c,body,n);}
// read one request: {:method :get :target "/p?q" :headers {"host" "..."} :body "..."}, or NIL
static V http_read(int c){Buf b={0};char x[8192];ssize_t n;const char*end=0;
 while(!end){n=read(c,x,sizeof x);if(n<=0){free(b.s);return NIL;}bput(&b,x,(size_t)n);if(b.n>1<<20){free(b.s);return NIL;}end=strstr(b.s,"\r\n\r\n");}
 size_t hl=(size_t)(end-b.s)+4;char meth[16]={0},tgt[4096]={0};if(sscanf(b.s,"%15s %4095s",meth,tgt)!=2){free(b.s);return NIL;}for(char*p=meth;*p;p++)*p=(char)(*p>='A'&&*p<='Z'?*p+32:*p);
 V hs=PTR(mknew(0,4));long clen=0;const char*l=strstr(b.s,"\r\n")+2;while(l<end){const char*e=strstr(l,"\r\n");const char*co=memchr(l,':',(size_t)(e-l));if(co){char k[256];size_t kn=(size_t)(co-l)<255?(size_t)(co-l):255;for(size_t i=0;i<kn;i++){char ch=l[i];k[i]=(char)(ch>='A'&&ch<='Z'?ch+32:ch);}k[kn]=0;const char*v=co+1;while(v<e&&(*v==' '||*v=='\t'))v++;
   if(!strcmp(k,"content-length"))clen=strtol(v,0,10);hs=mset(hs,mkstr(k,kn),mkstr(v,(size_t)(e-v)));}l=e+2;}
 if(clen<0||clen>64<<20)clen=0;while(b.n<hl+(size_t)clen){n=read(c,x,sizeof x);if(n<=0)break;bput(&b,x,(size_t)n);}size_t bl=b.n>hl?b.n-hl:0;if(bl>(size_t)clen)bl=(size_t)clen;
 V r=PTR(mknew(0,4));r=mset(r,kw("method"),kw(meth));r=mset(r,kw("target"),mkstr(tgt,strlen(tgt)));r=mset(r,kw("headers"),hs);r=mset(r,kw("body"),mkstr(b.s+hl,bl));free(b.s);return r;}
// (%http-serve port handler): serve 127.0.0.1:port forever; (handler request-map) answers [status content-type-or-headers-map body]. For the notebook and std/http.
// (%chdir dir): change the process's directory, for the notebook; answers the one it was in. Command line only.
NAT(f_chdir){ND;if(!IS(a[0],T_STR))err("%%chdir: takes a directory");char old[4096];if(!getcwd(old,sizeof old))old[0]=0;if(chdir(STR(a[0])->s))err("%%chdir: %.200s: %s",STR(a[0])->s,strerror(errno));dec(a[0]);return mkstr(old,strlen(old));}
NAT(f_http){ND;vm->serving=true;if(!ISINT(a[0]))err("io :http-serve: takes a port, a handler and a state");int port=(int)IVAL(a[0]);V h=a[1];V st=a[2]; /* (handler state request) answers [[status content-type-or-headers body] state] */
 int s=socket(AF_INET,SOCK_STREAM,0);int one=1;setsockopt(s,SOL_SOCKET,SO_REUSEADDR,&one,sizeof one);struct sockaddr_in ad={0};ad.sin_family=AF_INET;ad.sin_addr.s_addr=htonl(INADDR_LOOPBACK);ad.sin_port=htons((uint16_t)port);
 if(bind(s,(struct sockaddr*)&ad,sizeof ad)||listen(s,16)){close(s);err("%%http-serve: cannot listen on port %d",port);}signal(SIGPIPE,SIG_IGN);
 for(;;){int c=accept(s,0,0);if(c<0)continue;struct timeval tv={10,0};setsockopt(c,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof tv);setsockopt(c,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof tv);V req=http_read(c);if(req==NIL){close(c);continue;}jmp_buf jb,*old=vm->err_jb;
  if(setjmp(jb)){vm->err_jb=old;vm->draining=false;vm->in_macro=0;vm->nqst=0;vm->rd_pct=0;vm->arena=0;vm->curf=0;vm->nlbl=vm->lbl_moved=0;errtext();const char*e=errshow();http_reply(c,500,NIL,0,e,strlen(e),false);close(c);continue;}
  bool ishead=mget(req,vhash(kw("method")),kw("method"))==kw("head");vm->err_jb=&jb;inc(st);V ca[2]={st,req};V r2=call(h,ca,2);vm->err_jb=old;V r=NIL;
  if(ISV(r2)&&OBJ(r2)->n==2){r2=flat(r2);r=VEC(r2)->d[0];inc(r);V s2=VEC(r2)->d[1];inc(s2);dec(st);st=s2;}dec(r2);
  if(ISV(r))r=flat(r);
  if(IS(r,T_VEC)&&OBJ(r)->n==3&&ISINT(VEC(r)->d[0])&&IS(VEC(r)->d[2],T_STR)&&(IS(VEC(r)->d[1],T_STR)||ISM(VEC(r)->d[1])||VEC(r)->d[1]==NIL)){V hd=VEC(r)->d[1];http_reply(c,(int)IVAL(VEC(r)->d[0]),IS(hd,T_STR)?NIL:hd,IS(hd,T_STR)?STR(hd)->s:0,STR(VEC(r)->d[2])->s,OBJ(VEC(r)->d[2])->n,ishead);}
  else{const char*m="handler must answer [[status content-type-or-headers body] state]";http_reply(c,500,NIL,0,m,strlen(m),ishead);}dec(r);close(c);}}
/* the port file goes when the server stops (if it still names this server), so an editor does not try a dead port */
static char nrepl_pf[4096];static volatile sig_atomic_t nrepl_port;
static void nrepl_bye(void){if(!nrepl_pf[0])return;int fd=open(nrepl_pf,O_RDONLY);int p=-1;if(fd>=0){char b[32];ssize_t n=read(fd,b,sizeof b-1);close(fd);if(n>0&&b[0]>='0'&&b[0]<='9'){p=0;for(ssize_t i=0;i<n&&b[i]>='0'&&b[i]<='9';i++)p=p*10+(b[i]-'0');}}if(p==nrepl_port)unlink(nrepl_pf);nrepl_pf[0]=0;}
static void nrepl_sig(int sg){nrepl_bye();signal(sg,SIG_DFL);raise(sg);}
static int nrepl(int port){vm->serving=true;vm->io_vis=true;int s=socket(AF_INET,SOCK_STREAM,0);int one=1;setsockopt(s,SOL_SOCKET,SO_REUSEADDR,&one,sizeof one);struct sockaddr_in a={0};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);a.sin_port=htons((uint16_t)port);
 if(bind(s,(struct sockaddr*)&a,sizeof a)||listen(s,4)){perror("nrepl");return 1;}socklen_t al=sizeof a;getsockname(s,(struct sockaddr*)&a,&al);port=ntohs(a.sin_port);
 FILE*pf=fopen(".nrepl-port","w");if(pf){fprintf(pf,"%d",port);fclose(pf);if(getcwd(nrepl_pf,sizeof nrepl_pf-16))strcat(nrepl_pf,"/.nrepl-port");else nrepl_pf[0]=0;nrepl_port=port;atexit(nrepl_bye);signal(SIGINT,nrepl_sig);signal(SIGTERM,nrepl_sig);signal(SIGHUP,nrepl_sig);}printf("nREPL server started on port %d on host 127.0.0.1 - nrepl://127.0.0.1:%d\n",port,port);fflush(stdout);
 for(;;){int c=accept(s,0,0);if(c<0)continue;FILE*in=fdopen(c,"rb"),*o=fdopen(dup(c),"wb");
  for(;;){V m=bdec(in,bgetc(in));if(m==HOLE)break;if(ISM(m))nrepl_msg(o,m);dec(m);}fclose(in);fclose(o);}}

// lunula test [--accept|--accept-all] [PATH ...]: the tests are (test expr expected) forms. Each file runs in its own process,
// past a failing test (a plain run stops at the first); each failure is shown at its file:line with what it got.
// --accept writes what a test got where it has no expected value, (test expr); --accept-all also replaces a wrong one.
static FILE*jout; /* where lunula test reports: stderr, kept apart from what the tests print */
static int jcmp(const void*x,const void*y){const Jt*a=x,*b=y;return a->a<b->a?-1:a->a>b->a;}
static void jshow(const char*src,size_t a,size_t z){int k=(int)(z-a);const char*eol=memchr(src+a,'\n',(size_t)k);if(eol)k=(int)(eol-(src+a));if(k>90)k=90;fprintf(jout,"%.*s%s",k,src+a,src+a+k<src+z?" ...":"");}
/* one file: counts[0..3] = passed, failed, to fill in, did not run; gives 2 when an error stopped it */
static bool reads_back(const char*t){jmp_buf jb,*oj=vm->err_jb;bool ok=false;if(!setjmp(jb)){vm->err_jb=&jb;Rd r={t,t+strlen(t),1};ws(&r);V x=rd(&r);ws(&r);ok=r.p>=r.e;dec(x);}vm->err_jb=oj;return ok;} /* a printed value that does not read back cannot be written as the expected one */
static int judge(const char*path,int accept,int*counts){FILE*f=fopen(path,"rb");if(!f){perror(path);return 2;}Buf b={0};char t[4096];size_t n;bput(&b,"",0);while((n=fread(t,1,4096,f)))bput(&b,t,n);fclose(f);
 {char*sl=strrchr(path,'/');if(sl)snprintf(vm->ldir,sizeof vm->ldir,"%.*s",(int)(sl-path),path);}
 vm->judging=true;vm->jsrc=b.s;V o=NIL;vm->io_vis=true;int bad=eval_src(b.s,b.n,&o);vm->io_vis=false;vm->judging=false;vm->jsrc=0;
 if(bad){fflush(stdout);fprintf(jout,"%s: an error stopped the file; the tests after it did not run\n%s\n",path,errshow());}else dec(o);
 qsort(vm->jt,(size_t)vm->njt,sizeof(Jt),jcmp);Buf w={0};bput(&w,"",0);size_t at=0,last=0;int changed=0;
 for(int i=0;i<vm->njt;i++){Jt*x=&vm->jt[i];if(x->a<last)continue;last=x->z;if(!x->ran){counts[3]++;continue;}if(x->ok){counts[0]++;continue;}
  fprintf(jout,"%s:%d: ",path,x->line);
  bool rb=reads_back(x->got);
  if(x->has){counts[1]++;jshow(b.s,x->a,x->z);fprintf(jout,"\n  want %.*s%s%s\n  got  %s\n",(int)(x->ez-x->ea),b.s+x->ea,x->is?"\n  which is ":"",x->is?x->is:"",x->got);if(accept>=2&&rb){bput(&w,b.s+at,x->ea-at);bs(&w,x->got);at=x->ez;changed++;}}
  else{counts[2]++;jshow(b.s,x->a,x->z);fprintf(jout,"\n  no expected value; got %s%s\n",x->got,rb?"":" (it does not read back as written, so --accept leaves it)");if(accept&&rb){bput(&w,b.s+at,x->z-1-at);bs(&w," ");bs(&w,x->got);at=x->z-1;changed++;}}}
 bput(&w,b.s+at,b.n-at);
 if(changed&&accept){FILE*g=fopen(path,"wb");if(!g){perror(path);return 2;}fwrite(w.s,1,w.n,g);fclose(g);fprintf(jout,"%s: wrote %d expected value%s\n",path,changed,changed==1?"":"s");}
 free(w.s);free(b.s);return bad?2:0;}
static bool testname(const char*f){size_t n=strlen(f);if(n<5||strcmp(f+n-4,".lun"))return false;return (n>9&&!strcmp(f+n-9,"_test.lun"))||(n>9&&!strcmp(f+n-9,"-test.lun"))||!strncmp(f,"test_",5);}
static int scmp(const void*x,const void*y){return strcmp(*(char*const*)x,*(char*const*)y);}
static void testfiles(const char*p,bool top,char***out,int*no){struct stat st;if(stat(p,&st)){if(top)fprintf(stderr,"lunula test: no such file or directory: %s\n",p);return;}
 if(!S_ISDIR(st.st_mode)){*out=realloc(*out,sizeof(char*)*(*no+1));(*out)[(*no)++]=strdup(p);return;}
 DIR*d=opendir(p);if(!d)return;struct dirent*e;char**sub=0;int ns=0;while((e=readdir(d))){if(e->d_name[0]=='.')continue;char q[2048];snprintf(q,sizeof q,"%s/%s",p,e->d_name);struct stat s2;if(stat(q,&s2))continue;
  if(S_ISDIR(s2.st_mode)||testname(e->d_name)){sub=realloc(sub,sizeof(char*)*(ns+1));sub[ns++]=strdup(q);}}closedir(d);
 qsort(sub,(size_t)ns,sizeof(char*),scmp);for(int i=0;i<ns;i++){testfiles(sub[i],false,out,no);free(sub[i]);}free(sub);}
static int test_main(int c,char**v){int accept=0;jout=stderr;char**fs=0;int nf=0;
 for(int i=2;i<c;i++){if(!strcmp(v[i],"--accept"))accept=1;else if(!strcmp(v[i],"--accept-all"))accept=2;else if(v[i][0]=='-'){fprintf(stderr,"lunula test: unknown option %s (--accept fills in missing expected values; --accept-all also replaces wrong ones)\n",v[i]);return 2;}else testfiles(v[i],true,&fs,&nf);}
 if(c<=2||(c==3&&accept)){struct stat st;testfiles(!stat("tests",&st)&&S_ISDIR(st.st_mode)?"tests":".",true,&fs,&nf);}
 if(!nf){fprintf(stderr,"lunula test: no test files (*_test.lun, *-test.lun or test_*.lun)\n");return 2;}
 int tot[4]={0},stopped=0;
 for(int i=0;i<nf;i++){int pp[2];if(pipe(pp))return 2;fflush(stdout);fflush(stderr);pid_t pid=fork();
  if(pid==0){close(pp[0]);vm->digbuf.n=0;FILE*cap=tmpfile();if(cap){int k2=dup(2);dup2(fileno(cap),1);dup2(fileno(cap),2);FILE*rep=fdopen(k2,"w");if(rep){setvbuf(rep,0,_IONBF,0);jout=rep;}} /* what the tests print (both streams), shown only when the file fails; the report goes to the real stderr */
   int cnt[4]={0};int r=judge(fs[i],accept,cnt);fflush(stdout);
   if((r||cnt[1]||cnt[2])&&cap){fflush(cap);long m=lseek(fileno(cap),0,SEEK_CUR);if(m>0){lseek(fileno(cap),0,SEEK_SET);fprintf(jout,"%s printed:\n",fs[i]);char t[4096];ssize_t k;while((k=read(fileno(cap),t,sizeof t))>0)fwrite(t,1,(size_t)k,jout);}}
   if(write(pp[1],cnt,sizeof cnt)<0){}digdump();_exit(r);}
  close(pp[1]);int cnt[4]={0};ssize_t got=read(pp[0],cnt,sizeof cnt);close(pp[0]);int st=0;waitpid(pid,&st,0);
  if(got!=(ssize_t)sizeof cnt||!WIFEXITED(st)||WEXITSTATUS(st)){stopped++;if(got!=(ssize_t)sizeof cnt)fprintf(stderr,"%s: the test process died\n",fs[i]);}
  for(int k=0;k<4;k++)tot[k]+=cnt[k];free(fs[i]);}
 free(fs);int all=tot[0]+tot[1]+tot[2];
 fprintf(stderr,"%d file%s, %d test%s: %d passed",nf,nf==1?"":"s",all,all==1?"":"s",tot[0]);
 if(tot[1])fprintf(stderr,", %d failed",tot[1]);if(tot[2])fprintf(stderr,", %d to fill in",tot[2]);if(tot[3])fprintf(stderr,", %d did not run",tot[3]);if(stopped)fprintf(stderr,", %d file%s stopped by an error",stopped,stopped==1?"":"s");
 fprintf(stderr,"%s\n",(tot[1]||tot[2])&&!accept?" (--accept fills in missing expected values; --accept-all also replaces wrong ones)":"");
 return stopped||((tot[1]||tot[2])&&!accept)?1:0;}
#endif
static const char usage[]=
"lunula: a small, fast Lisp where every value is immutable\n\n"
"usage:\n"
"  lunula                       the REPL (,help there lists its commands)\n"
"  lunula FILE.lun [ARGS]       run a file: its definitions, then (main) when it defines main\n"
"  lunula run FILE [ARGS]       the same (for a file named like a subcommand)\n"
"  lunula eval 'CODE'           run code and print the last value, inside the host, as in the REPL (also -e)\n"
"  lunula -                     run the code on stdin, inside the host, as in the REPL\n"
"  lunula repl                  the REPL\n"
"  lunula test [--accept|--accept-all] [PATH ...]\n"
"                               run the (test expr expected) forms of test files (*_test.lun, *-test.lun, test_*.lun) or of the\n"
"                               files named (default: tests/), each failure shown with what it got;\n"
"                               --accept fills in missing expected values, --accept-all also replaces wrong ones\n"
"  lunula fmt [--check] [FILE ...]\n"
"                               lay out source: indentation and spacing only (stdin to stdout with no FILE)\n"
"  lunula check FILE ...        without running them: names nothing defines, calls with a number of arguments the\n"
"                               function does not take, and what the compiler refuses, as file:line: message\n"
"  lunula notebook FILE.lun [-o OUT.html | --serve [PORT]]\n"
"                               a notebook: ;; prose and code cells as a page, or served live\n"
"  lunula nrepl [PORT]          an nREPL server on 127.0.0.1 (Conjure, CIDER, Calva); writes .nrepl-port\n"
"  lunula build FILE.lun [OUT]  compile to a native program (C on stdout without OUT)\n"
"  lunula hash FILE             the hash to pin a library with (import \"FILE\" :sha256 \"...\")\n"
"  lunula update [--check|--force]\n"
"                               install the latest lunula over this one; --check only says whether there is one\n"
"  lunula help                  this\n\n"
"environment:\n"
"  LN_CACHE    where native code built by native, defc and build is kept (default ~/.cache/lunula)\n"
"  LN_CC       the C compiler for native code (default: the one lunula was built with, else clang, else cc)\n"
"  LN_CFLAGS   extra flags for that compiler\n"
"  LN_HOME     where lunula.c lives, for build (default: next to the binary, or ../share/lunula)\n"
"  LN_DIS=1    list the bytecode of each function as it is compiled, on stderr\n"
"  LN_NOFAST=1 compiled code without its fast tier (plain C for functions of ints), to compare\n"
"  LN_NOINLINE=1 every call of a function of the program is a call (none gets the function's body), to compare\n"
"  LN_NOINLINE=2 no call at all gets a function's body, a built-in's included, and a fn that let binds is a closure\n"
"  LN_NOIMG=1  start by reading the built-ins' text and compile each from it, not from the binary, to compare\n"
"  LN_IMGSTAT=1 when the process ends, say how many built-ins came compiled and how many from text (2: which)\n"
"  LN_DIGESTS=FILE  when the process ends, append a line \"name digest\" to FILE for each function it compiled\n"
"              (LN_DIGESTS=1: on stderr); two builds that print the same compile the same code\n\n"
"In code: (doc name) says what a global is; the tour is docs/tutorial.html.\n";
/* A program is its definitions; the host then calls (main), when there is a main. */
/* called, not compiled: code main loads (import, eval) does not see io */
static int call_host(const char*name,V*args,int n){int g=gfind(SYM(name));if(g<0||vm->gl[g].v==HOLE)return 0;V o=NIL;
 V b[64];int m=0;for(u32 i=0;i<impn(g);i++){V k=VEC(vm->gl[g].imp)->d[i];V hv=hostget(k);if(hv==NIL){const char*h=earhint(k);if(h)fprintf(stderr,"error: %s needs %s, which Lunula does not have: %s\n",name,nm(k),h);else fprintf(stderr,"error: %s needs %s, which the host does not give: bind it inside %s, with (let [%s ...] ...), or check its spelling; (doc f) shows what a function f needs\n",name,nm(k),name,nm(k));for(int j=0;j<m;j++)dec(b[j]);return 1;}b[m++]=hv;}
 for(int i=0;i<n&&m<64;i++)b[m++]=args[i];int e=e_call(vm->gl[g].v,b,m,&o);if(e==1){fflush(stdout);fprintf(stderr,"%s\n",errshow());return 1;}if(!e)dec(o);return e?1:0;}
static int run_main(void){return call_host("main",0,0);}
#if !defined(LN_LIB)&&!defined(LN_AOT)
// ───── The REPL: a line editor (history kept between sessions, completion of names), forms over several lines,
// numbered inputs whose results are In, Out, *1 *2 *3 and *e, and ,commands (,help lists them)
#include <termios.h>
#include <sys/ioctl.h>
static struct termios rl_orig;static bool rl_raw;static char**rh;static int nrh,crh;static char rh_path[600];
static void rl_off(void){if(rl_raw){tcsetattr(0,TCSANOW,&rl_orig);rl_raw=false;}}
static void rl_sig(int g){if(rl_raw){tcsetattr(0,TCSANOW,&rl_orig);if(write(1,"\x1b[?2004l",8)<0){}}signal(g,SIG_DFL);raise(g);}
static bool rl_on(void){if(rl_raw)return true;if(tcgetattr(0,&rl_orig)<0)return false;static bool hk;if(!hk){hk=true;signal(SIGTERM,rl_sig);signal(SIGHUP,rl_sig);}struct termios t=rl_orig;t.c_iflag&=~(tcflag_t)(BRKINT|ICRNL|INPCK|ISTRIP|IXON);t.c_cflag|=CS8;t.c_lflag&=~(tcflag_t)(ECHO|ICANON|IEXTEN|ISIG);t.c_cc[VMIN]=1;t.c_cc[VTIME]=0;
 if(tcsetattr(0,TCSANOW,&t)<0)return false;rl_raw=true;return true;}
/* a form on one line that reads the same: comments dropped, line breaks outside strings made spaces, inside them \n */
static char*rl_flat(const char*s){Buf b={0};bput(&b,"",0);int st=0; /* 0 code, 1 string, 2 raw string */
 for(const char*p=s;*p;p++){char c=*p;
  if(st==0){if(c==';'){while(p[1]&&p[1]!='\n')p++;continue;}if(c=='\n'||c=='\t'||c=='\r'){if(b.n&&b.s[b.n-1]!=' ')bs(&b," ");continue;}
   if(c==' '&&b.n&&b.s[b.n-1]==' ')continue;if(c=='"')st=1;else if(c=='#'&&p[1]=='"'){const char*e=strchr(p+2,'"');if(e&&memchr(p+2,'\n',(size_t)(e-p-2))){bs(&b,"\"");for(const char*q=p+2;q<e;q++){if(*q=='\n')bs(&b,"\\n");else if(*q=='\\')bs(&b,"\\\\");else bput(&b,q,1);}bs(&b,"\"");p=e;continue;} /* a raw string over lines: the same string, escaped */
   bs(&b,"#\"");p++;st=2;continue;}bput(&b,&c,1);}
  else{if(c=='\n'){bs(&b,st==1?"\\n":" ");continue;}if(st==1&&c=='\\'&&p[1]){bput(&b,p,2);p++;continue;}if(c=='"')st=0;bput(&b,&c,1);}}
 return b.s;}
static void rh_add(const char*s){char*t=rl_flat(s);size_t n=strlen(t);while(n&&t[n-1]==' ')t[--n]=0;
 if(!n||(nrh&&!strcmp(rh[nrh-1],t))){free(t);return;}if(nrh==crh){crh=crh?crh*2:256;rh=realloc(rh,sizeof*rh*(size_t)crh);}rh[nrh++]=t;
 if(*rh_path){FILE*f=fopen(rh_path,"a");if(f){fprintf(f,"%s\n",t);fclose(f);}}}
static void rh_load(void){const char*x=getenv("XDG_STATE_HOME"),*h=getenv("HOME");char d[520];if(x&&*x)snprintf(d,sizeof d,"%s/lunula",x);else if(h)snprintf(d,sizeof d,"%s/.local/state/lunula",h);else return;
 char p[520];snprintf(p,sizeof p,"%s",d);for(char*q=p+1;*q;q++)if(*q=='/'){*q=0;mkdir(p,0755);*q='/';}mkdir(p,0755);
 snprintf(rh_path,sizeof rh_path,"%s/history",d);FILE*f=fopen(rh_path,"r");if(!f)return;char l[8192];char*sv=rh_path[0]?strdup(rh_path):0;rh_path[0]=0;
 while(fgets(l,sizeof l,f)){l[strcspn(l,"\n")]=0;rh_add(l);}fclose(f);
 if(nrh>2000){FILE*w=fopen(sv,"w");if(w){for(int i=nrh-1000;i<nrh;i++)fprintf(w,"%s\n",rh[i]);fclose(w);}}snprintf(rh_path,sizeof rh_path,"%s",sv);free(sv);}
static int rl_cols(void){struct winsize w;return ioctl(1,TIOCGWINSZ,&w)==0&&w.ws_col?w.ws_col:80;}
/* the columns a terminal gives s: two for East Asian wide characters and most emoji, none for combining marks */
static size_t rl_width(const char*s,size_t n){size_t w=0;for(size_t i=0;i<n;){u8 c=(u8)s[i];u32 u;int k;if(c<0x80){u=c;k=1;}else if(c>=0xF0){u=c&7;k=4;}else if(c>=0xE0){u=c&15;k=3;}else if(c>=0xC0){u=c&31;k=2;}else{i++;continue;}
  for(int j=1;j<k&&i+(size_t)j<n;j++)u=u<<6|((u8)s[i+(size_t)j]&63);i+=(size_t)k;
  if((u>=0x300&&u<=0x36F)||(u>=0x200B&&u<=0x200F)||(u>=0xFE00&&u<=0xFE0F))continue;
  w+=((u>=0x1100&&u<=0x115F)||(u>=0x2E80&&u<=0xA4CF&&u!=0x303F)||(u>=0xAC00&&u<=0xD7A3)||(u>=0xF900&&u<=0xFAFF)||(u>=0xFE30&&u<=0xFE4F)||(u>=0xFF00&&u<=0xFF60)||(u>=0xFFE0&&u<=0xFFE6)||(u>=0x1F300&&u<=0x1F64F)||(u>=0x1F900&&u<=0x1F9FF)||(u>=0x20000&&u<=0x3FFFD))?2:1;}
 return w;}
static const char*rl_cmds[]={",help",",edit",",time",",hist",",rerun",",load",",save",",who",",quit",0};
static bool rl_delim(char c){return strchr(" \t\n()[]{}'\"`,@~#;^",c)!=0;}
/* the names that start with what is before the cursor: the one there is, or what they share, or a list of them */
static bool rl_complete(char**bp,size_t*len,size_t*cap,size_t*pos,const char*prompt){char*b=*bp;size_t ws=*pos;while(ws&&!rl_delim(b[ws-1]))ws--;
 bool cmd=ws==1&&b[0]==',';if(cmd)ws=0;size_t pl=*pos-ws;char pre[256];if(pl>=sizeof pre)return false;bool listed=false;memcpy(pre,b+ws,pl);pre[pl]=0;
 const char**m=0;int nm_=0,cm=0;
 if(cmd){for(int i=0;rl_cmds[i];i++)if(!strncmp(rl_cmds[i],pre,pl)){if(nm_==cm){cm=cm?cm*2:64;m=realloc(m,sizeof*m*(size_t)cm);}m[nm_++]=rl_cmds[i];}}
 else{if(!pl)return false;for(u32 i=0;i<vm->ngl;i++){if(vm->gl[i].v==HOLE&&vm->gl[i].lazy==NIL)continue;const char*s=nm(vm->gl[i].sym);if(strncmp(s,pre,pl)||(*s=='%'&&*pre!='%'))continue;
  if(nm_==cm){cm=cm?cm*2:64;m=realloc(m,sizeof*m*(size_t)cm);}m[nm_++]=s;}}
 if(!nm_){free(m);return false;}size_t k=strlen(m[0]);for(int i=1;i<nm_;i++){size_t j=0;while(j<k&&m[i][j]==m[0][j])j++;k=j;}
 const char*add=m[0]+pl;size_t an=k>pl?k-pl:0;if(nm_==1){an=strlen(add);}
 if(an||nm_==1){size_t ex=an+(nm_==1&&!cmd?0:0);if(*len+ex+2>*cap){*cap=(*len+ex)*2+16;*bp=b=realloc(b,*cap);}memmove(b+*pos+ex,b+*pos,*len-*pos+1);memcpy(b+*pos,add,an);*len+=ex;*pos+=ex;}
 else{for(int i=0;i<nm_;i++)for(int j=i+1;j<nm_;j++)if(strcmp(m[j],m[i])<0){const char*t=m[i];m[i]=m[j];m[j]=t;}
  int cols=rl_cols(),x=0;fputs("\r\n",stdout);for(int i=0;i<nm_&&i<200;i++){int w=(int)strlen(m[i])+2;if(x&&x+w>cols){fputs("\r\n",stdout);x=0;}printf("%s  ",m[i]);x+=w;}
  if(nm_>200)printf("\r\n(%d more)",nm_-200);fputs("\r\n",stdout);(void)prompt;listed=true;}
 free(m);return listed;}
/* The REPL's editor: one buffer for a whole form, drawn again on every key with colours. The bracket at the cursor and
   its partner are drawn reversed (red when their kinds differ or one has no partner, as is every closer that does not
   match); the closers still needed are drawn dimly after the text. Enter runs a complete form and otherwise opens a new
   line, indented to the bracket it is in; Alt-Enter runs it with those closers added; Ctrl-J always opens a line. */
static bool rl_open(const char*s);static int rl_color=-1;
enum{RC_P,RC_COM,RC_STR,RC_KW,RC_NUM,RC_BR,RC_SP,RC_EAR,RC_MATCH,RC_BAD};
static const char*rl_sgr[]={"","\x1b[2;3m","\x1b[32m","\x1b[36m","\x1b[33m","\x1b[2m","\x1b[1;34m","\x1b[35m","\x1b[1;7m","\x1b[1;7;31m"};
static const char*rl_forms[]={"def","defn","defmacro","defmethod","fn","let","loop","recur","if","do","quote","match","try","catch","cond","when","when-not","and","or","for","import",0};
typedef struct{int depth;bool str,com;size_t at[256];}RlScan;
static bool rl_tokc(char c){return c&&!strchr(" \t\n\r()[]{}\";,'`~@^",c);}
/* the kind of each byte of b into cl (when cl): the bracket at t and its partner are RC_MATCH, or RC_BAD; s is the state at the end */
static void rl_scan(const char*b,size_t n,u8*cl,long t,RlScan*s){memset(s,0,sizeof*s);long pt=-1;bool bad=false;
 for(size_t i=0;i<n;){char c=b[i];
  if(c==';'){size_t j=i;while(j<n&&b[j]!='\n')j++;if(cl)memset(cl+i,RC_COM,j-i);if(j>=n)s->com=true;i=j;continue;}
  if(c=='"'||(c=='#'&&i+1<n&&b[i+1]=='"')){bool raw=c=='#';size_t j=i+(raw?2:1);while(j<n&&b[j]!='"'){if(!raw&&b[j]=='\\'&&j+1<n)j++;j++;}if(j>=n){s->str=true;j=n;}else j++;if(cl)memset(cl+i,RC_STR,j-i);i=j;continue;}
  if(c=='('||c=='['||c=='{'){if(s->depth<256)s->at[s->depth]=i;s->depth++;if(cl)cl[i]=RC_BR;i++;continue;}
  if(c==')'||c==']'||c=='}'){if(cl)cl[i]=RC_BR;if(!s->depth){if(cl)cl[i]=RC_BAD;if((long)i==t)bad=true,pt=(long)i;i++;continue;}
   if(s->depth>256){s->depth--;i++;continue;}size_t o=s->at[--s->depth];bool ok=(b[o]=='('&&c==')')||(b[o]=='['&&c==']')||(b[o]=='{'&&c=='}');
   if(!ok&&cl)cl[i]=RC_BAD;if((long)i==t||(long)o==t){pt=(long)i==t?(long)o:(long)i;bad=!ok;}i++;continue;}
  if(!rl_tokc(c)){i++;continue;}
  size_t j=i;while(j<n&&rl_tokc(b[j]))j++;u8 k=RC_P;size_t m=j-i;
  if(c==':')k=RC_KW;else if((c>='0'&&c<='9')||((c=='-'||c=='+')&&m>1&&b[i+1]>='0'&&b[i+1]<='9'))k=RC_NUM;else if(m>2&&c=='*'&&b[j-1]=='*')k=RC_EAR;
  else for(int q=0;rl_forms[q];q++)if(strlen(rl_forms[q])==m&&!memcmp(rl_forms[q],b+i,m)){k=RC_SP;break;}
  if(cl)memset(cl+i,k,m);i=j;}
 if(cl&&pt>=0){cl[t]=bad?RC_BAD:RC_MATCH;cl[pt]=bad?RC_BAD:RC_MATCH;}}
/* what closes b: a quote if a string is open, then the closer of each open bracket */
static void rl_closers(const char*b,size_t n,Buf*g){RlScan s;rl_scan(b,n,0,-1,&s);if(s.str)bs(g,"\"");
 for(int k=(s.depth>256?256:s.depth)-1;k>=0;k--){char c=b[s.at[k]];bput(g,c=='('?")":c=='['?"]":"}",1);}}
/* draw the form from its first row; mode 0 while editing, 1 when it is done (then a new line), 2 parks the cursor at the
   end. A form taller than the terminal is drawn in a window of whole lines that holds the cursor (all of it when done). */
static void rl_draw(const char*pr,const char*co,const char*b,size_t len,size_t pos,int mode,size_t*prow,const char*tail){
 struct winsize ws;size_t H=ioctl(1,TIOCGWINSZ,&ws)==0&&ws.ws_row>4?(size_t)ws.ws_row-1:23;
 size_t cols=(size_t)rl_cols(),pw=rl_width(pr,strlen(pr));Buf o={0};char t_[40];bput(&o,"",0);
 u8*cl=calloc(len+1,1);long tg=-1;if(!mode){if(pos&&strchr(")]}",b[pos-1]))tg=(long)pos-1;else if(pos<len&&strchr("()[]{}",b[pos]))tg=(long)pos;}
 RlScan s;rl_scan(b,len,cl,tg,&s);Buf g={0};bput(&g,"",0);if(!mode)rl_closers(b,len,&g);if(tail)bs(&g,tail);
 size_t nln=1;for(size_t i=0;i<len;i++)nln+=b[i]=='\n';size_t*ls=malloc(sizeof*ls*nln),*le=malloc(sizeof*le*nln),*rw=malloc(sizeof*rw*nln),cp=mode?len:pos,cline=0;
 for(size_t k=0,i=0;k<nln;k++){ls[k]=i;while(i<len&&b[i]!='\n')i++;le[k]=i++;size_t w=pw+rl_width(b+ls[k],le[k]-ls[k])+(k==nln-1?rl_width(g.s,g.n):0);rw[k]=w?(w-1)/cols+1:1;if(cp>=ls[k]&&cp<=le[k])cline=k;}
 size_t wa=0,wz=nln-1,acc=0;for(size_t k=0;k<nln;k++)acc+=rw[k];
 if(mode!=1&&acc>H){wa=wz;acc=rw[wz];while(wa>0&&acc+rw[wa-1]<=H)acc+=rw[--wa];if(cline<wa){wa=wz=cline;acc=rw[wa];while(wz+1<nln&&acc+rw[wz+1]<=H)acc+=rw[++wz];}}
 if(*prow){snprintf(t_,sizeof t_,"\x1b[%zuA",*prow);bs(&o,t_);}bs(&o,"\r\x1b[J");bs(&o,wa?co:pr);
 int cu=0;for(size_t i=ls[wa];i<le[wz];i++){if(b[i]=='\n'){if(rl_color&&cu)bs(&o,"\x1b[0m");bs(&o,"\r\n");bs(&o,co);cu=0;continue;}
  if(rl_color&&cl[i]!=cu){if(cu)bs(&o,"\x1b[0m");bs(&o,rl_sgr[cl[i]]);cu=cl[i];}bput(&o,b+i,1);}
 if(cu)bs(&o,"\x1b[0m");if(g.n&&wz==nln-1){if(rl_color&&!tail)bs(&o,"\x1b[2m");bput(&o,g.s,g.n);if(rl_color&&!tail)bs(&o,"\x1b[0m");}
 size_t total=0,crow=0,ccol=0;for(size_t k=wa;k<=wz;k++){
  if(k==cline){size_t c=pw+rl_width(b+ls[k],cp-ls[k]),w=pw+rl_width(b+ls[k],le[k]-ls[k])+(k==nln-1?rl_width(g.s,g.n):0);
   if(c&&c%cols==0&&c==w){if(k==wz){crow=total+c/cols;ccol=0;}else{crow=total+(c-1)/cols;ccol=cols-1;}}else{crow=total+c/cols;ccol=c%cols;}}
  total+=rw[k];}
 size_t end=total-1;if(mode==1){bs(&o,"\r\n");*prow=0;}
 else{if(mode==2){crow=end;ccol=0;}if(crow>end){bs(&o,"\r\n");end++;}bs(&o,"\r");if(end>crow){snprintf(t_,sizeof t_,"\x1b[%zuA",end-crow);bs(&o,t_);}
  if(ccol){snprintf(t_,sizeof t_,"\x1b[%zuC",ccol);bs(&o,t_);}*prow=crow;}
 if(write(1,o.s,o.n)<0){}free(o.s);free(g.s);free(cl);free(ls);free(le);free(rw);}
/* a form from the terminal, or 0 at the end of input; "\x03" when ctrl-c cancels it */
static char*rl_read(const char*pr,const char*co){if(!rl_on()){fputs(pr,stdout);fflush(stdout);char l[8192];if(!fgets(l,sizeof l,stdin))return 0;l[strcspn(l,"\n")]=0;return strdup(l);}
 if(rl_color<0){const char*t=getenv("TERM");rl_color=!getenv("NO_COLOR")&&!(t&&!strcmp(t,"dumb"));}
 size_t cap=256,len=0,pos=0,prow=0;char*b=malloc(cap);b[0]=0;int hi=nrh;char*saved=0;const char*res=0;fputs("\x1b[?2004h",stdout);fflush(stdout);
 #define INS(s_,n_) do{size_t n__=(n_);if(len+n__+1>cap){cap=(len+n__)*2+16;b=realloc(b,cap);}memmove(b+pos+n__,b+pos,len-pos+1);memcpy(b+pos,(s_),n__);len+=n__;pos+=n__;}while(0)
 #define DEL(a_,z_) do{size_t a__=(a_),z__=(z_);memmove(b+a__,b+z__,len-z__+1);len-=z__-a__;if(pos>z__)pos-=z__-a__;else if(pos>a__)pos=a__;}while(0)
 #define NEXTC(i_) ({size_t i__=(i_);if(i__<len){i__++;while(i__<len&&((u8)b[i__]&0xC0)==0x80)i__++;}i__;})
 #define PREVC(i_) ({size_t i__=(i_);if(i__){i__--;while(i__&&((u8)b[i__]&0xC0)==0x80)i__--;}i__;})
 #define BOL(i_) ({size_t i__=(i_);while(i__&&b[i__-1]!='\n')i__--;i__;})
 #define EOL(i_) ({size_t i__=(i_);while(i__<len&&b[i__]!='\n')i__++;i__;})
 for(;;){rl_draw(pr,co,b,len,pos,0,&prow,0);
  u8 c;ssize_t rr;while((rr=read(0,&c,1))<0&&errno==EINTR){}if(rr<=0){free(b);b=0;break;}
  int hmove=0,key=c;
  if(c==27){u8 x;if(read(0,&x,1)<=0)continue;key=0;
   if(x=='['||x=='O'){char pm[16];int np=0;u8 f;for(;;){if(read(0,&f,1)<=0){f=0;break;}if(f>=0x40&&f<=0x7e)break;if(np<15)pm[np++]=(char)f;}pm[np]=0;
    bool ctl=strstr(pm,";5")!=0;
    if(f=='A')hmove=-1;else if(f=='B')hmove=1;
    else if(f=='C'){if(ctl){while(pos<len&&rl_delim(b[pos]))pos++;while(pos<len&&!rl_delim(b[pos]))pos++;}else pos=NEXTC(pos);continue;}
    else if(f=='D'){if(ctl){while(pos&&rl_delim(b[pos-1]))pos--;while(pos&&!rl_delim(b[pos-1]))pos--;}else pos=PREVC(pos);continue;}
    else if(f=='H'){pos=BOL(pos);continue;}else if(f=='F'){pos=EOL(pos);continue;}
    else if(f=='~'){int k=atoi(pm);if(k==1||k==7)pos=BOL(pos);else if(k==4||k==8)pos=EOL(pos);else if(k==3&&pos<len)DEL(pos,NEXTC(pos));
     else if(k==200){Buf p={0};bput(&p,"",0);const char*e="\x1b[201~";int m=0;u8 y;while(read(0,&y,1)>0){if(y==(u8)e[m]){if(++m==6)break;continue;}if(m){if(m>1)bput(&p,e+1,(size_t)m-1);m=0;if(y==(u8)e[0]){m=1;continue;}}if(y=='\t')bs(&p,"  ");else if(y=='\r'||y=='\n')bs(&p,"\n");else if(y>=32)bput(&p,(char*)&y,1);}
      INS(p.s,p.n);free(p.s);}continue;}
    else continue;}
   else if(x=='b'){while(pos&&rl_delim(b[pos-1]))pos--;while(pos&&!rl_delim(b[pos-1]))pos--;continue;}
   else if(x=='f'){while(pos<len&&rl_delim(b[pos]))pos++;while(pos<len&&!rl_delim(b[pos]))pos++;continue;}
   else if(x==13||x==10){RlScan s;rl_scan(b,len,0,-1,&s);if(s.depth>256){fputs("\a",stdout);fflush(stdout);continue;}Buf g={0};bput(&g,"",0);if(s.com&&s.depth)bs(&g,"\n");rl_closers(b,len,&g);pos=len;INS(g.s,g.n);free(g.s);break;}
   else continue;}
  if(key==13){if(!rl_open(b))break;key=10;}
  if(key==10){size_t p0=pos;RlScan s;rl_scan(b,pos,0,-1,&s);size_t ind=0;if(s.depth&&s.depth<=256&&!s.str){size_t o=s.at[s.depth-1];ind=rl_width(b+BOL(o),o-BOL(o))+(b[o]=='('?2:1);}
   if(!s.str)while(pos&&b[pos-1]==' ')pos--;DEL(pos,p0);char sp[130];sp[0]='\n';if(ind>128)ind=128;memset(sp+1,' ',ind);INS(sp,ind+1);continue;}
  if(c==3){pos=len;rl_draw(pr,co,b,len,pos,1,&prow,"^C");free(b);b=strdup("\x03");res="";break;}
  if(c==4){if(!len){free(b);b=0;break;}if(pos<len)DEL(pos,NEXTC(pos));continue;}
  if(c==127||c==8){if(pos)DEL(PREVC(pos),pos);continue;}
  if(c==1){pos=BOL(pos);continue;}if(c==5){pos=EOL(pos);continue;}
  if(c==11){size_t e=EOL(pos);if(e==pos&&e<len)e++;DEL(pos,e);continue;}if(c==21){DEL(BOL(pos),pos);continue;}
  if(c==23){size_t p=pos;while(p&&b[p-1]==' ')p--;while(p&&!rl_delim(b[p-1]))p--;if(p==pos&&p)p--;DEL(p,pos);continue;}
  if(c==12){fputs("\x1b[H\x1b[2J",stdout);fflush(stdout);prow=0;continue;}
  if(c==2){pos=PREVC(pos);continue;}if(c==6){pos=NEXTC(pos);continue;}
  if(c==9){if(!pos||(rl_delim(b[pos-1])&&!(pos==1&&b[0]==','))){INS("  ",2);continue;}rl_draw(pr,co,b,len,pos,2,&prow,0);size_t pr0=prow;fflush(stdout);if(rl_complete(&b,&len,&cap,&pos,pr))prow=0;else prow=pr0;continue;}
  if(c==16)hmove=-1;if(c==14)hmove=1;
  if(hmove){size_t bl=BOL(pos),el=EOL(pos);
   if(hmove<0&&bl){size_t pb=BOL(bl-1),col=rl_width(b+bl,pos-bl),p=pb;while(col&&p<bl-1){p=NEXTC(p);col--;}pos=p;continue;}
   if(hmove>0&&el<len){size_t nb=el+1,ne=EOL(nb),col=rl_width(b+bl,pos-bl),p=nb;while(col&&p<ne){p=NEXTC(p);col--;}pos=p;continue;}
   int nh=hi+hmove;if(nh<0||nh>nrh)continue;if(hi==nrh){free(saved);saved=strdup(b);}hi=nh;const char*t=hi==nrh?(saved?saved:""):rh[hi];len=strlen(t);if(len+1>cap){cap=len*2+16;b=realloc(b,cap);}memcpy(b,t,len+1);pos=len;continue;}
  if(c<32)continue;
  char ch=(char)c;INS(&ch,1);}
 #undef INS
 #undef DEL
 #undef NEXTC
 #undef PREVC
 #undef BOL
 #undef EOL
 if(!res)rl_draw(pr,co,b?b:"",b?len:0,b?len:0,1,&prow,0);
 fputs("\x1b[?2004l",stdout);free(saved);rl_off();fflush(stdout);return b;}
/* whether s needs more lines: a bracket or a string still open */
static bool rl_open(const char*s){int d=0;for(const char*p=s;*p;p++){char c=*p;
  if(c==';'){while(p[1]&&p[1]!='\n')p++;}
  else if(c=='"'||(c=='#'&&p[1]=='"')){bool raw=c=='#';p+=raw?2:1;while(*p&&*p!='"'){if(!raw&&*p=='\\'&&p[1])p++;p++;}if(!*p)return true;}
  else if(c=='('||c=='['||c=='{')d++;else if(c==')'||c==']'||c=='}')d--;}
 return d>0;}
static void rset(const char*name,V v){int g=gslot(SYM(name));V old=vm->gl[g].v;vm->gl[g].v=v;vm->gl[g].declared=true;if(old!=HOLE)dec(old);}
static V rget(const char*name){int g=gfind(SYM(name));return g<0?HOLE:vm->gl[g].v;}
static int rnum;
static void rpush(const char*name,V x){int g=gslot(SYM(name));V w=vm->gl[g].v;vm->gl[g].v=NIL; /* (def Out 5) at a prompt: start again, numbered as before */
 if(!IS(w,T_VEC)||OBJ(w)->flag||OBJ(w)->n!=(u32)rnum){if(w!=HOLE)dec(w);w=PTR(mkvec(0));for(int i=0;i<rnum;i++)w=vpush(w,NIL);}w=vpush(w,x);vm->gl[g].v=w;}
static bool rtty;
static double rnow(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1e3+t.tv_nsec/1e6;}
/* evaluate one input: it becomes (In n), its value (Out n) and *1 */
static void reval(const char*src,bool timed){size_t n=strlen(src);while(n&&(src[n-1]=='\n'||src[n-1]==' '))n--;if(rtty&&!timed)rh_add(src);
 const char*q=src;while(*q==' '||*q=='\n')q++;bool isdef=!strncmp(q,"(def",4); /* a definition prints nothing */
 rpush("In",mkstr(src,n));vm->io_vis=true;V o=NIL;double t0=rnow();int e=eval_src(src,n,&o);double t1=rnow();fflush(stdout);
 if(e){printf("%s\n",errshow());inc(vm->err_last);rset("*e",vm->err_last);rpush("Out",NIL);}
 else{if(!(isdef&&o==NIL)){Buf b={0};pr(&b,o,true);puts(b.s);free(b.s);}V s2=rget("*2");inc(s2);rset("*3",s2);V s1=rget("*1");inc(s1);rset("*2",s1);inc(o);rset("*1",o);rpush("Out",o);}
 if(timed){double ms=t1-t0;if(ms<1000)printf("time: %.3g ms\n",ms);else printf("time: %.3g s\n",ms/1e3);}
 rnum++;fflush(stdout);}
static const char*rhelp=
",help            this\n"
",edit [N|NAME|FILE]  edit input N, the definition of NAME (in the file it came from, if it did), FILE, or the\n"
"                 last input, in $VISUAL or $EDITOR; it runs when you quit (FILE is made if missing)\n"
",time CODE       run CODE and say how long it took\n"
",hist [N]        the last N inputs (default 20), numbered as the prompts were\n"
",rerun N ...     run inputs N ... again, as new inputs\n"
",load FILE       run FILE's definitions here (its main is not called)\n"
",save FILE       write this session's inputs to FILE\n"
",who             the names this session defined\n"
",quit            leave (also ctrl-d)\n"
"*1 *2 *3 are the last three results and *e the last error; (In 3) is what you typed at 3> and (Out 3) its value.\n"
"Keys: arrows, ctrl-a/e/k/u/w/l, alt-b/f; up and down go through earlier inputs (kept between sessions); tab completes a name.\n"
"Enter runs a complete form, else opens a new line; alt-enter runs it with the closers shown dimly added; ctrl-j opens a line.\n";
static const char*rin(int i){V w=rget("In");if(!IS(w,T_VEC)||i<1||(u32)i>=OBJ(w)->n||!IS(VEC(w)->d[i],T_STR))return 0;return STR(VEC(w)->d[i])->s;}
/* the files this session loaded or edited, the latest first: ,edit NAME looks in them for NAME's definition */
static char*rfiles[32];static int nrfiles;
static void rfile_add(const char*p){char*r=realpath(p,0);if(!r)r=strdup(p);for(int i=0;i<nrfiles;i++)if(!strcmp(rfiles[i],r)){free(rfiles[i]);memmove(rfiles+i,rfiles+i+1,sizeof*rfiles*(size_t)(nrfiles-i-1));nrfiles--;break;}
 if(nrfiles==32)free(rfiles[--nrfiles]);memmove(rfiles+1,rfiles,sizeof*rfiles*(size_t)nrfiles);rfiles[0]=r;nrfiles++;}
static void rload(const char*arg){struct stat st;if(stat(arg,&st)||!S_ISREG(st.st_mode)){printf("%s: not a file\n",arg);return;}FILE*f=fopen(arg,"rb");if(!f){printf("%s: %s\n",arg,strerror(errno));return;}Buf b={0};char t[4096];size_t n;bput(&b,"",0);while((n=fread(t,1,4096,f)))bput(&b,t,n);fclose(f);rfile_add(arg);
  char od[sizeof vm->ldir];memcpy(od,vm->ldir,sizeof vm->ldir);const char*sl=strrchr(arg,'/');if(sl)snprintf(vm->ldir,sizeof vm->ldir,"%.*s",(int)(sl-arg),arg);vm->io_vis=true;V o=NIL;int e=eval_src(b.s,b.n,&o);memcpy(vm->ldir,od,sizeof vm->ldir);free(b.s);fflush(stdout);
  if(e)printf("%s\n",errshow());else{dec(o);printf("loaded %s\n",arg);}}
/* the line of a top-level (def... name in a file this session loaded, 0 if none */
static int rdefline(const char*name,size_t nml,char*path,size_t pn){for(int k=0;k<nrfiles;k++){FILE*f=fopen(rfiles[k],"rb");if(!f)continue;char l[4096];int ln=0;
  while(fgets(l,sizeof l,f)){ln++;const char*q=l;if(*q!='(')continue;q++;if(strncmp(q,"def",3))continue;while(*q&&*q!=' '&&*q!='\t')q++;while(*q==' '||*q=='\t')q++;
   if(!strncmp(q,name,nml)&&(q[nml]==' '||q[nml]=='\n'||q[nml]=='\t'||q[nml]=='\r'||q[nml]==0||q[nml]==')')){fclose(f);snprintf(path,pn,"%s",rfiles[k]);return ln;}}fclose(f);}return 0;}
/* $VISUAL or $EDITOR on path, at line ln when the editor takes +N; its exit status */
static int redit(const char*path,int ln){const char*ed=getenv("VISUAL");if(!ed||!*ed)ed=getenv("EDITOR");if(!ed||!*ed)ed="vi";if(strchr(path,'\'')||strlen(path)>1200){printf("cannot edit that path (a quote in it, or too long)\n");return -1;}
 char w[64]={0};sscanf(ed,"%63s",w);const char*bn=strrchr(w,'/');bn=bn?bn+1:w;static const char*plus[]={"vi","vim","nvim","gvim","nano","emacs","emacsclient","micro","kak","mg","jed","joe","ne",0};bool pl=false;for(int i=0;plus[i];i++)if(!strcmp(bn,plus[i]))pl=true;
 char cmdl[1600];if(ln>0&&pl)snprintf(cmdl,sizeof cmdl,"%s +%d '%s'",ed,ln,path);else snprintf(cmdl,sizeof cmdl,"%s '%s'",ed,path);int rc=system(cmdl);return rc==-1?-1:WIFEXITED(rc)?WEXITSTATUS(rc):128+WTERMSIG(rc);}
static void repl_cmd(char*line){char*p=line+1;while(*p==' ')p++;char*cmd=p;while(*p&&*p!=' '&&*p!='\n')p++;size_t cl=(size_t)(p-cmd);while(*p==' ')p++;char*arg=p;size_t al=strlen(arg);while(al&&(arg[al-1]=='\n'||arg[al-1]==' '))arg[--al]=0;
#define IS_(w) (cl&&!strncmp(cmd,w,cl)&&cl<=strlen(w))
 if(!cl||IS_("help")){fputs(rhelp,stdout);return;}
 if(IS_("quit")||IS_("exit")){rl_off();exit(0);}
 if(IS_("time")){if(!al){puts("usage: ,time CODE");return;}reval(arg,true);return;}
 if(IS_("hist")){int k=al?atoi(arg):20;for(int i=rnum-k<1?1:rnum-k;i<rnum;i++){const char*s=rin(i);if(!s)continue;printf("%3d> ",i);for(const char*q=s;*q;q++){putchar(*q);if(*q=='\n')fputs("     ",stdout);}putchar('\n');}return;}
 if(IS_("rerun")){char*q=arg;while(*q){long i=strtol(q,&q,10);if(i<=0)break;const char*s=rin((int)i);if(!s){printf("there is no input %ld\n",i);return;}char*t=strdup(s);printf("%d> %s\n",rnum,t);reval(t,false);free(t);while(*q==' '||*q==',')q++;}return;}
 if(IS_("load")){if(!al){puts("usage: ,load FILE");return;}rload(arg);return;}
 if(IS_("save")){if(!al){puts("usage: ,save FILE");return;}FILE*f=fopen(arg,"w");if(!f){printf("%s: %s\n",arg,strerror(errno));return;}int k=0;for(int i=1;i<rnum;i++){const char*s=rin(i);if(s){fprintf(f,"%s%s\n",k?"\n":"",s);k++;}}fclose(f);printf("wrote %d inputs to %s\n",k,arg);return;}
 if(IS_("who")){int k=0;for(u32 i=vm->nboot;i<vm->ngl;i++){const char*s=nm(vm->gl[i].sym);if(vm->gl[i].v==HOLE||*s=='%'||!strcmp(s,"In")||!strcmp(s,"Out")||(s[0]=='*'&&strlen(s)==2))continue;printf("%s%s",k?"  ":"",s);k++;}puts(k?"":"(nothing yet)");return;}
 if(IS_("edit")){const char*init=0;char*own=0;struct stat st;
  if(al&&gfind(SYM(arg))<0&&(strchr(arg,'/')||(al>4&&!strcmp(arg+al-4,".lun"))||(!stat(arg,&st)&&S_ISREG(st.st_mode)))){ /* a file, as IPython's %edit: made if missing, run when the editor quits */
   int rc=redit(arg,0);if(rc!=0){printf("the editor exited with %d: nothing was run\n",rc);return;}if(access(arg,R_OK)){printf("%s was not written: nothing was run\n",arg);return;}rload(arg);return;}
  if(!al)init=rin(rnum-1);else if(arg[0]>='0'&&arg[0]<='9'){init=rin(atoi(arg));if(!init){printf("there is no input %s\n",arg);return;}}
  else{for(int i=rnum-1;i>=1&&!init;i--){const char*s=rin(i);if(!s)continue;const char*q=s;while(*q==' '||*q=='\n')q++;if(*q!='(')continue;q++;if(strncmp(q,"def",3))continue;while(*q&&*q!=' ')q++;while(*q==' ')q++;if(!strncmp(q,arg,al)&&(q[al]==' '||q[al]=='\n'||q[al]==0))init=s;}
   if(!init){char fp[4200];int ln=rdefline(arg,al,fp,sizeof fp);if(ln){int rc=redit(fp,ln);if(rc!=0){printf("the editor exited with %d: nothing was run\n",rc);return;}rload(fp);return;}}
   if(!init){int g=gfind(SYM(arg));if(g>=0&&vm->gl[g].form&&!vm->gl[g].std){Buf b={0};pr(&b,vm->gl[g].form,true);own=b.s;init=own;}else if(g>=0&&(vm->gl[g].v!=HOLE||vm->gl[g].lazy!=NIL)){printf("%s is built in: (doc %s) describes it\n",arg,arg);return;}else{Buf b={0};bs(&b,"(defn ");bs(&b,arg);bs(&b," []\n  )");own=b.s;init=own;}}}
  char path[]="/tmp/lunula-edit-XXXXXX.lun";int fd=mkstemps(path,4);if(fd<0){perror("edit");free(own);return;}FILE*f=fdopen(fd,"w");if(init)fprintf(f,"%s\n",init);fclose(f);free(own);
  int rc=redit(path,0);
  f=fopen(path,"rb");Buf b={0};char t[4096];size_t n;bput(&b,"",0);if(f){while((n=fread(t,1,4096,f)))bput(&b,t,n);fclose(f);}unlink(path);
  bool blank=true;for(size_t i=0;i<b.n;i++)if(!strchr(" \t\n",b.s[i]))blank=false;
  if(rc!=0)printf("the editor exited with %d: nothing was run\n",rc);else if(blank)puts("(empty: nothing was run)");else{fputs(b.s,stdout);if(b.n&&b.s[b.n-1]!='\n')putchar('\n');reval(b.s,false);}
  free(b.s);return;}
#undef IS_
 printf("there is no ,%.*s (,help lists the commands)\n",(int)cl,cmd);}
static int repl(void){rtty=isatty(0)&&isatty(1);if(rtty)rh_load();rnum=1;
 rset("In",PTR(mkvec(0)));rpush("In",NIL);rset("Out",PTR(mkvec(0)));rpush("Out",NIL);rset("*1",NIL);rset("*2",NIL);rset("*3",NIL);rset("*e",NIL);
 if(rtty)puts("Lunula. ,help lists the REPL's commands; *1 is the last value, (Out n) the value at n>.");
 Buf src={0};
 for(;;){char pr_[32],co[32];snprintf(pr_,sizeof pr_,"%d> ",rnum);size_t pw=strlen(pr_);memset(co,' ',pw);memcpy(co+pw-3,".. ",3);co[pw]=0;
  src.n=0;bput(&src,"",0);bool cancel=false,eof=false;
  if(rtty){char*l=rl_read(pr_,co);if(!l)eof=true;else if(!strcmp(l,"\x03"))cancel=true;else{bs(&src,l);bs(&src,"\n");}free(l);}
  else for(;;){char t[8192];if(!fgets(t,sizeof t,stdin)){eof=true;break;}t[strcspn(t,"\n")]=0;bs(&src,t);bs(&src,"\n");if(!rl_open(src.s))break;}
  if(cancel)continue;
  const char*q=src.s;while(*q==' '||*q=='\t'||*q=='\n')q++;
  if(*q){intr_on(true);if(*q==','){if(rtty)rh_add(q);repl_cmd((char*)q);}else reval(src.s,false);intr_on(false);}
  if(eof)break;}
 free(src.s);return 0;}
#endif
int main(int c,char**v){vm=vmnew();vm->cstack=(char*)__builtin_frame_address(0);
#if !defined(LN_AOT)
 vm->brec=c>1&&!strcmp(v[1],"%image");
#endif
 boot();V o=NIL;
#ifdef LN_AOT
 {V ca=PTR(mkvec(0));for(int i=1;i<c;i++)ca=vpush(ca,mkstr(v[i],strlen(v[i])));vm->cmd_args=immortal(ca);} /* a native program's arguments are all its own */
 vm->natmode=vm->natboot=true;natload(&ln_aot);imgset(ln_aot.img,ln_aot.nimg,ln_aot.imgf);vm->io_vis=true;{const char*e=getenv("LN_NATSTAT");if(e&&*e){vm->natstat=atoi(e);atexit(natstat);}}if(eval_src(ln_aot.src,ln_aot.nsrc,&o)){fflush(stdout);fprintf(stderr,"%s\n",errshow());return 1;}return run_main(); /* an error at the top level is shown as the interpreter shows it: kind, line, trace, hint */
#else
 {V av=PTR(mkvec(0));for(int i=1;i<c;i++)av=vpush(av,mkstr(v[i],strlen(v[i])));int g=gslot(SYM("%argv"));vm->gl[g].v=immortal(av);}
 /* lunula [FILE|SUBCOMMAND] ...: a file runs; a subcommand names a tool (a file of that name runs as ./NAME or with run) */
 int i=1;
 const char*cmd=i<c?v[i]:"repl";
#define SETARGS(from) do{V ca_=PTR(mkvec(0));for(int k_=(from);k_<c;k_++)ca_=vpush(ca_,mkstr(v[k_],strlen(v[k_])));vm->cmd_args=immortal(ca_);}while(0)
 SETARGS(c);
 if(!strcmp(cmd,"help")||!strcmp(cmd,"-h")||!strcmp(cmd,"--help")){fputs(usage,stdout);return 0;}
 if(!strcmp(cmd,"repl")){vm->io_vis=true;return repl();}
 if(!strcmp(cmd,"test"))return test_main(c,v);
 if(!strcmp(cmd,"check")){if(i+1>=c){fprintf(stderr,"usage: lunula check FILE...\n");return 2;}int bad=0;for(int j=i+1;j<c;j++){fflush(stdout);fflush(stderr);pid_t pid=fork();if(!pid)_exit(chk_file(v[j]));int st=0;waitpid(pid,&st,0);bad|=!WIFEXITED(st)||WEXITSTATUS(st);}return bad;} /* a process for each file: one file's definitions are not another's */
 if(!strcmp(cmd,"notebook")||!strcmp(cmd,"fmt")){ // tools/X.lun next to the binary (a checkout) or in ../share/lunula (installed)
  char d[700];if(!selfexe(d,sizeof d))d[0]=0;char*e=strrchr(d,'/');if(e)*e=0;char t[800];
  snprintf(t,sizeof t,"%s/tools/%s.lun",d,cmd);if(access(t,R_OK))snprintf(t,sizeof t,"%s/../share/lunula/%s.lun",d,cmd);
  FILE*f=fopen(t,"rb");if(!f){fprintf(stderr,"lunula: %s.lun is not installed next to this binary\n",cmd);return 1;}
  Buf b={0};char x[4096];size_t n;bput(&b,"",0);while((n=fread(x,1,4096,f)))bput(&b,x,n);fclose(f);{char*sl=strrchr(t,'/');if(sl)snprintf(vm->ldir,sizeof vm->ldir,"%.*s",(int)(sl-t),t);}
  vm->io_vis=true;if(eval_src(b.s,b.n,&o)){fflush(stdout);fprintf(stderr,"%s\n",errshow());return 1;}return run_main();}
 if(!strcmp(cmd,"%image")){vm->img=0;for(u32 g=0;g<vm->ngl;g++)if(vm->gl[g].lazy!=NIL)force(g);Buf im=imgmake(false,0,0,0),b={0};bs(&b,"// Written by `lunula %image` (make): the prelude's functions, compiled. See \"The image\" in lunula.c.\nstatic const unsigned char ln_pimg[]=");bcstr(&b,im.s,im.n);bfmt(&b,";\n#define LN_PIMGN %zu\nstatic const unsigned char ln_pbix[]=",im.n);bcstr(&b,vm->bxb.s,vm->bxb.n);bfmt(&b,";\n#define LN_PBIXN %zu\n",vm->bxb.n);fwrite(b.s,1,b.n,stdout);return 0;} /* what make runs to write prelude.h */
 if(!strcmp(cmd,"build")){if(i+1>=c){fprintf(stderr,"usage: lunula build FILE.lun [OUT]\n");return 2;}{const char*fi=0,*fo=0;bool bad=false;for(int j=i+1;j<c;j++){if(!strcmp(v[j],"-o")){if(j+1>=c||fo)bad=true;else fo=v[++j];}else if(*v[j]=='-')bad=true;else if(!fi)fi=v[j];else if(!fo)fo=v[j];else bad=true;}
  if(bad||!fi||(fo&&*fo=='-')){fprintf(stderr,"usage: lunula build FILE.lun [OUT]\n");return 2;}return compile_file(fi,fo);}}
 if(!strcmp(cmd,"update")){ // install.sh, as make install put it in ../share/lunula
  char d[600];if(!selfexe(d,sizeof d))d[0]=0;for(int j=0;j<2;j++){char*e=strrchr(d,'/');if(e)*e=0;}char t[700];snprintf(t,sizeof t,"%s/share/lunula/install.sh",d);
  if(!*d||access(t,R_OK)){fprintf(stderr,"lunula: this one was not installed (make install, or install.sh): in a checkout, git pull and make\n");return 1;}
  char**a=malloc(sizeof*a*(size_t)(c+6));int n=0;a[n++]="sh";a[n++]=t;a[n++]="--update";for(int j=i+1;j<c;j++)a[n++]=v[j];a[n++]="--prefix";a[n++]=d;a[n]=0;execvp("sh",a);perror("sh");return 1;}
 if(!strcmp(cmd,"nrepl"))return nrepl(i+1<c?atoi(v[i+1]):0);
 if(!strcmp(cmd,"hash")){if(i+1>=c){fprintf(stderr,"usage: lunula hash FILE\n");return 2;}FILE*f=fopen(v[i+1],"rb");if(!f){perror(v[i+1]);return 1;}Buf b={0};char t[4096];size_t n;bput(&b,"",0);while((n=fread(t,1,4096,f)))bput(&b,t,n);fclose(f);u8 d[32];sha256((const u8*)b.s,b.n,d);for(int k=0;k<32;k++)printf("%02x",d[k]);printf("  %s\n",v[i+1]);return 0;}
 if(!strcmp(cmd,"eval")||!strcmp(cmd,"-e")){if(i+1>=c){fprintf(stderr,"usage: lunula eval CODE\n");return 2;}SETARGS(i+2);vm->io_vis=true;if(eval_src(v[i+1],strlen(v[i+1]),&o)){fflush(stdout);fprintf(stderr,"%s\n",errshow());return 1;}if(o!=NIL){Buf b={0};pr(&b,o,true);fwrite(b.s,1,b.n,stdout);fputc('\n',stdout);}return 0;} /* a nil result is not printed: (*println* x) prints x alone */
 if(!strcmp(cmd,"-")){SETARGS(i+1);Buf b={0};char t[4096];size_t n;bput(&b,"",0);while((n=fread(t,1,4096,stdin)))bput(&b,t,n);vm->io_vis=true;int e=eval_src(b.s,b.n,&o);free(b.s);if(e){fflush(stdout);fprintf(stderr,"%s\n",errshow());return 1;}return 0;} /* - : the program on stdin, as if typed at the REPL: io is in scope */
 if(!strcmp(cmd,"run")){i++;if(i>=c){fprintf(stderr,"usage: lunula run FILE.lun [ARGS]\n");return 2;}}
 else if(cmd[0]=='-'){fprintf(stderr,"lunula: unknown option %s (lunula help lists them)\n",cmd);return 2;}
 {const char*file=v[i];SETARGS(i+1);{const char*sl=strrchr(file,'/');if(sl)snprintf(vm->ldir,sizeof vm->ldir,"%.*s",(int)(sl-file),file);}FILE*f=fopen(file,"rb");if(!f){perror(file);return 1;}
  Buf b={0};char t[4096];size_t n;bput(&b,"",0);while((n=fread(t,1,4096,f)))bput(&b,t,n);fclose(f);vm->io_vis=true;if(eval_src(b.s,b.n,&o)){fflush(stdout);fprintf(stderr,"%s\n",errshow());return 1;}return run_main();}
#undef SETARGS
#endif
}
#endif
