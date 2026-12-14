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
