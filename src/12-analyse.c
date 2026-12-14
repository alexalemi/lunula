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

