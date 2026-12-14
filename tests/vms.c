// Several VMs in one process: two that take turns on one thread (the same name defined differently, names interned in a
// different order, an error in one, a host function of one that asks the other, a run of one paused while the other
// works, one closed while the other goes on, native code that is one VM's at a time), then one VM a thread.
#include "../lunula.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#if defined(__GLIBC__)&&!defined(__SANITIZE_ADDRESS__)&&!defined(__SANITIZE_THREAD__)&&!defined(__has_feature)
#include <malloc.h>
#define HEAPUSE
#elif defined(__GLIBC__)
#if !__has_feature(address_sanitizer)&&!__has_feature(thread_sanitizer)
#include <malloc.h>
#define HEAPUSE
#endif
#endif
static int bad;
#define OK(x) do{if(!(x)){printf("vms FAIL line %d: %s\n",__LINE__,#x);__atomic_add_fetch(&bad,1,__ATOMIC_SEQ_CST);}}while(0)
static ln_value ev(LnVM*m,const char*s){ln_value v=LN_NIL_VALUE;if(ln_eval(m,s,strlen(s),&v)){printf("vms: %s in %s\n",ln_error_text(m),s);__atomic_add_fetch(&bad,1,__ATOMIC_SEQ_CST);}return v;}
static bool is(LnVM*m,const char*src,const char*want){ln_value v=ev(m,src);char*p=ln_print(m,v);bool r=!strcmp(p,want);if(!r)printf("got %s want %s\n",p,want);free(p);ln_unref(m,v);return r;}
static int64_t num(LnVM*m,const char*f,int64_t x){ln_value a=ln_int(m,x),r;if(ln_call_global(m,f,&a,1,&r)){printf("vms: %s\n",ln_error_text(m));__atomic_add_fetch(&bad,1,__ATOMIC_SEQ_CST);return -1;}int64_t y=ln_as_int(m,r);ln_unref(m,r);return y;}
/* a question of one VM answered by running the other: (*other* "f" n) calls the other's f; (*other* "boom" n) fails there, and the error is raised here as text */
static ln_value h_other(LnVM*vm,void*d,const ln_value*a,int n){(void)n;LnVM*o=*(LnVM**)d;ln_value x=ln_int(o,ln_as_int(vm,a[1])),r;
 if(ln_call_global(o,ln_as_string(vm,a[0],0),&x,1,&r)){const char*t=ln_error_text(o);ln_raise(vm,ln_string(vm,t,strlen(t)));}
 int64_t y=ln_as_int(o,r);ln_unref(o,r);return ln_int(vm,y);}
