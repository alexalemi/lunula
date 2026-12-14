// ───── The operating system, as host ops: a program asks, the host answers (an embedding app may refuse or fake any of them,
// and a handler may answer them in a test). Paths and arguments are strings.
static const char*sarg(V v,const char*who){if(!IS(v,T_STR)){Buf q={0};pr(&q,v,true);char t[100];snprintf(t,100,"%s",q.s);free(q.s);err("%s: takes a string, got %s",who,t);}return STR(v)->s;}
static ssize_t selfexe(char*d,size_t n){if(!n)return -1;
#if defined(__APPLE__)
 uint32_t sz=(uint32_t)n;if(_NSGetExecutablePath(d,&sz)!=0)return -1;char*r=realpath(d,0);if(r){snprintf(d,n,"%s",r);free(r);}return (ssize_t)strlen(d);
#elif defined(__linux__)
 ssize_t k=readlink("/proc/self/exe",d,n-1);if(k<0)return -1;d[k]=0;return k;
#else
 (void)d;return -1;
#endif
}
NAT(h_exit){ND;int c=ISINT(a[0])?(int)IVAL(a[0]):a[0]==NIL?0:1;if(vm->serving){V m=PTR(mknew(0,4));m=mset(m,kw("error"),kw("exit"));m=mset(m,kw("message"),mkstr("exit: not inside a server",25));m=mset(m,kw("code"),INT(c));throwx(m,NOFLOOR,false);}fflush(stdout);fflush(stderr);exit(c);}
NAT(h_getenv){ND;const char*v=getenv(sarg(a[0],"*getenv*"));dec(a[0]);return v?mkstr(v,strlen(v)):NIL;}
extern char**environ;
NAT(h_env){ND;(void)a;V m=PTR(mknew(0,4));for(char**e=environ;*e;e++){const char*q=strchr(*e,'=');if(!q)continue;m=mset(m,mkstr(*e,(size_t)(q-*e)),mkstr(q+1,strlen(q+1)));}return m;}
NAT(h_cwd){ND;(void)a;char b[4096];if(!getcwd(b,sizeof b))err("*cwd*: %s",strerror(errno));return mkstr(b,strlen(b));}
static V statv(V*a,bool link){struct stat st;const char*p=sarg(a[0],link?"*lstat*":"*stat*");V r=NIL;
 if(!(link?lstat(p,&st):stat(p,&st))){r=PTR(mknew(0,4));r=mset(r,kw("type"),kw(S_ISDIR(st.st_mode)?"dir":S_ISREG(st.st_mode)?"file":S_ISLNK(st.st_mode)?"link":"other"));r=mset(r,kw("size"),INT(st.st_size));
#if defined(__APPLE__)
  r=mset(r,kw("mtime"),flo((double)st.st_mtimespec.tv_sec+st.st_mtimespec.tv_nsec/1e9));
#else
  r=mset(r,kw("mtime"),flo((double)st.st_mtim.tv_sec+st.st_mtim.tv_nsec/1e9));
#endif
  r=mset(r,kw("mode"),INT(st.st_mode&07777));}dec(a[0]);return r;}
NAT(h_stat){ND;return statv(a,false);}NAT(h_lstat){ND;return statv(a,true);}
NAT(h_listdir){ND;DIR*d=opendir(sarg(a[0],"*list-dir*"));if(!d)err("*list-dir*: cannot open %.200s: %s",STR(a[0])->s,strerror(errno));V out=PTR(mkvec(0));struct dirent*e;
 while((e=readdir(d)))if(strcmp(e->d_name,".")&&strcmp(e->d_name,".."))out=vpush(out,mkstr(e->d_name,strlen(e->d_name)));closedir(d);dec(a[0]);return out;}
