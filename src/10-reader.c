// ───── Reader
typedef struct{const char*p,*e;int line;}Rd;
static void ws(Rd*r){while(r->p<r->e){char c=*r->p;if(c=='\n')r->line++;if(c==' '||c=='\t'||c=='\n'||c=='\r'||c==',')r->p++;else if(c==';'||(UN(c=='#')&&r->line==1&&r->e-r->p>2&&r->p[1]=='!'&&(r->p[2]=='/'||r->p[2]==' '))){while(r->p<r->e&&*r->p!='\n')r->p++;}else break;}} /* #!/usr/bin/env lunula on the first line is a comment */
static V rd(Rd*r);
static V list(int n,...){Vec*v=mkvec(n);v->o.flag=1;va_list a;va_start(a,n);for(int i=0;i<n;i++)v->d[i]=va_arg(a,V);va_end(a);return PTR(v);}
// lunula test: where each (test ...) is in the source, so its expected value can be written back
typedef struct Jt{const char*src;size_t a,z,ea,ez;int has,line;char*got,*is;bool ok,ran;}Jt;
static V rdseq(Rd*r,char close){V v=PTR(mkvec(0));const char*st=r->p-1;int line=r->line;OBJ(v)->pad=(uint16_t)(!vm->booting&&!vm->rd_nolines&&line<32767?line:0); /* the prelude's code has no lines: inlined into yours, it would show its own */const char*es[3]={0},*ee[3]={0};
 for(;;){ws(r);if(r->p>=r->e){dec(v);err("line %d: unexpected end, expected %c",r->line,close);}if(*r->p==close){r->p++;break;}u32 i=OBJ(v)->n;if(i<3)es[i]=r->p;V x=rd(r);if(i<3)ee[i]=r->p;v=vpush(v,x);}
 if(vm->judging&&close==')'&&vm->jsrc&&r->p<=r->e&&st>=vm->jsrc&&OBJ(v)->n>=2&&OBJ(v)->n<=3&&VEC(v)->d[0]==SYM("test")){
  if(vm->njt==vm->cjt){vm->cjt=vm->cjt?vm->cjt*2:64;vm->jt=realloc(vm->jt,sizeof(Jt)*vm->cjt);}Jt*t=&vm->jt[vm->njt];*t=(Jt){vm->jsrc,(size_t)(st-vm->jsrc),(size_t)(r->p-vm->jsrc),0,0,OBJ(v)->n==3,line,0,0,false,false};
  if(t->has){t->ea=(size_t)(es[2]-vm->jsrc);t->ez=(size_t)(ee[2]-vm->jsrc);}
  V w=PTR(mkvec(0));w=vpush(w,SYM("%test-at")|HGLOB);w=vpush(w,INT(vm->njt));for(u32 i=1;i<OBJ(v)->n;i++){inc(VEC(v)->d[i]);w=vpush(w,VEC(v)->d[i]);}dec(v);v=w;vm->njt++;}
 return v;}
