// ───── lunula nrepl [port]: an nREPL server (bencode over TCP, one client at a time) for Conjure, CIDER and friends.
// Writes .nrepl-port. Code arrives as Lunula; the few Clojure forms editors send on their own are answered or skipped.
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
static int bgetc(FILE*f){return fgetc(f);}
static V bdec(FILE*f,int c){DEEP();if(c==EOF)return HOLE;
 if(c=='i'){long long x=0;int s=1,d,nd=0;if((d=bgetc(f))=='-')s=-1;else if(d>='0'&&d<='9'){x=d-'0';nd++;}else return HOLE;while((d=bgetc(f))!='e'){if(d<'0'||d>'9'||nd>17)return HOLE;x=x*10+(d-'0');nd++;}if(!nd)return HOLE;return INT(s*x);}
 if(c=='l'){V v=PTR(mkvec(0));int d;while((d=bgetc(f))!='e'){V x=bdec(f,d);if(x==HOLE){dec(v);return HOLE;}v=vpush(v,x);}return v;}
 if(c=='d'){V m=PTR(mknew(0,4));int d;while((d=bgetc(f))!='e'){V k=bdec(f,d);if(k==HOLE){dec(m);return HOLE;}V x=bdec(f,bgetc(f));if(x==HOLE){dec(k);dec(m);return HOLE;}m=mset(m,k,x);}return m;}
 if(c>='0'&&c<='9'){size_t n=(size_t)(c-'0');int d;while((d=bgetc(f))!=':'){if(d==EOF||d<'0'||d>'9'||n>(1u<<28))return HOLE;n=n*10+(size_t)(d-'0');}char*b=malloc(n+1);if(fread(b,1,n,f)!=n){free(b);return HOLE;}V s=mkstr(b,n);free(b);return s;}
 return HOLE;}
static const char*mstr(V m,const char*k){V key=mkstr(k,strlen(k));V v=mget(m,vhash(key),key);dec(key);return IS(v,T_STR)?STR(v)->s:0;}
static void bstr(Buf*b,const char*s,size_t n){char t[24];snprintf(t,24,"%zu:",n);bs(b,t);bput(b,s,n);}
static void bstr0(Buf*b,const char*s){bstr(b,s,strlen(s));}
typedef struct{const char*k,*v;}KV;
// one reply: id and session echoed, the pairs given (keys in order), then status words, if any
static void reply(FILE*o,V m,const KV*kv,int n,const char*raw_k,const char*raw_v,const char*st1,const char*st2){Buf b={0};bs(&b,"d");
 const char*id=mstr(m,"id"),*se=mstr(m,"session");const char*ks[16];const char*vs[16];int nk=0;
 for(int i=0;i<n;i++){ks[nk]=kv[i].k;vs[nk++]=kv[i].v;}if(id){ks[nk]="id";vs[nk++]=id;}if(se){ks[nk]="session";vs[nk++]=se;}if(raw_k){ks[nk]=raw_k;vs[nk++]=0;}if(st1){ks[nk]="status";vs[nk++]=0;}
 for(int i=0;i<nk;i++)for(int j=i+1;j<nk;j++)if(strcmp(ks[j],ks[i])<0){const char*t=ks[i];ks[i]=ks[j];ks[j]=t;t=vs[i];vs[i]=vs[j];vs[j]=t;}
 for(int i=0;i<nk;i++){bstr0(&b,ks[i]);if(vs[i])bstr0(&b,vs[i]);else if(!strcmp(ks[i],"status")){bs(&b,"l");bstr0(&b,st1);if(st2)bstr0(&b,st2);bs(&b,"e");}else bs(&b,raw_v);}
 bs(&b,"e");fwrite(b.s,1,b.n,o);fflush(o);free(b.s);}