NAT(h_mkdir){ND;const char*p=sarg(a[0],"*mkdir*");if(mkdir(p,0777)&&errno!=EEXIST)err("*mkdir*: %.200s: %s",p,strerror(errno));dec(a[0]);return NIL;}
NAT(h_rm){ND;const char*p=sarg(a[0],"*rm*");if(remove(p))err("*rm*: %.200s: %s",p,strerror(errno));dec(a[0]);return NIL;}
NAT(h_rename){ND;const char*p=sarg(a[0],"*rename*"),*q=sarg(a[1],"*rename*");if(rename(p,q))err("*rename*: %.200s: %s",p,strerror(errno));dec(a[0]);dec(a[1]);return NIL;}
NAT(h_readline){ND;(void)a;Buf b={0};int c;bput(&b,"",0);while((c=getchar())!=EOF&&c!='\n'){char x=(char)c;bput(&b,&x,1);}if(c==EOF&&!b.n){free(b.s);return NIL;}V r=mkstr(b.s,b.n);free(b.s);return r;}
NAT(h_readstdin){ND;(void)a;Buf b={0};char x[4096];size_t n;bput(&b,"",0);while((n=fread(x,1,sizeof x,stdin)))bput(&b,x,n);V r=mkstr(b.s,b.n);free(b.s);return r;}
NAT(h_writeerr){ND;fwrite(sarg(a[0],"*eprint*"),1,OBJ(a[0])->n,stderr);dec(a[0]);return NIL;}
NAT(h_tty){ND;int fd=ISINT(a[0])?(int)IVAL(a[0]):1;return BOOL(isatty(fd));}
NAT(h_selfexe){ND;(void)a;char d[4096];ssize_t k=selfexe(d,sizeof d);if(k<0)return NIL;return mkstr(d,(size_t)k);}
NAT(h_sleep){ND;if(!ISINT(a[0])&&!ISFLO(a[0]))err("*sleep*: takes milliseconds");double ms=ISINT(a[0])?(double)IVAL(a[0]):fval(a[0]);dec(a[0]);if(!(ms>0))return NIL;struct timespec t={(time_t)(ms/1000),(long)(fmod(ms,1000)*1e6)},rem;while(nanosleep(&t,&rem)<0&&errno==EINTR)t=rem;return NIL;}
NAT(h_random){ND;(void)a;if(!vm->rnd_on){struct timespec t;clock_gettime(CLOCK_REALTIME,&t);vm->rnd_st=mix((u64)t.tv_nsec^(u64)t.tv_sec<<20^(u64)getpid());vm->rnd_on=true;}
 vm->rnd_st+=0x9e3779b97f4a7c15ull;u64 z=vm->rnd_st;z=(z^(z>>30))*0xbf58476d1ce4e5b9ull;z=(z^(z>>27))*0x94d049bb133111ebull;z^=z>>31;return flo((double)(z>>11)*(1.0/9007199254740992.0));}
