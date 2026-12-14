// ───── Strings (bytes; case changes and trimming are ASCII, other bytes pass through)
static const char*sx(V v,const char*who){if(!IS(v,T_STR))err("%s: takes a string",who);return STR(v)->s;}
static V decs(V*a,int n,V r){for(int i=0;i<n;i++)dec(a[i]);return r;}
static V scase(V*a,int up){const char*t=sx(a[0],up?"str/upper-case":"str/lower-case");u32 n=OBJ(a[0])->n;V r=mkstr(t,n);char*d=STR(r)->s;for(u32 i=0;i<n;i++)if(up?(d[i]>='a'&&d[i]<='z'):(d[i]>='A'&&d[i]<='Z'))d[i]^=32;return decs(a,1,r);}
NAT(f_upper){ND;return scase(a,1);}NAT(f_lower){ND;return scase(a,0);}
static bool wsp(char c){return c==' '||c=='\t'||c=='\n'||c=='\r'||c=='\f'||c=='\v';}
static V strim(V*a,int l,int r){const char*t=sx(a[0],"str/trim");u32 i=0,j=OBJ(a[0])->n;if(l)while(i<j&&wsp(t[i]))i++;if(r)while(j>i&&wsp(t[j-1]))j--;return decs(a,1,mkstr(t+i,j-i));}
NAT(f_trim){ND;return strim(a,1,1);}NAT(f_triml){ND;return strim(a,1,0);}NAT(f_trimr){ND;return strim(a,0,1);}
static i64 sfind(const char*h,u32 hn,const char*nd,u32 nn,i64 from,bool last){if(nn>hn)return -1;if(last){for(i64 i=from<0||from>(i64)(hn-nn)?(i64)(hn-nn):from;i>=0;i--)if(!memcmp(h+i,nd,nn))return i;return -1;}
 for(i64 i=from<0?0:from;i+nn<=hn;i++)if(!memcmp(h+i,nd,nn))return i;return -1;}
static V sidx(V*a,int n,bool last){const char*h=sx(a[0],"str/index-of"),*nd=sx(a[1],"str/index-of");i64 from=n>2&&ISINT(a[2])?IVAL(a[2]):-1;if(!last&&from<0)from=0;if(from>0)from=from>=scount(a[0])?(i64)OBJ(a[0])->n+(from-scount(a[0])):sbyte(a[0],from);i64 r=sfind(h,OBJ(a[0])->n,nd,OBJ(a[1])->n,from,last);return decs(a,n,r<0?NIL:INT(schar(a[0],(u32)r)));}
NAT(f_indexof){return sidx(a,n_,false);}NAT(f_lastindexof){return sidx(a,n_,true);}
NAT(f_includes){ND;sx(a[0],"str/includes?");sx(a[1],"str/includes?");bool b=sfind(STR(a[0])->s,OBJ(a[0])->n,STR(a[1])->s,OBJ(a[1])->n,0,false)>=0;return decs(a,2,BOOL(b));}
NAT(f_startswith){ND;sx(a[0],"str/starts-with?");sx(a[1],"str/starts-with?");u32 n=OBJ(a[0])->n,m=OBJ(a[1])->n;bool b=m<=n&&!memcmp(STR(a[0])->s,STR(a[1])->s,m);return decs(a,2,BOOL(b));}
NAT(f_endswith){ND;sx(a[0],"str/ends-with?");sx(a[1],"str/ends-with?");u32 n=OBJ(a[0])->n,m=OBJ(a[1])->n;bool b=m<=n&&!memcmp(STR(a[0])->s+n-m,STR(a[1])->s,m);return decs(a,2,BOOL(b));}
NAT(f_sreplace){ND;const char*t=sx(a[0],"str/replace"),*m=sx(a[1],"str/replace"),*r=sx(a[2],"str/replace");u32 n=OBJ(a[0])->n,mn=OBJ(a[1])->n,rn=OBJ(a[2])->n;if(!mn)err("str/replace: the text to find is empty");
 Buf b={0};bput(&b,"",0);u32 i=0;for(;;){i64 k=sfind(t,n,m,mn,i,false);if(k<0)break;bput(&b,t+i,(size_t)k-i);bput(&b,r,rn);i=(u32)k+mn;}bput(&b,t+i,n-i);V v=mkstr(b.s,b.n);free(b.s);return decs(a,3,v);}
NAT(f_join){if(n_==1){a[1]=a[0];a[0]=mkstr("",0);}const char*sep=sx(a[0],"str/join");u32 sn=OBJ(a[0])->n;V c=a[1];if(ISM(c))c=a[1]=mseq(a[1],2);else if(isseq(c))c=a[1]=f_entries(&a[1],1);else if(c!=NIL&&!ISV(c))err("str/join: takes a collection");c=flat(c);Buf b={0};bput(&b,"",0);
 for(u32 i=0;c!=NIL&&i<OBJ(c)->n;i++){if(i)bput(&b,sep,sn);pr(&b,VEC(c)->d[i],false);}V v=mkstr(b.s,b.n);free(b.s);return decs(a,2,v);}
