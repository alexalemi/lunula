// ───── The REPL: a line editor (history kept between sessions, completion of names), forms over several lines,
// numbered inputs whose results are In, Out, *1 *2 *3 and *e, and ,commands (,help lists them)
#include <termios.h>
#include <sys/ioctl.h>
static struct termios rl_orig;static bool rl_raw;static char**rh;static int nrh,crh;static char rh_path[600];
static void rl_off(void){if(rl_raw){tcsetattr(0,TCSANOW,&rl_orig);rl_raw=false;}}
static void rl_sig(int g){if(rl_raw){tcsetattr(0,TCSANOW,&rl_orig);if(write(1,"\x1b[?2004l",8)<0){}}signal(g,SIG_DFL);raise(g);}
static bool rl_on(void){if(rl_raw)return true;if(tcgetattr(0,&rl_orig)<0)return false;static bool hk;if(!hk){hk=true;signal(SIGTERM,rl_sig);signal(SIGHUP,rl_sig);}struct termios t=rl_orig;t.c_iflag&=~(tcflag_t)(BRKINT|ICRNL|INPCK|ISTRIP|IXON);t.c_cflag|=CS8;t.c_lflag&=~(tcflag_t)(ECHO|ICANON|IEXTEN|ISIG);t.c_cc[VMIN]=1;t.c_cc[VTIME]=0;
 if(tcsetattr(0,TCSANOW,&t)<0)return false;rl_raw=true;return true;}
/* a form on one line that reads the same: comments dropped, line breaks outside strings made spaces, inside them \n */
static char*rl_flat(const char*s){Buf b={0};bput(&b,"",0);int st=0; /* 0 code, 1 string, 2 raw string */
 for(const char*p=s;*p;p++){char c=*p;
  if(st==0){if(c==';'){while(p[1]&&p[1]!='\n')p++;continue;}if(c=='\n'||c=='\t'||c=='\r'){if(b.n&&b.s[b.n-1]!=' ')bs(&b," ");continue;}
   if(c==' '&&b.n&&b.s[b.n-1]==' ')continue;if(c=='"')st=1;else if(c=='#'&&p[1]=='"'){const char*e=strchr(p+2,'"');if(e&&memchr(p+2,'\n',(size_t)(e-p-2))){bs(&b,"\"");for(const char*q=p+2;q<e;q++){if(*q=='\n')bs(&b,"\\n");else if(*q=='\\')bs(&b,"\\\\");else bput(&b,q,1);}bs(&b,"\"");p=e;continue;} /* a raw string over lines: the same string, escaped */
   bs(&b,"#\"");p++;st=2;continue;}bput(&b,&c,1);}
  else{if(c=='\n'){bs(&b,st==1?"\\n":" ");continue;}if(st==1&&c=='\\'&&p[1]){bput(&b,p,2);p++;continue;}if(c=='"')st=0;bput(&b,&c,1);}}
 return b.s;}
static void rh_add(const char*s){char*t=rl_flat(s);size_t n=strlen(t);while(n&&t[n-1]==' ')t[--n]=0;
 if(!n||(nrh&&!strcmp(rh[nrh-1],t))){free(t);return;}if(nrh==crh){crh=crh?crh*2:256;rh=realloc(rh,sizeof*rh*(size_t)crh);}rh[nrh++]=t;
 if(*rh_path){FILE*f=fopen(rh_path,"a");if(f){fprintf(f,"%s\n",t);fclose(f);}}}
static void rh_load(void){const char*x=getenv("XDG_STATE_HOME"),*h=getenv("HOME");char d[520];if(x&&*x)snprintf(d,sizeof d,"%s/lunula",x);else if(h)snprintf(d,sizeof d,"%s/.local/state/lunula",h);else return;
 char p[520];snprintf(p,sizeof p,"%s",d);for(char*q=p+1;*q;q++)if(*q=='/'){*q=0;mkdir(p,0755);*q='/';}mkdir(p,0755);
 snprintf(rh_path,sizeof rh_path,"%s/history",d);FILE*f=fopen(rh_path,"r");if(!f)return;char l[8192];char*sv=rh_path[0]?strdup(rh_path):0;rh_path[0]=0;
 while(fgets(l,sizeof l,f)){l[strcspn(l,"\n")]=0;rh_add(l);}fclose(f);
 if(nrh>2000){FILE*w=fopen(sv,"w");if(w){for(int i=nrh-1000;i<nrh;i++)fprintf(w,"%s\n",rh[i]);fclose(w);}}snprintf(rh_path,sizeof rh_path,"%s",sv);free(sv);}