static void nrepl_eval(FILE*o,V m,const char*code){
 // Clojure that Conjure sends unasked: the platform probe, its preamble, ns switches
 if(!strncmp(code,"#?(",3)){KV kv[]={{"value","unknown"},{"ns","user"}};reply(o,m,kv,2,0,0,0,0);reply(o,m,0,0,0,0,"done",0);return;}
 if(strstr(code,"conjure.internal")||!strncmp(code,"(ns ",4)||!strncmp(code,"(require ",9)||!strncmp(code,"(in-ns ",7)){KV kv[]={{"value","nil"},{"ns","user"}};reply(o,m,kv,2,0,0,0,0);reply(o,m,0,0,0,0,"done",0);return;}
 Buf src={0};bput(&src,"",0);for(const char*p=code;*p;){if(*p=='"'){bput(&src,p++,1);while(*p&&*p!='"'){if(*p=='\\'&&p[1])bput(&src,p++,1);bput(&src,p++,1);}if(*p)bput(&src,p++,1);continue;} // strings are left alone
  static const char*pre[]={"clojure.core/","clojure.repl/","clojure.walk/",0};bool hit=false;for(int i=0;pre[i];i++)if(!strncmp(p,pre[i],strlen(pre[i]))){p+=strlen(pre[i]);hit=true;break;}if(!hit)bput(&src,p++,1);}
 Buf out={0};bput(&out,"",0);vm->outcap=&out;V v=NIL;int bad=eval_src(src.s,src.n,&v);vm->outcap=0;char e[2100];if(bad){const char*ln=mstr(m,"line");V lv=0;{V key=mkstr("line",4);lv=mget(m,vhash(key),key);dec(key);}vm->eoff=ISINT(lv)&&IVAL(lv)>0?(int)IVAL(lv)-1:ln?atoi(ln)-1:0;vm->esrc=src.s;vm->esrc_e=src.s+src.n;snprintf(e,sizeof e,"%s\n",errshow());}vm->esrc=0;vm->eoff=0;free(src.s);
 if(out.n){KV kv[]={{"out",out.s}};reply(o,m,kv,1,0,0,0,0);}free(out.s);
 if(bad){KV kv[]={{"err",e}};reply(o,m,kv,1,0,0,0,0);KV ex[]={{"ex",ekind()},{"root-ex",ekind()}};reply(o,m,ex,2,0,0,"eval-error",0);reply(o,m,0,0,0,0,"done",0);return;}
 Buf b={0};bput(&b,"",0);pr(&b,v,true);dec(v);KV kv[]={{"value",b.s},{"ns","user"}};reply(o,m,kv,2,0,0,0,0);free(b.s);reply(o,m,0,0,0,0,"done",0);}
