// ───── Collections. Every writer takes its container owned and returns it owned.
static V mkstr(const char*s,size_t n){Str*x=(Str*)mk(sizeof(Str)+n+1,T_STR,(u32)n,(u32)n+1);memcpy(x->s,s,n);x->s[n]=0;return PTR(x);}

/* Strings count, index and slice by character (UTF-8; a byte that starts no character counts as one, as (vec s) splits).
   A string's flag caches whether it is all ASCII (1: bytes are characters) or not (2). For one that is not, scache keeps
   its character count and the byte where every 64th character starts, dropped when the string is freed. */
static inline u32 clen(const u8*t,u32 i,u32 n){u8 c=t[i];u32 k=c<0x80?1:c>=0xF0?4:c>=0xE0?3:c>=0xC0?2:1;return i+k>n?n-i:k;}
static inline SC*scslot(Obj*o){return &vm->scache[(mix((u64)o)>>7)&63];}
static bool sascii(V v){Obj*o=OBJ(v);if(LIKELY(o->flag==1))return true;if(o->flag==2)return false;const u8*t=(const u8*)STR(v)->s;u32 n=o->n,i=0;
 for(;i+8<=n;i+=8){u64 w;memcpy(&w,t+i,8);if(w&0x8080808080808080ull)break;}for(;i<n;i++)if(t[i]&0x80)break;o->flag=i>=n?1:2;return o->flag==1;}
static SC*sc(V v){Obj*o=OBJ(v);SC*c=scslot(o);if(c->s==o)return c;free(c->ix);c->s=o;const u8*t=(const u8*)STR(v)->s;u32 n=o->n,k=0;
 c->ix=malloc(4ull*(n/64+2));c->ni=0;for(u32 i=0;i<n;i+=clen(t,i,n)){if(!(k&63))c->ix[c->ni++]=i;k++;}c->nch=k;return c;}
static void sdrop(Obj*o){SC*c=scslot(o);if(c->s==o){c->s=0;free(c->ix);c->ix=0;}}
static i64 scount(V v){return sascii(v)?OBJ(v)->n:sc(v)->nch;}
static u32 sbyte(V v,i64 i){ /* the byte where character i starts, for 0 <= i <= the count */
 if(sascii(v))return (u32)i;SC*c=sc(v);if(i>=c->nch)return OBJ(v)->n;u32 b=c->ix[i>>6];const u8*t=(const u8*)STR(v)->s;for(i64 k=i&63;k--;)b+=clen(t,b,OBJ(v)->n);return b;}
static i64 schar(V v,u32 b){ /* the character that byte b is in (or the count, at the end) */
 if(sascii(v))return b;SC*c=sc(v);u32 lo=0,hi=c->ni;while(hi-lo>1){u32 m=(lo+hi)/2;if(c->ix[m]<=b)lo=m;else hi=m;}u32 p=c->ix[lo];i64 k=(i64)lo<<6;
 const u8*t=(const u8*)STR(v)->s;while(p<OBJ(v)->n){u32 q=p+clen(t,p,OBJ(v)->n);if(q>b)break;p=q;k++;}return k;}
static i64 cpat(const u8*u,u32 n){ /* the code point of the character u starts (n bytes left) */ i64 c=u[0];int k=c>=0xf0?3:c>=0xe0?2:c>=0xc0?1:0;if(k&&(u32)k<n){c&=0x3f>>k;for(int i=1;i<=k;i++)c=c<<6|(u[i]&0x3f);}return c;}
/* a character is a one-character string; the ASCII ones are made once and kept (not counted as live: nothing frees them) */
static inline V ch1(u8 c){if(UN(!vm->onech[c])){vm->onech[c]=mkstr((char*)&c,1);vm->n_live--;}OBJ(vm->onech[c])->rc++;return vm->onech[c];} /* an ASCII character as a string: one a VM, made at its first use */
static V schr(V v,i64 i){u32 b=sbyte(v,i);u8 c=(u8)STR(v)->s[b];if(c<128)return ch1(c);return mkstr(STR(v)->s+b,clen((const u8*)STR(v)->s,b,OBJ(v)->n));}
static Vec*mkvec(u32 n){return (Vec*)mk(sizeof(Vec)+8ull*n,T_VEC,n,n);}
static Vec*vown(V v,u32 extra){Vec*a=VEC(v);u32 n=a->o.n;
 if(a->o.rc==1){hdrop(&a->o);if(n+extra>a->o.cap){u32 c=a->o.cap*2<n+extra?n+extra:a->o.cap*2;if(c<4)c=4;a=regrow(a,osize(&a->o),sizeof(Vec)+8ull*c);a->o.cap=c;}return a;}
 vm->n_copies++;Vec*b=(Vec*)mk(sizeof(Vec)+8ull*(n+extra),T_VEC,n,n+extra);b->o.flag=a->o.flag;memcpy(b->d,a->d,8ull*n);incs(b->d,n);dec(v);return b;}
