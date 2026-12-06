/* Lunula: embedding API. Compile lunula.c with -DLN_LIB and link it in. One VM per process, used from one thread.

   Ownership: a function that returns a ln_value gives you a reference; ln_unref it when done.
   ln_vector, ln_push, ln_set, ln_raise and ln_call take over the references passed to them as elements, keys,
   values or arguments (ln_push and ln_set also take the collection). Everything else borrows.
   When they refuse an input (ln_push on a non-vector, ln_set with a collection key, ln_call with more than 64
   arguments) they still release what they took and hand back the collection unchanged (ln_call returns 1).
   Out of memory, or an error inside a helper called outside ln_eval/ln_call, ends the process.

   The program reaches you through names in earmuffs that the host gives: (*println* "hi"), (*slurp* path), and one
   *name* for each question you add. You are the outermost answer: ln_eval runs inside the host, so code there sees
   them. They are implicit arguments: a function that uses one (prn uses *println*) takes it first, before the
   arguments written, though no call in Lunula writes it. ln_call_global("main", 0, 0, &r) gives a function the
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
typedef enum{LN_NIL,LN_BOOL,LN_INT,LN_FLOAT,LN_KEYWORD,LN_SYMBOL,LN_STRING,LN_VECTOR,LN_MAP,LN_FUNCTION}ln_type;
typedef ln_value(*ln_host)(void*data,const ln_value*args,int n);   /* args borrowed; returns a reference; may ln_raise */
#define LN_NIL_VALUE ((ln_value)6)

bool ln_open(void);
int ln_eval(const char*src,size_t len,ln_value*out);              /* 0 ok, 1 error; out may be NULL */
/* 0 ok, 1 error, 2 abandoned: code below your function took over (a run's caller that did not resume it); clean up and return, and the VM carries on unwinding.
   At most 64 arguments. */
int ln_call(ln_value f,const ln_value*args,int n,ln_value*out);
ln_value ln_global(const char*name);                              /* nil when undefined */
void ln_defop(const char*name,int params,ln_host fn,void*data);   /* answers the host question name (given as *name*): adds one, or replaces write, read-file and the rest */
int ln_call_global(const char*name,const ln_value*args,int n,ln_value*out); /* as ln_call on the global name, giving it first the host names it takes */
void ln_raise(ln_value v);                                        /* only inside an ln_host; does not return (longjmp) */
const char*ln_error_text(void);
ln_value ln_error(void);

ln_value ln_ref(ln_value v);
void ln_unref(ln_value v);
ln_type ln_typeof(ln_value v);
ln_value ln_int(int64_t x);          /* any int64: past 61 bits it is a big integer, still LN_INT */
ln_value ln_float(double x);
ln_value ln_bool(bool x);
ln_value ln_string(const char*s,size_t n);
ln_value ln_keyword(const char*s);
ln_value ln_vector(const ln_value*items,int n);
ln_value ln_map(void);
int64_t ln_as_int(ln_value v);       /* 0 for an integer outside int64; ln_as_float gives it as a float */
double ln_as_float(ln_value v);
bool ln_truthy(ln_value v);
const char*ln_as_string(ln_value v,size_t*n);   /* strings, keywords, symbols; NULL otherwise */
size_t ln_count(ln_value v);
ln_value ln_nth(ln_value v,size_t i);
ln_value ln_get(ln_value m,ln_value k);         /* keys: anything but collections */
ln_value ln_push(ln_value v,ln_value x);
ln_value ln_set(ln_value m,ln_value k,ln_value x);
char*ln_print(ln_value v);                      /* free() it */
size_t ln_live(void);                           /* live objects, for leak checks */
#ifdef __cplusplus
}
#endif
#endif