// (sh argv opts): run a program (no shell) and wait; opts :in string, :dir, :env {name value} added to the environment. Answers {:exit :out :err}.
NAT(h_sh){ND;
#ifdef __EMSCRIPTEN__
 err("sh: there are no processes here");
#else
 V av=a[0],o=a[1];if(!IS(av,T_VEC)||!OBJ(av)->n)err("sh: takes a vector of strings, the program first");if(o!=NIL&&!ISM(o))err("sh: options are a map");o=flat(o);u32 n=OBJ(av)->n;
 char**argv=calloc(n+1,sizeof*argv);for(u32 i=0;i<n;i++){V x=VEC(av)->d[i];if(!IS(x,T_STR)){free(argv);err("sh: argument %u is not a string",i);}argv[i]=STR(x)->s;}
 V in=o==NIL?TOMB:mget(o,vhash(kw("in")),kw("in")),dir=o==NIL?TOMB:mget(o,vhash(kw("dir")),kw("dir")),env=o==NIL?TOMB:mget(o,vhash(kw("env")),kw("env"));
 if(in!=TOMB&&in!=NIL&&!IS(in,T_STR)){free(argv);err("sh: :in is a string");}if(dir!=TOMB&&dir!=NIL&&!IS(dir,T_STR)){free(argv);err("sh: :dir is a string");}
 int pi[2]={-1,-1},po[2]={-1,-1},pe[2]={-1,-1};
 if(pipe(pi)||pipe(po)||pipe(pe)){int e=errno;if(pi[0]>=0){close(pi[0]);close(pi[1]);}if(po[0]>=0){close(po[0]);close(po[1]);}if(pe[0]>=0){close(pe[0]);close(pe[1]);}free(argv);err("sh: %s",strerror(e));}
 fflush(stdout);fflush(stderr);pid_t pid=fork();
 if(pid<0){int e=errno;close(pi[0]);close(pi[1]);close(po[0]);close(po[1]);close(pe[0]);close(pe[1]);free(argv);err("sh: %s",strerror(e));}
 if(!pid){dup2(pi[0],0);dup2(po[1],1);dup2(pe[1],2);close(pi[0]);close(pi[1]);close(po[0]);close(po[1]);close(pe[0]);close(pe[1]);
  if(dir!=TOMB&&dir!=NIL&&chdir(STR(dir)->s)){fprintf(stderr,"sh: cannot enter %s: %s\n",STR(dir)->s,strerror(errno));_exit(127);}
  if(env!=TOMB&&env!=NIL&&IS(flat(env),T_MAP)){Map*m=MAP(flat(env));u64 S=mslots(m->lg,m->o.n);for(u64 i=0;i<S;i++)if(m->e[i].h&&IS(m->e[i].k,T_STR)&&IS(m->e[i].v,T_STR))setenv(STR(m->e[i].k)->s,STR(m->e[i].v)->s,1);}
  execvp(argv[0],argv);fprintf(stderr,"sh: cannot run %s: %s\n",argv[0],strerror(errno));_exit(127);}
 free(argv);close(pi[0]);close(po[1]);close(pe[1]);
#if defined(F_SETNOSIGPIPE)
 fcntl(pi[1],F_SETNOSIGPIPE,1);
#elif !defined(LN_LIB)
 signal(SIGPIPE,SIG_IGN);
#endif
 const char*ins=(in!=TOMB&&in!=NIL)?STR(in)->s:"";size_t inn=(in!=TOMB&&in!=NIL)?OBJ(in)->n:0,ino=0;if(!inn){close(pi[1]);pi[1]=-1;}else fcntl(pi[1],F_SETFL,O_NONBLOCK);
 Buf ob={0},eb={0};bput(&ob,"",0);bput(&eb,"",0);int open_=2;
 while(open_||pi[1]>=0){struct pollfd p[3]={{po[0],POLLIN,0},{pe[0],POLLIN,0},{pi[1],POLLOUT,0}};if(poll(p,3,-1)<0){if(errno==EINTR)continue;break;}
  for(int k=0;k<2;k++)if(p[k].fd>=0&&p[k].revents){char x[8192];ssize_t r=read(p[k].fd,x,sizeof x);if(r>0)bput(k?&eb:&ob,x,(size_t)r);else if(r==0||(errno!=EINTR&&errno!=EAGAIN&&errno!=EWOULDBLOCK)){close(p[k].fd);if(k)pe[0]=-1;else po[0]=-1;open_--;}}
  if(pi[1]>=0&&p[2].revents){ssize_t w=write(pi[1],ins+ino,inn-ino);if(w>0){ino+=(size_t)w;if(ino>=inn){close(pi[1]);pi[1]=-1;}}else if(w<0&&errno!=EINTR&&errno!=EAGAIN&&errno!=EWOULDBLOCK){close(pi[1]);pi[1]=-1;}}}
 int stt=0;while(waitpid(pid,&stt,0)<0&&errno==EINTR);
 V r=PTR(mknew(0,4));r=mset(r,kw("exit"),INT(WIFEXITED(stt)?WEXITSTATUS(stt):128+WTERMSIG(stt)));r=mset(r,kw("out"),mkstr(ob.s,ob.n));r=mset(r,kw("err"),mkstr(eb.s,eb.n));free(ob.s);free(eb.s);dec(a[0]);dec(a[1]);return r;
#endif
}
// (%here): the directory imports are relative to; (%here dir) sets it and answers the old one