NAT(f_byte){ND;if(!ISINT(a[0])||IVAL(a[0])<0||IVAL(a[0])>255)err("byte: takes an integer from 0 to 255");char c=(char)IVAL(a[0]);return mkstr(&c,1);}
NAT(f_char){ND;if(!ISINT(a[0]))err("char: takes a code point");i64 c=IVAL(a[0]);char t[4];int k;if(c<0||c>0x10FFFF)err("char: %lld is not a code point",(long long)c);
 if(c<0x80){t[0]=(char)c;k=1;}else if(c<0x800){t[0]=(char)(0xC0|c>>6);t[1]=(char)(0x80|(c&63));k=2;}else if(c<0x10000){t[0]=(char)(0xE0|c>>12);t[1]=(char)(0x80|(c>>6&63));t[2]=(char)(0x80|(c&63));k=3;}else{t[0]=(char)(0xF0|c>>18);t[1]=(char)(0x80|(c>>12&63));t[2]=(char)(0x80|(c>>6&63));t[3]=(char)(0x80|(c&63));k=4;}return mkstr(t,(size_t)k);}
// (format "%s is %5.2f%%" x y): printf directives s d i x X o f e g c, flags and widths; s prints any value as str does
static void fmt_big(Buf*b,const char*spec,u32 k,V x){bool left=false,plus=false,sp=false,zero=false;int width=0;
 for(u32 j=1;j<k;j++){char c=spec[j];if(c=='-')left=true;else if(c=='+')plus=true;else if(c==' ')sp=true;else if(c=='0'&&!width)zero=true;else if(c>='0'&&c<='9'){if(width<100000)width=width*10+(c-'0');}else if(c=='.')break;}
 Buf q={0};bput(&q,"",0);bigstr(&q,x);const char*d=q.s;size_t dn=q.n;char sign=0;if(dn&&d[0]=='-'){sign='-';d++;dn--;}else if(plus)sign='+';else if(sp)sign=' ';
 size_t tot=dn+(sign!=0);size_t pad=(size_t)width>tot?(size_t)width-tot:0;
 if(!left&&!zero)for(size_t j=0;j<pad;j++)bput(b," ",1);
 if(sign)bput(b,&sign,1);
 if(!left&&zero)for(size_t j=0;j<pad;j++)bput(b,"0",1);
 bput(b,d,dn);
 if(left)for(size_t j=0;j<pad;j++)bput(b," ",1);
 free(q.s);}
NAT(f_format){const char*f=sx(a[0],"format");u32 n=OBJ(a[0])->n,ai=1;Buf b={0};bput(&b,"",0);
 for(u32 i=0;i<n;i++){if(f[i]!='%'){bput(&b,f+i,1);continue;}if(i+1<n&&f[i+1]=='%'){bput(&b,"%",1);i++;continue;}
  char spec[32];u32 k=0;spec[k++]='%';i++;while(i<n&&k<24&&strchr("-+ #0123456789.",f[i]))spec[k++]=f[i++];if(i>=n){free(b.s);err("format: the string ends inside a directive");}char cv=f[i];
  if((int)ai>=n_){free(b.s);err("format: more directives than arguments");}V x=a[ai++];char out[512];int w=0;
  if(cv=='s'){Buf q={0};pr(&q,x,false);spec[k++]='s';spec[k]=0;int need=snprintf(0,0,spec,q.s?q.s:"");if(need>0){char*o=malloc((size_t)need+1);snprintf(o,(size_t)need+1,spec,q.s?q.s:"");bput(&b,o,(size_t)need);free(o);}free(q.s);continue;}
  else if(cv=='c'){if(!ISINT(x)){free(b.s);err("format: %%c needs a code point");}V ch=f_char(&x,1);bput(&b,STR(ch)->s,OBJ(ch)->n);dec(ch);continue;}
  else if((cv=='d'||cv=='i')&&ISBIG(x)){fmt_big(&b,spec,k,x);continue;}
  else if(strchr("dixXo",cv)){if(!ISINT(x)){free(b.s);err(ISBIG(x)?"format: %%%c takes an integer of 61 bits; %%d prints any":"format: %%%c needs an integer",cv);}spec[k++]='l';spec[k++]='l';spec[k++]=cv;spec[k]=0;w=snprintf(out,sizeof out,spec,(long long)IVAL(x));
   if(w>=(int)sizeof out){char*o=malloc((size_t)w+1);snprintf(o,(size_t)w+1,spec,(long long)IVAL(x));bput(&b,o,(size_t)w);free(o);continue;}}
  else if(strchr("feEgG",cv)){if(!ISNUM(x)){free(b.s);err("format: %%%c needs a number",cv);}spec[k++]=cv;spec[k]=0;w=snprintf(out,sizeof out,spec,num(x));
   if(w>=(int)sizeof out){char*o=malloc((size_t)w+1);snprintf(o,(size_t)w+1,spec,num(x));bput(&b,o,(size_t)w);free(o);continue;}}
  else{free(b.s);err("format: unknown directive %%%c",cv);}if(w>0)bput(&b,out,(size_t)w);}
 if((int)ai<n_){free(b.s);err("format: more arguments than directives");}V v=mkstr(b.s,b.n);free(b.s);return decs(a,n_,v);}
NAT(f_here){ND;V old=mkstr(vm->ldir,strlen(vm->ldir));if(n_>0){if(!IS(a[0],T_STR))err("%%here: takes a directory");snprintf(vm->ldir,sizeof vm->ldir,"%s",STR(a[0])->s);dec(a[0]);}return old;}
NAT(f_isnative){ND;bool b=IS(a[0],T_NATIVE);dec(a[0]);return BOOL(b);}


