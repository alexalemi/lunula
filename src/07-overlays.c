// ───── Overlays. A big flat value written while shared becomes a flat base plus a persistent tree of
// changes, so no write to a shared value costs O(n). Sole ownership of the base folds the changes
// back in; n writes to one overlay (n/16 to a vector) also pay for a fresh flat copy.
#define IX(h,sh) ((u32)(((h)<<(sh))>>59))
static V ndnew(u32 dm,u32 nm){return PTR(mk(sizeof(Nd)+8ull*(3*PC(dm)+PC(nm)),T_NODE,dm,nm));}
#define ND_(v) ((Nd*)OBJ(v))
static V ndown(V v){Nd*n=ND_(v);if(n->o.rc==1)return v;V w=ndnew(n->o.n,n->o.cap);u32 D=3*PC(n->o.n),C=PC(n->o.cap);memcpy(ND_(w)->s,n->s,8ull*(D+C));for(u32 i=0;i<D;i+=3){inc(n->s[i+1]);inc(n->s[i+2]);}for(u32 i=0;i<C;i++)inc(n->s[D+i]);dec(v);return w;}
static V*ndfind(V v,u64 h){if(v==NIL)return 0;for(int sh=0;;sh+=5){Nd*n=ND_(v);u32 b=1u<<IX(h,sh);if(n->o.n&b){V*e=n->s+3*PC(n->o.n&(b-1));return e[0]==h?e:0;}if(!(n->o.cap&b))return 0;v=n->s[3*PC(n->o.n)+PC(n->o.cap&(b-1))];}}
static V ndpair(const V*a,u64 h,V k,int sh,V**out){u32 x=IX(a[0],sh),y=IX(h,sh);if(x==y){V w=ndnew(0,1u<<x);ND_(w)->s[0]=ndpair(a,h,k,sh+5,out);return w;}
 V w=ndnew(1u<<x|1u<<y,0);V*s=ND_(w)->s;int i=x<y?0:3;s[i]=a[0];s[i+1]=a[1];s[i+2]=a[2];s[3-i]=h;s[4-i]=k;s[5-i]=HOLE;*out=s+3-i;return w;}
// Find or add the entry for h; the caller has already excluded a different key with the same hash. Takes k only when adding.
static V ndput(V v,u64 h,V k,int sh,V**out,bool*added){if(v==NIL)v=ndnew(0,0);v=ndown(v);Nd*n=ND_(v);u32 dm=n->o.n,nm=n->o.cap,b=1u<<IX(h,sh),D=3*PC(dm),C=PC(nm);
 if(dm&b){u32 i=3*PC(dm&(b-1));V*e=n->s+i;if(e[0]==h){*out=e;return v;}
  *added=true;V c=ndpair(e,h,k,sh+5,out);V w=ndnew(dm&~b,nm|b);V*t=ND_(w)->s;u32 ci=PC(nm&(b-1));memcpy(t,n->s,8ull*i);memcpy(t+i,n->s+i+3,8ull*(D-i-3+ci));t[D-3+ci]=c;memcpy(t+D-2+ci,n->s+D+ci,8ull*(C-ci));dealloc(n,osize(&n->o));return w;}
 if(nm&b){u32 i=D+PC(nm&(b-1));n->s[i]=ndput(n->s[i],h,k,sh+5,out,added);return v;}
 *added=true;u32 i=3*PC(dm&(b-1));V w=ndnew(dm|b,nm);V*t=ND_(w)->s;memcpy(t,n->s,8ull*i);t[i]=h;t[i+1]=k;t[i+2]=HOLE;memcpy(t+i+3,n->s+i,8ull*(D+C-i));*out=t+i;dealloc(n,osize(&n->o));return w;}
