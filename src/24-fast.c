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