static int rl_cols(void){struct winsize w;return ioctl(1,TIOCGWINSZ,&w)==0&&w.ws_col?w.ws_col:80;}
/* the columns a terminal gives s: two for East Asian wide characters and most emoji, none for combining marks */
static size_t rl_width(const char*s,size_t n){size_t w=0;for(size_t i=0;i<n;){u8 c=(u8)s[i];u32 u;int k;if(c<0x80){u=c;k=1;}else if(c>=0xF0){u=c&7;k=4;}else if(c>=0xE0){u=c&15;k=3;}else if(c>=0xC0){u=c&31;k=2;}else{i++;continue;}
  for(int j=1;j<k&&i+(size_t)j<n;j++)u=u<<6|((u8)s[i+(size_t)j]&63);i+=(size_t)k;
  if((u>=0x300&&u<=0x36F)||(u>=0x200B&&u<=0x200F)||(u>=0xFE00&&u<=0xFE0F))continue;
  w+=((u>=0x1100&&u<=0x115F)||(u>=0x2E80&&u<=0xA4CF&&u!=0x303F)||(u>=0xAC00&&u<=0xD7A3)||(u>=0xF900&&u<=0xFAFF)||(u>=0xFE30&&u<=0xFE4F)||(u>=0xFF00&&u<=0xFF60)||(u>=0xFFE0&&u<=0xFFE6)||(u>=0x1F300&&u<=0x1F64F)||(u>=0x1F900&&u<=0x1F9FF)||(u>=0x20000&&u<=0x3FFFD))?2:1;}
 return w;}
static const char*rl_cmds[]={",help",",edit",",time",",hist",",rerun",",load",",save",",who",",quit",0};
static bool rl_delim(char c){return strchr(" \t\n()[]{}'\"`,@~#;^",c)!=0;}
/* the names that start with what is before the cursor: the one there is, or what they share, or a list of them */
static bool rl_complete(char**bp,size_t*len,size_t*cap,size_t*pos,const char*prompt){char*b=*bp;size_t ws=*pos;while(ws&&!rl_delim(b[ws-1]))ws--;
 bool cmd=ws==1&&b[0]==',';if(cmd)ws=0;size_t pl=*pos-ws;char pre[256];if(pl>=sizeof pre)return false;bool listed=false;memcpy(pre,b+ws,pl);pre[pl]=0;
 const char**m=0;int nm_=0,cm=0;
 if(cmd){for(int i=0;rl_cmds[i];i++)if(!strncmp(rl_cmds[i],pre,pl)){if(nm_==cm){cm=cm?cm*2:64;m=realloc(m,sizeof*m*(size_t)cm);}m[nm_++]=rl_cmds[i];}}
 else{if(!pl)return false;for(u32 i=0;i<vm->ngl;i++){if(vm->gl[i].v==HOLE&&vm->gl[i].lazy==NIL)continue;const char*s=nm(vm->gl[i].sym);if(strncmp(s,pre,pl)||(*s=='%'&&*pre!='%'))continue;
  if(nm_==cm){cm=cm?cm*2:64;m=realloc(m,sizeof*m*(size_t)cm);}m[nm_++]=s;}}
 if(!nm_){free(m);return false;}size_t k=strlen(m[0]);for(int i=1;i<nm_;i++){size_t j=0;while(j<k&&m[i][j]==m[0][j])j++;k=j;}
 const char*add=m[0]+pl;size_t an=k>pl?k-pl:0;if(nm_==1){an=strlen(add);}
 if(an||nm_==1){size_t ex=an+(nm_==1&&!cmd?0:0);if(*len+ex+2>*cap){*cap=(*len+ex)*2+16;*bp=b=realloc(b,*cap);}memmove(b+*pos+ex,b+*pos,*len-*pos+1);memcpy(b+*pos,add,an);*len+=ex;*pos+=ex;}
 else{for(int i=0;i<nm_;i++)for(int j=i+1;j<nm_;j++)if(strcmp(m[j],m[i])<0){const char*t=m[i];m[i]=m[j];m[j]=t;}
  int cols=rl_cols(),x=0;fputs("\r\n",stdout);for(int i=0;i<nm_&&i<200;i++){int w=(int)strlen(m[i])+2;if(x&&x+w>cols){fputs("\r\n",stdout);x=0;}printf("%s  ",m[i]);x+=w;}
  if(nm_>200)printf("\r\n(%d more)",nm_-200);fputs("\r\n",stdout);(void)prompt;listed=true;}
 free(m);return listed;}
/* The REPL's editor: one buffer for a whole form, drawn again on every key with colours. The bracket at the cursor and
   its partner are drawn reversed (red when their kinds differ or one has no partner, as is every closer that does not
   match); the closers still needed are drawn dimly after the text. Enter runs a complete form and otherwise opens a new
   line, indented to the bracket it is in; Alt-Enter runs it with those closers added; Ctrl-J always opens a line. */