static void nrepl_msg(FILE*o,V m){const char*op=mstr(m,"op");if(!op)op="";static int sess;
 if(!strcmp(op,"clone")){char t[64];unsigned long long r=(unsigned long long)time(0)*2654435761ull^(unsigned long long)getpid()<<20^(unsigned long long)++sess*0x9e3779b97f4a7c15ull;snprintf(t,64,"%08x-%04x-4%03x-a%03x-%012llx",(unsigned)(r>>32),(unsigned)(r>>16)&0xffff,(unsigned)sess&0xfff,(unsigned)(r>>4)&0xfff,(r*0x2545F4914F6CDD1Dull)&0xffffffffffffull);KV kv[]={{"new-session",t}};reply(o,m,kv,1,0,0,"done",0);}
 else if(!strcmp(op,"describe")){static const char*ops[]={"clone","close","completions","describe","eval","info","interrupt","load-file","lookup","ls-sessions",0};Buf b={0};bs(&b,"d");for(int i=0;ops[i];i++){bstr0(&b,ops[i]);bs(&b,"de");}bs(&b,"e");reply(o,m,0,0,"ops",b.s,"done",0);free(b.s);}
 else if(!strcmp(op,"eval")){const char*c=mstr(m,"code");nrepl_eval(o,m,c?c:"");}
 else if(!strcmp(op,"load-file")){const char*c=mstr(m,"file");nrepl_eval(o,m,c?c:"");}
 else if(!strcmp(op,"completions")||!strcmp(op,"complete")){const char*p=mstr(m,"prefix");if(!p)p=mstr(m,"symbol");if(!p)p="";size_t pl=strlen(p);Buf b={0};bs(&b,"l");int k=0;
  for(u32 g=0;g<vm->ngl&&k<200;g++){if(!vm->gl[g].v||(vm->gl[g].v==HOLE&&vm->gl[g].lazy==NIL))continue;const char*n=nm(vm->gl[g].sym);if(*n=='%'&&*p!='%')continue;if(strncmp(n,p,pl))continue;V v=vm->gl[g].v;
   const char*ty=vm->gl[g].lazy!=NIL?((ISPTR(vm->gl[g].lazy)?!strcmp(nm(VEC(vm->gl[g].lazy)->d[0]),"defmacro"):IVAL(vm->gl[g].lazy)&1)?"macro":"function"):vm->gl[g].macro?"macro":IS(v,T_FN)||IS(v,T_NATIVE)?"function":IS(v,T_OP)?"function":"var";bs(&b,"d");bstr0(&b,"candidate");bstr0(&b,n);bstr0(&b,"type");bstr0(&b,ty);bs(&b,"e");k++;}
  static const char*forms[]={"quote","if","let","fn","def","defmacro","loop","recur",0};for(int i=0;forms[i];i++)if(!strncmp(forms[i],p,pl)){bs(&b,"d");bstr0(&b,"candidate");bstr0(&b,forms[i]);bstr0(&b,"type");bstr0(&b,"special-form");bs(&b,"e");}
  bs(&b,"e");reply(o,m,0,0,"completions",b.s,"done",0);free(b.s);}
 else if(!strcmp(op,"info")||!strcmp(op,"lookup")){const char*s=mstr(m,"sym");if(!s)s=mstr(m,"symbol");if(!s){reply(o,m,0,0,0,0,"done","no-info");return;}V y=SYM(s);int g=gfind(y);
  if(g<0||!vm->gl[g].v||vm->gl[g].v==HOLE){reply(o,m,0,0,0,0,"done","no-info");return;}Buf d={0};bput(&d,"",0);describe(&d,y);Buf b={0};bs(&b,"d");bstr0(&b,"doc");bstr0(&b,d.s);bstr0(&b,"name");bstr0(&b,s);bstr0(&b,"ns");bstr0(&b,"user");bs(&b,"e");
  if(!strcmp(op,"info")){KV kv[]={{"doc",d.s},{"name",s},{"ns","user"}};reply(o,m,kv,3,0,0,"done",0);}else reply(o,m,0,0,"info",b.s,"done",0);free(b.s);free(d.s);}
 else if(!strcmp(op,"ls-sessions")){reply(o,m,0,0,"sessions","le","done",0);}
 else if(!strcmp(op,"interrupt")){reply(o,m,0,0,0,0,"done","session-idle");}
 else if(!strcmp(op,"close")){reply(o,m,0,0,0,0,"done",0);}
 else reply(o,m,0,0,0,0,"done","unknown-op");}

// (%http-serve port handler): serve 127.0.0.1:port forever; (handler path) answers [status content-type body]. For the notebook.
static void http_send(int c,const char*b,size_t n){for(size_t o=0;o<n;){ssize_t w=write(c,b+o,n-o);if(w<=0)return;o+=(size_t)w;}}
static bool http_hdr_ok(const char*s,size_t n){for(size_t i=0;i<n;i++)if(s[i]=='\r'||s[i]=='\n'||s[i]==0)return false;return true;}
static void http_reply(int c,int st,V hdrs,const char*ct,const char*body,size_t n,bool head){Buf h={0};char t[256];snprintf(t,sizeof t,"HTTP/1.1 %d %s\r\nContent-Length: %zu\r\nConnection: close\r\n",st,st==200?"OK":st==404?"Not Found":st<300?"OK":st<400?"Redirect":st<500?"Client Error":"Server Error",n);bs(&h,t);
 bool hasct=false;if(hdrs!=NIL&&ISM(hdrs)){V m=flat(hdrs);u64 S=mslots(MAP(m)->lg,MAP(m)->o.n);for(u64 i=0;i<S;i++){Ent*e=&MAP(m)->e[i];if(!e->h||!IS(e->k,T_STR)||!IS(e->v,T_STR))continue;const char*ks=STR(e->k)->s,*vs=STR(e->v)->s;size_t kn=OBJ(e->k)->n,vn=OBJ(e->v)->n;if(!kn||!http_hdr_ok(ks,kn)||!http_hdr_ok(vs,vn)||memchr(ks,':',kn))continue;if(!strcasecmp(ks,"content-type"))hasct=true;bs(&h,ks);bs(&h,": ");bs(&h,vs);bs(&h,"\r\n");}}
 if(!hasct){const char*cts=ct&&http_hdr_ok(ct,strlen(ct))?ct:"text/plain; charset=utf-8";bs(&h,"Content-Type: ");bs(&h,cts);bs(&h,"\r\n");}bs(&h,"\r\n");http_send(c,h.s,h.n);free(h.s);if(!head)http_send(c,body,n);}
