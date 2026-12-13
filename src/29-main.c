int main(int c,char**v){vm=vmnew();vm->cstack=(char*)__builtin_frame_address(0);
#if !defined(LN_AOT)
 vm->brec=c>1&&!strcmp(v[1],"%image");
#endif
 boot();V o=NIL;
#ifdef LN_AOT
 {V ca=PTR(mkvec(0));for(int i=1;i<c;i++)ca=vpush(ca,mkstr(v[i],strlen(v[i])));vm->cmd_args=immortal(ca);} /* a native program's arguments are all its own */
 vm->natmode=vm->natboot=true;natload(&ln_aot);imgset(ln_aot.img,ln_aot.nimg,ln_aot.imgf);vm->io_vis=true;{const char*e=getenv("LN_NATSTAT");if(e&&*e){vm->natstat=atoi(e);atexit(natstat);}}if(eval_src(ln_aot.src,ln_aot.nsrc,&o)){fflush(stdout);fprintf(stderr,"%s\n",errshow());return 1;}return run_main(); /* an error at the top level is shown as the interpreter shows it: kind, line, trace, hint */
#else
 {V av=PTR(mkvec(0));for(int i=1;i<c;i++)av=vpush(av,mkstr(v[i],strlen(v[i])));int g=gslot(SYM("%argv"));vm->gl[g].v=immortal(av);}
 /* lunula [FILE|SUBCOMMAND] ...: a file runs; a subcommand names a tool (a file of that name runs as ./NAME or with run) */
 int i=1;
 const char*cmd=i<c?v[i]:"repl";
#define SETARGS(from) do{V ca_=PTR(mkvec(0));for(int k_=(from);k_<c;k_++)ca_=vpush(ca_,mkstr(v[k_],strlen(v[k_])));vm->cmd_args=immortal(ca_);}while(0)
 SETARGS(c);
 if(!strcmp(cmd,"help")||!strcmp(cmd,"-h")||!strcmp(cmd,"--help")){fputs(usage,stdout);return 0;}
 if(!strcmp(cmd,"repl")){vm->io_vis=true;return repl();}
 if(!strcmp(cmd,"test"))return test_main(c,v);
 if(!strcmp(cmd,"check")){if(i+1>=c){fprintf(stderr,"usage: lunula check FILE...\n");return 2;}int bad=0;for(int j=i+1;j<c;j++){fflush(stdout);fflush(stderr);pid_t pid=fork();if(!pid)_exit(chk_file(v[j]));int st=0;waitpid(pid,&st,0);bad|=!WIFEXITED(st)||WEXITSTATUS(st);}return bad;} /* a process for each file: one file's definitions are not another's */
 if(!strcmp(cmd,"notebook")||!strcmp(cmd,"fmt")){ // tools/X.lun next to the binary (a checkout) or in ../share/lunula (installed)
  char d[700];ssize_t k=readlink("/proc/self/exe",d,sizeof d-1);if(k<0)k=0;d[k]=0;char*e=strrchr(d,'/');if(e)*e=0;char t[800];
  snprintf(t,sizeof t,"%s/tools/%s.lun",d,cmd);if(access(t,R_OK))snprintf(t,sizeof t,"%s/../share/lunula/%s.lun",d,cmd);
  FILE*f=fopen(t,"rb");if(!f){fprintf(stderr,"lunula: %s.lun is not installed next to this binary\n",cmd);return 1;}
  Buf b={0};char x[4096];size_t n;bput(&b,"",0);while((n=fread(x,1,4096,f)))bput(&b,x,n);fclose(f);{char*sl=strrchr(t,'/');if(sl)snprintf(vm->ldir,sizeof vm->ldir,"%.*s",(int)(sl-t),t);}
  vm->io_vis=true;if(eval_src(b.s,b.n,&o)){fflush(stdout);fprintf(stderr,"%s\n",errshow());return 1;}return run_main();}
 if(!strcmp(cmd,"%image")){vm->img=0;for(u32 g=0;g<vm->ngl;g++)if(vm->gl[g].lazy!=NIL)force(g);Buf im=imgmake(false,0,0,0),b={0};bs(&b,"// Written by `lunula %image` (make): the prelude's functions, compiled. See \"The image\" in lunula.c.\nstatic const unsigned char ln_pimg[]=");bcstr(&b,im.s,im.n);bfmt(&b,";\n#define LN_PIMGN %zu\nstatic const unsigned char ln_pbix[]=",im.n);bcstr(&b,vm->bxb.s,vm->bxb.n);bfmt(&b,";\n#define LN_PBIXN %zu\n",vm->bxb.n);fwrite(b.s,1,b.n,stdout);return 0;} /* what make runs to write prelude.h */
 if(!strcmp(cmd,"build")){if(i+1>=c){fprintf(stderr,"usage: lunula build FILE.lun [OUT]\n");return 2;}{const char*fi=0,*fo=0;bool bad=false;for(int j=i+1;j<c;j++){if(!strcmp(v[j],"-o")){if(j+1>=c||fo)bad=true;else fo=v[++j];}else if(*v[j]=='-')bad=true;else if(!fi)fi=v[j];else if(!fo)fo=v[j];else bad=true;}
  if(bad||!fi||(fo&&*fo=='-')){fprintf(stderr,"usage: lunula build FILE.lun [OUT]\n");return 2;}return compile_file(fi,fo);}}
 if(!strcmp(cmd,"update")){ // install.sh, as make install put it in ../share/lunula
  char d[600];ssize_t k=readlink("/proc/self/exe",d,sizeof d-1);if(k<0)k=0;d[k]=0;for(int j=0;j<2;j++){char*e=strrchr(d,'/');if(e)*e=0;}char t[700];snprintf(t,sizeof t,"%s/share/lunula/install.sh",d);
  if(!*d||access(t,R_OK)){fprintf(stderr,"lunula: this one was not installed (make install, or install.sh): in a checkout, git pull and make\n");return 1;}
  char**a=malloc(sizeof*a*(size_t)(c+6));int n=0;a[n++]="sh";a[n++]=t;a[n++]="--update";for(int j=i+1;j<c;j++)a[n++]=v[j];a[n++]="--prefix";a[n++]=d;a[n]=0;execvp("sh",a);perror("sh");return 1;}
 if(!strcmp(cmd,"nrepl"))return nrepl(i+1<c?atoi(v[i+1]):0);
 if(!strcmp(cmd,"hash")){if(i+1>=c){fprintf(stderr,"usage: lunula hash FILE\n");return 2;}FILE*f=fopen(v[i+1],"rb");if(!f){perror(v[i+1]);return 1;}Buf b={0};char t[4096];size_t n;bput(&b,"",0);while((n=fread(t,1,4096,f)))bput(&b,t,n);fclose(f);u8 d[32];sha256((const u8*)b.s,b.n,d);for(int k=0;k<32;k++)printf("%02x",d[k]);printf("  %s\n",v[i+1]);return 0;}
 if(!strcmp(cmd,"eval")||!strcmp(cmd,"-e")){if(i+1>=c){fprintf(stderr,"usage: lunula eval CODE\n");return 2;}SETARGS(i+2);vm->io_vis=true;if(eval_src(v[i+1],strlen(v[i+1]),&o)){fflush(stdout);fprintf(stderr,"%s\n",errshow());return 1;}if(o!=NIL){Buf b={0};pr(&b,o,true);fwrite(b.s,1,b.n,stdout);fputc('\n',stdout);}return 0;} /* a nil result is not printed: (*println* x) prints x alone */
 if(!strcmp(cmd,"-")){SETARGS(i+1);Buf b={0};char t[4096];size_t n;bput(&b,"",0);while((n=fread(t,1,4096,stdin)))bput(&b,t,n);vm->io_vis=true;int e=eval_src(b.s,b.n,&o);free(b.s);if(e){fflush(stdout);fprintf(stderr,"%s\n",errshow());return 1;}return 0;} /* - : the program on stdin, as if typed at the REPL: io is in scope */
 if(!strcmp(cmd,"run")){i++;if(i>=c){fprintf(stderr,"usage: lunula run FILE.lun [ARGS]\n");return 2;}}
 else if(cmd[0]=='-'){fprintf(stderr,"lunula: unknown option %s (lunula help lists them)\n",cmd);return 2;}
 {const char*file=v[i];SETARGS(i+1);{const char*sl=strrchr(file,'/');if(sl)snprintf(vm->ldir,sizeof vm->ldir,"%.*s",(int)(sl-file),file);}FILE*f=fopen(file,"rb");if(!f){perror(file);return 1;}
  Buf b={0};char t[4096];size_t n;bput(&b,"",0);while((n=fread(t,1,4096,f)))bput(&b,t,n);fclose(f);vm->io_vis=true;if(eval_src(b.s,b.n,&o)){fflush(stdout);fprintf(stderr,"%s\n",errshow());return 1;}return run_main();}
#undef SETARGS
#endif
}
#endif