static ln_value h_write(LnVM*vm,void*d,const ln_value*a,int n){(void)n;strncat((char*)d,ln_as_string(vm,a[0],0),200);return LN_NIL_VALUE;}
static void turns(void){LnVM*A=ln_open(),*B=ln_open(),*oa=B,*ob=A;char wa[256]="",wb[256]="";OK(A&&B&&A!=B);
 ln_defop(A,"other",2,h_other,&oa);ln_defop(B,"other",2,h_other,&ob);ln_defop(A,"write",1,h_write,wa);ln_defop(B,"write",1,h_write,wb);
 /* the same names, defined differently; keywords met in a different order, so their numbers differ */
 ln_unref(A,ev(A,"(def who :a) (def ks [:zeta :alpha :mid]) (defn f [x] (+ x 1)) (defn g [x] (reduce + 0 (map f (range x)))) (defmacro tw [x] (list '* 2 x))"));
 ln_unref(B,ev(B,"(def ks [:mid :alpha :zeta :b-only]) (def who :b) (defn f [x] (* x 100)) (defn g [x] (str/join \"-\" (map f (range x)))) (defn boom [x] (raise {:error :mine :message (str \"b\" x)}))"));
 for(int i=0;i<300;i++){OK(num(A,"f",i)==i+1);OK(num(B,"f",i)==i*100);}
 OK(is(A,"[who ks (g 5) (tw 4)]","[:a [:zeta :alpha :mid] 15 8]"));OK(is(B,"[who ks (g 3)]","[:b [:mid :alpha :zeta :b-only] \"0-100-200\"]"));
 {ln_value ka=ln_keyword(A,"b-only"),kb=ln_keyword(B,"b-only");size_t n;OK(!strcmp(ln_as_string(A,ka,&n),"b-only")&&n==6&&!strcmp(ln_as_string(B,kb,0),"b-only"));OK(is(B,"(nth ks 3)",":b-only"));}
 {ln_value v;OK(ln_eval(B,"(tw 4)",6,&v)==1&&strstr(ln_error_text(B),"tw"));} /* A's macro is not B's */
 /* redefined in one, while the other has code that copied its own f */
 ln_unref(A,ev(A,"(defn f [x] (- x 1))"));OK(num(A,"f",10)==9&&num(B,"f",10)==1000);OK(is(A,"(g 5)","5"));OK(is(B,"(g 2)","\"0-100\""));
 /* an error in one: its text is its own, the other goes on and has none */
 {ln_value v;OK(ln_eval(A,"(+ 1 :a)",8,&v)==1);OK(strstr(ln_error_text(A),"not a number"));OK(!strstr(ln_error_text(B),"not a number"));OK(num(B,"f",2)==200);
  OK(ln_eval(B,"(nope 1)",8,&v)==1);OK(strstr(ln_error_text(B),"nope")&&strstr(ln_error_text(A),"not a number"));ln_value e=ln_error(A);OK(ln_typeof(A,e)==LN_MAP);ln_unref(A,e);OK(num(A,"f",2)==1);}
 /* one asks the other from inside a host function, three deep; an error over there comes back as one here */
 ln_unref(A,ev(A,"(defn via [x] (+ 1 (*other* \"f\" x))) (defn deep [x] (*other* \"back\" x))"));ln_unref(B,ev(B,"(defn back [x] (+ 5 (*other* \"f\" x)))"));
 {ln_value a=ln_int(A,7),r;OK(!ln_call_global(A,"via",&a,1,&r)&&ln_as_int(A,r)==701);ln_unref(A,r);a=ln_int(A,7);OK(!ln_call_global(A,"deep",&a,1,&r)&&ln_as_int(A,r)==11);ln_unref(A,r);}
 OK(is(A,"(try (*other* \"boom\" 3) (catch e e))","\"b3\""));OK(is(A,"(*println* (f 3) who)","nil")&&!strcmp(wa,"2 :a\n")&&!*wb);OK(is(B,"(*println* who)","nil")&&!strcmp(wb,":b\n"));
 /* a run of A paused, its rest held here, while B computes and both allocate; no object of either is lost */
 ln_unref(A,ev(A,"(%defop frame [x]) (defn main [] ((fn again [i] (again (+ i (frame i)))) 0)) (defn start [] (%handle (main) (frame [x] k [x k])))"));
 ln_unref(B,ev(B,"(defn work [n] (count (reduce (fn [m i] (assoc m (str i) [i])) {} (range n))))"));
 {ln_value st=ln_global(A,"start"),r;OK(!ln_call(A,st,0,0,&r));size_t la=0,lb=0;
  for(int i=0;i<200;i++){if(i==10){la=ln_live(A);lb=ln_live(B);}OK(num(B,"work",50)==50);ln_value k=ln_nth(A,r,1),x=ln_nth(A,r,0);OK(ln_as_int(A,x)==i*2);ln_unref(A,r);ln_value a=ln_int(A,2);OK(!ln_call(A,k,&a,1,&r));ln_unref(A,k);}
  OK(ln_live(A)==la&&ln_live(B)==lb);ln_unref(A,r);}
 /* big blocks in both (they are malloc's own, and tracked); B is closed while A still holds its own; a third VM takes B's place */
 ln_unref(A,ev(A,"(def big (vec (range 200000))) (def strs (mapv str (range 3000)))"));ln_unref(B,ev(B,"(def big (mapv (fn [i] (* 3 i)) (range 300000))) (def m (reduce (fn [m i] (assoc m i (str i))) {} (range 20000)))"));
 OK(is(B,"[(count big) (count m) (nth big 1000)]","[300000 20000 3000]"));ln_value held=ln_global(B,"m");(void)held; /* never released: closing frees it all the same */
 ln_close(B);oa=0;OK(is(A,"[(reduce + 0 big) (count strs) (f 3) who]","[19999900000 3000 2 :a]"));
 LnVM*C=ln_open();oa=C;ln_unref(C,ev(C,"(defn f [x] (* x x))"));OK(num(C,"f",12)==144&&num(A,"via",12)==145&&num(A,"f",12)==11);
#ifdef VMS_NATIVE
 /* native code and defc work across multiple VMs simultaneously */
 OK(is(A,"(defn sq [x] (* x x)) ((native sq) 9)","81"));
 OK(is(C,"(defn cube [x] (* x x x)) ((native cube) 3)","27"));
 OK(num(A,"sq",5)==25&&num(C,"cube",4)==64);
 OK(is(A,"(defc :pure \"int ln_add1(int x);\" \"int ln_add1(int x){return x+1;}\") (ln_add1 41)","42"));
 OK(is(C,"(defc :pure \"int ln_add1(int x);\" \"int ln_add1(int x){return x+1;}\") (ln_add1 99)","100"));
 ln_close(A);OK(is(C,"(defn sq [x] (* x x)) ((native sq) 9)","81")); /* the very module A had loaded */
#else
 ln_close(A);
#endif
 /* what else a VM keeps until it is closed (the leak check sees what ln_close forgot): thawed functions and a thawed paused run, a library's text, methods, captured output */
 OK(is(C,"(defn h [n] (reduce + 0 (map inc (range n)))) (def h2 (thaw (freeze h))) (%defop ask1 [x]) (def k (%handle ((fn [] (+ 1 (ask1 1)))) (ask1 [x] k k))) (def k2 (thaw (freeze k)))"
  " (defmethod area [#circle c] (* 3 (c :r))) (import \"std/json\" :as json) (def txt (str/join \",\" (range 300000)))"
  " [(h2 10) (k2 4) (with-out-str (*println* (area #circle {:r 2}))) (json/write {:a [1 2]}) (peg-match (quote (<- :d+)) \"123\") (count txt) (count (thaw (freeze {:a (vec (range 1000)) :f h})))]",
  "[55 5 \"6\\n\" \"{\\\"a\\\":[1,2]}\" [\"123\"] 1988889 2]"));{ln_value v;OK(ln_eval(C,"(thaw \"LNF1garbage\")",20,&v)==1);}
 OK(num(C,"f",5)==25);ln_close(C);}