// read one request: {:method :get :target "/p?q" :headers {"host" "..."} :body "..."}, or NIL
static V http_read(int c){Buf b={0};char x[8192];ssize_t n;const char*end=0;
 while(!end){n=read(c,x,sizeof x);if(n<=0){free(b.s);return NIL;}bput(&b,x,(size_t)n);if(b.n>1<<20){free(b.s);return NIL;}end=strstr(b.s,"\r\n\r\n");}
 size_t hl=(size_t)(end-b.s)+4;char meth[16]={0},tgt[4096]={0};if(sscanf(b.s,"%15s %4095s",meth,tgt)!=2){free(b.s);return NIL;}for(char*p=meth;*p;p++)*p=(char)(*p>='A'&&*p<='Z'?*p+32:*p);
 V hs=PTR(mknew(0,4));long clen=0;const char*l=strstr(b.s,"\r\n")+2;while(l<end){const char*e=strstr(l,"\r\n");const char*co=memchr(l,':',(size_t)(e-l));if(co){char k[256];size_t kn=(size_t)(co-l)<255?(size_t)(co-l):255;for(size_t i=0;i<kn;i++){char ch=l[i];k[i]=(char)(ch>='A'&&ch<='Z'?ch+32:ch);}k[kn]=0;const char*v=co+1;while(v<e&&(*v==' '||*v=='\t'))v++;
   if(!strcmp(k,"content-length"))clen=strtol(v,0,10);hs=mset(hs,mkstr(k,kn),mkstr(v,(size_t)(e-v)));}l=e+2;}
 if(clen<0||clen>64<<20)clen=0;while(b.n<hl+(size_t)clen){n=read(c,x,sizeof x);if(n<=0)break;bput(&b,x,(size_t)n);}size_t bl=b.n>hl?b.n-hl:0;if(bl>(size_t)clen)bl=(size_t)clen;
 V r=PTR(mknew(0,4));r=mset(r,kw("method"),kw(meth));r=mset(r,kw("target"),mkstr(tgt,strlen(tgt)));r=mset(r,kw("headers"),hs);r=mset(r,kw("body"),mkstr(b.s+hl,bl));free(b.s);return r;}
// (%http-serve port handler): serve 127.0.0.1:port forever; (handler request-map) answers [status content-type-or-headers-map body]. For the notebook and std/http.
// (%chdir dir): change the process's directory, for the notebook; answers the one it was in. Command line only.
NAT(f_chdir){ND;if(!IS(a[0],T_STR))err("%%chdir: takes a directory");char old[4096];if(!getcwd(old,sizeof old))old[0]=0;if(chdir(STR(a[0])->s))err("%%chdir: %.200s: %s",STR(a[0])->s,strerror(errno));dec(a[0]);return mkstr(old,strlen(old));}
NAT(f_http){ND;vm->serving=true;if(!ISINT(a[0]))err("io :http-serve: takes a port, a handler and a state");int port=(int)IVAL(a[0]);V h=a[1];V st=a[2]; /* (handler state request) answers [[status content-type-or-headers body] state] */
 int s=socket(AF_INET,SOCK_STREAM,0);int one=1;setsockopt(s,SOL_SOCKET,SO_REUSEADDR,&one,sizeof one);struct sockaddr_in ad={0};ad.sin_family=AF_INET;ad.sin_addr.s_addr=htonl(INADDR_LOOPBACK);ad.sin_port=htons((uint16_t)port);
 if(bind(s,(struct sockaddr*)&ad,sizeof ad)||listen(s,16)){close(s);err("%%http-serve: cannot listen on port %d",port);}signal(SIGPIPE,SIG_IGN);
 for(;;){int c=accept(s,0,0);if(c<0)continue;struct timeval tv={10,0};setsockopt(c,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof tv);setsockopt(c,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof tv);V req=http_read(c);if(req==NIL){close(c);continue;}jmp_buf jb,*old=vm->err_jb;
  if(setjmp(jb)){vm->err_jb=old;vm->draining=false;vm->in_macro=0;vm->nqst=0;vm->rd_pct=0;vm->arena=0;vm->curf=0;vm->nlbl=vm->lbl_moved=0;errtext();const char*e=errshow();http_reply(c,500,NIL,0,e,strlen(e),false);close(c);continue;}
  bool ishead=mget(req,vhash(kw("method")),kw("method"))==kw("head");vm->err_jb=&jb;inc(st);V ca[2]={st,req};V r2=call(h,ca,2);vm->err_jb=old;V r=NIL;
  if(ISV(r2)&&OBJ(r2)->n==2){r2=flat(r2);r=VEC(r2)->d[0];inc(r);V s2=VEC(r2)->d[1];inc(s2);dec(st);st=s2;}dec(r2);
  if(ISV(r))r=flat(r);
  if(IS(r,T_VEC)&&OBJ(r)->n==3&&ISINT(VEC(r)->d[0])&&IS(VEC(r)->d[2],T_STR)&&(IS(VEC(r)->d[1],T_STR)||ISM(VEC(r)->d[1])||VEC(r)->d[1]==NIL)){V hd=VEC(r)->d[1];http_reply(c,(int)IVAL(VEC(r)->d[0]),IS(hd,T_STR)?NIL:hd,IS(hd,T_STR)?STR(hd)->s:0,STR(VEC(r)->d[2])->s,OBJ(VEC(r)->d[2])->n,ishead);}
  else{const char*m="handler must answer [[status content-type-or-headers body] state]";http_reply(c,500,NIL,0,m,strlen(m),ishead);}dec(r);close(c);}}
