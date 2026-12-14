/* Lunula: embedding API. Compile lunula.c with -DLN_LIB and link it in.

   A VM (LnVM) is one interpreter: its own memory, names, globals and stacks. A process may open several, and a thread
   may use several in turn; a VM is used by one thread at a time (it has no locks). Every function takes the VM. A
   value belongs to the VM that made it: never give one VM a value of another (a keyword is a number in its VM's own
   table of names); pass numbers and text across yourself. Native code (`native`, `defc`) works across multiple VMs
   in the same process. Built into a shared object, compile lunula.c
   with -ftls-model=initial-exec when the object is loaded at program start: the default model costs up to a tenth.

   Ownership: a function that returns a ln_value gives you a reference; ln_unref it when done.
   ln_vector, ln_push, ln_set, ln_raise and ln_call take over the references passed to them as elements, keys,
   values or arguments (ln_push and ln_set also take the collection). Everything else borrows.
   When they refuse an input (ln_push on a non-vector, ln_set on a non-map or with an unhashable key, ln_call with more than 64
   arguments) they still release what they took and hand back the collection unchanged (ln_call returns 1).
   Out of memory, or an error inside a helper called outside ln_eval/ln_call, ends the process.

   The program reaches you through names in earmuffs that the host gives: (*println* "hi"), (*slurp* path), and one
   *name* for each question you add. You are the outermost answer: ln_eval runs inside the host, so code there sees
   them. They are implicit arguments: a function that uses one (prn uses *println*) takes it first, before the
   arguments written, though no call in Lunula writes it. ln_call_global(vm, "main", 0, 0, &r) gives a function the
   host's names it takes (and fails when it needs one the host does not give); ln_call passes only what you give it.
   ln_defop answers a question: "write", "write-err", "read-file", "write-file", "append-file", "random", "args" are
   the raw ones under *print*, *eprintln*, *slurp*, *spit*, *rand* and *args*; any other name x (built in, like "getenv",
   or yours) is given to programs as *x*. A script cannot pause across a function of yours that is still running. */
#ifndef LUNULA_H
#define LUNULA_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef uint64_t ln_value;
typedef struct LnVM LnVM;
typedef enum{LN_NIL,LN_BOOL,LN_INT,LN_FLOAT,LN_KEYWORD,LN_SYMBOL,LN_STRING,LN_VECTOR,LN_MAP,LN_FUNCTION,LN_SET,LN_TAGGED}ln_type;
typedef ln_value(*ln_host)(LnVM*vm,void*data,const ln_value*args,int n);   /* vm: the one asking; args borrowed; returns a reference; may ln_raise */
#define LN_NIL_VALUE ((ln_value)6)

LnVM*ln_open(void);                                               /* a new VM; NULL when there is no memory for it */
void ln_close(LnVM*vm);                                           /* frees it and every value of it; not from inside one of its host functions */
int ln_eval(LnVM*vm,const char*src,size_t len,ln_value*out);      /* 0 ok, 1 error; out may be NULL */
/* 0 ok, 1 error, 2 abandoned: code below your function took over (a run's caller that did not resume it); clean up and return, and the VM carries on unwinding.
   At most 64 arguments. */
int ln_call(LnVM*vm,ln_value f,const ln_value*args,int n,ln_value*out);
ln_value ln_global(LnVM*vm,const char*name);                      /* nil when undefined */
void ln_defop(LnVM*vm,const char*name,int params,ln_host fn,void*data); /* answers the host question name (given as *name*): adds one, or replaces write, read-file and the rest */
int ln_call_global(LnVM*vm,const char*name,const ln_value*args,int n,ln_value*out); /* as ln_call on the global name, giving it first the host names it takes */
void ln_raise(LnVM*vm,ln_value v);                                /* only inside an ln_host, with its vm; does not return (longjmp) */
const char*ln_error_text(LnVM*vm);
ln_value ln_error(LnVM*vm);

ln_value ln_ref(LnVM*vm,ln_value v);
void ln_unref(LnVM*vm,ln_value v);
ln_type ln_typeof(LnVM*vm,ln_value v);
ln_value ln_int(LnVM*vm,int64_t x);  /* any int64: past 61 bits it is a big integer, still LN_INT */
ln_value ln_float(LnVM*vm,double x);
ln_value ln_bool(LnVM*vm,bool x);
ln_value ln_string(LnVM*vm,const char*s,size_t n);
ln_value ln_keyword(LnVM*vm,const char*s);
ln_value ln_vector(LnVM*vm,const ln_value*items,int n);
ln_value ln_map(LnVM*vm);
int64_t ln_as_int(LnVM*vm,ln_value v);  /* 0 for an integer outside int64; ln_as_float gives it as a float */
bool ln_to_int64(LnVM*vm,ln_value v,int64_t*out); /* true iff v is an integer fitting in int64 */
double ln_as_float(LnVM*vm,ln_value v);
bool ln_truthy(LnVM*vm,ln_value v);
const char*ln_as_string(LnVM*vm,ln_value v,size_t*n);   /* strings, keywords, symbols; NULL otherwise */
size_t ln_count(LnVM*vm,ln_value v);
ln_value ln_nth(LnVM*vm,ln_value v,size_t i);
ln_value ln_get(LnVM*vm,ln_value m,ln_value k);         /* keys: scalars, strings, bigints, or hashable collections */
ln_value ln_push(LnVM*vm,ln_value v,ln_value x);
ln_value ln_set(LnVM*vm,ln_value m,ln_value k,ln_value x);
ln_value ln_entries(LnVM*vm,ln_value v);                /* vector of [k v] pairs for maps, items for sets/vectors, nil otherwise */
ln_value ln_tag(LnVM*vm,ln_value v);                    /* tag symbol for LN_TAGGED, nil otherwise */
ln_value ln_untag(LnVM*vm,ln_value v);                  /* wrapped value for LN_TAGGED, nil otherwise */
char*ln_print(LnVM*vm,ln_value v);                      /* free() it */
size_t ln_live(LnVM*vm);                                /* live objects, for leak checks */
#ifdef __cplusplus
}
#endif
#endif
