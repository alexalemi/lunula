// A host: its own write in place of the default and its own questions (*twice*, *fail*); ln_eval runs inside the host. Its own write, a nested call from a host op, errors in both directions, pausing, and no leaks.
#include "../lunula.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static char out[256];static int bad;
#define OK(x) do{if(!(x)){printf("embed FAIL line %d: %s (%s)\n",__LINE__,#x,ln_error_text());bad++;}}while(0)
static ln_value h_write(void*d,const ln_value*a,int n){(void)n;strncat((char*)d,ln_as_string(a[0],0),200);return LN_NIL_VALUE;}
static ln_value h_twice(void*d,const ln_value*a,int n){(void)d;(void)n;ln_value r,x=ln_ref(a[1]);if(ln_call(a[0],&x,1,&r))ln_raise(ln_error());x=r;if(ln_call(a[0],&x,1,&r))ln_raise(ln_error());return r;}
static ln_value h_fail(void*d,const ln_value*a,int n){(void)d;(void)a;(void)n;ln_value m=ln_set(ln_map(),ln_keyword("host"),ln_int(7));ln_raise(m);return m;}
static ln_value ev(const char*s){ln_value v=LN_NIL_VALUE;if(ln_eval(s,strlen(s),&v)){printf("embed: %s in %s\n",ln_error_text(),s);bad++;}return v;}
static bool is(const char*src,const char*want){ln_value v=ev(src);char*p=ln_print(v);bool r=!strcmp(p,want);if(!r)printf("got %s want %s\n",p,want);free(p);ln_unref(v);return r;}
int main(void){ln_open();ln_defop("write",1,h_write,out);ln_defop("twice",2,h_twice,0);ln_defop("fail",0,h_fail,0);
 ln_unref(ev("(*println* \"hi\" [1 2])"));OK(!strcmp(out,"hi [1 2]\n"));
 OK(is("(*twice* (fn [x] (* x 10)) 4)","400"));OK(is("(try (*twice* (fn [x] (raise [:in x])) 4) (catch [:in x] (+ x 1)))","5"));
 OK(is("(try [1 (*fail*)] (catch {:host h} h))","7"));OK(is("((fn [v] (try (*twice* (fn [x] (raise [:in x])) v) (catch [:in x] x))) [1])","[1]"));OK(is("((fn [v] (try (*fail*) (catch {:host h} [v h]))) [2])","[[2] 7]"));OK(is("(apply *twice* [inc 1])","3"));OK(is("(let [*twice* (fn [& a] :mine)] (*twice* inc 1))",":mine"));
 OK(is("(%defop ask []) (%handle (*twice* (fn [x] (+ x (ask))) 1) (ask [] 5))","11"));
 OK(is("(try (%handle (*twice* (fn [x] (ask)) 1) (ask [] k (k 1))) (catch {:error e} e))",":pause"));
 OK(is("(try (%handle (try (*twice* (fn [x] (ask)) 1) (catch e :inner)) (ask [] (raise :h))) (catch e [:outer e]))","[:outer :h]"));
 OK(is("(try (*twice* (fn [x] (*twice* (fn [y] (if (> y 1) (raise :deep) (+ y 1))) x)) 1) (catch e e))",":deep"));
 OK(is("(try (apply *twice* [(fn [x] (try (apply *twice* [(fn [y] (raise [y]))  [x]]) (catch e e))) [[1]]]) (catch e e))","[[[[[[1]]]]]]"));
 ln_value bad_;OK(ln_eval("(+ 1 :a)",8,&bad_)==1);OK(strstr(ln_error_text(),"not a number"));OK(ln_eval("(foo",4,&bad_)==1);
 ln_unref(ev("(%defop frame [x]) (defn main [] ((fn again [i] (again (+ i (frame i)))) 0)) (defn start [] (%handle (main) (frame [x] k [x k])))"));
 ln_value st=ln_global("start"),r;OK(!ln_call(st,0,0,&r));size_t live=0;
 for(int i=0;i<200;i++){if(i==10)live=ln_live();ln_value k=ln_nth(r,1);OK(ln_as_int((ln_nth(r,0)))==i*2);ln_unref(r);ln_value a=ln_int(2);OK(!ln_call(k,&a,1,&r));ln_unref(k);}
 OK(ln_live()==live);ln_unref(r);
 ln_value tw=ev("(fn [i] (try (apply *twice* [(fn [x] (if (= x [2]) (raise [x x]) [(+ 1 (nth x 0))])) [i]]) (catch e 0)))");
 for(int i=0;i<200;i++){if(i==10)live=ln_live();ln_value a=ln_int(i%4);OK(!ln_call(tw,&a,1,&r));ln_unref(r);}OK(ln_live()==live);
 ln_value fl=ev("(fn [i] (try [[i] (*fail*)] (catch e e)))");for(int i=0;i<200;i++){if(i==10)live=ln_live();ln_value a=ln_int(i);OK(!ln_call(fl,&a,1,&r));ln_unref(r);}OK(ln_live()==live);
 ln_value ab=ev("(fn [i] (%handle [[i] (*twice* (fn [x] (ask)) [1])] (ask [] k [i])))");for(int i=0;i<200;i++){if(i==10)live=ln_live();ln_value a=ln_int(i);OK(!ln_call(ab,&a,1,&r));ln_unref(r);}OK(ln_live()==live);
 ln_value un=ev("(fn [i] [[i] (raise [i])])");for(int i=0;i<200;i++){if(i==10)live=ln_live();ln_value a=ln_int(i);OK(ln_call(un,&a,1,&r)==1);}OK(ln_live()==live);
 {ln_value b=ln_int(INT64_MAX),c=ln_int(INT64_MIN);OK(ln_typeof(b)==LN_INT&&ln_as_int(b)==INT64_MAX&&ln_as_int(c)==INT64_MIN);ln_value p=ev("(pow 2 100)");OK(ln_typeof(p)==LN_INT&&ln_as_int(p)==0&&ln_as_float(p)==1267650600228229401496703205376.0);ln_unref(b);ln_unref(c);ln_unref(p);} /* integers past 61 bits */
 ln_value v=ln_vector((ln_value[]){ln_int(1),ln_string("x",1)},2);v=ln_push(v,ln_float(.5));char*p=ln_print(v);OK(!strcmp(p,"[1 \"x\" 0.5]"));free(p);OK(ln_count(v)==3&&ln_typeof(v)==LN_VECTOR);ln_unref(v);
 ln_unref(ev("(defn greet [who] (*println* \"hi\" who) who) (defn pure [x] (* 2 x)) (defn needs [] *other*)"));
 {out[0]=0;ln_value a=ln_string("ann",3);OK(!ln_call_global("greet",&a,1,&r));OK(!strcmp(out,"hi ann\n"));ln_unref(r);
  a=ln_int(4);OK(!ln_call_global("pure",&a,1,&r)&&ln_as_int(r)==8);OK(ln_call_global("needs",0,0,&r)==1&&strstr(ln_error_text(),"*other*"));OK(ln_call_global("nope",0,0,&r)==1);}
 if(!bad)puts("embed: ok");return bad!=0;}
