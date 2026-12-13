// ───── Interning
typedef struct Nm{char*s;u32 n;u64 h;}Nm; /* h: hbytes of the name, which the hash of a keyword or symbol starts from */
static u64 hbytes(const char*s,size_t n){u64 h=0xcbf29ce484222325ull;for(size_t i=0;i<n;i++)h=(h^(u8)s[i])*0x100000001b3ull;return h;}
static u64 mix(u64 x){x^=x>>33;x*=0xff51afd7ed558ccdull;x^=x>>33;x*=0xc4ceb9fe1a85ec53ull;return x^x>>33;}
static u32 intern(const char*s,size_t n){
 if(vm->nnames*2>=vm->ntabcap){vm->ntabcap=vm->ntabcap?vm->ntabcap*2:1024;free(vm->ntab);vm->ntab=calloc(vm->ntabcap,4);for(u32 i=0;i<vm->nnames;i++){u32 p=mix(vm->names[i].h)&(vm->ntabcap-1);while(vm->ntab[p])p=(p+1)&(vm->ntabcap-1);vm->ntab[p]=i+1;}}
 u64 hb=hbytes(s,n);u32 p=mix(hb)&(vm->ntabcap-1);for(;vm->ntab[p];p=(p+1)&(vm->ntabcap-1)){Nm*m=&vm->names[vm->ntab[p]-1];if(m->n==n&&!memcmp(m->s,s,n))return vm->ntab[p]-1;}
 if(vm->nnames==vm->cnames){vm->cnames=vm->cnames?vm->cnames*2:512;vm->names=realloc(vm->names,vm->cnames*sizeof*vm->names);}
 char*c=malloc(n+1);memcpy(c,s,n);c[n]=0;vm->names[vm->nnames]=(Nm){c,(u32)n,hb};vm->ntab[p]=vm->nnames+1;return vm->nnames++;}
#define SYM(s) ((V)((u64)intern(s,strlen(s))<<3|7))
/* Hygiene (spec/hygiene.md): a symbol's word holds, above its number, the mark of the macro expansion that wrote it (0: the
   program's text), and bit 63 while it is an argument of a macro that is running. = and hash do not see marks; only
   the lookup of a local does. */
#define HSH 35
#define HB(v) ((v)&((1ull<<HSH)-1))
#define HCOL(v) ((v)>>HSH<<HSH)
#define HM (1ull<<63)
#define HGLOB (1ull<<HSH)           /* written by C for a global: no local has this mark */
#define HCALL (0x7ffffffull<<HSH)   /* (caller 'x): becomes the mark of the macro call */
static const char*nm(V v){return vm->names[(u32)(v>>3)].s;}