/* the port file goes when the server stops (if it still names this server), so an editor does not try a dead port */
static char nrepl_pf[4096];static volatile sig_atomic_t nrepl_port;
static void nrepl_bye(void){if(!nrepl_pf[0])return;int fd=open(nrepl_pf,O_RDONLY);int p=-1;if(fd>=0){char b[32];ssize_t n=read(fd,b,sizeof b-1);close(fd);if(n>0&&b[0]>='0'&&b[0]<='9'){p=0;for(ssize_t i=0;i<n&&b[i]>='0'&&b[i]<='9';i++)p=p*10+(b[i]-'0');}}if(p==nrepl_port)unlink(nrepl_pf);nrepl_pf[0]=0;}
static void nrepl_sig(int sg){nrepl_bye();signal(sg,SIG_DFL);raise(sg);}
static int nrepl(int port){vm->serving=true;vm->io_vis=true;int s=socket(AF_INET,SOCK_STREAM,0);int one=1;setsockopt(s,SOL_SOCKET,SO_REUSEADDR,&one,sizeof one);struct sockaddr_in a={0};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);a.sin_port=htons((uint16_t)port);
 if(bind(s,(struct sockaddr*)&a,sizeof a)||listen(s,4)){perror("nrepl");return 1;}socklen_t al=sizeof a;getsockname(s,(struct sockaddr*)&a,&al);port=ntohs(a.sin_port);
 FILE*pf=fopen(".nrepl-port","w");if(pf){fprintf(pf,"%d",port);fclose(pf);if(getcwd(nrepl_pf,sizeof nrepl_pf-16))strcat(nrepl_pf,"/.nrepl-port");else nrepl_pf[0]=0;nrepl_port=port;atexit(nrepl_bye);signal(SIGINT,nrepl_sig);signal(SIGTERM,nrepl_sig);signal(SIGHUP,nrepl_sig);}printf("nREPL server started on port %d on host 127.0.0.1 - nrepl://127.0.0.1:%d\n",port,port);fflush(stdout);
 for(;;){int c=accept(s,0,0);if(c<0)continue;FILE*in=fdopen(c,"rb"),*o=fdopen(dup(c),"wb");
  for(;;){V m=bdec(in,bgetc(in));if(m==HOLE)break;if(ISM(m))nrepl_msg(o,m);dec(m);}fclose(in);fclose(o);}}

