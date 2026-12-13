// ───── Values: low 3 bits. 0 int61 · 1,4,5 float (self-tagged) · 2 pointer · 3 keyword · 6 nil/bool · 7 symbol
#define NIL 6ull
#define FALSE 14ull
#define TRUE 22ull
#define HOLE 30ull
#define TOMB 38ull
#define GONE 46ull                            // compiled code has handed over to the interpreter: see cur
#define LBL(i) ((V)(i)<<3|6)                // the label of a boxed variable's place; i > 15
#define TAG(v) ((v)&7)
#define ISINT(v) (TAG(v)==0)
#define ISPTR(v) (TAG(v)==2)
#define ISKW(v) (TAG(v)==3)
#define ISSYM(v) (TAG(v)==7)
#define INT(x) ((V)((u64)(i64)(x)<<3))
#define IVAL(v) ((i64)(v)>>3)
#define BOOL(b) ((b)?TRUE:FALSE)
#define FALSY(v) (((v)&~8ull)==6)
#define OBJ(v) ((Obj*)((v)-2))
#define PTR(o) ((V)(o)+2)
#define INTMAX61 ((i64)((1ull<<60)-1))
#define INTMIN61 (-INTMAX61-1)
enum{T_FLO,T_STR,T_VEC,T_MAP,T_FN,T_NATIVE,T_OP,T_CONT,T_OVEC,T_OMAP,T_NODE,T_CACHE,T_EXPR,T_TAGD,T_BIG};
typedef struct{u32 rc;u8 type,flag;uint16_t pad;u32 n,cap;}Obj;      // 16 bytes
typedef struct{Obj o;double d;}Flo;typedef struct{Obj o;u32 d[];}Big; /* an integer past 61 bits: see Integers past 61 bits */
typedef struct{Obj o;char s[];}Str;
typedef struct{Obj o;V d[];}Vec;                                     // flag 1: list (code)
typedef struct{u64 h;V k,v;}Ent;
typedef struct{Obj o;u64 lg;Ent e[];}Map;                            // lg 0: packed, sorted by hash
typedef struct Proto Proto;
typedef struct{Obj o;Proto*p;V cap[];}Fn;
typedef V(*Nat)(V*a,int n);

typedef struct{Obj o;Nat f;const char*name;int lo,hi,fl;}Native;       // fl 1 takes overlays, 2 only reads, 4 has an effect
typedef struct{Obj o;V sym;int np;Nat host;ln_host uhost;void*ud;}Ques;                      // an op; o.n is its global slot. host answers when no handler does
typedef struct Frame{const struct Ins*ip;V*r;Proto*p;u32 prev,aux;}Frame;typedef struct{Obj o;V f,v;}Cache;  // Cache: what memoize keeps (v: a map from arguments to values)
#define CACHE(v) ((Cache*)OBJ(v))
typedef struct{Obj o;V form;}Expr;                                    // code standing for a value not known yet
   // return address, or (r odd) a marker; prev is the marker below + 1
typedef struct{Obj o;u64 mt;V d[];}Cont;                              // the rest: o.n registers, then o.cap frames, positions relative
#define CFR(c) ((Frame*)((c)->d+(c)->o.n))
typedef struct{Obj o;V base,root;i64 credit;u32 off,t0,pmax;V tail;}Ov; /* off: a vector view from base[off] (rest, drop); root is NIL then. tail: a flat vector of what was added at the end, items t0 and up (t0 a multiple of 32); pmax: one past the last page the tree got */                      // overlay: shared flat base under a small tree of changes
typedef struct{Obj o;V s[];}Nd;                                       // o.n data bits, o.cap child bits; s = (hash,key,val)* child*
#define OV(v) ((Ov*)OBJ(v))
#define MARKED(f) ((uintptr_t)(f)->r&1)
#define ISV(v) (IS(v,T_VEC)||IS(v,T_OVEC))
#define ISM(v) (IS(v,T_MAP)||IS(v,T_OMAP))
#define ISSET(v) ((IS(v,T_MAP)&&OBJ(v)->flag==1)||(IS(v,T_OMAP)&&OBJ(OV(v)->base)->flag==1)) // a set: a map, flag 1, each element its own value
#define SHARE_AT 64
#define STR(v) ((Str*)OBJ(v))
#define VEC(v) ((Vec*)OBJ(v))
#define MAP(v) ((Map*)OBJ(v))
#define FN(v) ((Fn*)OBJ(v))
#define IS(v,t) (ISPTR(v)&&OBJ(v)->type==(t))
#define IMMORTAL 0x40000000u