typedef void(*Walk)(V*e,void*c);
static void ndwalk(V v,Walk f,void*c){if(v==NIL)return;Nd*n=ND_(v);u32 D=3*PC(n->o.n),C=PC(n->o.cap);for(u32 i=0;i<D;i+=3)f(n->s+i,c);for(u32 i=0;i<C;i++)ndwalk(n->s[D+i],f,c);}
static V ovnew(V v){vm->n_shares++;Ov*o=(Ov*)mk(sizeof(Ov),IS(v,T_VEC)?T_OVEC:T_OMAP,OBJ(v)->n,OBJ(v)->flag);o->base=v;o->root=NIL;o->credit=0;o->off=0;o->t0=o->pmax=0;o->tail=NIL;return PTR(o);}
static void pgput(V*e,void*c){Vec*v=c;Vec*pg=VEC(e[2]);u64 b=(u64)IVAL(e[1])*32;for(u32 j=0;j<32&&b+j<v->o.n;j++){V x=pg->d[j];inc(x);dec(v->d[b+j]);v->d[b+j]=x;}}
static void mpput(V*e,void*c){Map**m=c;if(e[2]==TOMB)*m=mdel(*m,e[1]);else{inc(e[1]);inc(e[2]);*m=mput(*m,e[1],e[2]);}}
static V ovapply(Ov*o,bool consume){ // the overlay's contents as a unique flat value; consume reuses a base nobody else holds
 if(o->o.type==T_OMAP){Map*m,*b=MAP(o->base);u64 lg=5;while((u64)(o->o.n+1)*3>(2ull<<lg))lg++; /* sized for all of it at once: put in hash order, a growing table clusters */
  if(o->o.n<16)lg=b->lg;if(consume){hdrop(&b->o);m=lg>b->lg?mrehash(b,lg,0,true):b;}else{vm->n_copies++;m=mrehash(b,lg>b->lg?lg:b->lg,lg>b->lg?0:b->o.cap,false);}ndwalk(o->root,mpput,&m);return PTR(m);}
 u32 n=o->o.n;Vec*v;
 u32 off=o->off;if(consume)hdrop(OBJ(o->base));if(consume&&off){v=VEC(o->base);for(u32 i=0;i<off;i++)dec(v->d[i]);memmove(v->d,v->d+off,8ull*(v->o.n-off));v->o.n-=off;o->off=0;off=0;}
 if(consume){v=VEC(o->base);if(v->o.n<n){v=regrow(v,osize(&v->o),sizeof(Vec)+8ull*n);v->o.cap=n;}else for(u32 i=n;i<v->o.n;i++)dec(v->d[i]);for(u32 i=v->o.n;i<n;i++)v->d[i]=NIL;v->o.n=n;}
 else{vm->n_copies++;Vec*b=VEC(o->base);v=mkvec(n);v->o.flag=(u8)o->o.cap;u32 h=off<b->o.n?b->o.n-off:0;if(h>n)h=n;memcpy(v->d,b->d+off,8ull*h);incs(v->d,h);for(u32 i=h;i<n;i++)v->d[i]=NIL;}
 if(o->tail!=NIL){Vec*t=VEC(o->tail);u32 m=n>o->t0?n-o->t0:0;if(m>t->o.n)m=t->o.n;bool mine=t->o.rc==1; /* ours alone: its items move */
  for(u32 i=0;i<m;i++){V x=t->d[i];if(!mine)inc(x);dec(v->d[o->t0+i]);v->d[o->t0+i]=x;}if(mine){for(u32 i=m;i<t->o.n;i++)dec(t->d[i]);t->o.n=0;}}
 ndwalk(o->root,pgput,v);return PTR(v);}
static V flat(V v){ // borrowed view with flat storage; changes only the representation
 if(!ISPTR(v)||OBJ(v)->type<T_OVEC||OBJ(v)->type>T_OMAP)return v;Ov*o=OV(v);
 if(o->root!=NIL||OBJ(o->base)->n!=o->o.n||o->off||o->tail!=NIL){V x=ovapply(o,false);dec(o->base);dec(o->root);dec(o->tail);o->base=x;o->root=NIL;o->credit=0;o->off=0;o->t0=o->pmax=0;o->tail=NIL;}return o->base;}
static V flatown(V v){V x=flat(v);if(x!=v){inc(x);dec(v);}return x;}
// Make *pv safe to write: a unique flat value, or a uniquely held overlay over a shared base.
static bool writable(V*pv){V v=*pv;Obj*x=OBJ(v); // true when flat
 if(x->type==T_VEC||x->type==T_MAP){if(x->rc==1){hdrop(x);return true;}if(x->n<=SHARE_AT){*pv=x->type==T_VEC?PTR(vown(v,0)):PTR(mown(v));return true;}*pv=v=ovnew(v);}
 Ov*o=OV(v);if(o->o.rc>1){Ov*q=(Ov*)mk(sizeof(Ov),o->o.type,o->o.n,o->o.cap);q->base=o->base;q->root=o->root;q->credit=0;q->off=o->off;q->t0=o->t0;q->pmax=o->pmax;q->tail=o->tail;inc(o->base);inc(o->root);inc(o->tail);dec(v);o=q;*pv=v=PTR(q);}
 bool sole=OBJ(o->base)->rc==1;if(!sole&&!o->off&&++o->credit<=(i64)(o->o.type==T_OVEC?o->o.n>>4:o->o.n))return false; /* a vector's pages hold a copy's worth after n/32 scattered writes, and a write here costs some 60 times a copied item */ /* a view is made flat at its first change */
 V f=ovapply(o,sole);if(sole)o->base=NIL;dec(v);*pv=f;return true;}
static u64 pgh(u64 p){return mix(p+1);}
#define OVOPEN(o) ((o)->pmax<=(o)->t0>>5) /* the tree has no page at or past the tail's start: the tail alone holds those items */
static V*vslot(V*pv,u32 i){ // writable slot for index i < capacity of the value; overlay slots past the end may hold stale values
 if(writable(pv))return &VEC(*pv)->d[i];Ov*o=OV(*pv);V*e;bool add=false;u64 p=i>>5;Vec*t=o->tail!=NIL?VEC(o->tail):0;
 if(t&&i>=o->t0&&OVOPEN(o)&&t->o.rc==1&&i-o->t0<t->o.n)return &t->d[i-o->t0];
 o->root=ndput(o->root,pgh(p),INT(p),0,&e,&add);if(p>=o->pmax)o->pmax=(u32)p+1;
 if(add){Vec*b=VEC(o->base),*pg=mkvec(32);for(u32 j=0;j<32;j++){u64 k=p*32+j;V x=t&&k>=o->t0&&k-o->t0<t->o.n?t->d[k-o->t0]:k<b->o.n?b->d[k]:NIL;inc(x);pg->d[j]=x;}e[2]=PTR(pg);}
 else if(OBJ(e[2])->rc>1){Vec*a=VEC(e[2]),*pg=mkvec(32);for(u32 j=0;j<32;j++){inc(a->d[j]);pg->d[j]=a->d[j];}dec(e[2]);e[2]=PTR(pg);}
 return &VEC(e[2])->d[i&31];}