// lunula test [--accept|--accept-all] [PATH ...]: the tests are (test expr expected) forms. Each file runs in its own process,
// past a failing test (a plain run stops at the first); each failure is shown at its file:line with what it got.
// --accept writes what a test got where it has no expected value, (test expr); --accept-all also replaces a wrong one.
static FILE*jout; /* where lunula test reports: stderr, kept apart from what the tests print */
static int jcmp(const void*x,const void*y){const Jt*a=x,*b=y;return a->a<b->a?-1:a->a>b->a;}
static void jshow(const char*src,size_t a,size_t z){int k=(int)(z-a);const char*eol=memchr(src+a,'\n',(size_t)k);if(eol)k=(int)(eol-(src+a));if(k>90)k=90;fprintf(jout,"%.*s%s",k,src+a,src+a+k<src+z?" ...":"");}
/* one file: counts[0..3] = passed, failed, to fill in, did not run; gives 2 when an error stopped it */
static bool reads_back(const char*t){jmp_buf jb,*oj=vm->err_jb;bool ok=false;if(!setjmp(jb)){vm->err_jb=&jb;Rd r={t,t+strlen(t),1};ws(&r);V x=rd(&r);ws(&r);ok=r.p>=r.e;dec(x);}vm->err_jb=oj;return ok;} /* a printed value that does not read back cannot be written as the expected one */
static int judge(const char*path,int accept,int*counts){FILE*f=fopen(path,"rb");if(!f){perror(path);return 2;}Buf b={0};char t[4096];size_t n;bput(&b,"",0);while((n=fread(t,1,4096,f)))bput(&b,t,n);fclose(f);
 {char*sl=strrchr(path,'/');if(sl)snprintf(vm->ldir,sizeof vm->ldir,"%.*s",(int)(sl-path),path);}
 vm->judging=true;vm->jsrc=b.s;V o=NIL;vm->io_vis=true;int bad=eval_src(b.s,b.n,&o);vm->io_vis=false;vm->judging=false;vm->jsrc=0;
 if(bad){fflush(stdout);fprintf(jout,"%s: an error stopped the file; the tests after it did not run\n%s\n",path,errshow());}else dec(o);
 qsort(vm->jt,(size_t)vm->njt,sizeof(Jt),jcmp);Buf w={0};bput(&w,"",0);size_t at=0,last=0;int changed=0;
 for(int i=0;i<vm->njt;i++){Jt*x=&vm->jt[i];if(x->a<last)continue;last=x->z;if(!x->ran){counts[3]++;continue;}if(x->ok){counts[0]++;continue;}
  fprintf(jout,"%s:%d: ",path,x->line);
  bool rb=reads_back(x->got);
  if(x->has){counts[1]++;jshow(b.s,x->a,x->z);fprintf(jout,"\n  want %.*s%s%s\n  got  %s\n",(int)(x->ez-x->ea),b.s+x->ea,x->is?"\n  which is ":"",x->is?x->is:"",x->got);if(accept>=2&&rb){bput(&w,b.s+at,x->ea-at);bs(&w,x->got);at=x->ez;changed++;}}
  else{counts[2]++;jshow(b.s,x->a,x->z);fprintf(jout,"\n  no expected value; got %s%s\n",x->got,rb?"":" (it does not read back as written, so --accept leaves it)");if(accept&&rb){bput(&w,b.s+at,x->z-1-at);bs(&w," ");bs(&w,x->got);at=x->z-1;changed++;}}}
 bput(&w,b.s+at,b.n-at);
 if(changed&&accept){FILE*g=fopen(path,"wb");if(!g){perror(path);return 2;}fwrite(w.s,1,w.n,g);fclose(g);fprintf(jout,"%s: wrote %d expected value%s\n",path,changed,changed==1?"":"s");}
 free(w.s);free(b.s);return bad?2:0;}
static bool testname(const char*f){size_t n=strlen(f);if(n<5||strcmp(f+n-4,".lun"))return false;return (n>9&&!strcmp(f+n-9,"_test.lun"))||(n>9&&!strcmp(f+n-9,"-test.lun"))||!strncmp(f,"test_",5);}
static int scmp(const void*x,const void*y){return strcmp(*(char*const*)x,*(char*const*)y);}
static void testfiles(const char*p,bool top,char***out,int*no){struct stat st;if(stat(p,&st)){if(top)fprintf(stderr,"lunula test: no such file or directory: %s\n",p);return;}
 if(!S_ISDIR(st.st_mode)){*out=realloc(*out,sizeof(char*)*(*no+1));(*out)[(*no)++]=strdup(p);return;}
 DIR*d=opendir(p);if(!d)return;struct dirent*e;char**sub=0;int ns=0;while((e=readdir(d))){if(e->d_name[0]=='.')continue;char q[2048];snprintf(q,sizeof q,"%s/%s",p,e->d_name);struct stat s2;if(stat(q,&s2))continue;
  if(S_ISDIR(s2.st_mode)||testname(e->d_name)){sub=realloc(sub,sizeof(char*)*(ns+1));sub[ns++]=strdup(q);}}closedir(d);
 qsort(sub,(size_t)ns,sizeof(char*),scmp);for(int i=0;i<ns;i++){testfiles(sub[i],false,out,no);free(sub[i]);}free(sub);}
