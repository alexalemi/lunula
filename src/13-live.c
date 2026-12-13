// ───── Compiler: liveness, run backwards. s is live-after on entry, live-before on exit.
// Locals used directly as operands are read after compound operands are evaluated.
static void refs(Node*n,Set*s,int below){if(!n)return;if(n->k==N_LOCAL&&n->id<below)add(s,n->id);for(int i=0;i<n->n;i++)refs(n->a[i],s,below);}
static void live(Node*n,Set*s);
static bool plain(Node*n){return n->k==N_LOCAL;}
/* prt: a local a writer among the siblings updates; (v k) of it reads (v is a collection, or the writer raises) */
static bool wrnat(Node*n){if(n->k!=N_NAT)return false;int f=((Native*)OBJ(n->v))->fl;return !(f&4)&&!(f&2);}
static int wroot(Node*n){if(n->k==N_LOCAL)return n->id;if(wrnat(n)&&n->n)return wroot(n->a[0]);return -1;}
static int sroot(Node**a,int n){for(int i=0;i<n;i++)if(wrnat(a[i])){int r=wroot(a[i]);if(r>=0)return r;}return -1;}
static bool pure(Node*n,bool*w){switch(n->k){case N_LOCAL:case N_CONST:case N_CAP:return true;case N_NAT:{int f=((Native*)OBJ(n->v))->fl;if(f&4)return false;if(!(f&2)){*w=true;int o=vm->prt,r=wroot(n);if(r>=0)vm->prt=r;bool ok=true;for(int i=0;i<n->n&&ok;i++)ok=pure(n->a[i],w);vm->prt=o;return ok;}break;}
  case N_CALL:if(vm->prt>=0&&n->n>=2&&n->n<=3&&n->a[0]->k==N_LOCAL&&n->a[0]->id==vm->prt){for(int i=1;i<n->n;i++)if(!pure(n->a[i],w))return false;return true;}return false;
  case N_PRIM:case N_VEC:case N_IF:break;default:return false;}
 for(int i=0;i<n->n;i++)if(!pure(n->a[i],w))return false;return true;}
static int ordr(Node*n);static int ordrs(Node**a,int n,int i){int o=vm->prt;vm->prt=sroot(a,n);int r=ordr(a[i]);vm->prt=o;return r;}
static int ordr(Node*n){bool w=false;return n->k==N_LOCAL?2:pure(n,&w)&&w?1:0;}   // 0 first, 1 pure writers, 2 plain locals
static void livea(Node**a,int n,Set*s){for(int p=2;p>=0;p--)for(int i=n-1;i>=0;i--)if(ordrs(a,n,i)==p)live(a[i],s);}
static void live(Node*n,Set*s){switch(n->k){
 case N_LOCAL:n->last=!has(s,n->id);add(s,n->id);break;
 case N_IF:{Set t=*s,e=*s;live(n->a[1],&t);live(n->a[2],&e);for(int i=0;i<4;i++){u64 u=t.w[i]|e.w[i];n->d0.w[i]=u&~t.w[i];n->d1.w[i]=u&~e.w[i];s->w[i]=u;}live(n->a[0],s);break;}
 case N_LET:live(n->a[1],s);n->dropv=!has(s,n->id);del(s,n->id);live(n->a[0],s);break;
 case N_LOOP:{int m=n->n-1;Set out=*s;
  n->d1=*s;refs(n->a[m],&n->d1,n->id);for(;;){*s=out;live(n->a[m],s);Set h=*s;for(int i=0;i<m;i++)del(&h,n->id+i);if(!memcmp(&h,&n->d1,sizeof h))break;n->d1=h;} // to a fixed point
  n->d0=(Set){{0}};for(int i=0;i<m;i++){if(!has(s,n->id+i))add(&n->d0,n->id+i);del(s,n->id+i);}
  for(int i=m-1;i>=0;i--)live(n->a[i],s);break;}
 case N_RECUR:*s=n->loop->d1;livea(n->a,n->n,s);break;
 case N_CALL:{int m=n->argc;
  livea(n->a,m,s);break;}
 case N_HANDLE:for(int i=n->n-1;i>=0;i--)live(n->a[i],s);break;
 case N_TRY:{Set c=n->op?(Set){{0}}:*s,b=*s;live(n->a[1],&c);n->dropv=!n->op&&!has(&c,n->id);del(&c,n->id);if(n->op)live(n->a[2],&b);n->d1=c;for(int i=0;i<4;i++){n->d0.w[i]=c.w[i]&~b.w[i];s->w[i]=b.w[i]|c.w[i];}live(n->a[0],s);break;}
 case N_DO:for(int i=n->n-1;i>=0;i--)live(n->a[i],s);break;
 default:livea(n->a,n->n,s);}}

