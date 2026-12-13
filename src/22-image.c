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
static Ie imgread(const u8*at){Ir z={at,0,0};Ie e={0,0,0,0};u8 fl=*z.p++;e.macro=fl&1;if(fl&2){u64 n=iru(&z);e.doc=mkstr((const char*)z.p,n);z.p+=n;}if(fl&4)e.imp=immortal(irv(&z));e.gd=(u32)iru(&z);e.hd=(u32)iru(&z);e.nd=(u32)iru(&z);e.dp=z.p;for(u32 i=0;i<e.nd;i++)iru(&z);z.nat=(u32)iru(&z);e.p=irp(&z);return e;}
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
