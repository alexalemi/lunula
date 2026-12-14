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