static bool rl_open(const char*s);static int rl_color=-1;
enum{RC_P,RC_COM,RC_STR,RC_KW,RC_NUM,RC_BR,RC_SP,RC_EAR,RC_MATCH,RC_BAD};
static const char*rl_sgr[]={"","\x1b[2;3m","\x1b[32m","\x1b[36m","\x1b[33m","\x1b[2m","\x1b[1;34m","\x1b[35m","\x1b[1;7m","\x1b[1;7;31m"};
static const char*rl_forms[]={"def","defn","defmacro","defmethod","fn","let","loop","recur","if","do","quote","match","try","catch","cond","when","when-not","and","or","for","import",0};
typedef struct{int depth;bool str,com;size_t at[256];}RlScan;
static bool rl_tokc(char c){return c&&!strchr(" \t\n\r()[]{}\";,'`~@^",c);}
/* the kind of each byte of b into cl (when cl): the bracket at t and its partner are RC_MATCH, or RC_BAD; s is the state at the end */
static void rl_scan(const char*b,size_t n,u8*cl,long t,RlScan*s){memset(s,0,sizeof*s);long pt=-1;bool bad=false;
 for(size_t i=0;i<n;){char c=b[i];
  if(c==';'){size_t j=i;while(j<n&&b[j]!='\n')j++;if(cl)memset(cl+i,RC_COM,j-i);if(j>=n)s->com=true;i=j;continue;}
  if(c=='"'||(c=='#'&&i+1<n&&b[i+1]=='"')){bool raw=c=='#';size_t j=i+(raw?2:1);while(j<n&&b[j]!='"'){if(!raw&&b[j]=='\\'&&j+1<n)j++;j++;}if(j>=n){s->str=true;j=n;}else j++;if(cl)memset(cl+i,RC_STR,j-i);i=j;continue;}
  if(c=='('||c=='['||c=='{'){if(s->depth<256)s->at[s->depth]=i;s->depth++;if(cl)cl[i]=RC_BR;i++;continue;}
  if(c==')'||c==']'||c=='}'){if(cl)cl[i]=RC_BR;if(!s->depth){if(cl)cl[i]=RC_BAD;if((long)i==t)bad=true,pt=(long)i;i++;continue;}
   if(s->depth>256){s->depth--;i++;continue;}size_t o=s->at[--s->depth];bool ok=(b[o]=='('&&c==')')||(b[o]=='['&&c==']')||(b[o]=='{'&&c=='}');
   if(!ok&&cl)cl[i]=RC_BAD;if((long)i==t||(long)o==t){pt=(long)i==t?(long)o:(long)i;bad=!ok;}i++;continue;}
  if(!rl_tokc(c)){i++;continue;}
  size_t j=i;while(j<n&&rl_tokc(b[j]))j++;u8 k=RC_P;size_t m=j-i;
  if(c==':')k=RC_KW;else if((c>='0'&&c<='9')||((c=='-'||c=='+')&&m>1&&b[i+1]>='0'&&b[i+1]<='9'))k=RC_NUM;else if(m>2&&c=='*'&&b[j-1]=='*')k=RC_EAR;
  else for(int q=0;rl_forms[q];q++)if(strlen(rl_forms[q])==m&&!memcmp(rl_forms[q],b+i,m)){k=RC_SP;break;}
  if(cl)memset(cl+i,k,m);i=j;}
 if(cl&&pt>=0){cl[t]=bad?RC_BAD:RC_MATCH;cl[pt]=bad?RC_BAD:RC_MATCH;}}
/* what closes b: a quote if a string is open, then the closer of each open bracket */
static void rl_closers(const char*b,size_t n,Buf*g){RlScan s;rl_scan(b,n,0,-1,&s);if(s.str)bs(g,"\"");
 for(int k=(s.depth>256?256:s.depth)-1;k>=0;k--){char c=b[s.at[k]];bput(g,c=='('?")":c=='['?"]":"}",1);}}
/* draw the form from its first row; mode 0 while editing, 1 when it is done (then a new line), 2 parks the cursor at the
   end. A form taller than the terminal is drawn in a window of whole lines that holds the cursor (all of it when done). */