static int delim(char c){return !c||strchr(" \t\r\n,()[]{}\";`~",c)!=0;} /* a ' inside a name is part of it: x' */
static V rd(Rd*r){DEEP();ws(r);if(r->p>=r->e)err("line %d: unexpected end of input",r->line);char c=*r->p++;
 switch(c){case'(':{V v=rdseq(r,')');OBJ(v)->flag=1;return v;}case'[':return rdseq(r,']');
  case'{':{V v=rdseq(r,'}');Vec*a=VEC(v);if(a->o.n&1)err("line %d: map needs an even number of forms",r->line);
   V l=list(1,SYM("hash-map")|HGLOB);for(u32 i=0;i<a->o.n;i++){inc(a->d[i]);l=vpush(l,a->d[i]);}dec(v);OBJ(l)->flag=2;return l;}   // flag 2: map literal form
  case'#':if(r->p<r->e&&*r->p=='('){if(vm->rd_pct)err("line %d: #() cannot contain another #()",r->line);r->p++;vm->rd_pct=1;vm->rd_rest=false;int np=vm->rd_pct;V b=rdseq(r,')');OBJ(b)->flag=1;np=vm->rd_pct-1;bool rs=vm->rd_rest;vm->rd_pct=0;
    V ps=PTR(mkvec(0));for(int i=1;i<=np;i++){char t[8];snprintf(t,8,"%%%d",i);ps=vpush(ps,SYM(t));}if(rs)ps=vpush(vpush(ps,SYM("&")),SYM("%&"));return list(3,SYM("fn"),ps,b);}
   if(r->p<r->e&&*r->p=='{'){r->p++;V v=rdseq(r,'}');V l=list(1,SYM("hash-set")|HGLOB);for(u32 i=0;i<OBJ(v)->n;i++){inc(VEC(v)->d[i]);l=vpush(l,VEC(v)->d[i]);}dec(v);OBJ(l)->flag=4;return l;}   // flag 4: set literal form
   if(r->p<r->e&&*r->p=='"'){const char*s=++r->p;while(r->p<r->e&&*r->p!='"'){if(*r->p=='\n')r->line++;r->p++;}if(r->p>=r->e)err("line %d: unterminated string",r->line);r->p++;return mkstr(s,(size_t)(r->p-1-s));}  // no escapes
   if(r->p<r->e&&((*r->p|32)>='a'&&(*r->p|32)<='z')){const char*s=r->p;while(r->p<r->e&&!delim(*r->p))r->p++;size_t tn=(size_t)(r->p-s);
    if((tn==1&&(*s=='t'||*s=='f'))||(tn==4&&!memcmp(s,"true",4))||(tn==5&&!memcmp(s,"false",5)))err("line %d: #%.*s is not a boolean here: write %s",r->line,(int)tn,s,*s=='t'?"true":"false");V t=(V)((u64)intern(s,(size_t)(r->p-s))<<3|7);V l=list(3,SYM("tagged")|HGLOB,list(2,SYM("quote"),t),rd(r));OBJ(l)->flag=3;return l;}break;
  case')':case']':case'}':err("line %d: unexpected %c",r->line,c);
  case'\'':return list(2,SYM("quote"),rd(r));case'`':return list(2,SYM("quasiquote")|HGLOB,rd(r));
  case'@':return list(2,(SYM("deref")|HGLOB),rd(r));
  case'~':if(r->p<r->e&&*r->p=='@'){r->p++;return list(2,SYM("unquote-splicing"),rd(r));}return list(2,SYM("unquote"),rd(r));
  case'"':{Buf b={0};bput(&b,"",0);while(r->p<r->e&&*r->p!='"'){char x=*r->p++;if(x=='\n')r->line++;if(x=='\\'&&r->p<r->e){x=*r->p++;
    if(x=='u'||x=='x'){int nd=x=='u'?4:2;u32 cp=0;for(int i=0;i<nd;i++){char h=r->p<r->e?*r->p:0;int d=h>='0'&&h<='9'?h-'0':h>='a'&&h<='f'?h-'a'+10:h>='A'&&h<='F'?h-'A'+10:-1;if(d<0){free(b.s);err("line %d: \\%c needs %d hex digits",r->line,x,nd);}cp=cp*16+(u32)d;r->p++;}
     if(x=='x'){char c=(char)cp;bput(&b,&c,1);continue;}
     if(cp>=0xD800&&cp<0xDC00&&r->e-r->p>=6&&r->p[0]=='\\'&&r->p[1]=='u'){u32 lo=0;bool ok=true;for(int i=2;i<6;i++){char h=r->p[i];int d=h>='0'&&h<='9'?h-'0':h>='a'&&h<='f'?h-'a'+10:h>='A'&&h<='F'?h-'A'+10:-1;if(d<0)ok=false;else lo=lo*16+(u32)d;}if(ok&&lo>=0xDC00&&lo<0xE000){cp=0x10000+((cp-0xD800)<<10)+(lo-0xDC00);r->p+=6;}}
     char t[4];int k;if(cp<0x80){t[0]=(char)cp;k=1;}else if(cp<0x800){t[0]=(char)(0xC0|cp>>6);t[1]=(char)(0x80|(cp&63));k=2;}else if(cp<0x10000){t[0]=(char)(0xE0|cp>>12);t[1]=(char)(0x80|(cp>>6&63));t[2]=(char)(0x80|(cp&63));k=3;}else{t[0]=(char)(0xF0|cp>>18);t[1]=(char)(0x80|(cp>>12&63));t[2]=(char)(0x80|(cp>>6&63));t[3]=(char)(0x80|(cp&63));k=4;}bput(&b,t,(size_t)k);continue;}
    x=x=='n'?'\n':x=='t'?'\t':x=='r'?'\r':x=='0'?'\0':x=='e'?'\033':x=='f'?'\f':x=='b'?'\b':x;}bput(&b,&x,1);}if(r->p>=r->e){free(b.s);err("line %d: unterminated string",r->line);}r->p++;V v=mkstr(b.s,b.n);free(b.s);return v;}}
 const char*s=r->p-1;while(r->p<r->e&&!delim(*r->p))r->p++;size_t n=r->p-s;
 if(c==':'&&n>1)return (V)((u64)intern(s+1,n-1)<<3|3);
 if((c>='0'&&c<='9')||((c=='-'||c=='+')&&n>1&&s[1]>='0'&&s[1]<='9')){bool sgn=c=='-'||c=='+';bool hex=n-sgn>2&&s[sgn]=='0'&&(s[sgn+1]=='x'||s[sgn+1]=='X');
  if(n>63){V b=bparse(s,n,hex?16:10);if(b!=HOLE)return b;err("line %d: number too long",r->line);}char t[64];memcpy(t,s,n);t[n]=0;char*e;
  if(hex||!strpbrk(t,".eE")){errno=0;long long x=strtoll(t,&e,hex?16:10);if(!*e){if(errno){V b=bparse(t,n,hex?16:10);if(b==HOLE)err("line %d: %s is too large for an integer",r->line,t);return b;}return mkint(x);}if(hex)err("line %d: bad number %s",r->line,t);}double d=strtod(t,&e);if(!*e)return flo(d);err("line %d: bad number %s",r->line,t);}
 if(n==3&&!memcmp(s,"nil",3))return NIL;if(n==4&&!memcmp(s,"true",4))return TRUE;if(n==5&&!memcmp(s,"false",5))return FALSE;
 if(n==5&&!memcmp(s,"##Inf",5))return flo(INFINITY);if(n==6&&!memcmp(s,"##-Inf",6))return flo(-INFINITY);if(n==5&&!memcmp(s,"##NaN",5))return flo(NAN);
 if(vm->rd_pct&&c=='%'&&n<=2){if(n==2&&s[1]=='&'){vm->rd_rest=true;return SYM("%&");}int i=n==1?1:s[1]>='1'&&s[1]<='9'?s[1]-'0':0;if(i){if(i+1>vm->rd_pct)vm->rd_pct=i+1;char t[8];snprintf(t,8,"%%%d",i);return SYM(t);}}
 if(n==1&&*s=='.')err("line %d: there are no dotted pairs: a list is a vector, [a b], and (into [x] v) puts x in front",r->line);
 return (V)((u64)intern(s,n)<<3|7);}

