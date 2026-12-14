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