static void rl_draw(const char*pr,const char*co,const char*b,size_t len,size_t pos,int mode,size_t*prow,const char*tail){
 struct winsize ws;size_t H=ioctl(1,TIOCGWINSZ,&ws)==0&&ws.ws_row>4?(size_t)ws.ws_row-1:23;
 size_t cols=(size_t)rl_cols(),pw=rl_width(pr,strlen(pr));Buf o={0};char t_[40];bput(&o,"",0);
 u8*cl=calloc(len+1,1);long tg=-1;if(!mode){if(pos&&strchr(")]}",b[pos-1]))tg=(long)pos-1;else if(pos<len&&strchr("()[]{}",b[pos]))tg=(long)pos;}
 RlScan s;rl_scan(b,len,cl,tg,&s);Buf g={0};bput(&g,"",0);if(!mode)rl_closers(b,len,&g);if(tail)bs(&g,tail);
 size_t nln=1;for(size_t i=0;i<len;i++)nln+=b[i]=='\n';size_t*ls=malloc(sizeof*ls*nln),*le=malloc(sizeof*le*nln),*rw=malloc(sizeof*rw*nln),cp=mode?len:pos,cline=0;
 for(size_t k=0,i=0;k<nln;k++){ls[k]=i;while(i<len&&b[i]!='\n')i++;le[k]=i++;size_t w=pw+rl_width(b+ls[k],le[k]-ls[k])+(k==nln-1?rl_width(g.s,g.n):0);rw[k]=w?(w-1)/cols+1:1;if(cp>=ls[k]&&cp<=le[k])cline=k;}
 size_t wa=0,wz=nln-1,acc=0;for(size_t k=0;k<nln;k++)acc+=rw[k];
 if(mode!=1&&acc>H){wa=wz;acc=rw[wz];while(wa>0&&acc+rw[wa-1]<=H)acc+=rw[--wa];if(cline<wa){wa=wz=cline;acc=rw[wa];while(wz+1<nln&&acc+rw[wz+1]<=H)acc+=rw[++wz];}}
 if(*prow){snprintf(t_,sizeof t_,"\x1b[%zuA",*prow);bs(&o,t_);}bs(&o,"\r\x1b[J");bs(&o,wa?co:pr);
 int cu=0;for(size_t i=ls[wa];i<le[wz];i++){if(b[i]=='\n'){if(rl_color&&cu)bs(&o,"\x1b[0m");bs(&o,"\r\n");bs(&o,co);cu=0;continue;}
  if(rl_color&&cl[i]!=cu){if(cu)bs(&o,"\x1b[0m");bs(&o,rl_sgr[cl[i]]);cu=cl[i];}bput(&o,b+i,1);}
 if(cu)bs(&o,"\x1b[0m");if(g.n&&wz==nln-1){if(rl_color&&!tail)bs(&o,"\x1b[2m");bput(&o,g.s,g.n);if(rl_color&&!tail)bs(&o,"\x1b[0m");}
 size_t total=0,crow=0,ccol=0;for(size_t k=wa;k<=wz;k++){
  if(k==cline){size_t c=pw+rl_width(b+ls[k],cp-ls[k]),w=pw+rl_width(b+ls[k],le[k]-ls[k])+(k==nln-1?rl_width(g.s,g.n):0);
   if(c&&c%cols==0&&c==w){if(k==wz){crow=total+c/cols;ccol=0;}else{crow=total+(c-1)/cols;ccol=cols-1;}}else{crow=total+c/cols;ccol=c%cols;}}
  total+=rw[k];}
 size_t end=total-1;if(mode==1){bs(&o,"\r\n");*prow=0;}
 else{if(mode==2){crow=end;ccol=0;}if(crow>end){bs(&o,"\r\n");end++;}bs(&o,"\r");if(end>crow){snprintf(t_,sizeof t_,"\x1b[%zuA",end-crow);bs(&o,t_);}
  if(ccol){snprintf(t_,sizeof t_,"\x1b[%zuC",ccol);bs(&o,t_);}*prow=crow;}
 if(write(1,o.s,o.n)<0){}free(o.s);free(g.s);free(cl);free(ls);free(le);free(rw);}
