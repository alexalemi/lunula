// A host: its own write in place of the default and its own questions (*twice*, *fail*); ln_eval runs inside the host. Its own write, a nested call from a host op, errors in both directions, pausing, and no leaks.
#include "../lunula.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static char out[256];static int bad;static LnVM*M;
#define OK(x) do{if(!(x)){printf("embed FAIL line %d: %s (%s)\n",__LINE__,#x,ln_error_text(M));bad++;}}while(0)
static ln_value h_write(LnVM*vm,void*d,const ln_value*a,int n){(void)n;if(vm!=M)bad++;strncat((char*)d,ln_as_string(M,a[0],0),200);return LN_NIL_VALUE;}
static ln_value h_twice(LnVM*vm,void*d,const ln_value*a,int n){(void)d;(void)n;(void)vm;ln_value r,x=ln_ref(M,a[1]);if(ln_call(M,a[0],&x,1,&r))ln_raise(M,ln_error(M));x=r;if(ln_call(M,a[0],&x,1,&r))ln_raise(M,ln_error(M));return r;}
static ln_value h_fail(LnVM*vm,void*d,const ln_value*a,int n){(void)d;(void)a;(void)n;(void)vm;ln_value m=ln_set(M,ln_map(M),ln_keyword(M,"host"),ln_int(M,7));ln_raise(M,m);return m;}
static ln_value ev(const char*s){ln_value v=LN_NIL_VALUE;if(ln_eval(M,s,strlen(s),&v)){printf("embed: %s in %s\n",ln_error_text(M),s);bad++;}return v;}
static bool is(const char*src,const char*want){ln_value v=ev(src);char*p=ln_print(M,v);bool r=!strcmp(p,want);if(!r)printf("got %s want %s\n",p,want);free(p);ln_unref(M,v);return r;}
int main(void){M=ln_open();ln_defop(M,"write",1,h_write,out);ln_defop(M,"twice",2,h_twice,0);ln_defop(M,"fail",0,h_fail,0);
 ln_unref(M,ev("(*println* \"hi\" [1 2])"));OK(!strcmp(out,"hi [1 2]\n"));
 OK(is("(*twice* (fn [x] (* x 10)) 4)","400"));OK(is("(try (*twice* (fn [x] (raise [:in x])) 4) (catch [:in x] (+ x 1)))","5"));
 OK(is("(try [1 (*fail*)] (catch {:host h} h))","7"));OK(is("((fn [v] (try (*twice* (fn [x] (raise [:in x])) v) (catch [:in x] x))) [1])","[1]"));OK(is("((fn [v] (try (*fail*) (catch {:host h} [v h]))) [2])","[[2] 7]"));OK(is("(apply *twice* [inc 1])","3"));OK(is("(let [*twice* (fn [& a] :mine)] (*twice* inc 1))",":mine"));
 OK(is("(%defop ask []) (%handle (*twice* (fn [x] (+ x (ask))) 1) (ask [] 5))","11"));
 OK(is("(try (%handle (*twice* (fn [x] (ask)) 1) (ask [] k (k 1))) (catch {:error e} e))",":pause"));
 OK(is("(try (%handle (try (*twice* (fn [x] (ask)) 1) (catch e :inner)) (ask [] (raise :h))) (catch e [:outer e]))","[:outer :h]"));
 OK(is("(try (*twice* (fn [x] (*twice* (fn [y] (if (> y 1) (raise :deep) (+ y 1))) x)) 1) (catch e e))",":deep"));
 OK(is("(try (apply *twice* [(fn [x] (try (apply *twice* [(fn [y] (raise [y]))  [x]]) (catch e e))) [[1]]]) (catch e e))","[[[[[[1]]]]]]"));
 ln_value bad_;OK(ln_eval(M,"(+ 1 :a)",8,&bad_)==1);OK(strstr(ln_error_text(M),"not a number"));OK(ln_eval(M,"(foo",4,&bad_)==1);
 ln_unref(M,ev("(%defop frame [x]) (defn main [] ((fn again [i] (again (+ i (frame i)))) 0)) (defn start [] (%handle (main) (frame [x] k [x k])))"));
 ln_value st=ln_global(M,"start"),r;OK(!ln_call(M,st,0,0,&r));size_t live=0;
 for(int i=0;i<200;i++){if(i==10)live=ln_live(M);ln_value k=ln_nth(M,r,1);OK(ln_as_int(M,(ln_nth(M,r,0)))==i*2);ln_unref(M,r);ln_value a=ln_int(M,2);OK(!ln_call(M,k,&a,1,&r));ln_unref(M,k);}
 OK(ln_live(M)==live);ln_unref(M,r);
 ln_value tw=ev("(fn [i] (try (apply *twice* [(fn [x] (if (= x [2]) (raise [x x]) [(+ 1 (nth x 0))])) [i]]) (catch e 0)))");
 for(int i=0;i<200;i++){if(i==10)live=ln_live(M);ln_value a=ln_int(M,i%4);OK(!ln_call(M,tw,&a,1,&r));ln_unref(M,r);}OK(ln_live(M)==live);
 ln_value fl=ev("(fn [i] (try [[i] (*fail*)] (catch e e)))");for(int i=0;i<200;i++){if(i==10)live=ln_live(M);ln_value a=ln_int(M,i);OK(!ln_call(M,fl,&a,1,&r));ln_unref(M,r);}OK(ln_live(M)==live);
 ln_value ab=ev("(fn [i] (%handle [[i] (*twice* (fn [x] (ask)) [1])] (ask [] k [i])))");for(int i=0;i<200;i++){if(i==10)live=ln_live(M);ln_value a=ln_int(M,i);OK(!ln_call(M,ab,&a,1,&r));ln_unref(M,r);}OK(ln_live(M)==live);
 ln_value un=ev("(fn [i] [[i] (raise [i])])");for(int i=0;i<200;i++){if(i==10)live=ln_live(M);ln_value a=ln_int(M,i);OK(ln_call(M,un,&a,1,&r)==1);}OK(ln_live(M)==live);
 {ln_value b=ln_int(M,INT64_MAX),c=ln_int(M,INT64_MIN),z=ln_int(M,0);int64_t out64=99;
  OK(ln_typeof(M,b)==LN_INT&&ln_as_int(M,b)==INT64_MAX&&ln_as_int(M,c)==INT64_MIN);
  OK(ln_to_int64(M,z,&out64)&&out64==0);OK(ln_to_int64(M,b,&out64)&&out64==INT64_MAX);OK(ln_to_int64(M,c,&out64)&&out64==INT64_MIN);
  ln_value p=ev("(pow 2 100)");OK(ln_typeof(M,p)==LN_INT&&ln_as_int(M,p)==0&&!ln_to_int64(M,p,&out64)&&ln_as_float(M,p)==1267650600228229401496703205376.0);
  OK(!ln_to_int64(M,LN_NIL_VALUE,&out64));
  /* sets, tagged values, entries, and bigint/vector keys */
  ln_value st_=ev("#{1 2}"),tg=ev("#pt [3 4]");
  OK(ln_typeof(M,st_)==LN_SET&&ln_count(M,st_)==2);OK(ln_typeof(M,tg)==LN_TAGGED);
  ln_value tsym=ln_tag(M,tg),tu=ln_untag(M,tg);OK(ln_typeof(M,tsym)==LN_SYMBOL&&!strcmp(ln_as_string(M,tsym,0),"pt")&&ln_typeof(M,tu)==LN_VECTOR&&ln_count(M,tu)==2);
  OK(ln_tag(M,st_)==LN_NIL_VALUE&&ln_untag(M,st_)==LN_NIL_VALUE);ln_unref(M,tu);
  ln_value se=ln_entries(M,st_);OK(ln_typeof(M,se)==LN_VECTOR&&ln_count(M,se)==2);ln_unref(M,se);
  ln_value m=ln_map(M),vk=ln_vector(M,(ln_value[]){ln_int(M,1),ln_int(M,2)},2);
  m=ln_set(M,m,ln_ref(M,p),ln_int(M,77));m=ln_set(M,m,ln_ref(M,vk),ln_int(M,88));
  ln_value g1=ln_get(M,m,p),g2=ln_get(M,m,vk),me=ln_entries(M,m);
  OK(ln_as_int(M,g1)==77&&ln_as_int(M,g2)==88&&ln_typeof(M,me)==LN_VECTOR&&ln_count(M,me)==2);
  ln_unref(M,g1);ln_unref(M,g2);ln_unref(M,me);ln_unref(M,m);ln_unref(M,vk);ln_unref(M,st_);ln_unref(M,tg);
  ln_unref(M,b);ln_unref(M,c);ln_unref(M,p);} /* integers past 61 bits */
 ln_value v=ln_vector(M,(ln_value[]){ln_int(M,1),ln_string(M,"x",1)},2);v=ln_push(M,v,ln_float(M,.5));char*p=ln_print(M,v);OK(!strcmp(p,"[1 \"x\" 0.5]"));free(p);OK(ln_count(M,v)==3&&ln_typeof(M,v)==LN_VECTOR);ln_unref(M,v);
 ln_unref(M,ev("(defn greet [who] (*println* \"hi\" who) who) (defn pure [x] (* 2 x)) (defn needs [] *other*)"));
 {out[0]=0;ln_value a=ln_string(M,"ann",3);OK(!ln_call_global(M,"greet",&a,1,&r));OK(!strcmp(out,"hi ann\n"));ln_unref(M,r);
  a=ln_int(M,4);OK(!ln_call_global(M,"pure",&a,1,&r)&&ln_as_int(M,r)==8);OK(ln_call_global(M,"needs",0,0,&r)==1&&strstr(ln_error_text(M),"*other*"));OK(ln_call_global(M,"nope",0,0,&r)==1);}
 ln_close(M);if(!bad)puts("embed: ok");return bad!=0;}
