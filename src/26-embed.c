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