/* a form from the terminal, or 0 at the end of input; "\x03" when ctrl-c cancels it */
static char*rl_read(const char*pr,const char*co){if(!rl_on()){fputs(pr,stdout);fflush(stdout);char l[8192];if(!fgets(l,sizeof l,stdin))return 0;l[strcspn(l,"\n")]=0;return strdup(l);}
 if(rl_color<0){const char*t=getenv("TERM");rl_color=!getenv("NO_COLOR")&&!(t&&!strcmp(t,"dumb"));}
 size_t cap=256,len=0,pos=0,prow=0;char*b=malloc(cap);b[0]=0;int hi=nrh;char*saved=0;const char*res=0;fputs("\x1b[?2004h",stdout);fflush(stdout);
 #define INS(s_,n_) do{size_t n__=(n_);if(len+n__+1>cap){cap=(len+n__)*2+16;b=realloc(b,cap);}memmove(b+pos+n__,b+pos,len-pos+1);memcpy(b+pos,(s_),n__);len+=n__;pos+=n__;}while(0)
 #define DEL(a_,z_) do{size_t a__=(a_),z__=(z_);memmove(b+a__,b+z__,len-z__+1);len-=z__-a__;if(pos>z__)pos-=z__-a__;else if(pos>a__)pos=a__;}while(0)
 #define NEXTC(i_) ({size_t i__=(i_);if(i__<len){i__++;while(i__<len&&((u8)b[i__]&0xC0)==0x80)i__++;}i__;})
 #define PREVC(i_) ({size_t i__=(i_);if(i__){i__--;while(i__&&((u8)b[i__]&0xC0)==0x80)i__--;}i__;})
 #define BOL(i_) ({size_t i__=(i_);while(i__&&b[i__-1]!='\n')i__--;i__;})
 #define EOL(i_) ({size_t i__=(i_);while(i__<len&&b[i__]!='\n')i__++;i__;})
 for(;;){rl_draw(pr,co,b,len,pos,0,&prow,0);
  u8 c;ssize_t rr;while((rr=read(0,&c,1))<0&&errno==EINTR){}if(rr<=0){free(b);b=0;break;}
  int hmove=0,key=c;
  if(c==27){u8 x;if(read(0,&x,1)<=0)continue;key=0;
   if(x=='['||x=='O'){char pm[16];int np=0;u8 f;for(;;){if(read(0,&f,1)<=0){f=0;break;}if(f>=0x40&&f<=0x7e)break;if(np<15)pm[np++]=(char)f;}pm[np]=0;
    bool ctl=strstr(pm,";5")!=0;
    if(f=='A')hmove=-1;else if(f=='B')hmove=1;
    else if(f=='C'){if(ctl){while(pos<len&&rl_delim(b[pos]))pos++;while(pos<len&&!rl_delim(b[pos]))pos++;}else pos=NEXTC(pos);continue;}
    else if(f=='D'){if(ctl){while(pos&&rl_delim(b[pos-1]))pos--;while(pos&&!rl_delim(b[pos-1]))pos--;}else pos=PREVC(pos);continue;}
    else if(f=='H'){pos=BOL(pos);continue;}else if(f=='F'){pos=EOL(pos);continue;}
    else if(f=='~'){int k=atoi(pm);if(k==1||k==7)pos=BOL(pos);else if(k==4||k==8)pos=EOL(pos);else if(k==3&&pos<len)DEL(pos,NEXTC(pos));
     else if(k==200){Buf p={0};bput(&p,"",0);const char*e="\x1b[201~";int m=0;u8 y;while(read(0,&y,1)>0){if(y==(u8)e[m]){if(++m==6)break;continue;}if(m){if(m>1)bput(&p,e+1,(size_t)m-1);m=0;if(y==(u8)e[0]){m=1;continue;}}if(y=='\t')bs(&p,"  ");else if(y=='\r'||y=='\n')bs(&p,"\n");else if(y>=32)bput(&p,(char*)&y,1);}
      INS(p.s,p.n);free(p.s);}continue;}
    else continue;}
   else if(x=='b'){while(pos&&rl_delim(b[pos-1]))pos--;while(pos&&!rl_delim(b[pos-1]))pos--;continue;}
   else if(x=='f'){while(pos<len&&rl_delim(b[pos]))pos++;while(pos<len&&!rl_delim(b[pos]))pos++;continue;}
   else if(x==13||x==10){RlScan s;rl_scan(b,len,0,-1,&s);if(s.depth>256){fputs("\a",stdout);fflush(stdout);continue;}Buf g={0};bput(&g,"",0);if(s.com&&s.depth)bs(&g,"\n");rl_closers(b,len,&g);pos=len;INS(g.s,g.n);free(g.s);break;}
   else continue;}
  if(key==13){if(!rl_open(b))break;key=10;}
  if(key==10){size_t p0=pos;RlScan s;rl_scan(b,pos,0,-1,&s);size_t ind=0;if(s.depth&&s.depth<=256&&!s.str){size_t o=s.at[s.depth-1];ind=rl_width(b+BOL(o),o-BOL(o))+(b[o]=='('?2:1);}
   if(!s.str)while(pos&&b[pos-1]==' ')pos--;DEL(pos,p0);char sp[130];sp[0]='\n';if(ind>128)ind=128;memset(sp+1,' ',ind);INS(sp,ind+1);continue;}
  if(c==3){pos=len;rl_draw(pr,co,b,len,pos,1,&prow,"^C");free(b);b=strdup("\x03");res="";break;}
  if(c==4){if(!len){free(b);b=0;break;}if(pos<len)DEL(pos,NEXTC(pos));continue;}
  if(c==127||c==8){if(pos)DEL(PREVC(pos),pos);continue;}
  if(c==1){pos=BOL(pos);continue;}if(c==5){pos=EOL(pos);continue;}
  if(c==11){size_t e=EOL(pos);if(e==pos&&e<len)e++;DEL(pos,e);continue;}if(c==21){DEL(BOL(pos),pos);continue;}
  if(c==23){size_t p=pos;while(p&&b[p-1]==' ')p--;while(p&&!rl_delim(b[p-1]))p--;if(p==pos&&p)p--;DEL(p,pos);continue;}
  if(c==12){fputs("\x1b[H\x1b[2J",stdout);fflush(stdout);prow=0;continue;}
  if(c==2){pos=PREVC(pos);continue;}if(c==6){pos=NEXTC(pos);continue;}
  if(c==9){if(!pos||(rl_delim(b[pos-1])&&!(pos==1&&b[0]==','))){INS("  ",2);continue;}rl_draw(pr,co,b,len,pos,2,&prow,0);size_t pr0=prow;fflush(stdout);if(rl_complete(&b,&len,&cap,&pos,pr))prow=0;else prow=pr0;continue;}
  if(c==16)hmove=-1;if(c==14)hmove=1;
  if(hmove){size_t bl=BOL(pos),el=EOL(pos);
   if(hmove<0&&bl){size_t pb=BOL(bl-1),col=rl_width(b+bl,pos-bl),p=pb;while(col&&p<bl-1){p=NEXTC(p);col--;}pos=p;continue;}
   if(hmove>0&&el<len){size_t nb=el+1,ne=EOL(nb),col=rl_width(b+bl,pos-bl),p=nb;while(col&&p<ne){p=NEXTC(p);col--;}pos=p;continue;}
   int nh=hi+hmove;if(nh<0||nh>nrh)continue;if(hi==nrh){free(saved);saved=strdup(b);}hi=nh;const char*t=hi==nrh?(saved?saved:""):rh[hi];len=strlen(t);if(len+1>cap){cap=len*2+16;b=realloc(b,cap);}memcpy(b,t,len+1);pos=len;continue;}
  if(c<32)continue;
  char ch=(char)c;INS(&ch,1);}
 #undef INS
 #undef DEL
 #undef NEXTC
 #undef PREVC
 #undef BOL
 #undef EOL
 if(!res)rl_draw(pr,co,b?b:"",b?len:0,b?len:0,1,&prow,0);
 fputs("\x1b[?2004l",stdout);free(saved);rl_off();fflush(stdout);return b;}