static V vat(V v,u32 i){if(IS(v,T_VEC))return VEC(v)->d[i];Ov*o=OV(v);if(o->tail!=NIL&&i>=o->t0&&OVOPEN(o))return VEC(o->tail)->d[i-o->t0];V*e=ndfind(o->root,pgh(i>>5));return e?VEC(e[2])->d[i&31]:o->tail!=NIL&&i>=o->t0&&i-o->t0<OBJ(o->tail)->n?VEC(o->tail)->d[i-o->t0]:VEC(o->base)->d[i+o->off];} // borrowed
static V vset(V v,u32 i,V x){V*s=vslot(&v,i);V o=*s;*s=x;dec(o);return v;}
/* Adding at the end of an overlay goes to its tail, a flat vector, once the count is a multiple of 32 and the tree has
   no page there. The credit is counted as for a write through the tree (writable twice), so the flat copy comes when it did. */
#define OVTAIL(o,n) ((o)->tail!=NIL&&OBJ((o)->tail)->rc==1&&OVOPEN(o)&&(n)==(o)->t0+OBJ((o)->tail)->n)
static V vadd(V v,V x){if(IS(v,T_VEC)&&(OBJ(v)->rc==1||OBJ(v)->n<=SHARE_AT))return vpush(v,x);
 if(IS(v,T_OVEC)&&OBJ(v)->rc==1){Ov*o=OV(v);u32 n=o->o.n;if(OVTAIL(o,n)&&OBJ(o->base)->rc>1&&o->credit+2<=(i64)(n>>4)){o->credit+=2;o->tail=vpush(o->tail,x);o->o.n=n+1;return v;}}
 if(writable(&v))return vpush(v,x);u32 n=OBJ(v)->n;
 {Ov*o=OV(v);if(o->tail==NIL&&!(n&31)&&o->pmax<=n>>5){o->tail=PTR(mk(sizeof(Vec)+8ull*32,T_VEC,0,32));o->t0=n;}
  if(OVTAIL(o,n)){if(writable(&v))return vpush(v,x);o->tail=vpush(o->tail,x);o->o.n=n+1;return v;}}
 V*s=vslot(&v,n); // credit can flatten here
 if(IS(v,T_VEC))return vpush(v,x);V o=*s;*s=x;dec(o);OBJ(v)->n=n+1;return v;}
static V mget(V m,u64 h,V k){ // borrowed; TOMB when absent
 if(IS(m,T_MAP)){Ent*e=mfind(MAP(m),h,k);return e?e->v:TOMB;}Ov*o=OV(m);V*e=ndfind(o->root,h);if(e&&veq(e[1],k))return e[2];Ent*b=mfind(MAP(o->base),h,k);return b?b->v:TOMB;}
// Slot for key k (owned) in a writable map; *had tells whether it was present. A fresh slot holds NIL or the base's value.
static V*mslot(V*pm,u64 h,V k,bool*had){bool f=writable(pm);
 if(!f){Ov*o=OV(*pm);V*e=ndfind(o->root,h);if(e&&!veq(e[1],k)){V x=ovapply(o,false);dec(*pm);*pm=x;f=true;}}        // two keys, one hash: rare, go flat
 if(f){Ent*e=mfind(MAP(*pm),h,k);*had=e!=0;if(e){dec(k);return &e->v;}inc(k);*pm=PTR(mput(MAP(*pm),k,NIL));e=mfind(MAP(*pm),h,k);dec(k);return &e->v;}
 V cu=mget(*pm,h,k);*had=cu!=TOMB;inc(cu);Ov*o=OV(*pm);V*e;bool add=false;o->root=ndput(o->root,h,k,0,&e,&add);if(!add){dec(k);dec(e[2]);}e[2]=*had?cu:NIL;if(!*had)o->o.n++;return e+2;}
static V mset(V m,V k,V v){if(IS(m,T_MAP)&&OBJ(m)->rc==1)return PTR(mput(MAP(m),k,v));bool had;V*s=mslot(&m,vhash(k),k,&had);V o=*s;*s=v;dec(o);return m;}
static V mrem(V m,V k){u64 h=vhash(k);if(mget(m,h,k)==TOMB)return m;if(IS(m,T_MAP)&&OBJ(m)->rc==1)return PTR(mdel(MAP(m),k));
 bool had;inc(k);V*s=mslot(&m,h,k,&had);if(IS(m,T_MAP))return PTR(mdel(MAP(m),k));V o=*s;*s=TOMB;dec(o);OBJ(m)->n--;return m;}

