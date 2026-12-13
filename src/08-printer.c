// ───── Printer
static void bigstr(Buf*b,V v);
static void bput(Buf*b,const char*s,size_t n){if(b->n+n+1>b->c){b->c=(b->n+n+1)*2;b->s=realloc(b->s,b->c);}memcpy(b->s+b->n,s,n);b->n+=n;b->s[b->n]=0;}
static void bs(Buf*b,const char*s){bput(b,s,strlen(s));}
static int itoa_(i64 x,char*t){char u[24];int n=0;u64 y=x<0?-(u64)x:(u64)x;do{u[n++]=(char)('0'+y%10);y/=10;}while(y);int k=0;if(x<0)t[k++]='-';while(n)t[k++]=u[--n];t[k]=0;return k;}
static bool isseq(V v);static V seqp(V s);static V seqpeek(V s);static V seqnext(V s);static V seqvec(V s,i64 n,const char*who);
static void pr(Buf*b,V v,bool q){char t[64];DEEP();v=flat(v);
 if(ISINT(v)){bput(b,t,(size_t)itoa_(IVAL(v),t));}
 else if(ISBIG(v))bigstr(b,v);
 else if(ISFLO(v)){double d=fval(v);if(isnan(d))bs(b,"##NaN");else if(isinf(d))bs(b,d>0?"##Inf":"##-Inf");else{int p=1;for(;p<18;p++){snprintf(t,64,"%.*g",p,d);if(strtod(t,0)==d)break;}if(fabs(d)<1e16&&fabs(d)>=1e-4&&strchr(t,'e'))snprintf(t,64,"%.1f",d);if(!strpbrk(t,".e"))strcat(t,".0");bs(b,t);}}
 else if(ISKW(v)){bs(b,":");bs(b,nm(v));}else if(ISSYM(v))bs(b,nm(v));
 else if(v==NIL)bs(b,"nil");else if(v==TRUE)bs(b,"true");else if(v==FALSE)bs(b,"false");else if(v==HOLE)bs(b,"#hole");
 else switch(OBJ(v)->type){
  case T_STR:if(!q){bput(b,STR(v)->s,OBJ(v)->n);break;}bs(b,"\"");for(u32 i=0;i<OBJ(v)->n;i++){char c=STR(v)->s[i];if(c=='"')bs(b,"\\\"");else if(c=='\\')bs(b,"\\\\");else if(c=='\n')bs(b,"\\n");else if(c=='\t')bs(b,"\\t");else if(c=='\r')bs(b,"\\r");else if((unsigned char)c<32||c==127){char t[8];snprintf(t,8,"\\x%02x",(unsigned char)c);bs(b,t);}else bput(b,&c,1);}bs(b,"\"");break;
  case T_VEC:{bool l=OBJ(v)->flag;bs(b,l?"(":"[");for(u32 i=0;i<OBJ(v)->n;i++){if(i)bs(b," ");pr(b,VEC(v)->d[i],true);}bs(b,l?")":"]");break;}
  case T_MAP:{Map*m=MAP(v);u64 S=mslots(m->lg,m->o.n);bool f=true;if(m->o.flag==1){bs(b,"#{");for(u64 i=0;i<S;i++)if(m->e[i].h){if(!f)bs(b," ");f=false;pr(b,m->e[i].k,true);}bs(b,"}");break;}bs(b,"{");for(u64 i=0;i<S;i++)if(m->e[i].h){if(!f)bs(b,", ");f=false;pr(b,m->e[i].k,true);bs(b," ");pr(b,m->e[i].v,true);}bs(b,"}");break;}
  case T_FN:bs(b,"#fn");if(FN(v)->p->name!=NIL){bs(b,"[");bs(b,nm(FN(v)->p->name));bs(b,"]");}break;
  case T_OP:bs(b,"#op[");bs(b,nm(((Ques*)OBJ(v))->sym));bs(b,"]");break;case T_CONT:bs(b,"#rest");break;case T_TAGD:if(isseq(v)){bs(b,"(");inc(v);V c=v;int k=0;for(;;){if(isseq(c)){if(k++)bs(b," ");if(k>100){bs(b,"...");break;}pr(b,vat(seqp(c),0),q);V nx=seqpeek(c);if(nx==HOLE&&k<10)nx=seqnext(c);if(nx==HOLE){bs(b," ...");break;}dec(c);c=nx;}else{if(c!=NIL&&ISV(c))for(u32 i=0;i<OBJ(c)->n;i++){if(k++)bs(b," ");pr(b,vat(c,i),q);}break;}}dec(c);bs(b,")");break;}bs(b,"#");pr(b,CACHE(v)->f,true);bs(b," ");pr(b,CACHE(v)->v,true);break;case T_CACHE:bs(b,"#memo");break;case T_EXPR:bs(b,"#later ");pr(b,((Expr*)OBJ(v))->form,true);break;
  default:bs(b,"#fn[");bs(b,((Native*)OBJ(v))->name);bs(b,"]");}}