/* whether s needs more lines: a bracket or a string still open */
static bool rl_open(const char*s){int d=0;for(const char*p=s;*p;p++){char c=*p;
  if(c==';'){while(p[1]&&p[1]!='\n')p++;}
  else if(c=='"'||(c=='#'&&p[1]=='"')){bool raw=c=='#';p+=raw?2:1;while(*p&&*p!='"'){if(!raw&&*p=='\\'&&p[1])p++;p++;}if(!*p)return true;}
  else if(c=='('||c=='['||c=='{')d++;else if(c==')'||c==']'||c=='}')d--;}
 return d>0;}
static void rset(const char*name,V v){int g=gslot(SYM(name));V old=vm->gl[g].v;vm->gl[g].v=v;vm->gl[g].declared=true;if(old!=HOLE)dec(old);}
static V rget(const char*name){int g=gfind(SYM(name));return g<0?HOLE:vm->gl[g].v;}
static int rnum;
static void rpush(const char*name,V x){int g=gslot(SYM(name));V w=vm->gl[g].v;vm->gl[g].v=NIL; /* (def Out 5) at a prompt: start again, numbered as before */
 if(!IS(w,T_VEC)||OBJ(w)->flag||OBJ(w)->n!=(u32)rnum){if(w!=HOLE)dec(w);w=PTR(mkvec(0));for(int i=0;i<rnum;i++)w=vpush(w,NIL);}w=vpush(w,x);vm->gl[g].v=w;}
static bool rtty;
static double rnow(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1e3+t.tv_nsec/1e6;}
/* evaluate one input: it becomes (In n), its value (Out n) and *1 */
static void reval(const char*src,bool timed){size_t n=strlen(src);while(n&&(src[n-1]=='\n'||src[n-1]==' '))n--;if(rtty&&!timed)rh_add(src);
 const char*q=src;while(*q==' '||*q=='\n')q++;bool isdef=!strncmp(q,"(def",4); /* a definition prints nothing */
 rpush("In",mkstr(src,n));vm->io_vis=true;V o=NIL;double t0=rnow();int e=eval_src(src,n,&o);double t1=rnow();fflush(stdout);
 if(e){printf("%s\n",errshow());inc(vm->err_last);rset("*e",vm->err_last);rpush("Out",NIL);}
 else{if(!(isdef&&o==NIL)){Buf b={0};pr(&b,o,true);puts(b.s);free(b.s);}V s2=rget("*2");inc(s2);rset("*3",s2);V s1=rget("*1");inc(s1);rset("*2",s1);inc(o);rset("*1",o);rpush("Out",o);}
 if(timed){double ms=t1-t0;if(ms<1000)printf("time: %.3g ms\n",ms);else printf("time: %.3g s\n",ms/1e3);}
 rnum++;fflush(stdout);}
static const char*rhelp=
",help            this\n"
",edit [N|NAME|FILE]  edit input N, the definition of NAME (in the file it came from, if it did), FILE, or the\n"
"                 last input, in $VISUAL or $EDITOR; it runs when you quit (FILE is made if missing)\n"
",time CODE       run CODE and say how long it took\n"
",hist [N]        the last N inputs (default 20), numbered as the prompts were\n"
",rerun N ...     run inputs N ... again, as new inputs\n"
",load FILE       run FILE's definitions here (its main is not called)\n"
",save FILE       write this session's inputs to FILE\n"
",who             the names this session defined\n"
",quit            leave (also ctrl-d)\n"
"*1 *2 *3 are the last three results and *e the last error; (In 3) is what you typed at 3> and (Out 3) its value.\n"
"Keys: arrows, ctrl-a/e/k/u/w/l, alt-b/f; up and down go through earlier inputs (kept between sessions); tab completes a name.\n"
"Enter runs a complete form, else opens a new line; alt-enter runs it with the closers shown dimly added; ctrl-j opens a line.\n";
static const char*rin(int i){V w=rget("In");if(!IS(w,T_VEC)||i<1||(u32)i>=OBJ(w)->n||!IS(VEC(w)->d[i],T_STR))return 0;return STR(VEC(w)->d[i])->s;}
/* the files this session loaded or edited, the latest first: ,edit NAME looks in them for NAME's definition */
static char*rfiles[32];static int nrfiles;
static void rfile_add(const char*p){char*r=realpath(p,0);if(!r)r=strdup(p);for(int i=0;i<nrfiles;i++)if(!strcmp(rfiles[i],r)){free(rfiles[i]);memmove(rfiles+i,rfiles+i+1,sizeof*rfiles*(size_t)(nrfiles-i-1));nrfiles--;break;}
 if(nrfiles==32)free(rfiles[--nrfiles]);memmove(rfiles+1,rfiles,sizeof*rfiles*(size_t)nrfiles);rfiles[0]=r;nrfiles++;}
