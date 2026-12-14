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
