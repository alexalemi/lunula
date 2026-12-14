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