static void rload(const char*arg){struct stat st;if(stat(arg,&st)||!S_ISREG(st.st_mode)){printf("%s: not a file\n",arg);return;}FILE*f=fopen(arg,"rb");if(!f){printf("%s: %s\n",arg,strerror(errno));return;}Buf b={0};char t[4096];size_t n;bput(&b,"",0);while((n=fread(t,1,4096,f)))bput(&b,t,n);fclose(f);rfile_add(arg);
  char od[sizeof vm->ldir];memcpy(od,vm->ldir,sizeof vm->ldir);const char*sl=strrchr(arg,'/');if(sl)snprintf(vm->ldir,sizeof vm->ldir,"%.*s",(int)(sl-arg),arg);vm->io_vis=true;V o=NIL;int e=eval_src(b.s,b.n,&o);memcpy(vm->ldir,od,sizeof vm->ldir);free(b.s);fflush(stdout);
  if(e)printf("%s\n",errshow());else{dec(o);printf("loaded %s\n",arg);}}
/* the line of a top-level (def... name in a file this session loaded, 0 if none */
static int rdefline(const char*name,size_t nml,char*path,size_t pn){for(int k=0;k<nrfiles;k++){FILE*f=fopen(rfiles[k],"rb");if(!f)continue;char l[4096];int ln=0;
  while(fgets(l,sizeof l,f)){ln++;const char*q=l;if(*q!='(')continue;q++;if(strncmp(q,"def",3))continue;while(*q&&*q!=' '&&*q!='\t')q++;while(*q==' '||*q=='\t')q++;
   if(!strncmp(q,name,nml)&&(q[nml]==' '||q[nml]=='\n'||q[nml]=='\t'||q[nml]=='\r'||q[nml]==0||q[nml]==')')){fclose(f);snprintf(path,pn,"%s",rfiles[k]);return ln;}}fclose(f);}return 0;}
/* $VISUAL or $EDITOR on path, at line ln when the editor takes +N; its exit status */
static int redit(const char*path,int ln){const char*ed=getenv("VISUAL");if(!ed||!*ed)ed=getenv("EDITOR");if(!ed||!*ed)ed="vi";if(strchr(path,'\'')||strlen(path)>1200){printf("cannot edit that path (a quote in it, or too long)\n");return -1;}
 char w[64]={0};sscanf(ed,"%63s",w);const char*bn=strrchr(w,'/');bn=bn?bn+1:w;static const char*plus[]={"vi","vim","nvim","gvim","nano","emacs","emacsclient","micro","kak","mg","jed","joe","ne",0};bool pl=false;for(int i=0;plus[i];i++)if(!strcmp(bn,plus[i]))pl=true;
 char cmdl[1600];if(ln>0&&pl)snprintf(cmdl,sizeof cmdl,"%s +%d '%s'",ed,ln,path);else snprintf(cmdl,sizeof cmdl,"%s '%s'",ed,path);int rc=system(cmdl);return rc==-1?-1:WIFEXITED(rc)?WEXITSTATUS(rc):128+WTERMSIG(rc);}