static V vpush(V v,V x){Vec*a=vown(v,1);a->d[a->o.n++]=x;return PTR(a);}
NI static Ent*tie(Ent*e,Ent*end,u64 h,V k){vm->fncmp=true;while(e!=end&&e->h==h&&vcmp(e->k,k)<0)e++;vm->fncmp=false;return e;} // a key that is a function may not be comparable: hash ties keep their order
static Ent*mhome(Map*m,u64 h,V k){Ent*e=m->lg?m->e+(h>>(64-m->lg)):m->e,*end=m->lg?0:m->e+m->o.n;
 while(e!=end&&e->h&&e->h<h)e++;if(UN(e!=end&&e->h==h&&e->k!=k))e=tie(e,end,h,k);return e;}
static Ent*mfind(Map*m,u64 h,V k){Ent*e=m->lg?m->e+(h>>(64-m->lg)):m->e;
 if(!m->lg){for(u32 i=0;i<m->o.n;i++,e++)if(e->h==h&&veq(e->k,k))return e;return 0;}
 for(;e->h&&e->h<=h;e++)if(e->h==h&&veq(e->k,k))return e;return 0;}
static Map*mknew(u64 lg,u32 cap){u64 S=mslots(lg,cap);Map*m=(Map*)mk(sizeof(Map)+S*sizeof(Ent),T_MAP,0,cap);m->lg=lg;if(lg)memset(m->e,0,S*sizeof(Ent));return m;}
static Map*mrehash(Map*m,u64 lg,u32 cap,bool consume){u64 S=mslots(m->lg,m->o.n),last=0;
 for(;lg;lg++){last=0;u64 i=0;for(;i<S;i++)if(m->e[i].h){u64 p=m->e[i].h>>(64-lg);if(p<last)p=last;last=p+1;}if(last<mslots(lg,0)-2)break;} // clustered hashes need a bigger table
 Map*q=mknew(lg,cap);last=0;
 for(u64 i=0;i<S;i++)if(m->e[i].h){u64 p=lg?m->e[i].h>>(64-lg):last;if(p<last)p=last;q->e[p]=m->e[i];last=p+1;if(!consume){inc(m->e[i].k);inc(m->e[i].v);}}
 q->o.n=m->o.n;q->o.flag=m->o.flag;if(consume){hdrop(&m->o);dealloc(m,osize(&m->o));}return q;}
static Map*mown(V v){Map*m=MAP(v);if(m->o.rc==1){hdrop(&m->o);return m;}vm->n_copies++;Map*q=mrehash(m,m->lg,m->o.cap,false);dec(v);return q;}
static Map*mdel(Map*m,V k);
/* The entry the last get found in a hashed or packed map, kept by address only: a put into the map at that address next
   looks there first, and when the entry is one of the map's and holds the key, no hash and no search are needed. */
static Map*mput(Map*m,V k,V v){hdrop(&m->o);Ent*e=vm->laste;      // m unique; k, v owned
 if(vm->lastm==m&&e<m->e+mslots(m->lg,m->o.n)&&e->h&&!vm->nlbl&&!vm->lbl_moved&&veq(e->k,k)){dec(k);V o=e->v;e->v=v;dec(o);return m;}
 u64 h=vhash(k);e=mfind(m,h,k);
 if(e){dec(k);V o=e->v;e->v=v;dec(o);return m;}
 if(!m->lg){if(m->o.n==m->o.cap){if(m->o.n<16)m=mrehash(m,0,m->o.cap?m->o.cap*2:4,true);else m=mrehash(m,5,0,true);}}
 else if((u64)(m->o.n+1)*3>(2ull<<m->lg))m=mrehash(m,m->lg+1,0,true);
 for(;;){e=mhome(m,h,k);if(!m->lg){Ent*end=m->e+m->o.n;memmove(e+1,e,(char*)end-(char*)e);break;}
  Ent*q=e;while(q->h)q++;if(q>=m->e+mslots(m->lg,0)-2){m=mrehash(m,m->lg+1,0,true);continue;}memmove(e+1,e,(char*)q-(char*)e);break;}
 *e=(Ent){h,k,v};m->o.n++;return m;}
static Map*mdel(Map*m,V k){u64 h=vhash(k);Ent*e=mfind(m,h,k);if(!e)return m;hdrop(&m->o);V a=e->k,b=e->v;
 if(!m->lg)memmove(e,e+1,(char*)(m->e+m->o.n)-(char*)(e+1));
 else{Ent*q=e+1;while(q->h&&(u64)(q-m->e)!=q->h>>(64-m->lg))q++;memmove(e,e+1,(char*)q-(char*)(e+1));q[-1]=(Ent){0,0,0};}
 m->o.n--;dec(a);dec(b);
 if(m->lg>5&&(u64)m->o.n*8<(1ull<<m->lg))m=mrehash(m,m->lg-1,0,true);return m;}

