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