static void repl_cmd(char*line){char*p=line+1;while(*p==' ')p++;char*cmd=p;while(*p&&*p!=' '&&*p!='\n')p++;size_t cl=(size_t)(p-cmd);while(*p==' ')p++;char*arg=p;size_t al=strlen(arg);while(al&&(arg[al-1]=='\n'||arg[al-1]==' '))arg[--al]=0;
#define IS_(w) (cl&&!strncmp(cmd,w,cl)&&cl<=strlen(w))
 if(!cl||IS_("help")){fputs(rhelp,stdout);return;}
 if(IS_("quit")||IS_("exit")){rl_off();exit(0);}
 if(IS_("time")){if(!al){puts("usage: ,time CODE");return;}reval(arg,true);return;}
 if(IS_("hist")){int k=al?atoi(arg):20;for(int i=rnum-k<1?1:rnum-k;i<rnum;i++){const char*s=rin(i);if(!s)continue;printf("%3d> ",i);for(const char*q=s;*q;q++){putchar(*q);if(*q=='\n')fputs("     ",stdout);}putchar('\n');}return;}
 if(IS_("rerun")){char*q=arg;while(*q){long i=strtol(q,&q,10);if(i<=0)break;const char*s=rin((int)i);if(!s){printf("there is no input %ld\n",i);return;}char*t=strdup(s);printf("%d> %s\n",rnum,t);reval(t,false);free(t);while(*q==' '||*q==',')q++;}return;}
 if(IS_("load")){if(!al){puts("usage: ,load FILE");return;}rload(arg);return;}
 if(IS_("save")){if(!al){puts("usage: ,save FILE");return;}FILE*f=fopen(arg,"w");if(!f){printf("%s: %s\n",arg,strerror(errno));return;}int k=0;for(int i=1;i<rnum;i++){const char*s=rin(i);if(s){fprintf(f,"%s%s\n",k?"\n":"",s);k++;}}fclose(f);printf("wrote %d inputs to %s\n",k,arg);return;}
 if(IS_("who")){int k=0;for(u32 i=vm->nboot;i<vm->ngl;i++){const char*s=nm(vm->gl[i].sym);if(vm->gl[i].v==HOLE||*s=='%'||!strcmp(s,"In")||!strcmp(s,"Out")||(s[0]=='*'&&strlen(s)==2))continue;printf("%s%s",k?"  ":"",s);k++;}puts(k?"":"(nothing yet)");return;}
 if(IS_("edit")){const char*init=0;char*own=0;struct stat st;
  if(al&&gfind(SYM(arg))<0&&(strchr(arg,'/')||(al>4&&!strcmp(arg+al-4,".lun"))||(!stat(arg,&st)&&S_ISREG(st.st_mode)))){ /* a file, as IPython's %edit: made if missing, run when the editor quits */
   int rc=redit(arg,0);if(rc!=0){printf("the editor exited with %d: nothing was run\n",rc);return;}if(access(arg,R_OK)){printf("%s was not written: nothing was run\n",arg);return;}rload(arg);return;}
  if(!al)init=rin(rnum-1);else if(arg[0]>='0'&&arg[0]<='9'){init=rin(atoi(arg));if(!init){printf("there is no input %s\n",arg);return;}}
  else{for(int i=rnum-1;i>=1&&!init;i--){const char*s=rin(i);if(!s)continue;const char*q=s;while(*q==' '||*q=='\n')q++;if(*q!='(')continue;q++;if(strncmp(q,"def",3))continue;while(*q&&*q!=' ')q++;while(*q==' ')q++;if(!strncmp(q,arg,al)&&(q[al]==' '||q[al]=='\n'||q[al]==0))init=s;}
   if(!init){char fp[4200];int ln=rdefline(arg,al,fp,sizeof fp);if(ln){int rc=redit(fp,ln);if(rc!=0){printf("the editor exited with %d: nothing was run\n",rc);return;}rload(fp);return;}}
   if(!init){int g=gfind(SYM(arg));if(g>=0&&vm->gl[g].form&&!vm->gl[g].std){Buf b={0};pr(&b,vm->gl[g].form,true);own=b.s;init=own;}else if(g>=0&&(vm->gl[g].v!=HOLE||vm->gl[g].lazy!=NIL)){printf("%s is built in: (doc %s) describes it\n",arg,arg);return;}else{Buf b={0};bs(&b,"(defn ");bs(&b,arg);bs(&b," []\n  )");own=b.s;init=own;}}}
  char path[]="/tmp/lunula-edit-XXXXXX.lun";int fd=mkstemps(path,4);if(fd<0){perror("edit");free(own);return;}FILE*f=fdopen(fd,"w");if(init)fprintf(f,"%s\n",init);fclose(f);free(own);
  int rc=redit(path,0);
  f=fopen(path,"rb");Buf b={0};char t[4096];size_t n;bput(&b,"",0);if(f){while((n=fread(t,1,4096,f)))bput(&b,t,n);fclose(f);}unlink(path);
  bool blank=true;for(size_t i=0;i<b.n;i++)if(!strchr(" \t\n",b.s[i]))blank=false;
  if(rc!=0)printf("the editor exited with %d: nothing was run\n",rc);else if(blank)puts("(empty: nothing was run)");else{fputs(b.s,stdout);if(b.n&&b.s[b.n-1]!='\n')putchar('\n');reval(b.s,false);}
  free(b.s);return;}
#undef IS_
 printf("there is no ,%.*s (,help lists the commands)\n",(int)cl,cmd);}
static int repl(void){rtty=isatty(0)&&isatty(1);if(rtty)rh_load();rnum=1;
 rset("In",PTR(mkvec(0)));rpush("In",NIL);rset("Out",PTR(mkvec(0)));rpush("Out",NIL);rset("*1",NIL);rset("*2",NIL);rset("*3",NIL);rset("*e",NIL);
 if(rtty)puts("Lunula. ,help lists the REPL's commands; *1 is the last value, (Out n) the value at n>.");
 Buf src={0};
 for(;;){char pr_[32],co[32];snprintf(pr_,sizeof pr_,"%d> ",rnum);size_t pw=strlen(pr_);memset(co,' ',pw);memcpy(co+pw-3,".. ",3);co[pw]=0;
  src.n=0;bput(&src,"",0);bool cancel=false,eof=false;
  if(rtty){char*l=rl_read(pr_,co);if(!l)eof=true;else if(!strcmp(l,"\x03"))cancel=true;else{bs(&src,l);bs(&src,"\n");}free(l);}
  else for(;;){char t[8192];if(!fgets(t,sizeof t,stdin)){eof=true;break;}t[strcspn(t,"\n")]=0;bs(&src,t);bs(&src,"\n");if(!rl_open(src.s))break;}
  if(cancel)continue;
  const char*q=src.s;while(*q==' '||*q=='\t'||*q=='\n')q++;
  if(*q){intr_on(true);if(*q==','){if(rtty)rh_add(q);repl_cmd((char*)q);}else reval(src.s,false);intr_on(false);}
  if(eof)break;}
 free(src.s);return 0;}
#endif