static int test_main(int c,char**v){int accept=0;jout=stderr;char**fs=0;int nf=0;
 for(int i=2;i<c;i++){if(!strcmp(v[i],"--accept"))accept=1;else if(!strcmp(v[i],"--accept-all"))accept=2;else if(v[i][0]=='-'){fprintf(stderr,"lunula test: unknown option %s (--accept fills in missing expected values; --accept-all also replaces wrong ones)\n",v[i]);return 2;}else testfiles(v[i],true,&fs,&nf);}
 if(c<=2||(c==3&&accept)){struct stat st;testfiles(!stat("tests",&st)&&S_ISDIR(st.st_mode)?"tests":".",true,&fs,&nf);}
 if(!nf){fprintf(stderr,"lunula test: no test files (*_test.lun, *-test.lun or test_*.lun)\n");return 2;}
 int tot[4]={0},stopped=0;
 for(int i=0;i<nf;i++){int pp[2];if(pipe(pp))return 2;fflush(stdout);fflush(stderr);pid_t pid=fork();
  if(pid==0){close(pp[0]);vm->digbuf.n=0;FILE*cap=tmpfile();if(cap){int k2=dup(2);dup2(fileno(cap),1);dup2(fileno(cap),2);FILE*rep=fdopen(k2,"w");if(rep){setvbuf(rep,0,_IONBF,0);jout=rep;}} /* what the tests print (both streams), shown only when the file fails; the report goes to the real stderr */
   int cnt[4]={0};int r=judge(fs[i],accept,cnt);fflush(stdout);
   if((r||cnt[1]||cnt[2])&&cap){fflush(cap);long m=lseek(fileno(cap),0,SEEK_CUR);if(m>0){lseek(fileno(cap),0,SEEK_SET);fprintf(jout,"%s printed:\n",fs[i]);char t[4096];ssize_t k;while((k=read(fileno(cap),t,sizeof t))>0)fwrite(t,1,(size_t)k,jout);}}
   if(write(pp[1],cnt,sizeof cnt)<0){}digdump();_exit(r);}
  close(pp[1]);int cnt[4]={0};ssize_t got=read(pp[0],cnt,sizeof cnt);close(pp[0]);int st=0;waitpid(pid,&st,0);
  if(got!=(ssize_t)sizeof cnt||!WIFEXITED(st)||WEXITSTATUS(st)){stopped++;if(got!=(ssize_t)sizeof cnt)fprintf(stderr,"%s: the test process died\n",fs[i]);}
  for(int k=0;k<4;k++)tot[k]+=cnt[k];free(fs[i]);}
 free(fs);int all=tot[0]+tot[1]+tot[2];
 fprintf(stderr,"%d file%s, %d test%s: %d passed",nf,nf==1?"":"s",all,all==1?"":"s",tot[0]);
 if(tot[1])fprintf(stderr,", %d failed",tot[1]);if(tot[2])fprintf(stderr,", %d to fill in",tot[2]);if(tot[3])fprintf(stderr,", %d did not run",tot[3]);if(stopped)fprintf(stderr,", %d file%s stopped by an error",stopped,stopped==1?"":"s");
 fprintf(stderr,"%s\n",(tot[1]||tot[2])&&!accept?" (--accept fills in missing expected values; --accept-all also replaces wrong ones)":"");
 return stopped||((tot[1]||tot[2])&&!accept)?1:0;}