/* a VM a thread, all at once: each opens its own, runs a program with its own answer, and closes it */
static void*one(void*p){long id=(long)p;LnVM*m=ln_open();char src[600],want[64];
 snprintf(src,sizeof src,"(def id %ld) (defn f [x] (+ x id)) (defn job [n] (let [m (reduce (fn [m i] (assoc m (keyword (str \"k\" (mod i 50) \"-\" id)) (f i))) {} (range n)) v (mapv (fn [i] (try (if (= 0 (mod i 7)) (raise [:odd i]) i) (catch [:odd j] (- j)))) (range n))] (+ (reduce + 0 (vals m)) (reduce + 0 v) (count (str/join \",\" (sort (map str (keys m))))))))",id);
 ln_unref(m,ev(m,src));int64_t first=0;for(int i=0;i<40;i++){int64_t r=num(m,"job",400);if(!i)first=r;OK(r==first&&r>0);OK(num(m,"f",i)==i+id);}
#ifdef VMS_NATIVE
 OK(is(m,"(defn nf [x] (+ x id)) ((native nf) 10)",({static _Thread_local char wb[32];snprintf(wb,sizeof wb,"%ld",10+id);wb;})));
#endif
 snprintf(want,sizeof want,"%ld",id);OK(is(m,"id",want));ln_value v;OK(ln_eval(m,"(nope)",6,&v)==1&&strstr(ln_error_text(m),"nope"));ln_close(m);return (void*)first;}
/* a VM made on one thread and used on another, one thread at a time */
static void*use(void*p){LnVM*m=p;OK(num(m,"f",1)==42);OK(is(m,"(reduce + 0 (map f (range 100)))","9050"));return 0;}
/* opened and closed over and over: what the process holds does not grow */
static void cycles(void){
#ifdef HEAPUSE
 size_t at5=0,end=0;for(int i=0;i<60;i++){LnVM*m=ln_open();ln_unref(m,ev(m,"(defn f [n] (reduce + 0 (map inc (range n)))) (def big (vec (range 100000))) (def m (reduce (fn [m i] (assoc m (keyword (str \"k\" i)) [i (str i)])) {} (range 3000))) (try (raise :x) (catch e e)) [(f 1000) (sort (map str (range 500)))]"));ln_value v;OK(ln_eval(m,"(let [x (undefined-name 1)] x)",30,&v)==1);ln_close(m);
  struct mallinfo2 mi=mallinfo2();size_t u=mi.uordblks+mi.hblkhd;if(i==25)at5=u;end=u;} /* by then malloc's own caches of freed blocks, which it counts as in use, are full (tests/run.sh turns the per-thread one off: it fills too slowly) */
 if(end>at5+4096){printf("vms: 34 more VMs opened and closed left %zu bytes more in use\n",end-at5);bad++;}
#endif
}
int main(void){turns();cycles();
 enum{T=6};pthread_t t[T];void*r[T];for(long i=0;i<T;i++)pthread_create(&t[i],0,one,(void*)(i+1));for(int i=0;i<T;i++)pthread_join(t[i],&r[i]);for(int i=1;i<T;i++)OK(r[i]!=r[0]);
 LnVM*m=ln_open();ln_unref(m,ev(m,"(defn f [x] (+ x 41))"));pthread_t u;pthread_create(&u,0,use,m);pthread_join(u,0);OK(num(m,"f",2)==43);ln_close(m);
 if(!bad)puts("vms: ok");fflush(stdout);return bad!=0;}