#endif
static const char usage[]=
"lunula: a small, fast Lisp where every value is immutable\n\n"
"usage:\n"
"  lunula                       the REPL (,help there lists its commands)\n"
"  lunula FILE.lun [ARGS]       run a file: its definitions, then (main) when it defines main\n"
"  lunula run FILE [ARGS]       the same (for a file named like a subcommand)\n"
"  lunula eval 'CODE'           run code and print the last value, inside the host, as in the REPL (also -e)\n"
"  lunula -                     run the code on stdin, inside the host, as in the REPL\n"
"  lunula repl                  the REPL\n"
"  lunula test [--accept|--accept-all] [PATH ...]\n"
"                               run the (test expr expected) forms of test files (*_test.lun, *-test.lun, test_*.lun) or of the\n"
"                               files named (default: tests/), each failure shown with what it got;\n"
"                               --accept fills in missing expected values, --accept-all also replaces wrong ones\n"
"  lunula fmt [--check] [FILE ...]\n"
"                               lay out source: indentation and spacing only (stdin to stdout with no FILE)\n"
"  lunula check FILE ...        without running them: names nothing defines, calls with a number of arguments the\n"
"                               function does not take, and what the compiler refuses, as file:line: message\n"
"  lunula notebook FILE.lun [-o OUT.html | --serve [PORT]]\n"
"                               a notebook: ;; prose and code cells as a page, or served live\n"
"  lunula nrepl [PORT]          an nREPL server on 127.0.0.1 (Conjure, CIDER, Calva); writes .nrepl-port\n"
"  lunula build FILE.lun [OUT]  compile to a native program (C on stdout without OUT)\n"
"  lunula hash FILE             the hash to pin a library with (import \"FILE\" :sha256 \"...\")\n"
"  lunula update [--check|--force]\n"
"                               install the latest lunula over this one; --check only says whether there is one\n"
"  lunula help                  this\n\n"
"environment:\n"
"  LN_CACHE    where native code built by native, defc and build is kept (default ~/.cache/lunula)\n"
"  LN_CC       the C compiler for native code (default: the one lunula was built with, else clang, else cc)\n"
"  LN_CFLAGS   extra flags for that compiler\n"
"  LN_HOME     where lunula.c lives, for build (default: next to the binary, or ../share/lunula)\n"
"  LN_DIS=1    list the bytecode of each function as it is compiled, on stderr\n"
"  LN_NOFAST=1 compiled code without its fast tier (plain C for functions of ints), to compare\n"
"  LN_NOINLINE=1 every call of a function of the program is a call (none gets the function's body), to compare\n"
"  LN_NOINLINE=2 no call at all gets a function's body, a built-in's included, and a fn that let binds is a closure\n"
"  LN_NOIMG=1  start by reading the built-ins' text and compile each from it, not from the binary, to compare\n"
"  LN_IMGSTAT=1 when the process ends, say how many built-ins came compiled and how many from text (2: which)\n"
"  LN_DIGESTS=FILE  when the process ends, append a line \"name digest\" to FILE for each function it compiled\n"
"              (LN_DIGESTS=1: on stderr); two builds that print the same compile the same code\n\n"
"In code: (doc name) says what a global is; the tour is docs/tutorial.html.\n";
/* A program is its definitions; the host then calls (main), when there is a main. */
/* called, not compiled: code main loads (import, eval) does not see io */
static int call_host(const char*name,V*args,int n){int g=gfind(SYM(name));if(g<0||vm->gl[g].v==HOLE)return 0;V o=NIL;
 V b[64];int m=0;for(u32 i=0;i<impn(g);i++){V k=VEC(vm->gl[g].imp)->d[i];V hv=hostget(k);if(hv==NIL){const char*h=earhint(k);if(h)fprintf(stderr,"error: %s needs %s, which Lunula does not have: %s\n",name,nm(k),h);else fprintf(stderr,"error: %s needs %s, which the host does not give: bind it inside %s, with (let [%s ...] ...), or check its spelling; (doc f) shows what a function f needs\n",name,nm(k),name,nm(k));for(int j=0;j<m;j++)dec(b[j]);return 1;}b[m++]=hv;}
 for(int i=0;i<n&&m<64;i++)b[m++]=args[i];int e=e_call(vm->gl[g].v,b,m,&o);if(e==1){fflush(stdout);fprintf(stderr,"%s\n",errshow());return 1;}if(!e)dec(o);return e?1:0;}
static int run_main(void){return call_host("main",0,0);}
#if !defined(LN_LIB)&&!defined(LN_AOT)
